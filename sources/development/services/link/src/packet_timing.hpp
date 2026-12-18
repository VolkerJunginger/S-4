// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <limits>
#include <sstream>
#include <string>

namespace s4link::timing {
static_assert(std::atomic<uint64_t>::is_always_lock_free);
static_assert(std::atomic<int64_t>::is_always_lock_free);
// Single writer (audio/consumer thread), concurrent read-only status thread.
// Fixed 1 ms buckets [-128,512) ms plus overflow buckets. Percentiles are
// conservative bucket upper bounds, not exact network transit measurements.
class Histogram {
  static constexpr int64_t lower = -128000, step = 1000;
  static constexpr size_t bins = 642;
  std::array<std::atomic<uint64_t>, bins> values_{};
  std::atomic<int64_t> min_{INT64_MAX}, max_{INT64_MIN};
public:
  void add(int64_t value) noexcept {
    const size_t index = value < lower ? 0 : value >= 512000 ? bins - 1 : size_t((value - lower) / step) + 1;
    min_.store(std::min(min_.load(std::memory_order_relaxed), value), std::memory_order_relaxed);
    max_.store(std::max(max_.load(std::memory_order_relaxed), value), std::memory_order_relaxed);
    values_[index].fetch_add(1, std::memory_order_release);
  }
  std::string json(bool detailed = false) const {
    std::array<uint64_t, bins> counts{}; uint64_t count = 0;
    for (size_t i = 0; i < bins; ++i) { counts[i] = values_[i].load(std::memory_order_acquire); count += counts[i]; }
    if (!count) return "{\"samples\":0}";
    const auto maximum = max_.load(std::memory_order_relaxed);
    auto percentile = [&](uint64_t percent) {
      const auto target = count / 100 * percent + (count % 100 * percent + 99) / 100;
      uint64_t sum = 0;
      for (size_t i = 0; i < bins; ++i) if ((sum += counts[i]) >= target)
        return i == bins - 1 ? maximum : lower + int64_t(i) * step;
      return maximum;
    };
    std::ostringstream s;
    s << "{\"samples\":" << count << ",\"min_us\":" << min_.load(std::memory_order_relaxed)
      << ",\"p50_upper_us\":" << percentile(50) << ",\"p95_upper_us\":" << percentile(95)
      << ",\"p99_upper_us\":" << percentile(99) << ",\"max_us\":" << maximum
      << ",\"below_range\":" << counts.front() << ",\"above_range\":" << counts.back();
    if (detailed) {
      s << ",\"lower_us\":" << lower << ",\"step_us\":" << step << ",\"counts\":[";
      for (size_t i = 0; i < bins; ++i) { if (i) s << ','; s << counts[i]; }
      s << ']';
    }
    s << '}';
    return s.str();
  }
};
struct NoClock { int64_t operator()() const noexcept { return 0; } };
class Packets {
  Histogram begin_, end_, residence_;
  std::atomic<uint64_t> partialLate_{0}, fullyLate_{0}, valid_{0}, invalid_{0};
public:
  uint64_t count() const noexcept { return valid_.load(); }
  void observe(int64_t arrival, int64_t begin, int64_t end, int64_t inspected, int64_t delay) noexcept {
    // Differences stay bounded even for corrupt/test timestamps. Packets more
    // than a minute outside the mapping are rejected, not silently clamped.
    if (arrival <= 0 || inspected < arrival || begin <= 0 || end <= begin ||
        arrival - begin < -60000000 || arrival - begin > 60000000 || end - begin > 60000000) {
      invalid_.fetch_add(1, std::memory_order_relaxed); return;
    }
    const auto beginAge = arrival - begin, endAge = arrival - end;
    begin_.add(beginAge); end_.add(endAge); residence_.add(inspected - arrival);
    if (beginAge > delay) partialLate_.fetch_add(1, std::memory_order_relaxed);
    if (endAge >= delay) fullyLate_.fetch_add(1, std::memory_order_relaxed);
    valid_.fetch_add(1, std::memory_order_relaxed);
  }
  std::string json(bool detailed = false) const {
    return "{\"valid_packets\":" + std::to_string(valid_.load()) + ",\"invalid_mapping\":" + std::to_string(invalid_.load()) +
      ",\"late_at_begin\":" + std::to_string(partialLate_.load()) + ",\"late_for_entire_packet\":" + std::to_string(fullyLate_.load()) +
      ",\"arrival_age_begin\":" + begin_.json(detailed) + ",\"arrival_age_end\":" + end_.json(detailed) +
      ",\"queue_residence_until_front\":" + residence_.json(detailed) + '}';
  }
};
} // namespace s4link::timing
