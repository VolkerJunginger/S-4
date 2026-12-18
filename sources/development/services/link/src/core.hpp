// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <chrono>
#include <cstdint>
#include <limits>
#include <optional>
#include "packet_timing.hpp"

namespace s4link {
inline int16_t pcm(float x) noexcept {
  if (!std::isfinite(x)) return 0;
  return static_cast<int16_t>(std::lround(std::clamp(double(x), -1.0, 1.0) * (x < 0 ? 32768.0 : 32767.0)));
}

// Exactly one producer and one consumer. A full queue drops the NEW packet;
// the producer never overwrites a packet being read by the audio callback.
template<class T, size_t N> class Queue {
  static_assert(N > 1);
  static_assert(std::atomic<size_t>::is_always_lock_free);
  std::array<T, N> data_{};
  alignas(64) std::atomic<size_t> read_{0};
  alignas(64) std::atomic<size_t> write_{0};
public:
  T* reserve() noexcept {
    auto w = write_.load(std::memory_order_relaxed);
    if ((w + 1) % N == read_.load(std::memory_order_acquire)) return nullptr;
    return &data_[w];
  }
  void commit() noexcept { write_.store((write_.load(std::memory_order_relaxed) + 1) % N, std::memory_order_release); }
  const T* front() const noexcept {
    auto r = read_.load(std::memory_order_relaxed);
    return r == write_.load(std::memory_order_acquire) ? nullptr : &data_[r];
  }
  size_t size() const noexcept {
    const auto w = write_.load(std::memory_order_acquire), r = read_.load(std::memory_order_acquire);
    return (w + N - r) % N;
  }
  void pop() noexcept { read_.store((read_.load(std::memory_order_relaxed) + 1) % N, std::memory_order_release); }
};

// Deadline selection is recalculated from Link's CURRENT mapping each iteration.
// A stalled sender emits no catch-up burst, and peer loss does not stop the clock.
class Clock {
  std::optional<int64_t> next_;
public:
  uint64_t missed = 0;
  template<class State> std::optional<int64_t> deadline(const State& s, int64_t now,
      double quantum, int64_t offset) {
    const double position = s.beatAtTime(std::chrono::microseconds(now - offset), quantum) * 24.;
    if (!std::isfinite(position) || std::abs(position) > 1e15) { next_.reset(); return {}; }
    auto current = static_cast<int64_t>(std::floor(position + 1e-8));
    if (!next_) next_ = static_cast<int64_t>(std::ceil(position - 1e-8));
    if (current < *next_ - 24) next_ = current + 1; // session discontinuity
    if (current > *next_) { missed += uint64_t(current - *next_); next_ = current; }
    return s.timeAtBeat(double(*next_) / 24., quantum).count() + offset;
  }
  template<class State> std::optional<int64_t> tick(const State& s, int64_t now,
      double quantum, int64_t offset) {
    auto due = deadline(s, now, quantum, offset);
    if (!due || now < *due) return {};
    ++*next_;
    // A fixed 2 ms cutoff discarded ordinary scheduler delays on the S-4,
    // turning a stable 48 Hz input into missing/doubled MIDI-clock intervals.
    // Preserve a due pulse while it is still within half its current period.
    // Older pulses remain discarded: never catch up with a cluster of clocks.
    const auto following = s.timeAtBeat(double(*next_) / 24., quantum).count() + offset;
    if (now - *due > std::max<int64_t>(1, (following - *due) / 2)) { ++missed; return {}; }
    return due;
  }
};

class Transport {
  bool requested_ = false, running_ = false;
  std::optional<double> launch_;
  int64_t requestTime_ = std::numeric_limits<int64_t>::min();
public:
  void observeFactory(bool playing) { running_=playing; }
  template<class State> void adopt(const State& s) {
    requested_=running_=s.isPlaying();requestTime_=s.timeForIsPlaying().count();launch_.reset();
  }
  template<class State> uint8_t update(const State& s, int64_t now, double quantum, int64_t offset) {
    const auto requestTime = s.timeForIsPlaying().count();
    if (requested_ != s.isPlaying() || requestTime_ != requestTime) {
      requested_ = s.isPlaying(); requestTime_ = requestTime;
      if (requested_) {
        const auto beat = s.beatAtTime(std::chrono::microseconds(requestTime), quantum);
        launch_ = std::ceil((beat - 1e-8) / quantum) * quantum;
        // A late join starts on a future grid boundary, not mid-bar.
        const auto current = s.beatAtTime(std::chrono::microseconds(now - offset), quantum);
        if (*launch_ < current - 0.01) launch_ = std::ceil((current - 1e-8) / quantum) * quantum;
      } else launch_.reset();
    }
    if (!requested_ && running_ && now >= requestTime + offset) { running_ = false; return 0xFC; }
    if (requested_ && !running_ && launch_ &&
        now >= s.timeAtBeat(*launch_, quantum).count() + offset) {
      const auto late = now - s.timeAtBeat(*launch_, quantum).count() - offset;
      const auto period = s.timeAtBeat(*launch_ + 1. / 24., quantum).count() - s.timeAtBeat(*launch_, quantum).count();
      if (late > std::max<int64_t>(1, period / 2)) { *launch_ += quantum; return 0; }
      running_ = true; launch_.reset(); return 0xFA;
    }
    return 0;
  }
  bool running() const noexcept { return running_; }
};

// Timestamp based resampling: each output frame queries the Link timeline, so
// different sample clocks and sample rates do not cause FIFO drift. Linear
// interpolation deliberately repitches on tempo changes; no time stretching.
template<class Info> struct Packet {
  static constexpr size_t maxFrames = 1024;
  Info info{};
  int64_t arrivalTimeUs = 0;
  uint64_t timingSerial = 0;
  std::array<int16_t, maxFrames * 2> samples{};
};
template<class Info> class Receiver {
public:
  Queue<Packet<Info>, 1024> queue;
  uint64_t dropped = 0, silentFrames = 0;
  uint64_t sessionDropped = 0, expiredDropped = 0, malformedDropped = 0, renderedFrames = 0, futureFrames = 0;
  int64_t lastPacketOffsetUs = 0;
  bool packetTimeValid = false;
  timing::Packets timing;
private:
  float held_[2]{};
  float gain_ = 0;
  uint64_t lastTimingSerial_ = 0;
public:
  template<class State, class Clock = timing::NoClock> void render(float* l, float* r, size_t n, const State& state,
      int64_t outputTime, double sampleRate, double quantum, int64_t latency, Clock clock = {}) noexcept {
    for (size_t i = 0; i < n; ++i) {
      auto time = outputTime + static_cast<int64_t>(double(i) * 1e6 / sampleRate) - latency;
      auto beat = state.beatAtTime(std::chrono::microseconds(time), quantum);
      float values[2]{}; bool found = false;
      // Queue length bounds work even after a discontinuity or session change.
      for (size_t k = 0; k < 1024; ++k) {
        auto p = queue.front(); if (!p) break;
        auto begin = p->info.beginBeats(state, quantum), end = p->info.endBeats(state, quantum);
        if (!begin || !end) {
          packetTimeValid = false; queue.pop(); ++dropped; ++sessionDropped; continue;
        }
        if (!std::isfinite(*begin) || !std::isfinite(*end) || *end <= *begin) {
          packetTimeValid = false; queue.pop(); ++dropped; ++malformedDropped; continue;
        }
        if (p->timingSerial && p->timingSerial != lastTimingSerial_) {
          lastTimingSerial_ = p->timingSerial;
          const auto inspected = clock();
          if (inspected) timing.observe(p->arrivalTimeUs, state.timeAtBeat(*begin, quantum).count(),
            state.timeAtBeat(*end, quantum).count(), inspected, latency);
        }
        if (i == 0) {
          lastPacketOffsetUs = state.timeAtBeat(*begin, quantum).count() - time;
          packetTimeValid = true;
        }
        if (beat >= *end) {
          ++expiredDropped;
          queue.pop(); ++dropped; continue;
        }
        if (beat < *begin) { ++futureFrames; break; }
        auto position = std::clamp((beat - *begin) / (*end - *begin) * p->info.numFrames,
                                   0., double(p->info.numFrames - 1));
        auto a = size_t(position), b = std::min(a + 1, p->info.numFrames - 1);
        auto fraction = float(position - a);
        for (size_t c = 0; c < 2; ++c) {
          auto channel = p->info.numChannels == 1 ? 0 : c;
          float va = p->samples[a * p->info.numChannels + channel] / 32768.f;
          float vb = p->samples[b * p->info.numChannels + channel] / 32768.f;
          values[c] = va + (vb - va) * fraction;
        }
        found = true; break;
      }
      if (!found) ++silentFrames; else ++renderedFrames;
      // Fade only at loss/recovery; never slew-limit the waveform itself.
      const auto step = float(1. / (sampleRate * .001));
      gain_ = std::clamp(gain_ + (found ? step : -step), 0.f, 1.f);
      if (found) { held_[0] = values[0]; held_[1] = values[1]; }
      l[i] = held_[0] * gain_; r[i] = held_[1] * gain_;
    }
  }
};
} // namespace s4link
