// SPDX-License-Identifier: GPL-2.0-or-later
// Select the interface scanner and define LINK_AUDIO before SDK headers.
#include "link_sdk.hpp"
#include "core.hpp"
#include "jack.hpp"
#include "control_io.hpp"
#include "clock_worker.hpp"
#include "factory_tempo.hpp"
#include "factory_transport.hpp"
#include "clock_ownership.hpp"
#include "plugin_bus.hpp"
#include "plugin_audio.hpp"
#include "attachment.hpp"
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <iomanip>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

using Micros = std::chrono::microseconds;
static volatile std::sig_atomic_t interrupted = 0;
static void interrupt(int) { interrupted = 1; }
static_assert(std::atomic<uint64_t>::is_always_lock_free);

struct Options {
  bool follow = false, list = false, check = false, feedback = false, session = false, audio = false, inject = false;
  bool tempoFromS4=false, networkAll=false;
  double quantum = 4;
  int64_t offset = 0, latency = 100000, tapLatency = 0;
  std::string usbInterface, midi, receivePeer, receiveChannel, receiveId, destination, statusFile, pluginCatalog;
  bool receives() const { return !receiveChannel.empty() || !receiveId.empty(); }
  std::vector<std::string> sends;
  std::array<std::string, 4> trackSources{};
};
static Options options(int argc, char** argv) {
  Options o; std::set<std::string> seen;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    auto value = [&]() { if (++i == argc) throw std::runtime_error("Missing value for " + a); return std::string(argv[i]); };
    auto number = [&]() { auto s = value(); size_t n; auto v = std::stod(s, &n); if (n != s.size() || !std::isfinite(v)) throw std::runtime_error("Invalid " + a); return v; };
    if (a == "--help") {
      std::cout << "s4-linkd [--list | --sdk-check] [--midi-device /dev/snd/midiC…D…]\n"
        "  [--tempo-from-s4] [--network-all]\n"
        "  [--session] [--audio] [--midi-inject] [--status-file PATH] [--receive-id 0xHEX]\n"
        "  [--follow-start-stop] [--quantum 4] [--offset-ms -500..500]\n"
        "  [--send main|track1|track2|track3|track4] (repeatable)\n"
        "  [--receive-peer NAME --receive-channel NAME]\n"
        "  [--receive-to plugin|mix|track1|track2|track3|track4] [--latency-ms 10..500]\n"
        "  [--receive-track track1|track2|track3|track4 0xHEX] (repeatable)\n"
        "  [--tap-latency-ms 0..500] [--duplex]\n"
        "  [--plugin-catalog PATH] (with --audio; enables per-instance Pd receivers)\n"
        "No device setup, MIDI routing, network changes or installation are performed.\n";
      std::exit(0);
    } else if (a == "--list") o.list = true;
    else if (a == "--sdk-check") o.check = true;
    else if (a == "--session") o.session = true;
    else if (a == "--audio") o.audio = true;
    else if (a == "--midi-inject") o.inject = true;
    else if (a == "--tempo-from-s4") o.tempoFromS4=true;
    else if (a == "--network-all") o.networkAll=true;
    else if (a == "--usb-interface") {
      o.usbInterface = value();
      if (o.usbInterface.empty() || o.usbInterface.size() > 15 || o.usbInterface.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.:-") != std::string::npos)
        throw std::runtime_error("Invalid USB interface name");
    }
    else if (a == "--status-file") o.statusFile = value();
    else if (a == "--plugin-catalog") o.pluginCatalog = value();
    else if (a == "--receive-id") o.receiveId = value();
    else if (a == "--follow-start-stop") o.follow = true;
    else if (a == "--duplex" || a == "--allow-feedback") o.feedback = true;
    else if (a == "--midi-device") o.midi = value();
    else if (a == "--receive-peer") o.receivePeer = value();
    else if (a == "--receive-channel") o.receiveChannel = value();
    else if (a == "--receive-to") o.destination = value();
    else if (a == "--receive-track") {
      const auto track = value(), id = value();
      if (track.size() != 6 || track.substr(0, 5) != "track" || track[5] < '1' || track[5] > '4' || !s4link::control::idValid(id))
        throw std::runtime_error("Invalid track source");
      auto& selected = o.trackSources[track[5] - '1'];
      if (!selected.empty()) throw std::runtime_error("Duplicate track source");
      selected = id;
    }
    else if (a == "--send") { auto v = value(); if (!seen.insert(v).second) throw std::runtime_error("Duplicate send"); o.sends.push_back(v); }
    else if (a == "--quantum") { auto v = number(); if (v < 1 || v > 16) throw std::runtime_error("Quantum outside 1..16"); o.quantum = v; }
    else if (a == "--latency-ms") { auto v = number(); if (v < 10 || v > 500) throw std::runtime_error("Latency outside 10..500 ms"); o.latency = int64_t(v * 1000); }
    else if (a == "--offset-ms") { auto v = number(); if (std::abs(v) > 500) throw std::runtime_error("Offset outside +/-500 ms"); o.offset = int64_t(v * 1000); }
    else if (a == "--tap-latency-ms") { auto v = number(); if (v < 0 || v > 500) throw std::runtime_error("Tap latency outside 0..500 ms"); o.tapLatency = int64_t(v * 1000); }
    else throw std::runtime_error("Unknown option: " + a);
  }
  auto route = [](const std::string& s) { return s == "main" || (s.size() == 6 && s.substr(0,5) == "track" && s[5] >= '1' && s[5] <= '4'); };
  for (const auto& s : o.sends) if (!route(s)) throw std::runtime_error("Invalid send: " + s);
  if ((!o.receivePeer.empty()) != (!o.receiveChannel.empty())) throw std::runtime_error("Receive needs both peer and channel");
    if (!o.destination.empty() && o.destination != "plugin" && (o.destination == "main" || (o.destination != "mix" && !route(o.destination)))) throw std::runtime_error("Invalid receive destination");
  if (!o.destination.empty() && !o.receives()) throw std::runtime_error("Receive destination needs a channel");
  if (o.tempoFromS4 && !o.inject) throw std::runtime_error("Factory tempo source requires managed MIDI clock ownership");
  if (o.inject && !o.midi.empty()) throw std::runtime_error("Select one MIDI output transport");
  if (!o.pluginCatalog.empty() && (!o.audio || o.pluginCatalog.front() != '/')) throw std::runtime_error("Plugin catalog requires --audio and an absolute persistent path");
  if (!o.receiveId.empty() && (o.receiveId.size() != 18 || o.receiveId.substr(0,2) != "0x" || o.receiveId.find_first_not_of("0123456789abcdef",2) != std::string::npos || !o.receivePeer.empty())) throw std::runtime_error("Invalid or conflicting receive ID");
  if (std::any_of(o.trackSources.begin(), o.trackSources.end(), [](const auto& id) { return !id.empty(); }) &&
      (!o.audio || o.pluginCatalog.empty())) throw std::runtime_error("Track sources require --audio and --plugin-catalog");
  if (o.follow && o.midi.empty() && !o.inject) throw std::runtime_error("Start/stop requires a MIDI device");
  if ((o.receives() || std::any_of(o.trackSources.begin(), o.trackSources.end(), [](const auto& id) { return !id.empty(); })) && !o.sends.empty() && !o.feedback) throw std::runtime_error("Simultaneous send/receive requires --duplex");
  if (o.sends.empty() && !o.receives() && o.midi.empty() && !o.inject && !o.session && !o.audio && !o.list && !o.check) throw std::runtime_error("No function selected; use --help");
  return o;
}

