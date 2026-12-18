// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <exception>
#include <memory>
#include <string>

namespace s4link {
// App-thread resource recovery. Never called by JACK or the clock sender.
// A local attachment failure must not tear down the Link network participant.
template<class T> class Attachment {
  std::unique_ptr<T> value_;
  int64_t retryAt_ = 0;
public:
  std::string error;
  uint64_t attempts = 0;
  T* get() const { return value_.get(); }
  void reset() { value_.reset(); }
  template<class Create, class Check> void update(int64_t now, Create create, Check check) {
    if (value_) {
      try { check(*value_); }
      catch (const std::exception& e) {
        error = e.what(); value_.reset(); retryAt_ = now + 1000000;
      }
    }
    if (!value_ && now >= retryAt_) {
      ++attempts;
      try { value_ = create(); error.clear(); }
      catch (const std::exception& e) { error = e.what(); retryAt_ = now + 1000000; }
    }
  }
};
} // namespace s4link
