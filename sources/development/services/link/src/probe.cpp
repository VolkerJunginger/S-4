// SPDX-License-Identifier: GPL-2.0-or-later
#include "link_sdk.hpp"
#include "core.hpp"
#include "control_io.hpp"
#include <iostream>
#include <memory>
#include <thread>
#include <vector>
using Micros = std::chrono::microseconds;
using Info = ableton::LinkAudioSource::BufferHandle::Info;
struct Incoming { Info info{}; int64_t arrival = 0; };
struct Probe {
  std::string id, name;
  s4link::Queue<Incoming, 1024> queue;
  s4link::timing::Packets timing;
  std::atomic<uint64_t> overflow{0};
  uint64_t sessionMismatch = 0;
  std::unique_ptr<ableton::LinkAudioSource> source;
  ~Probe() { source.reset(); }
};
int main(int argc, char** argv) {
  try {
    unsigned seconds = 30; std::string peer = "S-4";
    for (int i = 1; i < argc; ++i) {
      const std::string arg = argv[i];
      if (arg == "--help") { std::cout << "s4-link-probe [--seconds 5..60] [--peer NAME]\nMetadata-only SDK receiver, no audio output; JSON after completion.\n"; return 0; }
      if (++i == argc) throw std::runtime_error("Missing argument");
      if (arg == "--peer") peer = argv[i];
      else if (arg == "--seconds") {
        std::string text = argv[i];
        if (text.empty() || text.size() > 2 || !std::all_of(text.begin(), text.end(), [](unsigned char c) { return c >= '0' && c <= '9'; })) throw std::runtime_error("Invalid duration");
        seconds = unsigned(std::stoul(text));
      } else throw std::runtime_error("Unknown option");
    }
    if (seconds < 5 || seconds > 60 || peer.empty() || peer.size() > 128) throw std::runtime_error("Invalid duration/peer");
    ableton::LinkAudio link(120., "S-4 timing probe");
    link.enableLinkAudio(true); link.enable(true);
    std::vector<std::unique_ptr<Probe>> probes;
    const auto start = link.clock().micros(), end = start + std::chrono::seconds(seconds);
    auto nextDiscover = start;
    while (link.clock().micros() < end) {
      const auto now = link.clock().micros();
      if (now >= nextDiscover) {
        for (const auto& channel : link.channels()) if (channel.peerName == peer) {
          std::ostringstream stream; stream << channel.id; const auto id = stream.str();
          if (probes.size() == 5 || std::any_of(probes.begin(), probes.end(), [&](const auto& p) { return p->id == id; })) continue;
          auto p = std::make_unique<Probe>(); p->id = id; p->name = channel.name; auto* ptr = p.get();
          p->source = std::make_unique<ableton::LinkAudioSource>(link, channel.id, [ptr, &link](auto buffer) {
            const auto time = link.clock().micros().count();
            if (auto* message = ptr->queue.reserve()) { message->info = buffer.info; message->arrival = time; ptr->queue.commit(); }
            else ++ptr->overflow;
          });
          probes.push_back(std::move(p));
        }
        nextDiscover = now + std::chrono::seconds(1);
      }
      const auto state = link.captureAudioSessionState();
      for (auto& probe : probes) while (auto* packet = probe->queue.front()) {
        const auto begin = packet->info.beginBeats(state, 4.), finish = packet->info.endBeats(state, 4.);
        if (now - start < std::chrono::seconds(5)) {}
        else if (begin && finish && std::isfinite(*begin) && std::isfinite(*finish) && *finish > *begin)
          probe->timing.observe(packet->arrival, state.timeAtBeat(*begin, 4.).count(), state.timeAtBeat(*finish, 4.).count(), link.clock().micros().count(), 50000);
        else ++probe->sessionMismatch;
        probe->queue.pop();
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    // Unsubscribe first; then summarize stable counters without losing callback
    // ownership. No audio samples, projects or settings are recorded/changed.
    for (auto& probe : probes) probe->source.reset();
    link.enable(false);
    std::cout << "{\"format\":1,\"scope\":\"S-4 to Mac SDK callback delivery age; additional metadata-only receiver, not Ableton's internal receiver or acoustic roundtrip\",\"duration_seconds\":" << seconds
      << ",\"warmup_seconds\":5,\"hypothetical_receive_delay_ms\":50,\"streams\":[";
    bool first = true;
    for (const auto& probe : probes) {
      if (!first) std::cout << ',';
      first = false;
      std::cout << "{\"source\":" << s4link::jsonString(probe->id) << ",\"name\":" << s4link::jsonString(probe->name)
        << ",\"session_mismatch\":" << probe->sessionMismatch << ",\"queue_overflow\":" << probe->overflow.load()
        << ",\"packet_timing\":" << probe->timing.json() << '}';
    }
    std::cout << "]}\n";
    return std::any_of(probes.begin(), probes.end(), [](const auto& p) { return p->timing.count() > 0; }) ? 0 : 2;
  } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