struct Midi {
  int fd = -1;
  bool running = false;
  explicit Midi(const std::string& path) {
    if (path.empty()) return;
    if (path.rfind("/dev/snd/midiC", 0) != 0) throw std::runtime_error("Expected an explicitly verified ALSA raw MIDI device path");
    fd = open(path.c_str(), O_WRONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) throw std::runtime_error("MIDI open: " + std::string(std::strerror(errno)));
    struct stat st{};
    if (fstat(fd, &st) || !S_ISCHR(st.st_mode)) { close(fd); fd = -1; throw std::runtime_error("MIDI target is not a character device"); }
  }
  void send(uint8_t byte) {
    if (fd >= 0 && write(fd, &byte, 1) != 1) throw std::runtime_error("MIDI write failed; stopping instead of accumulating stale clocks");
    if (byte == 0xFA) running = true;
    if (byte == 0xFC) running = false;
  }
  ~Midi() { if (fd >= 0) { if (running) { uint8_t stop = 0xFC; (void)write(fd, &stop, 1); } close(fd); } }
};

struct Audio {
  using Info = ableton::LinkAudioSource::BufferHandle::Info;
  struct Send { std::string route; std::unique_ptr<ableton::LinkAudioSink> sink; jack_port_t* ports[2]{}; };
  ableton::LinkAudio& link;
  const Options& opt;
  Jack jack;
  jack_client_t* client = nullptr;
  jack_port_t* outputs[2]{};
  std::array<std::array<jack_port_t*, 2>, 4> trackOutputs{};
  std::vector<Send> sends;
  s4link::Receiver<Info> receiver;
  std::shared_ptr<s4link::ReceiveHub> receiveHub = std::make_shared<s4link::ReceiveHub>();
  std::unique_ptr<s4link::ReceiveHub::Subscription> source;
  std::optional<Info> lastReceived;
  uint64_t receiveSequence = 0;
  std::unique_ptr<s4link::bus::Writer> pluginBus;
  std::unique_ptr<s4link::PluginAudio> plugins;
  std::atomic<bool> failed{false};
  std::atomic<uint64_t> xruns{0}, overflow{0}, invalid{0}, silent{0}, discarded{0}, sent{0};
  std::atomic<uint64_t> received{0}, sessionDropped{0}, expiredDropped{0}, malformedDropped{0}, rendered{0}, futureFrames{0};
  std::atomic<uint64_t> packetRate{0}, packetFrames{0};
  std::atomic<int64_t> packetOffsetUs{0}, jackCycleAgeUs{0};
  std::atomic<bool> packetTimeValid{false};
  std::atomic<float> inputPeak{0}, outputPeak{0};
  std::atomic<uint64_t> packetSession{0}, audioSession{0};
  template<class Id> static uint64_t sessionBits(const Id& id) noexcept {
    uint64_t result = 0; for (auto byte : id) result = (result << 8) | byte; return result;
  }
  uint32_t rate = 0;
  std::atomic<int64_t> outputLatency{0};
  static constexpr size_t maxFrames = 4096;
  Audio(ableton::LinkAudio& l, const Options& o) : link(l), opt(o) {
    jack_status_t status{};
    client = jack.client_open("s4-link", static_cast<jack_options_t>(JackNoStartServer | JackUseExactName), &status);
    if (!client) throw std::runtime_error("Cannot open unique JACK client s4-link on an existing server");
    try {
      rate = jack.get_sample_rate(client);
      if (!rate || jack.get_buffer_size(client) > maxFrames) throw std::runtime_error("Unsupported JACK rate/buffer");
      if (!opt.pluginCatalog.empty()) plugins = std::make_unique<s4link::PluginAudio>(rate, s4link::control::directory, receiveHub);
      if (plugins) plugins->configureTracks(opt.trackSources, unsigned(opt.latency / 1000));
      for (size_t track = 0; track < 4; ++track) if (!opt.trackSources[track].empty()) {
        for (size_t c = 0; c < 2; ++c) {
          auto name = "receive_track" + std::to_string(track + 1) + (c ? "_R" : "_L");
          trackOutputs[track][c] = jack.port_register(client, name.c_str(), JACK_DEFAULT_AUDIO_TYPE, JackPortIsOutput, 0);
          if (!trackOutputs[track][c]) throw std::runtime_error("Cannot register track receiver output");
        }
      }
      // Check factory endpoints before publishing any audio streams. The
      // Launcher settings screen runs while the factory app is stopped.
      for (const auto& r : opt.sends) for (size_t c = 0; c < 2; ++c) {
        auto pair = r == "main" ? 0 : r[5] - '0';
        auto name = "mix:out_" + std::to_string(pair * 2 + c + 1);
        if (!jack.port_by_name(client, name.c_str())) throw std::runtime_error("Waiting for S-4 factory audio port: " + name);
      }
      for (const auto& r : opt.sends) {
        Send send; send.route = r;
        const auto label = r == "main" ? "S-4 Main" : "S-4 Track " + r.substr(5);
        send.sink = std::make_unique<ableton::LinkAudioSink>(link, label, maxFrames * 2);
        for (size_t c = 0; c < 2; ++c) {
          auto name = "send_" + r + (c == 0 ? "_L" : "_R");
          send.ports[c] = jack.port_register(client, name.c_str(), JACK_DEFAULT_AUDIO_TYPE, JackPortIsInput, 0);
          if (!send.ports[c]) throw std::runtime_error("Cannot register JACK input");
        }
        sends.push_back(std::move(send));
      }
      if (opt.receives()) {
        for (size_t c = 0; c < 2; ++c) {
          outputs[c] = jack.port_register(client, c == 0 ? "receive_L" : "receive_R", JACK_DEFAULT_AUDIO_TYPE, JackPortIsOutput, 0);
          if (!outputs[c]) throw std::runtime_error("Cannot register JACK output");
        }
        if (opt.destination == "plugin") pluginBus = std::make_unique<s4link::bus::Writer>(rate);
      }
      if (jack.set_process_callback(client, [](jack_nframes_t n, void* p) { return static_cast<Audio*>(p)->process(n); }, this)) throw std::runtime_error("JACK callback registration failed");
      if (jack.set_xrun_callback(client, [](void* p) { ++static_cast<Audio*>(p)->xruns; return 0; }, this)) throw std::runtime_error("JACK xrun callback failed");
      jack.on_shutdown(client, [](void* p) { static_cast<Audio*>(p)->failed.store(true); }, this);
      if (jack.activate(client)) throw std::runtime_error("JACK activation failed");
      route();
      // Initial latency observation. Hardware acceptance must verify this mapping.
      if (outputs[0]) { jack_latency_range_t range{}; jack.port_get_latency_range(outputs[0], JackPlaybackLatency, &range); outputLatency = int64_t(double(range.max) * 1e6 / rate); }
    } catch (...) { jack.client_close(client); client = nullptr; throw; }
  }
  ~Audio() {
    if (client) jack.deactivate(client);
    // Pinned LinkAudio.ipp clears the Source's callback under its callback lock,
    // waiting for an in-flight call before the captured receiver is destroyed.
    source.reset();
    if (client) jack.client_close(client);
  }
  void connect(const std::string& from, const std::string& to, bool exclusive) {
    auto port = jack.port_by_name(client, to.c_str());
    if (!port) throw std::runtime_error("JACK destination missing: " + to);
    auto existing = jack.port_get_all_connections(client, port);
    bool connected = false, other = false;
    if (existing) { for (size_t i = 0; existing[i]; ++i) { if (from == existing[i]) connected = true; else other = true; } jack.free(existing); }
    if (exclusive && other) throw std::runtime_error("Receive destination occupied; configure exclusive routing first: " + to);
    if (!connected && jack.connect(client, from.c_str(), to.c_str())) throw std::runtime_error("JACK connection failed: " + from + " -> " + to);
  }
  void route() {
    for (auto& s : sends) for (size_t c = 0; c < 2; ++c) {
      auto pair = s.route == "main" ? 0 : 1 + (s.route[5] - '1');
      connect("mix:out_" + std::to_string(pair * 2 + c + 1), jack.port_name(s.ports[c]), false);
    }
    for (size_t track = 0; track < 4; ++track) for (size_t c = 0; c < 2; ++c) if (trackOutputs[track][c])
      connect(jack.port_name(trackOutputs[track][c]), "track" + std::to_string(track + 1) + ":in_" + std::to_string(3 + c), true);
    if (!opt.destination.empty() && opt.destination != "plugin") for (size_t c = 0; c < 2; ++c) {
      auto dest = opt.destination == "mix" ? "mix:in_" + std::to_string(11 + c) : opt.destination + ":in_" + std::to_string(3 + c);
      connect(jack.port_name(outputs[c]), dest, true);
    }
  }
  void discover() {
    if (plugins) plugins->update(link, s4link::network::usbSelected.load());
    if (source || !opt.receives()) return;
    auto channels = link.channels();
    const ableton::LinkAudio::Channel* chosen = nullptr;
    for (const auto& c : channels) {
      std::ostringstream id; id << c.id;
      if ((!opt.receiveId.empty() && id.str() == opt.receiveId) || (opt.receiveId.empty() && c.peerName == opt.receivePeer && c.name == opt.receiveChannel)) {
      if (chosen) throw std::runtime_error("Ambiguous peer/channel names; rename the remote stream");
      chosen = &c;
      }
    }
    if (!chosen) return;
    // Resolve names once; subscribe by stable channel ID for this process lifetime.
    source = receiveHub->subscribe(link, *chosen, [this](ableton::LinkAudioSource::BufferHandle b) {
      if (!b.samples || b.info.numFrames == 0 || b.info.numFrames > s4link::Packet<Info>::maxFrames ||
          (b.info.numChannels != 1 && b.info.numChannels != 2) || !b.info.sampleRate ||
          !std::isfinite(b.info.tempo) || b.info.tempo <= 0 || !std::isfinite(b.info.sessionBeatTime)) { ++invalid; return; }
      if (lastReceived && lastReceived->sessionId == b.info.sessionId && b.info.count <= lastReceived->count) { ++invalid; return; }
      lastReceived = b.info;
      ++received; packetRate.store(b.info.sampleRate); packetFrames.store(b.info.numFrames);
      packetSession.store(sessionBits(b.info.sessionId));
      float peak = inputPeak.load();
      for (size_t i = 0; i < b.info.numFrames * b.info.numChannels; ++i)
        peak = std::max(peak, std::abs(float(b.samples[i]) / 32768.f));
      inputPeak.store(peak);
      auto slot = receiver.queue.reserve();
      if (!slot) { ++overflow; return; }
      slot->arrivalTimeUs = link.clock().micros().count(); slot->timingSerial = ++receiveSequence;
      slot->info = b.info;
      std::copy_n(b.samples, b.info.numFrames * b.info.numChannels, slot->samples.begin());
      receiver.queue.commit();
    });
  }
  int process(jack_nframes_t n) noexcept {
    float* out[2]{};
    for (size_t c = 0; c < 2; ++c) if (outputs[c]) { out[c] = static_cast<float*>(jack.port_get_buffer(outputs[c], n)); std::fill_n(out[c], n, 0.f); }
    std::array<std::array<float*, 2>, 4> trackBuffers{};
    for (size_t track = 0; track < 4; ++track) for (size_t c = 0; c < 2; ++c) if (trackOutputs[track][c]) {
      trackBuffers[track][c] = static_cast<float*>(jack.port_get_buffer(trackOutputs[track][c], n));
      std::fill_n(trackBuffers[track][c], n, 0.f);
    }
    if (failed.load()) return 0;
    if (n > maxFrames || jack.get_sample_rate(client) != rate) { failed.store(true); return 0; }
    jack_nframes_t frame{}; jack_time_t cycle{}, next{}; float period{};
    if (jack.get_cycle_times(client, &frame, &cycle, &next, &period)) { failed.store(true); return 0; }
    const auto linkNow = link.clock().micros().count();
    const auto jackNow = int64_t(jack.get_time());
    jackCycleAgeUs.store(jackNow - int64_t(cycle));
    const auto host = linkNow + int64_t(cycle) - jackNow;
    const auto state = link.captureAudioSessionState();
    // Read-only diagnostics against the pinned SDK; does not change session state.
    audioSession.store(sessionBits(ableton::detail::linkApiState(state).timelineSessionId));
    for (auto& s : sends) {
      ableton::LinkAudioSink::BufferHandle b(*s.sink);
      if (!b || b.maxNumSamples < n * 2) continue;
      const auto l = static_cast<const float*>(jack.port_get_buffer(s.ports[0], n));
      const auto r = static_cast<const float*>(jack.port_get_buffer(s.ports[1], n));
      for (size_t i = 0; i < n; ++i) { b.samples[i*2] = s4link::pcm(l[i]); b.samples[i*2+1] = s4link::pcm(r[i]); }
      if (b.commit(state, state.beatAtTime(Micros(host - opt.tapLatency), opt.quantum), opt.quantum, n, 2, rate)) ++sent;
    }
    if (out[0]) receiver.render(out[0], out[1], n, state, host + outputLatency.load(), rate, opt.quantum, opt.latency, [&] { return link.clock().micros().count(); });
    if (pluginBus) pluginBus->write(out[0], out[1], n, s4link::bus::now());
    if (plugins) {
      plugins->process(n, state, host, opt.quantum, opt.latency, [&] { return link.clock().micros().count(); });
      plugins->processTracks(n, state, host, opt.quantum, trackBuffers, [&] { return link.clock().micros().count(); });
    }
    silent.store(receiver.silentFrames); discarded.store(receiver.dropped);
    sessionDropped.store(receiver.sessionDropped); expiredDropped.store(receiver.expiredDropped);
    malformedDropped.store(receiver.malformedDropped); rendered.store(receiver.renderedFrames);
    futureFrames.store(receiver.futureFrames); packetOffsetUs.store(receiver.lastPacketOffsetUs);
    packetTimeValid.store(receiver.packetTimeValid);
    float peak = outputPeak.load();
    if (out[0]) for (size_t i = 0; i < n; ++i) peak = std::max(peak, std::max(std::abs(out[0][i]), std::abs(out[1][i])));
    outputPeak.store(peak);
    return 0;
  }
};

