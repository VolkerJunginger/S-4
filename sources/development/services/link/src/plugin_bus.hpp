// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <stdexcept>
#include <string>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace s4link::bus {
inline constexpr const char* path = "/tmp/esc-s4-link-receiver-v1";
inline constexpr uint64_t magic = 0x4553434c4e4b5258ULL;
inline constexpr size_t capacity = 65536, maxFrames = 4096;
static_assert(__atomic_always_lock_free(sizeof(uint64_t), nullptr), "64-bit IPC atomics required");
static_assert(sizeof(float) == 4, "IPC ABI requires float32");
// Native-endian, same-machine ABI v1. All concurrently accessed words use GCC/
// Clang atomic builtins; no process-private pointers, locks or stdlib objects.
struct alignas(64) Shared {
  uint64_t signature, version, generation, generationStart, rate, active;
  uint64_t heartbeat, published, reserved;
  alignas(64) uint64_t samples[capacity]; // two float32 samples per atomic word
};
inline uint64_t load(const uint64_t& word) noexcept { return __atomic_load_n(&word, __ATOMIC_ACQUIRE); }
inline void store(uint64_t& word, uint64_t value) noexcept { __atomic_store_n(&word, value, __ATOMIC_RELEASE); }
inline uint64_t now() noexcept {
  return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
    std::chrono::steady_clock::now().time_since_epoch()).count());
}
class Mapping {
  int fd_ = -1;
  Shared* shared_ = nullptr;
public:
  Mapping(const std::string& name, bool writer) {
    fd_ = open(name.c_str(), (writer ? O_RDWR | O_CREAT : O_RDONLY) | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0600);
    if (fd_ < 0) throw std::runtime_error("Receiver bus is not available");
    try {
      struct stat info{};
      if (fstat(fd_, &info) || !S_ISREG(info.st_mode) || info.st_uid != geteuid() || (info.st_mode & 077) || info.st_nlink != 1)
        throw std::runtime_error("Unsafe receiver bus owner/type");
      if (writer && flock(fd_, LOCK_EX | LOCK_NB)) throw std::runtime_error("Receiver bus already has a writer");
      const bool fresh = writer && info.st_size == 0;
      if (fresh && (fchmod(fd_, 0600) || ftruncate(fd_, sizeof(Shared)))) throw std::runtime_error("Cannot size receiver bus");
      if (!fresh && info.st_size != off_t(sizeof(Shared))) throw std::runtime_error("Receiver bus size differs");
      void* memory = mmap(nullptr, sizeof(Shared), writer ? PROT_READ | PROT_WRITE : PROT_READ, MAP_SHARED, fd_, 0);
      if (memory == MAP_FAILED) throw std::runtime_error("Cannot map receiver bus");
      shared_ = static_cast<Shared*>(memory);
      if (fresh) { store(shared_->version, 1); store(shared_->signature, magic); }
      if (load(shared_->signature) != magic || load(shared_->version) != 1)
        throw std::runtime_error("Receiver bus ABI differs");
    } catch (...) {
      if (shared_) munmap(shared_, sizeof(Shared));
      close(fd_); fd_ = -1; shared_ = nullptr; throw;
    }
  }
  ~Mapping() { if (shared_) munmap(shared_, sizeof(Shared)); if (fd_ >= 0) close(fd_); }
  Mapping(const Mapping&) = delete;
  Mapping& operator=(const Mapping&) = delete;
  Shared* get() const noexcept { return shared_; }
};
class Writer {
  Mapping mapping_;
  Shared& shared_;
public:
  Writer(uint32_t rate, const std::string& name = path) : mapping_(name, true), shared_(*mapping_.get()) {
    restart(rate);
  }
  void restart(uint32_t rate) noexcept {
    store(shared_.active, 0);
    store(shared_.generationStart, load(shared_.published));
    store(shared_.rate, rate);
    store(shared_.generation, load(shared_.generation) + 1);
  }
  ~Writer() { store(shared_.active, 0); }
  void write(const float* left, const float* right, size_t frames, uint64_t time) noexcept {
    if (!left || !right || !frames || frames > maxFrames) return;
    const uint64_t begin = load(shared_.published), end = begin + frames;
    __atomic_store_n(&shared_.reserved, end, __ATOMIC_SEQ_CST);
    // Publish the reservation before any old slots can be overwritten.
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    for (size_t i = 0; i < frames; ++i) {
      float pair[2] = {std::isfinite(left[i]) ? left[i] : 0.f, std::isfinite(right[i]) ? right[i] : 0.f};
      uint64_t bits; std::memcpy(&bits, pair, sizeof(bits));
      __atomic_store_n(&shared_.samples[(begin + i) % capacity], bits, __ATOMIC_RELAXED);
    }
    store(shared_.published, end); store(shared_.heartbeat, time); store(shared_.active, 1);
  }
  uint64_t frames() const noexcept { return load(shared_.published) - load(shared_.generationStart); }
};
class Reader {
  uint64_t generation_ = 0, cursor_ = 0;
  bool primed_ = false;
  float gain_ = 0.f, held_[2]{};
  std::array<float, maxFrames * 2> scratch_{};
public:
  uint64_t underruns = 0, resyncs = 0;
  void render(const Shared* shared, float* left, float* right, size_t frames,
              uint32_t rate, uint64_t time) noexcept {
    if (!frames || frames > maxFrames) { if (left) std::fill_n(left, frames, 0.f); if (right) std::fill_n(right, frames, 0.f); return; }
    bool valid = shared && load(shared->active) && load(shared->rate) == rate;
    uint64_t generation = 0, published = 0;
    if (valid) {
      const auto heartbeat = load(shared->heartbeat);
      valid = heartbeat > time ? heartbeat - time <= 10000 : time - heartbeat < 250000;
      generation = load(shared->generation); published = load(shared->published);
      const auto start = load(shared->generationStart);
      const uint64_t buffer = std::max<size_t>(512, frames * 2);
      if (generation_ != generation) { generation_ = generation; primed_ = false; }
      if (!primed_ && published >= start && published - start >= buffer) {
        cursor_ = published - buffer; primed_ = true;
      }
      if (published < start) { primed_ = false; valid = false; }
      if (valid && primed_ && (published < cursor_ || published - cursor_ > buffer + frames * 4)) {
        cursor_ = published - std::min(published - start, buffer); ++resyncs;
      }
      valid = valid && primed_ && published >= cursor_ && published - cursor_ >= frames;
      if (valid) {
        for (size_t i = 0; i < frames; ++i) {
          const uint64_t bits = __atomic_load_n(&shared->samples[(cursor_ + i) % capacity], __ATOMIC_RELAXED);
          std::memcpy(scratch_.data() + i * 2, &bits, sizeof(bits));
        }
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        const auto reserved = __atomic_load_n(&shared->reserved, __ATOMIC_SEQ_CST);
        valid = load(shared->generation) == generation && load(shared->active)
          && reserved >= cursor_ && reserved - cursor_ <= capacity;
        if (valid) cursor_ += frames;
      }
    }
    if (!valid) { primed_ = false; ++underruns; }
    const float step = 1.f / std::max(1.f, float(rate) * .002f);
    for (size_t i = 0; i < frames; ++i) {
      gain_ = std::clamp(gain_ + (valid ? step : -step), 0.f, 1.f);
      if (valid) { held_[0] = scratch_[i * 2]; held_[1] = scratch_[i * 2 + 1]; }
      if (left) left[i] = held_[0] * gain_;
      if (right) right[i] = held_[1] * gain_;
    }
  }
};
} // namespace s4link::bus
