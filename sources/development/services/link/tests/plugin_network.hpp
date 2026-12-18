// SPDX-License-Identifier: GPL-2.0-or-later
#include "../src/plugin_audio.hpp"
static void pluginFailures() {
  char pattern[]="/tmp/s4-plugin-failure-XXXXXX";const std::string root=mkdtemp(pattern);
  struct Cleanup { std::string root;~Cleanup(){std::filesystem::remove_all(root);} } cleanup{root};
  ableton::LinkAudio link(120.,"offline plugin failure test");
  s4link::PluginAudio plugins(48000,root);
  const std::string bad=root+"/00000000000000000000000000000001";
  const std::string good=root+"/00000000000000000000000000000002";
  for(const auto& instance:{bad,good}) {
    s4link::control::privateDirectory(instance);
    s4link::control::write(instance+"/request","0x0000000000000001 "+std::to_string(s4link::bus::now())+" 1 100");
  }
  mkdir((bad+"/audio").c_str(),0700); // corrupt per-instance IPC path
  plugins.update(link);
  assert(plugins.count()==1 && !plugins.error.empty());
  plugins.process(128,link.captureAudioSessionState(),link.clock().micros().count(),4.,100000);
  plugins.update(link);
  assert(s4link::control::read(good+"/applied")=="0x0000000000000001 1");
  s4link::bus::Mapping mapping(good+"/audio",false);
  const auto generation=s4link::bus::load(mapping.get()->generation);
  rmdir((bad+"/audio").c_str());plugins.update(link);
  assert(plugins.count()==2 && plugins.error.empty());
  plugins.process(128,link.captureAudioSessionState(),link.clock().micros().count(),4.,100000);
  mkdir((bad+"/applied").c_str(),0700); // acknowledgement publication failure
  plugins.update(link);
  assert(!plugins.error.empty());
  assert(s4link::control::read(good+"/applied")=="0x0000000000000001 1");
  assert(s4link::bus::load(mapping.get()->generation)==generation);
  rmdir((bad+"/applied").c_str());plugins.update(link);
  assert(plugins.error.empty());
  assert(s4link::control::read(bad+"/applied")=="0x0000000000000001 1");
  assert(s4link::bus::load(mapping.get()->published)>=256);
  std::cout<<"PASS: plugin IPC failures stay local; healthy generation survives and failed instances recover; network disabled\n";
}
static void trackNetwork() {
  char pattern[] = "/tmp/s4-track-network-XXXXXX"; const std::string root = mkdtemp(pattern);
  struct Cleanup { std::string root; ~Cleanup() { std::filesystem::remove_all(root); } } cleanup{root};
  ableton::LinkAudio sender(120., "CI track sender"), target(120., "CI track receiver");
  std::array<std::unique_ptr<ableton::LinkAudioSink>, 4> sinks;
  for (size_t i = 0; i < 4; ++i) sinks[i] = std::make_unique<ableton::LinkAudioSink>(sender, "Source"+std::to_string(i), 8192);
  sender.enableLinkAudio(true); target.enableLinkAudio(true); sender.enable(true); target.enable(true);
  s4link::PluginAudio plugins(48000, root);
  std::array<std::string, 4> ids{}; std::array<float, 4> peaks{};
  float samples[4][2][128]{}; std::array<std::array<float*, 2>, 4> outputs{};
  for (size_t i = 0; i < 4; ++i) outputs[i] = {samples[i][0],samples[i][1]};
  const auto lease = root + "/00000000000000000000000000000001";
  s4link::control::privateDirectory(lease);
  bool configured = false; int phase = 0;
  auto now = sender.clock().micros(), next = now, nextControl = now, phaseStart = now;
  const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(12);
  while (std::chrono::steady_clock::now() < end && phase < 3) {
    now = sender.clock().micros();
    if (now >= nextControl) {
      for (const auto& c : target.channels()) if (c.peerName == "CI track sender") {
        for (size_t i = 0; i < 4; ++i) if (c.name == "Source"+std::to_string(i)) { std::ostringstream id; id << c.id; ids[i] = id.str(); }
      }
      if (!configured && std::all_of(ids.begin(),ids.end(),[](const auto& id){return !id.empty();})) {
        plugins.configureTracks(ids,100); configured = true; phaseStart = now;
      }
      // Source Off: the lease alone overrides Track 2, no receive request.
      if (phase == 1) s4link::control::write(lease+"/alive",std::to_string(getpid())+" "+std::to_string(s4link::bus::now())+" 2");
      else unlink((lease+"/alive").c_str());
      plugins.update(target);
      assert(plugins.overriddenTracks() == (phase == 1 ? 2u : 0u));
      nextControl = now + Micros(50000);
    }
    if (now >= next) {
      auto state = sender.captureAudioSessionState();
      for (size_t i = 0; i < 4; ++i) {
        ableton::LinkAudioSink::BufferHandle b(*sinks[i]);
        if (b && b.maxNumSamples >= 256) {
          for (size_t j = 0; j < 128; ++j) { b.samples[j*2] = int16_t((i+1)*2048); b.samples[j*2+1] = -b.samples[j*2]; }
          b.commit(state,state.beatAtTime(now,4.),4.,128,2,48000);
        }
      }
      plugins.processTracks(128,target.captureAudioSessionState(),now.count(),4.,outputs);
      if (configured && now-phaseStart > Micros(600000)) for (size_t i = 0; i < 4; ++i) for (size_t j = 0; j < 128; ++j) {
        assert(std::abs(samples[i][0][j]+samples[i][1][j]) < .001f);
        if (phase == 1 && i == 1) assert(samples[i][0][j] == 0);
        peaks[i] = std::max(peaks[i],std::abs(samples[i][0][j]));
      }
      if (configured && now-phaseStart > Micros(1200000)) {
        for (size_t i = 0; i < 4; ++i) {
          if (phase == 1 && i == 1) assert(peaks[i] == 0);
          else assert(std::abs(peaks[i]-float(i+1)/16.f) < .001f);
        }
        ++phase; phaseStart=now;peaks.fill(0);
      }
      next = now + Micros(2667);
    }
    std::this_thread::sleep_for(std::chrono::microseconds(250));
  }
  assert(phase == 3);
  std::cout << "PASS: four independent stereo track sources, global100ms, Source-Off Bridge overrides only Track2 and unload restores source; actual SDK, no S-4/JACK\n";
}
static void pluginNetwork() {
  char pattern[] = "/tmp/s4-plugin-network-XXXXXX"; const std::string root = mkdtemp(pattern);
  struct Cleanup { std::string root; ~Cleanup() { std::filesystem::remove_all(root); } } cleanup{root};
  ableton::LinkAudio sender(120., "CI plugin sender"), target(120., "CI plugin receiver");
  ableton::LinkAudioSink one(sender, "One", 8192), two(sender, "Two", 8192);
  sender.enableLinkAudio(true); target.enableLinkAudio(true); sender.enable(true); target.enable(true);
  auto hub = std::make_shared<s4link::ReceiveHub>();
  s4link::PluginAudio plugins(48000, root, hub);
  std::atomic<uint64_t> legacyPackets{0};
  std::unique_ptr<s4link::ReceiveHub::Subscription> legacy;
  const std::string tokens[] = {"00000000000000000000000000000001", "00000000000000000000000000000002"};
  for (const auto& token : tokens) s4link::control::privateDirectory(root + "/" + token);
  std::unique_ptr<s4link::bus::Mapping> maps[2]; s4link::bus::Reader readers[2];
  std::string ids[2]; float peaks[2]{}; int phase = 0;
  auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(12);
  auto next = sender.clock().micros(), nextControl = next, phaseStart = next;
  while (std::chrono::steady_clock::now() < deadline && phase < 4) {
    auto now = sender.clock().micros();
    if (now >= nextControl) {
      for (const auto& channel : target.channels()) if (channel.peerName == "CI plugin sender") {
        std::ostringstream id; id << channel.id;
        if (channel.name == "One") ids[0] = id.str();
        if (channel.name == "Two") {
          ids[1] = id.str();
          if (!legacy) legacy = hub->subscribe(target, channel, [&](auto) { ++legacyPackets; });
        }
      }
      if (!ids[0].empty() && !ids[1].empty()) {
        for (size_t i = 0; i < 2; ++i) {
          const auto request = root + "/" + tokens[i] + "/request";
          if (phase == 2 && i == 0) { unlink(request.c_str()); continue; }
          s4link::control::write(request, ids[phase ? 1 : i] + " " + std::to_string(s4link::bus::now()) + " " + std::to_string(i ? 1 : phase + 1) + (i || !phase ? " 250" : phase == 3 ? " 10" : " 500"));
        }
        const unsigned globalLatency = phase == 1 ? 500 : phase == 3 ? 10 : 250;
        plugins.configureTracks({},globalLatency);
        plugins.update(target);
        assert(s4link::display::network(s4link::control::read(root + "/network")));
        for (size_t i = 0; i < 2; ++i) if (!(phase == 2 && i == 0)) {
          auto stats = s4link::display::sample(s4link::control::read(root + "/" + tokens[i] + "/status"));
          assert(stats && stats->revision == uint64_t(i ? 1 : phase + 1));
        }
        const auto status = plugins.status();
        assert(status.find("\"latency_ms\":"+std::to_string(globalLatency)) != std::string::npos);
        if (phase == 1) assert(status.find("\"latency_ms\":500") != std::string::npos);
        if (phase == 3) assert(status.find("\"latency_ms\":10") != std::string::npos);
      }
      nextControl = now + Micros(100000);
    }
    if (now >= next) {
      auto state = sender.captureAudioSessionState();
      for (size_t i = 0; i < 2; ++i) {
        ableton::LinkAudioSink::BufferHandle buffer(i ? two : one);
        if (buffer && buffer.maxNumSamples >= 256) {
          const int16_t value = i ? 4096 : 8192;
          for (size_t j = 0; j < 128; ++j) { buffer.samples[j * 2] = value; buffer.samples[j * 2 + 1] = -value; }
          buffer.commit(state, state.beatAtTime(now, 4.), 4., 128, 2, 48000);
        }
      }
      const auto receivedState = target.captureAudioSessionState();
      plugins.process(128, receivedState, now.count(), 4., 250000, [&] { return target.clock().micros().count(); });
      for (size_t i = 0; i < 2; ++i) {
        if (!maps[i]) try { maps[i] = std::make_unique<s4link::bus::Mapping>(root + "/" + tokens[i] + "/audio", false); } catch (...) {}
        float left[128]{}, right[128]{};
        readers[i].render(maps[i] ? maps[i]->get() : nullptr, left, right, 128, 48000, s4link::bus::now());
        if (now - phaseStart > Micros(600000)) for (size_t j = 0; j < 128; ++j) {
          assert(std::abs(left[j] + right[j]) < .001f); peaks[i] = std::max(peaks[i], std::abs(left[j]));
        }
      }
      if ((phase == 2 ? peaks[0] < .001f && now - phaseStart > Micros(800000) : peaks[0] > (phase ? .124f : .249f)) && peaks[1] > .124f) {
        assert(peaks[0] <= (phase == 2 ? .001f : phase ? .126f : .251f) && peaks[1] <= .126f);
        ++phase; phaseStart = now; peaks[0] = peaks[1] = 0;
      }
      next = now + Micros(2667);
    }
    std::this_thread::sleep_for(std::chrono::microseconds(250));
  }
  std::cout << "Plugin network phases=" << phase << " instances=" << plugins.count() << std::endl;
  assert(phase == 4 && plugins.count() == 2 && legacyPackets > 100);
  assert(plugins.status().find("\"arrival_age_begin\":{\"samples\":0}") == std::string::npos);
  sender.enable(false); target.enable(false);
  std::cout << "PASS: actual SDK independent stereo buses, shared-channel fanout including legacy receiver, per-instance 10/250/500 ms latency, live source switch and Off without retuning the second instance; synthetic peers, no JACK/Pd/Factory\n";
}
