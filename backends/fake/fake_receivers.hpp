// FakeReceivers: a ReceiverMonitor with what a test says (P25). By default AirPlay is installed, set up for
// HuygenSync and playing a song; Spotify Connect is not installed.
// Thread-safety: none; tests only.
#pragma once

#include "huysync/api/receivers.hpp"

namespace huysync::backends::fake {

class FakeReceivers final : public api::ReceiverMonitor {
 public:
  FakeReceivers() {
    facts.installed = {"shairport-sync"};
    facts.configs["shairport-sync"] = "pa = { sink = \"HuygenSync\"; };";
    facts.players = {{"org.mpris.MediaPlayer2.ShairportSync", "Playing", "Nina Simone", "Feeling Good"}};
  }
  std::vector<api::ReceiverState> receivers() override { return api::receiver_states(facts); }
  api::ReceiverFacts facts;
};

}  // namespace huysync::backends::fake
