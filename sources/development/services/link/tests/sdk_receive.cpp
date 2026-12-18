// SPDX-License-Identifier: GPL-2.0-or-later
#include "../src/link_sdk.hpp"
#include "../src/core.hpp"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <thread>
using Info = ableton::LinkAudioSource::BufferHandle::Info;
using Micros = std::chrono::microseconds;
#include "plugin_network.hpp"
static void offline() {
  pluginFailures();
  ableton::LinkAudio link(120., "offline receive mapping");
  for (double bpm : {60., 120., 180.}) for (double beat : {-17., .25, 4., 73.}) {
    auto state = link.captureAudioSessionState(); const auto time = link.clock().micros();
    state.setTempo(bpm, time); state.requestBeatAtTime(beat, time, 4.);
    const auto& api = ableton::detail::linkApiState(state); // pinned SDK internals, test only
    auto receiver = std::make_unique<s4link::Receiver<Info>>(); auto* packet = receiver->queue.reserve();
    packet->info = {}; packet->info.numFrames = 256; packet->info.numChannels = 2;
    packet->info.sampleRate = 48000; packet->info.tempo = bpm; packet->info.sessionId = api.timelineSessionId;
    packet->info.sessionBeatTime = ableton::link_audio::globalBeatAtBeat(api.timeline,
      ableton::link::Beats{state.beatAtTime(time, 4.)}, ableton::link::Beats{4.}).floating();
    packet->samples.fill(16384); receiver->queue.commit();
    float left[128]{}, right[128]{};
    receiver->render(left, right, 128, state, time.count() + 100000, 48000, 4., 100000);
    assert(left[127] > .49f && right[127] > .49f);
    assert(receiver->sessionDropped == 0 && receiver->renderedFrames > 120);
  }
  std::cout << "PASS: real SDK Info/session/beat mapping, 60/120/180 BPM, negative and shifted beats, receive latency; network disabled\n";
}
static void network() {
  const char* allowed = std::getenv("S4_RUN_LIFECYCLE_TEST");
  if (!allowed || std::string(allowed) != "1") throw std::runtime_error("Disposable Linux CI opt-in required");
  struct Endpoint {
    ableton::LinkAudio link;
    ableton::LinkAudioSink sink;
    std::unique_ptr<s4link::Receiver<Info>> receiver = std::make_unique<s4link::Receiver<Info>>();
    std::atomic<uint64_t> received{0};
    std::unique_ptr<ableton::LinkAudioSource> source;
    float peak = 0;
    explicit Endpoint(const char* name) : link(120., name), sink(link, "CI samples", 8192) {
      link.enableLinkAudio(true); link.enable(true);
    }
    void discover(const char* peer) {
      if (source) return;
      for (const auto& channel : link.channels()) if (channel.peerName == peer && channel.name == "CI samples") {
        source = std::make_unique<ableton::LinkAudioSource>(link, channel.id, [this](ableton::LinkAudioSource::BufferHandle b) {
          if (b.info.numFrames > s4link::Packet<Info>::maxFrames || b.info.numChannels != 2) return;
          auto* p = receiver->queue.reserve(); if (!p) return;
          p->info = b.info; std::copy_n(b.samples, b.info.numFrames * 2, p->samples.begin()); receiver->queue.commit(); ++received;
        }); break;
      }
    }
    void tick(int16_t value) {
      const auto now = link.clock().micros(); const auto state = link.captureAudioSessionState();
      ableton::LinkAudioSink::BufferHandle buffer(sink);
      if (buffer && buffer.maxNumSamples >= 256) {
        for (size_t i = 0; i < 128; ++i) { buffer.samples[i * 2] = value; buffer.samples[i * 2 + 1] = -value; }
        buffer.commit(state, state.beatAtTime(now, 4.), 4., 128, 2, 48000);
      }
      float left[128]{}, right[128]{};
      receiver->render(left, right, 128, state, now.count(), 48000, 4., 100000);
      for (size_t i = 0; i < 128; ++i) { peak = std::max(peak, std::abs(left[i])); assert(std::abs(left[i] + right[i]) < .001f); }
    }
    bool ready() const { return received > 100 && receiver->renderedFrames > 10000 && peak > .12f; }
    void stats(const char* name) const {
      std::cout << name << " packets=" << received << " rendered=" << receiver->renderedFrames
        << " session_dropped=" << receiver->sessionDropped << " expired=" << receiver->expiredDropped
        << " malformed=" << receiver->malformedDropped << " silent=" << receiver->silentFrames << " peak=" << peak << std::endl;
    }
  } a("CI audio endpoint A"), b("CI audio endpoint B");
  const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(8);
  auto next = a.link.clock().micros();
  while (std::chrono::steady_clock::now() < end) {
    a.discover("CI audio endpoint B"); b.discover("CI audio endpoint A");
    const auto now = a.link.clock().micros();
    if (now >= next) { a.tick(8192); b.tick(4096); next = now + Micros(2667); }
    if (a.ready() && b.ready()) break;
    std::this_thread::sleep_for(std::chrono::microseconds(250));
  }
  a.source.reset(); b.source.reset(); a.link.enable(false); b.link.enable(false);
  a.stats("SDK duplex A"); b.stats("SDK duplex B");
  assert(a.ready() && b.ready());
  std::cout << "PASS: actual SDK simultaneous sink/source network audio and production receiver render in both directions; synthetic peers, no JACK/Live/S-4\n";

}
int main(int argc, char** argv) {
  if (argc == 2 && std::string(argv[1]) == "--network") { network(); pluginNetwork(); trackNetwork(); } else offline();
}
