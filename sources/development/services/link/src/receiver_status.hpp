// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "plugin_control.hpp"
#include <optional>

namespace s4link::display {
inline void publish(const std::string& path, const std::string& text) noexcept {
  // Optional telemetry must never tear down working audio on an IPC error.
  try { control::write(path, text); } catch (const std::exception&) {}
}
inline constexpr const char* networks[] = {"Backend-off", "USB", "USB-no-peer", "AUTO", "AUTO-no-peer"};
inline constexpr const char* receives[] = {"Off", "Backend-off", "Source-missing", "Connecting", "Waiting", "Receiving", "DSP-paused"};
inline constexpr const char* buffers[] = {"Idle", "Priming", "OK", "Net-gaps", "Local-gaps", "No-data"};
struct Network { uint64_t time = 0, usb = 0, peers = 0; };
struct Sample { uint64_t time = 0, revision = 0, rendered = 0, silent = 0; };
inline bool fresh(uint64_t stamp, uint64_t now) { return stamp && stamp <= now && now - stamp < 3000000; }
template<size_t N> bool fields(const std::string& text, uint64_t (&out)[N]) {
  std::istringstream input(text); std::string field;
  if (!(input >> field) || field != "S4RX1") return false;
  for (auto& value : out) {
    if (!(input >> field) || field.empty() || field.size() > 20 ||
        !std::all_of(field.begin(), field.end(), [](unsigned char c) { return std::isdigit(c); })) return false;
    try { value = std::stoull(field); } catch (...) { return false; }
  }
  return !(input >> field);
}
inline std::optional<Network> network(const std::string& text) {
  uint64_t v[3]; if (!fields(text, v) || v[1] > 1) return {};
  return Network{v[0], v[1], v[2]};
}
inline std::optional<Sample> sample(const std::string& text) {
  uint64_t v[4]; if (!fields(text, v) || !v[1]) return {};
  return Sample{v[0], v[1], v[2], v[3]};
}
struct View { unsigned network = 0, receive = 0, buffer = 0;
  bool operator==(const View& v) const { return network == v.network && receive == v.receive && buffer == v.buffer; }
};
// Worker-only classifier. "silent" counts missing timeline frames, not quiet
// music. Revisions and counter rollback reset the baseline. UI holds gap alerts
// for two seconds; it never adjusts latency or any audio state.
class Monitor {
  Sample previous_{};
  uint64_t revision_ = 0, warmUntil_ = 0, gapUntil_ = 0, localUntil_ = 0, lastAudio_ = 0, underruns_ = 0;
public:
  View update(uint64_t now, unsigned selected, bool online, bool acknowledged, uint64_t revision,
              unsigned latency, const std::optional<Network>& net, const std::optional<Sample>& stats,
              uint64_t dspTime, uint64_t underruns) {
    View view;
    const bool live = net && fresh(net->time, now);
    if (live) view.network = net->usb ? (net->peers ? 1 : 2) : (net->peers ? 3 : 4);
    if (!selected) return view;
    if (!live) { view.receive = 1; view.buffer = 5; return view; }
    if (!online) { view.receive = 2; view.buffer = 5; return view; }
    if (revision_ != revision) {
      revision_ = revision; previous_ = {}; lastAudio_ = gapUntil_ = localUntil_ = 0;
      warmUntil_ = now + uint64_t(latency + 500) * 1000; underruns_ = underruns;
    }
    if (!acknowledged) { view.receive = 3; view.buffer = 1; return view; }
    if (!fresh(dspTime, now) || now - dspTime >= 250000) { view.receive = 6; return view; }
    if (!stats || stats->revision != revision || !fresh(stats->time, now)) { view.receive = 4; view.buffer = 5; return view; }
    if (stats->time != previous_.time) {
      const bool monotonic = previous_.revision == revision && stats->rendered >= previous_.rendered && stats->silent >= previous_.silent;
      if (monotonic) {
        const auto good = stats->rendered - previous_.rendered, lost = stats->silent - previous_.silent;
        if (good) lastAudio_ = now;
        // >1% missing frames in the latest reporting interval.
        if (now >= warmUntil_ && lost > (good + lost) / 100) gapUntil_ = now + 2000000;
      } else {
        lastAudio_ = 0; gapUntil_ = localUntil_ = 0;
        warmUntil_ = now + uint64_t(latency + 500) * 1000;
      }
      previous_ = *stats;
    }
    if (now >= warmUntil_ && underruns > underruns_) localUntil_ = now + 2000000;
    underruns_ = underruns;
    view.receive = lastAudio_ && now - lastAudio_ < 3000000 ? 5 : 4;
    view.buffer = now < warmUntil_ ? 1 : now < localUntil_ ? 4 : now < gapUntil_ ? 3 : view.receive == 5 ? 2 : 5;
    return view;
  }
};
} // namespace s4link::display
