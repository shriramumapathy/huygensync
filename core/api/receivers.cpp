#include "huysync/api/receivers.hpp"

#include <algorithm>
#include <cctype>

namespace huysync::api {
namespace {

struct Known {
  const char* id;
  const char* name;
  std::vector<const char*> programs;  // in order of preference
};

const std::vector<Known>& known() {
  static const std::vector<Known> k{{"airplay", "AirPlay", {"shairport-sync"}},
                                    {"spotify", "Spotify Connect", {"spotifyd", "librespot"}}};
  return k;
}

std::string lower(std::string s) {
  for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

// A player's bus name is the program's, give or take case and an instance suffix
// (org.mpris.MediaPlayer2.ShairportSync, org.mpris.MediaPlayer2.spotifyd.instance1234).
bool is_program(const std::string& bus_name, std::string_view program) {
  std::string tail =
      lower(bus_name.substr(std::min(bus_name.size(), std::string_view("org.mpris.MediaPlayer2.").size())));
  std::string p = lower(std::string(program));
  std::erase(tail, '-');
  std::erase(p, '-');
  return tail == p || tail.starts_with(p + ".");
}

}  // namespace

std::vector<ReceiverState> receiver_states(const ReceiverFacts& f) {
  std::vector<ReceiverState> out;
  for (const auto& k : known()) {
    ReceiverState r;
    r.id = k.id;
    r.name = k.name;
    for (const char* p : k.programs) {
      const bool installed = std::find(f.installed.begin(), f.installed.end(), p) != f.installed.end();
      const auto player =
          std::find_if(f.players.begin(), f.players.end(),
                       [&](const ReceiverFacts::Player& pl) { return is_program(pl.bus_name, p); });
      if (!installed && player == f.players.end()) continue;
      r.program = p;
      r.installed = installed || player != f.players.end();
      if (const auto c = f.configs.find(p); c != f.configs.end())
        r.routed = c->second.find("HuygenSync") != std::string::npos;
      if (player != f.players.end()) {
        r.running = true;
        r.playing = player->status == "Playing";
        r.artist = player->artist;
        r.title = player->title;
      }
      break;
    }
    out.push_back(std::move(r));
  }
  return out;
}

Json to_json(const ReceiverState& r) {
  Json j{{"id", r.id},           {"name", r.name},      {"program", r.program}, {"installed", r.installed},
         {"running", r.running}, {"playing", r.playing}};
  if (r.routed) j["routed"] = *r.routed;
  if (!r.artist.empty()) j["artist"] = r.artist;
  if (!r.title.empty()) j["title"] = r.title;
  return j;
}

}  // namespace huysync::api
