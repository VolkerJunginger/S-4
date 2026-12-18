// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <cstddef>

namespace s4link::network {
// USB means carrier + a usable IPv4 address, not just an inserted cable.
// If no Link peer survives on USB, reopen other interfaces after a grace
// period, then retry USB later. Changing gateways never recreates Link.
class Policy {
  bool usb_ = false;
  int64_t lastPeer_ = 0, retryAt_ = 0;
public:
  bool update(bool usbReady, std::size_t peers, int64_t now) {
    if (!usbReady) { usb_ = false; retryAt_ = 0; lastPeer_ = now; return false; }
    if (!usb_) {
      if (now < retryAt_) return false;
      usb_ = true; lastPeer_ = now;
    }
    if (peers) lastPeer_ = now;
    if (now - lastPeer_ >= 20000000) { usb_ = false; retryAt_ = now + 30000000; }
    return usb_;
  }
};
}
