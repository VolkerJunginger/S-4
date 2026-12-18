// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "plugin_control.hpp"
#include "receiver_status.hpp"
#include "core.hpp"
#include <signal.h>
#include <ctime>
#include "control_io.hpp"
#include "receive_hub.hpp"

namespace s4link {
class PluginAudio {
  using Info = ableton::LinkAudioSource::BufferHandle::Info;
  struct Stream {
    std::string token, id;
    uint64_t revision;
    unsigned latencyMs;
    std::shared_ptr<bus::Writer> writer;
    Receiver<Info> receiver;
    std::unique_ptr<ReceiveHub::Subscription> source;
    bool initialized = false;
    std::atomic<bool> ready{false};
    std::atomic<uint64_t> rendered{0}, silent{0};
    std::optional<Info> last;
    uint64_t sequence = 0;
    std::atomic<uint64_t> packets{0}, overflow{0}, queueDepth{0}, queuePeak{0};
    Stream(std::string t, std::string i, uint64_t rev, unsigned delay, std::shared_ptr<bus::Writer> w) : token(std::move(t)), id(std::move(i)), revision(rev), latencyMs(delay), writer(std::move(w)) {}
    ~Stream() { source.reset(); } // wait for callbacks before last/receiver members die
    void discover(ableton::LinkAudio& link, ReceiveHub& hub, const std::vector<ableton::LinkAudio::Channel>& channels) {
      const auto present = std::any_of(channels.begin(), channels.end(), [&](const auto& channel) {
        std::ostringstream channelId; channelId << channel.id; return channelId.str() == id;
      });
      if (!present) { source.reset(); last.reset(); return; }
      if (source) return;
      for (const auto& channel : channels) {
        std::ostringstream channelId; channelId << channel.id; if (channelId.str() != id) continue;
        source = hub.subscribe(link, channel, [this, &link](ableton::LinkAudioSource::BufferHandle b) {
          const auto arrived = link.clock().micros().count();
          if (!b.samples || !b.info.numFrames || b.info.numFrames > Packet<Info>::maxFrames ||
              (b.info.numChannels != 1 && b.info.numChannels != 2) || !b.info.sampleRate ||
              !std::isfinite(b.info.tempo) || b.info.tempo <= 0 || !std::isfinite(b.info.sessionBeatTime)) return;
          if (last && last->sessionId == b.info.sessionId && b.info.count <= last->count) return;
          last = b.info;
          ++packets;
          if (auto* packet = receiver.queue.reserve()) {
            packet->arrivalTimeUs = arrived; packet->timingSerial = ++sequence;
            packet->info = b.info; std::copy_n(b.samples, b.info.numFrames * b.info.numChannels, packet->samples.begin()); receiver.queue.commit();
          } else ++overflow;
        });
        return;
      }
    }
  };
  struct Slot {
    std::unique_ptr<Stream> current;
    std::atomic<Stream*> published{nullptr}, hazard{nullptr};
    std::vector<std::unique_ptr<Stream>> retired;
    std::string acknowledged;
    void replace(std::unique_ptr<Stream> next) {
      auto old = std::move(current); current = std::move(next);
      published.store(current.get()); acknowledged.clear();
      if (old) retired.push_back(std::move(old));
    }
    void reclaim() {
      auto* busy = hazard.load();
      retired.erase(std::remove_if(retired.begin(), retired.end(), [&](const auto& stream) { return stream.get() != busy; }), retired.end());
    }
  };
  std::array<Slot, control::maxInstances> slots_;
  std::array<Slot, 4> tracks_;
  std::array<std::string, 4> trackSources_{};
  std::atomic<unsigned> bridgeTracks_{0};
  unsigned latencyMs_ = 100;
  std::string root_;
  uint32_t rate_;
  std::shared_ptr<ReceiveHub> hub_;
public:
  std::string error; // control thread only; diagnostic, never read by JACK
  explicit PluginAudio(uint32_t rate, std::string root = control::directory, std::shared_ptr<ReceiveHub> hub = std::make_shared<ReceiveHub>()) : root_(std::move(root)), rate_(rate), hub_(std::move(hub)) { control::privateDirectory(root_); }
  void configureTracks(const std::array<std::string, 4>& sources, unsigned latencyMs) {
    trackSources_ = sources; latencyMs_ = latencyMs;
  }
  // Called only on the daemon control thread. Stream creation and destruction,
  // subscription changes and filesystem work never run on the JACK thread.
  void update(ableton::LinkAudio& link, bool usb = false) {
    error.clear();
    const auto now = bus::now();
    display::publish(root_ + "/network", "S4RX1 " + std::to_string(now) + " " + (usb ? "1 " : "0 ") + std::to_string(link.numPeers()));
    const auto requests = control::requests(root_, bus::now()); const auto channels = link.channels();
    bridgeTracks_.store(control::bridgeTracks(root_, now));
    display::publish(root_ + "/latency", std::to_string(latencyMs_));
    for (size_t i = 0; i < tracks_.size(); ++i) {
      auto& slot = tracks_[i];
      if (!trackSources_[i].empty()) {
        if (!slot.current) slot.replace(std::make_unique<Stream>("track" + std::to_string(i + 1), trackSources_[i], 1, latencyMs_, nullptr));
        slot.current->discover(link, *hub_, channels);
      }
      slot.reclaim();
    }
    for (auto& slot : slots_) {
      if (slot.current && std::none_of(requests.begin(), requests.end(), [&](const auto& request) { return request.token == slot.current->token; })) slot.replace(nullptr);
      slot.reclaim();
    }
    for (const auto& request : requests) {
      try {
        Slot* slot = nullptr;
        for (auto& candidate : slots_) if (candidate.current && candidate.current->token == request.token) slot = &candidate;
        if (!slot) for (auto& candidate : slots_) if (!candidate.current && candidate.retired.empty()) { slot = &candidate; break; }
        if (!slot) continue;
        const auto acknowledgment = request.id + " " + std::to_string(request.revision);
        if (!slot->current || slot->current->id != request.id || slot->current->revision != request.revision || slot->current->latencyMs != latencyMs_) {
          // Share the inode/lock across source switches; one writer on JACK's
          // single process thread. New generation starts at its first callback.
          auto writer = slot->current ? slot->current->writer : std::make_shared<bus::Writer>(rate_, root_ + "/" + request.token + "/audio");
          auto stream = std::make_unique<Stream>(request.token, request.id, request.revision, latencyMs_, std::move(writer));
          stream->discover(link, *hub_, channels); slot->replace(std::move(stream));
        }
        slot->current->discover(link, *hub_, channels);
        if (slot->current->ready.load() && slot->acknowledged != acknowledgment) {
          control::write(root_ + "/" + request.token + "/applied", acknowledgment);
          slot->acknowledged = acknowledgment;
        }
        display::publish(root_ + "/" + request.token + "/status", "S4RX1 " + std::to_string(now) + " " +
          std::to_string(slot->current->revision) + " " + std::to_string(slot->current->rendered.load()) + " " + std::to_string(slot->current->silent.load()));
        display::publish(root_ + "/" + request.token + "/timing", "{\"format\":1,\"time_us\":" + std::to_string(now) +
          ",\"daemon_pid\":" + std::to_string(getpid()) + ",\"source\":" + jsonString(request.id) + ",\"revision\":" + std::to_string(request.revision) +
          ",\"latency_ms\":" + std::to_string(latencyMs_) + ",\"packet_timing\":" + slot->current->receiver.timing.json(true) + "}");
        slot->reclaim();
      } catch (const std::exception& e) {
        // A broken per-instance ring or acknowledgement must not destroy
        // other receivers, sends or the JACK attachment. Retry next update.
        if (error.empty()) error = e.what();
      }
    }
    // Reclaim only our bounded ephemeral IPC files after the owning plugin
    // process is gone or its control worker has explicitly closed its lease.
    for (const auto& item : std::filesystem::directory_iterator(root_)) {
      const auto token = item.path().filename().string(); if (!control::tokenValid(token)) continue;
      bool busy = false;
      for (const auto& slot : slots_) {
        if (slot.current && slot.current->token == token) busy = true;
        for (const auto& retired : slot.retired) if (retired->token == token) busy = true;
      }
      if (busy) continue;
      struct stat st{};
      if (lstat(item.path().c_str(), &st) || !S_ISDIR(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 077) || std::time(nullptr) - st.st_mtime < 10) continue;
      const auto alive = control::read(item.path().string() + "/alive", 32);
      long pid = 0; std::istringstream input(alive); input >> pid;
      if (pid > 0 && pid <= std::numeric_limits<pid_t>::max() && (kill(pid_t(pid), 0) == 0 || errno != ESRCH)) continue;
      for (const auto* name : {"request", "applied", "audio", "alive", "status", "timing"}) unlink((item.path().string() + "/" + name).c_str());
      rmdir(item.path().c_str());
    }
  }
  template<class State, class Clock = timing::NoClock> void process(size_t n, const State& state, int64_t time, double quantum, int64_t latency, Clock clock = {}) noexcept {
    float left[bus::maxFrames], right[bus::maxFrames];
    for (auto& slot : slots_) {
      Stream* stream;
      do { stream = slot.published.load(); slot.hazard.store(stream); } while (stream != slot.published.load());
      if (stream) {
        if (!stream->initialized) { stream->writer->restart(rate_); stream->initialized = true; }
        const auto depth = stream->receiver.queue.size();
        stream->queueDepth.store(depth); stream->queuePeak.store(std::max(stream->queuePeak.load(), uint64_t(depth)));
        stream->receiver.render(left, right, n, state, time, rate_, quantum, stream->latencyMs ? int64_t(stream->latencyMs) * 1000 : latency, clock);
        stream->writer->write(left, right, n, bus::now()); stream->ready.store(true);
        stream->rendered.store(stream->receiver.renderedFrames); stream->silent.store(stream->receiver.silentFrames);
      }
      slot.hazard.store(nullptr);
    }
  }
  template<class State, class Clock = timing::NoClock> void processTracks(size_t n, const State& state, int64_t time,
      double quantum, const std::array<std::array<float*, 2>, 4>& outputs, Clock clock = {}) noexcept {
    float scratch[2][bus::maxFrames];
    const auto mask = bridgeTracks_.load();
    for (size_t i = 0; i < tracks_.size(); ++i) {
      auto& slot = tracks_[i]; Stream* stream;
      do { stream = slot.published.load(); slot.hazard.store(stream); } while (stream != slot.published.load());
      if (stream) {
        auto* left = outputs[i][0] ? outputs[i][0] : scratch[0];
        auto* right = outputs[i][1] ? outputs[i][1] : scratch[1];
        stream->receiver.render(left, right, n, state, time, rate_, quantum, int64_t(latencyMs_) * 1000, clock);
        if (mask & (1u << i)) { std::fill_n(left, n, 0.f); std::fill_n(right, n, 0.f); }
      }
      slot.hazard.store(nullptr);
    }
  }
  unsigned overriddenTracks() const { return bridgeTracks_.load(); }
  size_t count() const { return std::count_if(slots_.begin(), slots_.end(), [](const Slot& s) { return bool(s.current); }); }
  std::string status() const {
    std::string result = "["; bool first = true;
    for (const auto& slot : slots_) if (slot.current) {
      const auto& stream = *slot.current; if (!first) result += ','; first = false;
      result += "{\"source\":" + jsonString(stream.id) + ",\"subscribed\":" + (stream.source ? "true" : "false") +
        ",\"latency_ms\":" + std::to_string(stream.latencyMs) +
        ",\"rendered_frames\":" + std::to_string(stream.rendered.load()) + ",\"silent_frames\":" + std::to_string(stream.silent.load()) +
        ",\"packets\":" + std::to_string(stream.packets.load()) + ",\"queue_overflow\":" + std::to_string(stream.overflow.load()) +
        ",\"queue_packets\":" + std::to_string(stream.queueDepth.load()) + ",\"queue_peak_packets\":" + std::to_string(stream.queuePeak.load()) +
        ",\"packet_timing\":" + stream.receiver.timing.json() + "}";
    }
    return result + ']';
  }
};
}
