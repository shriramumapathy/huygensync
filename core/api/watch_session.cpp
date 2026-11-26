#include "watch_session.hpp"

#include <algorithm>
#include <cmath>

#include "device_opener.hpp"
#include "server_context.hpp"

namespace huysync::api::detail {

namespace {

constexpr const char* kScreen = "screen";
constexpr const char* kDelays = "picture-delays";

double delay_s(const WatchState& w) {
  const auto it = w.picture_delay_ms.find(w.target);
  return it == w.picture_delay_ms.end() ? 0.0 : it->second / 1000.0;
}

bool on_tv(const WatchState& w) { return w.target != kScreen && w.tv_conn != nullptr; }

// How long after the sound source is set its first frame is heard: the group latency and the ingest lead.
Duration sound_lead(const ServerContext& ctx) {
  return ctx.engine.status().group_latency + std::chrono::milliseconds(80);
}

void changed(ServerContext& ctx, const char* what) {
  ctx.broadcast(make_event("watch_changed", Json{{"what", what}}));
}

void stop_sound(ServerContext& ctx) {
  if (ctx.source_kind == "watch") {
    ctx.engine.set_source(nullptr);
    ctx.source_kind.clear();
  }
}

// Opens the sound at `at_s` (media time) off the control thread and makes it the zone's source; `done`
// answers on the control thread. A newer open or stop (the epoch) drops it.
void start_sound(ServerContext& ctx, double at_s, std::function<void(Status)> done) {
  auto& w = ctx.watch;
  if (!ctx.services.media) return done(Error{ErrorCode::kUnavailable, "this daemon cannot play video files"});
  const std::uint64_t epoch = w.epoch;
  const std::string path = w.path;
  at_s = std::clamp(at_s, 0.0, w.info.duration_s > 0 ? w.info.duration_s : at_s);
  auto* media = ctx.services.media;
  auto* ex = ctx.executor;
  ctx.opener->post([&ctx, media, ex, path, at_s, epoch, done = std::move(done)]() mutable {
    // A std::function must be copyable: the opened source travels in a shared box.
    auto src = std::make_shared<Result<std::unique_ptr<source::AudioSource>>>(media->open_audio(path, at_s));
    ex->post([&ctx, epoch, at_s, src, done = std::move(done)]() mutable {
      if (epoch != ctx.watch.epoch) return done(Error{ErrorCode::kCancelled, "another video was opened"});
      if (!*src) {
        ctx.watch.problem = "The sound could not be read: " + src->error().message;
        return done(src->error());
      }
      ctx.engine.set_source(std::move(*src).value());
      ctx.source_kind = "watch";
      ctx.watch.start_s = at_s;
      ctx.watch.playing = true;
      ctx.watch.ended = false;
      ctx.watch.ends_at.reset();
      ctx.broadcast(make_event("source_changed", Json{{"source", ctx.watch.path}}));
      done(ok_status());
    });
  });
}

// A TV's answer, back on the control thread for this epoch only.
Done on_control(ServerContext& ctx, std::function<void(Status)> then) {
  const std::uint64_t epoch = ctx.watch.epoch;
  auto* ex = ctx.executor;
  return [&ctx, ex, epoch, then = std::move(then)](Status s) mutable {
    ex->post([&ctx, epoch, s = std::move(s), then = std::move(then)]() mutable {
      if (epoch != ctx.watch.epoch) return;
      if (!s) ctx.watch.problem = "The TV said: " + s.error().message;
      then(std::move(s));
    });
  };
}

void play(ServerContext& ctx, Respond respond) {
  auto& w = ctx.watch;
  w.problem.clear();
  if (!on_tv(w)) {
    start_sound(ctx, w.ended ? 0.0 : w.paused_at, [&ctx, respond](Status s) {
      if (!s) return respond(s.error());
      changed(ctx, "playing");
      respond(watch_state_json(ctx));
    });
    return;
  }
  // A TV: it plays by its own clock; the sound starts when it reports playing (tick_watch).
  w.follower.reset();
  w.starting = true;
  w.tv_seek_sent = false;
  w.playing = true;
  const double from = w.ended ? 0.0 : w.paused_at;
  auto after = on_control(ctx, [&ctx, respond](Status s) {
    if (!s) {
      ctx.watch.starting = false;
      ctx.watch.playing = false;
      return respond(s.error());
    }
    ctx.watch.tv_loaded = true;
    changed(ctx, "playing");
    respond(watch_state_json(ctx));
  });
  if (w.tv_loaded) {
    w.tv_conn->seek(from, [conn = w.tv_conn.get(), after](Status s) mutable {
      if (!s) return after(std::move(s));
      conn->play(std::move(after));
    });
    return;
  }
  if (!ctx.services.media_server) return respond(Error{ErrorCode::kUnavailable, "no media server"});
  auto link = ctx.services.media_server->share_with(w.tv->host);
  if (!link) return respond(link.error());
  w.link = *link;
  w.tv_conn->load(w.link.lan_url, w.info, from, std::move(after));
}

void pause(ServerContext& ctx) {
  auto& w = ctx.watch;
  w.paused_at = watch_position(ctx, ctx.clock.now());
  stop_sound(ctx);
  w.playing = false;
  w.starting = false;
  if (on_tv(w) && w.tv_loaded) w.tv_conn->pause(on_control(ctx, [](Status) {}));
}

void save_delays(ServerContext& ctx) {
  if (!ctx.services.watch_store) return;
  Json j = Json::object();
  for (const auto& [k, v] : ctx.watch.picture_delay_ms) j[k] = v;
  (void)ctx.services.watch_store->save(kDelays, j);
}

Json targets_json(const ServerContext& ctx) {
  Json list = Json::array();
  list.push_back(Json{{"id", kScreen},
                      {"name", "This computer's screens"},
                      {"kind", "screen"},
                      {"medium", "Wired: HDMI, DisplayPort, USB-C, or any screen of this computer"}});
  for (auto* f : ctx.services.tv_finders) {
    for (const auto& tv : f->found()) {
      list.push_back(Json{{"id", tv.id},
                          {"name", tv.name},
                          {"kind", tv.kind},
                          {"medium", tv.kind == "cast" ? "Wi-Fi: Google Cast" : "Wi-Fi: DLNA"}});
    }
  }
  return list;
}

}  // namespace

double watch_position(const ServerContext& ctx, TimePoint now) {
  const auto& w = ctx.watch;
  if (!w.playing || ctx.source_kind != "watch") return w.paused_at;
  const auto st = ctx.engine.status();
  if (!st.source_anchor) return w.start_s;
  const double frames = ctx.engine.schedule().sounding_position(now) - *st.source_anchor;
  double at = w.start_s + std::max(0.0, frames / kInternalRate.as_double());
  if (w.ends_at) at = std::min(at, *w.ends_at);
  return w.info.duration_s > 0 ? std::min(at, w.info.duration_s) : at;
}

Json watch_state_json(const ServerContext& ctx) {
  const auto& w = ctx.watch;
  Json delays = Json::object();
  for (const auto& [k, v] : w.picture_delay_ms) delays[k] = v;
  Json j{{"open", w.open},
         {"available", ctx.services.media != nullptr},
         {"playing", w.playing},
         {"starting", w.starting},
         {"ended", w.ended},
         {"target", w.target},
         {"picture_delay_ms", delays},
         {"problem", w.problem}};
  if (w.open) {
    j["title"] = w.info.title;
    j["duration_s"] = w.info.duration_s;
    j["paused_at"] = w.paused_at;
    j["video"] = Json{{"codec", w.info.video_codec}, {"width", w.info.width}, {"height", w.info.height}};
    j["audio_codec"] = w.info.audio_codec;
    j["container"] = w.info.container;
    j["media_url"] = w.link.local_url;
  }
  if (w.tv) j["tv"] = Json{{"id", w.tv->id}, {"name", w.tv->name}, {"kind", w.tv->kind}};
  return j;
}

Json watch_telemetry_json(const ServerContext& ctx, TimePoint now) {
  return Json{{"position_s", watch_position(ctx, now)},
              {"playing", ctx.watch.playing && !ctx.watch.starting}};
}

void load_watch_delays(ServerContext& ctx) {
  if (!ctx.services.watch_store) return;
  const auto j = ctx.services.watch_store->load(kDelays);
  if (!j || !j->is_object()) return;
  for (const auto& [k, v] : j->items()) {
    if (v.is_number() && k.size() <= 128)
      ctx.watch.picture_delay_ms[k] = std::clamp(v.get<double>(), -500.0, 2000.0);
  }
}

void tick_watch(ServerContext& ctx, TimePoint now) {
  auto& w = ctx.watch;
  if (!w.open) return;
  // Another source chosen while watching: the video stands where it was.
  if (w.playing && !w.starting && ctx.source_kind != "watch") {
    w.playing = false;
    if (on_tv(w) && w.tv_loaded) w.tv_conn->pause(on_control(ctx, [](Status) {}));
    changed(ctx, "paused");
  }
  // The end of the film: the source has read its last frame, which is heard a group latency later.
  if (w.playing && !w.starting && ctx.source_kind == "watch") {
    const auto st = ctx.engine.status();
    if (!st.source_active && st.source_anchor && !w.ends_at) {
      const double heard = watch_position(ctx, now);
      w.ends_at = heard + to_seconds(st.group_latency) + 0.1;
      if (w.info.duration_s > 0) w.ends_at = std::min(*w.ends_at, w.info.duration_s);
    }
    if (w.ends_at && watch_position(ctx, now) >= *w.ends_at - 0.02) {
      w.paused_at = *w.ends_at;
      stop_sound(ctx);
      w.playing = false;
      w.ended = true;
      changed(ctx, "ended");
    }
  }
  // A TV: ask where it is (often while starting and for coarse reports), and follow it.
  if (!on_tv(w) || !w.tv_loaded || w.polling || !(w.playing || w.starting)) return;
  const Duration every =
      w.tv->kind == "dlna" ? std::chrono::milliseconds(100) : std::chrono::milliseconds(500);
  if (now - w.last_poll < every) return;
  w.last_poll = now;
  w.polling = true;
  const std::uint64_t epoch = w.epoch;
  auto* ex = ctx.executor;
  w.tv_conn->position([&ctx, ex, epoch](Result<TvPosition> r) {
    ex->post([&ctx, epoch, r = std::move(r)] {
      auto& ws = ctx.watch;
      if (epoch != ws.epoch) return;
      ws.polling = false;
      if (!r) return;
      ws.follower.report(*r);
      const TimePoint t = ctx.clock.now();
      const Duration lead = sound_lead(ctx);
      // A TV that started elsewhere than asked (DLNA TVs take a seek only once playing): send it there.
      if (ws.starting && r->playing && std::abs(r->media_s - ws.paused_at) > 2.0 && !ws.tv_seek_sent) {
        ws.tv_seek_sent = true;
        ws.follower.reset();
        ws.tv_conn->seek(ws.paused_at, on_control(ctx, [](Status) {}));
        return;
      }
      if (ws.starting && r->playing) {
        // The TV is under way: start the sound where the TV will be when it is first heard.
        if (const auto at = ws.follower.tv_media_at(t + lead, delay_s(ws))) {
          ws.starting = false;
          start_sound(ctx, *at, [&ctx](Status s) {
            if (!s) ctx.watch.problem = s.error().message;
          });
        }
        return;
      }
      if (ws.playing && ctx.source_kind == "watch") {
        if (const auto to = ws.follower.correction(t, watch_position(ctx, t), delay_s(ws), lead))
          start_sound(ctx, *to, [](Status) {});
      }
    });
  });
}

void register_watch_commands(CommandExecutor& ex, ServerContext& ctx) {
  ex.register_method(
      {"watch.open",
       "Opens a video to watch: its picture on a screen or TV, its sound on the group. The computer only.",
       {param::string("path", 4096)}},
      [&ctx](const Args& a, const CallContext& call) -> Result<Json> {
        if (!ctx.services.media) return Error{ErrorCode::kUnavailable, "this daemon cannot play video files"};
        auto& w = ctx.watch;
        stop_sound(ctx);
        if (on_tv(w) && w.tv_loaded) w.tv_conn->stop([](Status) {});
        ++w.epoch;
        w.open = false;
        w.playing = w.starting = w.ended = w.tv_loaded = false;
        w.problem.clear();
        const std::uint64_t epoch = w.epoch;
        const std::string path = a.str("path");
        auto* media = ctx.services.media;
        auto* executor = ctx.executor;
        ctx.opener->post([&ctx, media, executor, path, epoch, respond = call.defer()] {
          auto info = media->probe(path);
          executor->post([&ctx, path, epoch, info = std::move(info), respond]() {
            auto& ws = ctx.watch;
            if (epoch != ws.epoch) return respond(Error{ErrorCode::kCancelled, "another video was opened"});
            if (!info) return respond(info.error());
            if (!info->has_audio() && !info->has_video())
              return respond(Error{ErrorCode::kUnsupported, "that file holds no picture and no sound"});
            ws.path = path;
            ws.info = *info;
            ws.open = true;
            ws.paused_at = 0.0;
            ws.link = {};
            if (ctx.services.media_server) {
              if (auto l = ctx.services.media_server->publish(path))
                ws.link = *l;
              else
                ws.problem = "The picture cannot be served: " + l.error().message;
            }
            changed(ctx, "opened");
            respond(watch_state_json(ctx));
          });
        });
        return Json::object();
      });

  ex.register_method({"watch.play", "Plays the opened video from where it stands.", {}},
                     [&ctx](const Args&, const CallContext& call) -> Result<Json> {
                       if (!ctx.watch.open) return Error{ErrorCode::kNotFound, "no video is open"};
                       play(ctx, call.defer());
                       return Json::object();
                     });

  ex.register_method({"watch.pause", "Pauses the video; Play goes on from there.", {}},
                     [&ctx](const Args&, const CallContext&) -> Result<Json> {
                       if (!ctx.watch.open) return Error{ErrorCode::kNotFound, "no video is open"};
                       pause(ctx);
                       changed(ctx, "paused");
                       return watch_state_json(ctx);
                     });

  ex.register_method({"watch.seek",
                      "Moves to a time in the video.",
                      {param::number("s", 0.0, 1e7).note("seconds from the start")}},
                     [&ctx](const Args& a, const CallContext& call) -> Result<Json> {
                       auto& w = ctx.watch;
                       if (!w.open) return Error{ErrorCode::kNotFound, "no video is open"};
                       const double s =
                           w.info.duration_s > 0 ? std::min(a.num("s"), w.info.duration_s) : a.num("s");
                       w.ended = false;
                       if (!w.playing) {
                         w.paused_at = s;
                         if (on_tv(w) && w.tv_loaded) w.tv_conn->seek(s, on_control(ctx, [](Status) {}));
                         changed(ctx, "seeked");
                         return watch_state_json(ctx);
                       }
                       w.paused_at = s;
                       if (on_tv(w)) {
                         // The TV moves; the sound waits for it to report playing again.
                         stop_sound(ctx);
                         w.follower.reset();
                         w.starting = true;
                         w.tv_seek_sent = true;  // this seek is the one
                         w.tv_conn->seek(s, on_control(ctx, [&ctx, respond = call.defer()](Status st) {
                                           if (!st) return respond(st.error());
                                           changed(ctx, "seeked");
                                           respond(watch_state_json(ctx));
                                         }));
                         return Json::object();
                       }
                       start_sound(ctx, s, [&ctx, respond = call.defer()](Status st) {
                         if (!st) return respond(st.error());
                         changed(ctx, "seeked");
                         respond(watch_state_json(ctx));
                       });
                       return Json::object();
                     });

  ex.register_method({"watch.stop", "Stops and closes the video.", {}},
                     [&ctx](const Args&, const CallContext&) -> Result<Json> {
                       auto& w = ctx.watch;
                       stop_sound(ctx);
                       if (on_tv(w) && w.tv_loaded) w.tv_conn->stop([](Status) {});
                       if (ctx.services.media_server) ctx.services.media_server->withdraw();
                       ++w.epoch;
                       w.open = w.playing = w.starting = w.ended = w.tv_loaded = false;
                       w.path.clear();
                       w.info = {};
                       w.link = {};
                       w.problem.clear();
                       changed(ctx, "closed");
                       return watch_state_json(ctx);
                     });

  ex.register_method(
      {"watch.targets", "Where a picture can play: this computer's screens and the TVs found.", {}},
      [&ctx](const Args&, const CallContext&) -> Result<Json> {
        for (auto* f : ctx.services.tv_finders) f->search();  // fresh answers for next time
        return Json{{"targets", targets_json(ctx)}, {"current", ctx.watch.target}};
      });

  ex.register_method(
      {"watch.show_on",
       "Where the picture plays: \"screen\", or a TV's id from watch.targets.",
       {param::string("target", 256)}},
      [&ctx](const Args& a, const CallContext& call) -> Result<Json> {
        auto& w = ctx.watch;
        const std::string target = a.str("target");
        if (target == w.target) return watch_state_json(ctx);
        const bool was_playing = w.playing;
        if (w.open) pause(ctx);
        if (w.tv_conn && w.tv_loaded) w.tv_conn->stop([](Status) {});
        if (ctx.services.media_server && w.open) {
          if (auto l = ctx.services.media_server->publish(w.path)) w.link = *l;  // off the network again
        }
        w.tv_conn.reset();
        w.tv.reset();
        w.tv_loaded = false;
        if (target == kScreen) {
          w.target = kScreen;
          changed(ctx, "target");
          return watch_state_json(ctx);
        }
        std::optional<FoundTv> tv;
        TvFinder* finder = nullptr;
        for (auto* f : ctx.services.tv_finders) {
          for (const auto& t : f->found()) {
            if (t.id == target) {
              tv = t;
              finder = f;
            }
          }
        }
        if (!tv) return Error{ErrorCode::kNotFound, "that TV is not on the network now"};
        const std::uint64_t epoch = ++w.epoch;  // answers for the old target are dropped
        auto* ex2 = ctx.executor;
        ctx.opener->post([&ctx, ex2, finder, tv = *tv, epoch, was_playing, respond = call.defer()]() mutable {
          auto conn = std::make_shared<Result<std::unique_ptr<VideoTarget>>>(finder->connect(tv));
          ex2->post([&ctx, tv, epoch, was_playing, respond, conn]() mutable {
            auto& ws = ctx.watch;
            if (epoch != ws.epoch) return respond(Error{ErrorCode::kCancelled, "the target changed again"});
            if (!*conn) {
              ws.problem = "Could not reach " + tv.name + ": " + conn->error().message;
              return respond(conn->error());
            }
            ws.tv = tv;
            ws.tv_conn = std::move(*conn).value();
            ws.target = tv.id;
            ws.follower = TvFollower(TvFollower::Config{tv.kind == "cast" ? 0.12 : 0.15});
            changed(ctx, "target");
            if (was_playing && ws.open) return play(ctx, respond);
            respond(watch_state_json(ctx));
          });
        });
        return Json::object();
      });

  ex.register_method(
      {"watch.picture_delay",
       "How late a screen or TV shows the picture (its own processing), so the sound waits for it.",
       {param::number("ms", -500.0, 2000.0),
        param::string("target", 256).optional().note("absent: the current one")}},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> {
        const std::string target = a.opt_str("target").value_or(ctx.watch.target);
        ctx.watch.picture_delay_ms[target] = a.num("ms");
        save_delays(ctx);
        changed(ctx, "delay");
        return watch_state_json(ctx);
      });
}

}  // namespace huysync::api::detail