int main(int argc, char** argv) {
  try {
    const auto opt = options(argc, argv);
    s4link::network::hostInterface = opt.usbInterface;
    s4link::network::allInterfaces = opt.networkAll;
    ableton::LinkAudio link(120., "S-4");
    if (opt.check) {
      auto s = link.captureAppSessionState();
      auto t = link.clock().micros();
      ableton::LinkAudioSink sink(link, "SDK check", 8192);
      auto beat = s.beatAtTime(t, 4.);
      if (std::abs((s.timeAtBeat(beat, 4.) - t).count()) > 2 || sink.maxNumSamples() < 8192) throw std::runtime_error("SDK check failed");
      std::cout << "Link 4.1.1 API/clock/sink check PASS (network disabled; no JACK/hardware)\n"; return 0;
    }
    Midi midi(opt.midi);
    s4link::MidiInjection injection(opt.inject,false);
    s4link::midi::Owner clockOwner(opt.inject);
    auto sendMidi = [&](uint8_t byte) { if (opt.inject) injection.send(byte); else midi.send(byte); };
    link.enableStartStopSync(opt.follow);
    link.enableLinkAudio(opt.list || opt.audio || !opt.sends.empty() || opt.receives());
    link.enable(true);
    const bool wantsMidi = midi.fd >= 0 || opt.inject;
    const bool wantsAudio = !opt.sends.empty() || opt.receives() || !opt.pluginCatalog.empty();
    std::unique_ptr<s4link::control::Catalog> pluginCatalog;
    if (!opt.pluginCatalog.empty()) pluginCatalog = std::make_unique<s4link::control::Catalog>(opt.pluginCatalog);
    std::atomic<uint64_t> factoryTransport{0},transportRevision{0};
    s4link::factory::Edges transportEdges;
    uint64_t transportCommits=0;
    int64_t nextTransportPoll=0;
    bool transportMonitor=false;
    using Worker = s4link::ClockWorker<decltype(link), decltype(sendMidi)>;
    s4link::Attachment<Worker> clock;
    s4link::Attachment<Audio> audio;
    s4link::Attachment<s4link::FactoryTempo> factoryTempo;
    s4link::TempoPublisher tempoPublisher;
    s4link::FactoryTempo::Reading factoryReading{};
    int64_t nextTempoCheck=0;
    uint64_t tempoCommits=0;
    uint64_t missed = 0, sent = 0, maxLate = 0, lateTicks = 0, transportStarts = 0, transportStops = 0;
    std::signal(SIGINT, interrupt); std::signal(SIGTERM, interrupt);
    auto nextStatus = link.clock().micros();
    while (!interrupted) {
      s4link::network::peers.store(link.numPeers());
      auto now = link.clock().micros();
      if(opt.follow && opt.inject && now.count()>=nextTransportPoll) {
        const auto host=s4link::bus::now();
        const auto reading=s4link::factory::observe(host);
        const auto sample=reading.sample;
        transportMonitor=reading.available;
        transportRevision.fetch_add(1);
        factoryTransport.store(sample?((sample->seen<<1)|uint64_t(sample->playing)):0);
        if(s4link::factory::publish(link,transportEdges,sample,host,now.count()))++transportCommits;
        transportRevision.fetch_add(1);
        nextTransportPoll=now.count()+20000;
      }
      if (wantsMidi) clock.update(now.count(),
        [&] { return std::make_unique<Worker>(true, link, sendMidi, opt.follow, opt.quantum, opt.offset, !opt.tempoFromS4, &factoryTransport, !opt.inject, &transportRevision); },
        [&](Worker& worker) {
          try { worker.check(); }
          catch (...) {
            worker.stop();
            missed += worker.missed.load(); sent += worker.sent.load();
            lateTicks += worker.lateTicks.load();
            transportStarts += worker.transportStarts.load();transportStops += worker.transportStops.load();
            maxLate = std::max(maxLate, worker.maxLateUs.load());
            throw;
          }
        });
      if(opt.tempoFromS4) {
        if(now.count()>=nextTempoCheck) {
          factoryTempo.update(now.count(),[]{return std::make_unique<s4link::FactoryTempo>();},[](auto& source){source.check();});
          nextTempoCheck=now.count()+500000;
        }
        factoryReading=factoryTempo.get()?factoryTempo.get()->reading(now.count()):s4link::FactoryTempo::Reading{};
        auto state=link.captureAppSessionState();
        if(auto bpm=tempoPublisher.update(factoryReading.bpm,factoryReading.serial,factoryReading.fresh,state.tempo())) {
          state.setTempo(*bpm,now);link.commitAppSessionState(state);++tempoCommits;
        }
      }
      if (now >= nextStatus) {
        clockOwner.update(clock.get() != nullptr);
        if (pluginCatalog) pluginCatalog->update(link.channels());
        if (wantsAudio) audio.update(now.count(), [&] { return std::make_unique<Audio>(link, opt); },
          [&](Audio& a) {
            if (a.failed.load()) throw std::runtime_error("Waiting for JACK graph/rate/buffer recovery");
            a.route(); a.discover();
          });
        const auto state = link.captureAppSessionState();
        auto* worker = clock.get(); auto* a = audio.get();
        const bool midiReady = worker && (opt.tempoFromS4 || worker->sent.load() > 0);
        const std::string midiState = !wantsMidi ? "off" : midiReady ? "sending" : worker ? "starting" : "waiting";
        const std::string audioState = !wantsAudio ? "idle" : a ? "connected" : "waiting";
        const bool attached = (!wantsMidi || midiReady) && (!wantsAudio || a) && (!opt.tempoFromS4 || factoryReading.fresh);
        const auto missedTotal = missed + (worker ? worker->missed.load() : 0);
        const auto sentTotal = sent + (worker ? worker->sent.load() : 0);
        const auto lateTotal = std::max(maxLate, worker ? worker->maxLateUs.load() : uint64_t(0));
        const auto lateTickTotal = lateTicks + (worker ? worker->lateTicks.load() : uint64_t(0));
        std::string message;
        if(opt.tempoFromS4 && !factoryReading.fresh) message="Waiting for S-4 project clock";
        if (!clock.error.empty()) message = "MIDI: " + clock.error;
        if (!audio.error.empty()) message += (message.empty() ? "" : "; ") + std::string("Audio: ") + audio.error;
        if (pluginCatalog && !pluginCatalog->error.empty()) message += (message.empty() ? "" : "; ") + std::string("Sources: ") + pluginCatalog->error;
        if (a && a->plugins && !a->plugins->error.empty()) message += (message.empty() ? "" : "; ") + std::string("Bridge: ") + a->plugins->error;
        std::cout << "peers=" << link.numPeers() << " bpm=" << state.tempo() << " missed_ticks=" << missedTotal
          << " clock_max_late_us=" << lateTotal << " clock_rt=" << (worker && worker->realtime.load())
          << " clock_late_ticks=" << lateTickTotal << " midi=" << midiState << " audio_io=" << audioState;
        if (a) std::cout << " xruns=" << a->xruns << " sent=" << a->sent << " rx_overflow=" << a->overflow
          << " rx_invalid=" << a->invalid << " rx_discarded=" << a->discarded << " silent_frames=" << a->silent;
        if (!message.empty()) std::cout << " waiting_reason=" << message;
        std::cout << '\n';
        std::ostringstream snapshot;
        std::ostringstream packetSession, audioSession, appSession;
        packetSession << "0x" << std::hex << std::setfill('0') << std::setw(16) << (a ? a->packetSession.load() : 0);
        audioSession << "0x" << std::hex << std::setfill('0') << std::setw(16) << (a ? a->audioSession.load() : 0);
        appSession << ableton::detail::linkApiState(state).timelineSessionId;
        snapshot << "{\"state\":" << s4link::jsonString(attached ? "running" : "link only")
          << ",\"message\":" << s4link::jsonString(message)
          << ",\"midi_state\":" << s4link::jsonString(midiState)
          << ",\"midi_error\":" << s4link::jsonString(clock.error)
          << ",\"audio_state\":" << s4link::jsonString(audioState)
          << ",\"audio_error\":" << s4link::jsonString(audio.error)
          << ",\"midi_attempts\":" << clock.attempts << ",\"audio_attempts\":" << audio.attempts
          << ",\"peers\":" << link.numPeers() << ",\"bpm\":" << state.tempo()
          << ",\"network_preference\":" << s4link::jsonString(s4link::network::usbSelected.load() ? "usb" : "available interfaces")
          << ",\"missed_ticks\":" << missedTotal << ",\"audio\":" << (link.isLinkAudioEnabled() ? "true" : "false")
          << ",\"transport_monitor\":" << (transportMonitor?"true":"false")
          << ",\"transport_sent\":" << transportCommits
          << ",\"link_playing\":" << (state.isPlaying()?"true":"false")
          << ",\"midi_start_sent\":" << transportStarts+(worker?worker->transportStarts.load():0)
          << ",\"midi_stop_sent\":" << transportStops+(worker?worker->transportStops.load():0)
          << ",\"factory_transport_known\":" << (factoryTransport.load()?"true":"false")
          << ",\"factory_playing\":" << ((factoryTransport.load()&1)?"true":"false")
          << ",\"transport_state\":" << s4link::jsonString(!opt.follow?"Off":transportMonitor?"Two-way":"Waiting MIDI out")
          << ",\"tempo_source\":" << s4link::jsonString(opt.tempoFromS4?"s4":"link")
          << ",\"factory_bpm\":" << factoryReading.bpm << ",\"factory_tempo_fresh\":" << (factoryReading.fresh?"true":"false")
          << ",\"tempo_commits\":" << tempoCommits
          << ",\"network_mode\":" << s4link::jsonString(opt.networkAll?"all":"prefer-usb")
          << ",\"clock_sent\":" << sentTotal << ",\"clock_max_late_us\":" << lateTotal
          << ",\"clock_late_ticks\":" << lateTickTotal
          << ",\"clock_rt\":" << (worker && worker->realtime.load() ? "true" : "false")
          << ",\"clock_rt_error\":" << (worker ? worker->realtimeError.load() : 0)
          << ",\"clock_timer_slack_ns\":" << (worker ? worker->timerSlackNs.load() : -1)
          << ",\"plugin_frames\":" << (a && a->pluginBus ? a->pluginBus->frames() : 0)
          << ",\"plugin_instances\":" << (a && a->plugins ? a->plugins->count() : 0)
          << ",\"plugin_receivers\":" << (a && a->plugins ? a->plugins->status() : "[]")
          << ",\"rx_packet_timing\":" << (a ? a->receiver.timing.json() : "{}")
          << ",\"rx_packets\":" << (a ? a->received.load() : 0)
          << ",\"rx_session_dropped\":" << (a ? a->sessionDropped.load() : 0)
          << ",\"rx_expired_dropped\":" << (a ? a->expiredDropped.load() : 0)
          << ",\"rx_malformed_dropped\":" << (a ? a->malformedDropped.load() : 0)
          << ",\"rx_rendered_frames\":" << (a ? a->rendered.load() : 0)
          << ",\"rx_silent_frames\":" << (a ? a->silent.load() : 0)
          << ",\"rx_future_frames\":" << (a ? a->futureFrames.load() : 0)
          << ",\"rx_packet_rate\":" << (a ? a->packetRate.load() : 0)
          << ",\"rx_packet_frames\":" << (a ? a->packetFrames.load() : 0)
          << ",\"rx_packet_time_valid\":" << (a && a->packetTimeValid.load() ? "true" : "false")
          << ",\"rx_packet_offset_us\":" << (a ? a->packetOffsetUs.load() : 0)
          << ",\"jack_cycle_age_us\":" << (a ? a->jackCycleAgeUs.load() : 0)
          << ",\"rx_input_peak\":" << (a ? a->inputPeak.load() : 0)
          << ",\"rx_output_peak\":" << (a ? a->outputPeak.load() : 0)
          << ",\"rx_packet_session\":" << s4link::jsonString(packetSession.str())
          << ",\"rx_audio_session\":" << s4link::jsonString(audioSession.str())
          << ",\"rx_app_session\":" << s4link::jsonString(appSession.str())
          << ",\"xruns\":" << (a ? a->xruns.load() : 0) << ",\"channels\":[";
        bool first = true;
        for (const auto& channel : link.channels()) {
          std::ostringstream id; id << channel.id;
          if (!first) snapshot << ',';
          first = false;
          snapshot << "{\"id\":" << s4link::jsonString(id.str()) << ",\"peer\":" << s4link::jsonString(channel.peerName)
            << ",\"name\":" << s4link::jsonString(channel.name) << '}';
        }
        snapshot << "]}\n";
        s4link::writeAtomicFile(opt.statusFile, snapshot.str());
        if (opt.list) for (const auto& c : link.channels()) std::cout << "channel peer=\"" << c.peerName << "\" name=\"" << c.name << "\"\n";
        std::cout.flush(); nextStatus = now + std::chrono::seconds(1);
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    factoryTempo.reset(); clock.reset(); audio.reset(); link.enableLinkAudio(false); link.enable(false);
    s4link::writeAtomicFile(opt.statusFile, "{\"state\":\"stopped\",\"channels\":[]}\n");
    return 0;
  } catch (const std::exception& e) { std::cerr << "s4-linkd: " << e.what() << '\n'; return 1; }
}
