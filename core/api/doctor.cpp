#include "huysync/api/doctor.hpp"

namespace huysync::api {
namespace {

bool has(std::string_view text, std::string_view part) { return text.find(part) != std::string_view::npos; }

std::string name_of(const DoctorOutput& o) { return o.name.empty() ? o.id : o.name; }

}  // namespace

std::string_view to_string(Severity s) noexcept {
  switch (s) {
    case Severity::kError:
      return "error";
    case Severity::kWarning:
      return "warning";
    case Severity::kInfo:
      return "info";
  }
  return "warning";
}

std::string ownership_problem_code(std::string_view p) {
  if (p.starts_with("sound card ") && has(p, "was not taken over")) return "ownership.card_busy";
  if (p.starts_with("the mixer of sound card")) return "ownership.mixer_not_set";
  if (p.starts_with("the jack of sound card")) return "ownership.jack_not_switched";
  if (p.starts_with("speaker ") && has(p, "did not reconnect")) return "ownership.speaker_not_reconnected";
  if (p.starts_with("Bluetooth speakers were not taken over")) return "ownership.bluetooth_failed";
  if (p.starts_with("could not give back")) return "ownership.release_incomplete";
  if (p.starts_with("could not update the takeover record")) return "ownership.record_failed";
  // Anything else is the platform saying why Bluetooth cannot be taken over (not installed, not running).
  return "ownership.bluetooth_unavailable";
}

std::vector<Finding> diagnose(const DoctorFacts& f) {
  std::vector<Finding> out;
  const auto add = [&](std::string code, Severity s, std::string title, std::string fix) {
    out.push_back(Finding{std::move(code), s, std::move(title), std::move(fix)});
  };
  for (const auto& p : f.ownership_problems) {
    const std::string code = ownership_problem_code(p);
    const std::string fix = code == "ownership.card_busy"
                                ? "Close the program using that sound card, then run 'huysyncctl takeover'."
                            : code == "ownership.release_incomplete"
                                ? "Run 'huysyncd --release' to put back what is left."
                            : code == "ownership.speaker_not_reconnected"
                                ? "Switch the speaker off and on, or run 'huysyncctl connect ADDRESS'."
                                : "See the message; the rest of the takeover went ahead.";
    add(code, code == "ownership.release_incomplete" ? Severity::kError : Severity::kWarning, p, fix);
  }
  for (const auto& card : f.headphones_need_setup)
    add("output.headphones_can_split", Severity::kInfo,
        "Sound card " + card + " can play headphones as an output of their own, beside its speakers",
        "Once, with root: 'sudo ./scripts/setup_independent_headphones.sh', then restart the computer.");
  if (f.ownership_available && !f.owned)
    add("ownership.released", Severity::kWarning, "The outputs are with the desktop, not with HuygenSync",
        "Run 'huysyncctl takeover' (the daemon does it by itself when it starts).");
  if (!f.bluetooth)
    add("bluetooth.unavailable", Severity::kInfo, "Bluetooth control is not available",
        "Check that the bluetooth service runs; wired outputs still work.");
  if (f.outputs.empty()) {
    add("group.empty", Severity::kWarning, "No output is in the group",
        "Add some: 'huysyncctl devices', then 'huysyncctl group add ID', or the Devices tab.");
  }
  if (!f.waiting.empty()) {
    std::string ids;
    for (const auto& w : f.waiting) ids += (ids.empty() ? "" : ", ") + w;
    add("group.waiting", Severity::kInfo, "Waiting for outputs the group had: " + ids,
        "Switch them on or connect them; they join by themselves.");
  }
  if (f.source.empty()) {
    add("source.none", Severity::kWarning, "Nothing is selected to play",
        "Choose a source: 'huysyncctl source select loopback' plays system audio.");
  } else if (!f.source_active) {
    add("source.silent", Severity::kInfo, "The source '" + f.source + "' is not delivering audio",
        "Start playing something, or choose another source.");
  }
  if (f.volume <= 0.0) add("volume.zero", Severity::kWarning, "The group's volume is at zero", "Raise it.");
  bool assumed = false;
  for (const auto& o : f.outputs) {
    if (o.state == "lost") {
      add("output.lost", Severity::kError, name_of(o) + " is lost (" + o.id + ")",
          "Check that it is on and in range; it is reopened by itself when it is back.");
    } else if (o.health == "poor") {
      add("output.unstable", Severity::kWarning, name_of(o) + " keeps dropping out or running dry",
          "Move it closer to the computer, or choose a safer latency mode ('huysyncctl latency-mode safe').");
    }
    if (o.muted)
      add("output.muted", Severity::kInfo, name_of(o) + " is muted", "Unmute it if you want to hear it.");
    if (o.latency_source == "default" || o.latency_source == "database") assumed = true;
  }
  if (assumed) {
    add("latency.assumed", Severity::kWarning, "Some outputs' delays are assumed, not measured",
        f.group_kind == "earphones" ? "Set them by ear: 'huysyncctl tune'."
                                    : "Measure them: 'huysyncctl calibrate --wait' (needs a microphone).");
  }
  if (f.sync_verdict == "out_of_sync") {
    add("sync.out_of_sync", Severity::kError,
        "The outputs are " + std::to_string(static_cast<int>(f.skew_ms)) + " ms apart (target 10 ms)",
        "Wait a few seconds after a change; if it stays, check 'huysyncctl group list' for an output that is "
        "not locked.");
  }
  if (!f.microphone && f.group_kind == "speakers")
    add("microphone.unavailable", Severity::kInfo, "No microphone: latencies cannot be measured",
        "Plug one in or set the lag by ear with 'huysyncctl tune'.");
  // Receivers (P25): only those the owner installed; HuygenSync never starts them.
  for (const auto& r : f.receivers) {
    if (!r.installed) continue;
    const std::string unit = r.program == "shairport-sync" ? "shairport-sync" : r.program;
    if (r.routed && !*r.routed)
      add("receiver." + r.id + ".not_routed", Severity::kWarning,
          r.name + " (" + r.program + ") does not play into HuygenSync",
          "Use the example settings in packaging/receivers/ so it plays to the \"HuygenSync\" sink.");
    if (!r.running)
      add("receiver." + r.id + ".not_running", Severity::kInfo,
          r.name + " (" + r.program + ") is installed but not running",
          "systemctl --user enable --now " + unit);
  }
  return out;
}

}  // namespace huysync::api
