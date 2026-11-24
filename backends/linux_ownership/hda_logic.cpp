#include "hda_logic.hpp"

#include <algorithm>
#include <charconv>
#include <map>
#include <optional>
#include <set>

namespace huysync::backends::linux_ownership {

namespace {

constexpr std::size_t kMaxNodes = 256;       // a codec has well under a hundred
constexpr std::size_t kMaxConnections = 32;  // per node
constexpr int kMaxDepth = 8;                 // pin -> mixers/selectors -> DAC

std::optional<int> hex(std::string_view s) {
  if (s.starts_with("0x")) s.remove_prefix(2);
  int v = 0;
  const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v, 16);
  if (ec != std::errc{} || end != s.data() + s.size() || v < 0 || v > 0x7fff) return std::nullopt;
  return v;
}

std::string_view trim(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
  return s;
}

HdaNode::Type node_type(std::string_view bracket) {
  using T = HdaNode::Type;
  if (bracket == "Audio Output") return T::kDac;
  if (bracket == "Pin Complex") return T::kPin;
  if (bracket == "Audio Mixer") return T::kMixer;
  if (bracket == "Audio Selector") return T::kSelector;
  return T::kOther;
}

// "Pin Default 0x90170110: [Fixed] Speaker at Int N/A" -> used, "Speaker".
void read_pin_default(std::string_view line, HdaNode& n) {
  const auto open = line.find('[');
  const auto close = line.find(']', open == std::string_view::npos ? 0 : open);
  if (open == std::string_view::npos || close == std::string_view::npos) return;
  n.pin_used = line.substr(open + 1, close - open - 1) != "N/A";
  auto rest = trim(line.substr(close + 1));
  const auto at = rest.find(" at ");
  n.pin_device = std::string(trim(rest.substr(0, at)));
}

// "     0x02 0x03*" -> {2, 3}.
void read_connections(std::string_view line, HdaNode& n) {
  while (!line.empty() && n.connections.size() < kMaxConnections) {
    line = trim(line);
    const auto end = line.find(' ');
    auto word = line.substr(0, end);
    if (word.ends_with('*')) word.remove_suffix(1);
    if (const auto v = hex(word)) n.connections.push_back(*v);
    if (end == std::string_view::npos) break;
    line.remove_prefix(end);
  }
}

using Graph = std::map<int, const HdaNode*>;

void reach(const Graph& g, int nid, int depth, std::set<int>& dacs, std::set<int>& seen) {
  if (depth > kMaxDepth || !seen.insert(nid).second) return;
  const auto it = g.find(nid);
  if (it == g.end()) return;
  const HdaNode& n = *it->second;
  if (n.type == HdaNode::Type::kDac) {
    dacs.insert(nid);
    return;
  }
  if (depth > 0 && n.type == HdaNode::Type::kPin) return;  // never through another pin
  for (const int c : n.connections) reach(g, c, depth + 1, dacs, seen);
}

std::set<int> dacs_of(const Graph& g, int pin) {
  std::set<int> dacs;
  std::set<int> seen;
  reach(g, pin, 0, dacs, seen);
  return dacs;
}

bool is_headphone(const HdaNode& n) { return n.pin_device == "HP Out"; }
bool is_loudspeaker(const HdaNode& n) { return n.pin_device == "Speaker" || n.pin_device == "Line Out"; }

}  // namespace

std::vector<HdaNode> parse_hda_codec(std::string_view text) {
  std::vector<HdaNode> nodes;
  bool want_connections = false;
  while (!text.empty()) {
    const auto eol = text.find('\n');
    const std::string_view line = text.substr(0, eol);
    text.remove_prefix(eol == std::string_view::npos ? text.size() : eol + 1);
    if (line.starts_with("Node ")) {
      want_connections = false;
      if (nodes.size() >= kMaxNodes) break;
      // "Node 0x14 [Pin Complex] wcaps ..."
      const auto space = line.find(' ', 5);
      const auto open = line.find('[');
      const auto close = line.find(']');
      const auto nid = hex(line.substr(5, space == std::string_view::npos ? line.size() : space - 5));
      if (!nid || open == std::string_view::npos || close == std::string_view::npos || close < open) continue;
      nodes.push_back(HdaNode{*nid, node_type(line.substr(open + 1, close - open - 1)), {}, false, {}});
      continue;
    }
    if (nodes.empty()) continue;
    const auto t = trim(line);
    if (want_connections) {
      want_connections = false;
      read_connections(t, nodes.back());
      continue;
    }
    if (t.starts_with("Pin Default ")) {
      read_pin_default(t, nodes.back());
    } else if (t.starts_with("Connection: ")) {
      want_connections = true;  // the list is on the next line
    }
  }
  return nodes;
}

bool can_play_headphones_separately(const std::vector<HdaNode>& nodes) {
  Graph g;
  for (const auto& n : nodes) g[n.nid] = &n;
  std::vector<std::set<int>> outs;
  for (const auto& n : nodes) {
    if (n.type == HdaNode::Type::kPin && n.pin_used && is_loudspeaker(n)) outs.push_back(dacs_of(g, n.nid));
  }
  if (outs.empty()) return false;
  for (const auto& hp : nodes) {
    if (hp.type != HdaNode::Type::kPin || !hp.pin_used || !is_headphone(hp)) continue;
    for (const int dac : dacs_of(g, hp.nid)) {
      const bool others_fine = std::all_of(outs.begin(), outs.end(), [&](const std::set<int>& o) {
        return std::any_of(o.begin(), o.end(), [&](int d) { return d != dac; });
      });
      if (others_fine) return true;
    }
  }
  return false;
}

std::string_view to_string(HeadphoneSplit s) noexcept {
  switch (s) {
    case HeadphoneSplit::kReady:
      return "ready";
    case HeadphoneSplit::kNeedsSetup:
      return "needs_setup";
    case HeadphoneSplit::kNotPossible:
      break;
  }
  return "not_possible";
}

HeadphoneSplit headphone_split(const std::vector<std::string>& codec_texts,
                               const std::vector<std::string>& playback_pcm_names) {
  if (std::any_of(playback_pcm_names.begin(), playback_pcm_names.end(),
                  [](const std::string& n) { return n.find("Alt Analog") != std::string::npos; }))
    return HeadphoneSplit::kReady;
  for (const auto& text : codec_texts) {
    if (can_play_headphones_separately(parse_hda_codec(text))) return HeadphoneSplit::kNeedsSetup;
  }
  return HeadphoneSplit::kNotPossible;
}

}  // namespace huysync::backends::linux_ownership
