// Internal: the Watch session of a zone. One video at a time: its file (served by the MediaServer for the
// picture), its sound (the zone's source while watching, opened at a media time), and where the picture
// plays: "screen" (HuygenSync's own player on a screen of this computer, which follows the sound itself) or
// a TV found on the network (which plays by its own clock; the sound follows it, through TvFollower).
// Everything here runs on the control thread; file and TV work runs on the device opener's thread or the
// TV backend's, and comes back through the executor's post(). `epoch` goes up with every open and stop, so
// an answer from before it is dropped.
#pragma once

#include <map>
#include <memory>
#include <optional>
#include <string>

#include "huysync/api/command_executor.hpp"
#include "huysync/api/watch.hpp"

#include "tv_follower.hpp"

namespace huysync::api::detail {

struct ServerContext;

struct WatchState {
  bool open = false;
  std::string path;
  MediaInfo info;
  bool playing = false;   // the sound is (or is about to be) playing
  bool starting = false;  // a TV was told to play; the sound starts when it reports playing
  bool ended = false;
  double start_s = 0.0;    // media time of the sound source's frame 0
  double paused_at = 0.0;  // where it stands while not playing
  std::string target = "screen";
  std::optional<FoundTv> tv;
  std::unique_ptr<VideoTarget> tv_conn;
  bool tv_loaded = false;
  bool tv_seek_sent = false;  // the TV was told where to start, once it plays
  MediaServer::Link link;
  std::map<std::string, double> picture_delay_ms;  // by target id
  TvFollower follower;
  bool polling = false;
  TimePoint last_poll{};
  std::string problem;  // what went wrong last, in words; empty when nothing did
  // The sound's source has read its last frame: the media time at which that frame is heard. Until then,
  // and with a known length, the position is capped there.
  std::optional<double> ends_at;
  std::uint64_t epoch = 0;
};

void register_watch_commands(CommandExecutor& ex, ServerContext& ctx);
void tick_watch(ServerContext& ctx, TimePoint now);
// The media time being heard now (or where it stands, when not playing).
double watch_position(const ServerContext& ctx, TimePoint now);
// For the state and for telemetry.
Json watch_state_json(const ServerContext& ctx);
Json watch_telemetry_json(const ServerContext& ctx, TimePoint now);
// Picture delays from the store, at the zone's start.
void load_watch_delays(ServerContext& ctx);

}  // namespace huysync::api::detail
