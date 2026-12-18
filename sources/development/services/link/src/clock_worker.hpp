// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core.hpp"
#include <condition_variable>
#include <exception>
#include <mutex>
#include <thread>
#ifdef __linux__
#include <pthread.h>
#include <sched.h>
#include <sys/prctl.h>
#endif

namespace s4link {
// Dedicated soft-deadline sender. No logging, filesystem, channel discovery or
// JACK graph work here. This is NOT a hard realtime or timestamped factory input.
// Link uses MONOTONIC_RAW on Linux, so never interpret its epoch as steady_clock.
template<class Link, class Send> class ClockWorker {
  Link& link_;
  Send send_;
  bool follow_;
  bool emitClock_;
  bool stopOwnedOnExit_;
  std::atomic<uint64_t>* factoryTransport_;
  std::atomic<uint64_t>* transportRevision_;
  double quantum_;
  int64_t offset_;
  std::atomic<bool> stop_{false}, failed_{false};
  std::exception_ptr error_;
  std::mutex mutex_;
  std::condition_variable wake_;
  std::thread thread_;

  void run() noexcept {
    Clock clock;
    Transport transport;
    bool ownedPlayback = false;
    std::optional<bool> lastFactoryPlaying;
    std::optional<int64_t> lastTransportTime;
    bool lastTransportPlaying=false;
#ifdef __linux__
    // Lowest FIFO priority: below JACK/audio workers. Apply to this bounded,
    // sleeping sender only, never the app/discovery or audio threads.
    sched_param parameters{}; parameters.sched_priority = 1;
    const auto error = pthread_setschedparam(pthread_self(), SCHED_FIFO, &parameters);
    realtime.store(error == 0, std::memory_order_relaxed);
    realtimeError.store(error, std::memory_order_relaxed);
    // Avoid intentional timer coalescing for this thread. Failure is visible;
    // lack of CAP_SYS_NICE does not stop Link Audio or discovery.
    if (prctl(PR_SET_TIMERSLACK, 1UL, 0UL, 0UL, 0UL) == 0)
      timerSlackNs.store(prctl(PR_GET_TIMERSLACK, 0UL, 0UL, 0UL, 0UL), std::memory_order_relaxed);
#endif
    try {
      while (!stop_.load(std::memory_order_relaxed)) {
        const auto anchor = std::chrono::steady_clock::now();
        const auto revision=transportRevision_?transportRevision_->load():0;
        const auto state = link_.captureAppSessionState();
        const auto now = link_.clock().micros().count();
        const auto token=factoryTransport_?factoryTransport_->load():0;
        const bool coherent=!(revision&1) && (!transportRevision_ || revision==transportRevision_->load());
        bool adopted=false;
        if(follow_ && coherent && factoryTransport_) {
          const auto stamp=token>>1;
          const auto host=uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
          if(token && host>=stamp && host-stamp<=500000) {
            const bool actual=bool(token&1);
            if(actual==state.isPlaying()) {
              transport.adopt(state);adopted=true;
              if(!actual)ownedPlayback=false;
            } else if((lastFactoryPlaying && *lastFactoryPlaying!=actual) ||
                      (lastTransportTime && (lastTransportPlaying!=state.isPlaying() || std::abs(*lastTransportTime-state.timeForIsPlaying().count())>20000))) {
              transport.observeFactory(actual);
            }
            lastFactoryPlaying=actual;
          } else lastFactoryPlaying.reset();
        }
        if (follow_ && coherent && !adopted) if (auto b = transport.update(state, now, quantum_, offset_)) {
          send_(b);
          if(b==0xFA)++transportStarts;else if(b==0xFC)++transportStops;
          ownedPlayback = b == 0xFA; // only a successful Start owns playback
        }
        if(coherent) { lastTransportTime=state.timeForIsPlaying().count();lastTransportPlaying=state.isPlaying(); }
        if (auto due = emitClock_ ? clock.tick(state, now, quantum_, offset_) : std::nullopt) {
          send_(0xF8);
          ++sent;
          const auto late = uint64_t(std::max<int64_t>(0, link_.clock().micros().count() - *due));
          if (late > 2000) ++lateTicks;
          if (late > maxLateUs.load(std::memory_order_relaxed)) maxLateUs.store(late, std::memory_order_relaxed);
        }
        auto due = emitClock_ ? clock.deadline(state, now, quantum_, offset_) : std::nullopt;
        missed.store(clock.missed, std::memory_order_relaxed);
        // Re-evaluate the live Link mapping at least every millisecond, but
        // shorten the final wait to the tick deadline. Never sleep tick-to-tick
        // using a rounded interval, which accumulates drift.
        const auto wait = due ? std::clamp<int64_t>(*due - now, 1, 1000) : 1000;
        std::unique_lock<std::mutex> lock(mutex_);
        // Always yield, even if capturing Link state overran the refresh budget.
        // This is essential when the sender has FIFO priority.
        const auto until = std::max(anchor + std::chrono::microseconds(wait),
          std::chrono::steady_clock::now() + std::chrono::microseconds(20));
        wake_.wait_until(lock, until,
                         [&] { return stop_.load(std::memory_order_relaxed); });
      }
    } catch (...) { error_ = std::current_exception(); }
    if (ownedPlayback && stopOwnedOnExit_) {
      try { send_(0xFC); } catch (...) { if (!error_) error_ = std::current_exception(); }
    }
    if (error_) failed_.store(true, std::memory_order_release);
  }
public:
  std::atomic<uint64_t> missed{0}, sent{0}, maxLateUs{0}, lateTicks{0}, transportStarts{0}, transportStops{0};
  std::atomic<bool> realtime{false};
  std::atomic<int> realtimeError{0};
  std::atomic<long> timerSlackNs{-1};
  ClockWorker(bool enabled, Link& link, Send send, bool follow, double quantum, int64_t offset, bool emitClock = true, std::atomic<uint64_t>* factoryTransport = nullptr, bool stopOwnedOnExit = true, std::atomic<uint64_t>* transportRevision = nullptr)
    : link_(link), send_(send), follow_(follow), emitClock_(emitClock), stopOwnedOnExit_(stopOwnedOnExit), factoryTransport_(factoryTransport), transportRevision_(transportRevision), quantum_(quantum), offset_(offset) {
    if (enabled) thread_ = std::thread([this] { run(); });
  }
  ClockWorker(const ClockWorker&) = delete;
  ClockWorker& operator=(const ClockWorker&) = delete;
  ~ClockWorker() { stop(); }
  void stop() {
    { std::lock_guard<std::mutex> lock(mutex_); stop_.store(true, std::memory_order_relaxed); }
    wake_.notify_one();
    if (thread_.joinable()) thread_.join();
  }
  void check() const {
    if (failed_.load(std::memory_order_acquire)) std::rethrow_exception(error_);
  }
};
} // namespace s4link
