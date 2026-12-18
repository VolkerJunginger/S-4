// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Use the pinned SDK's explicit LINK_API_CONTROLLER customization guard.
// SDK files and platform clock/thread settings remain unchanged.
#define LINK_AUDIO YES
#include "numeric_multicast.hpp"
#include <ableton/platforms/Config.hpp>
#include <ableton/link_audio/Buffer.hpp>
#include <ableton/link_audio/Id.hpp>
#include <ableton/link_audio/SessionController.hpp>
#include <ableton/link_audio/Sink.hpp>
#include "network_policy.hpp"
#include <atomic>
#include <chrono>
#include <algorithm>
#include <string>
#include <vector>

namespace s4link::network {
inline std::atomic<size_t> peers{0};
// Set before Link creates its network thread, from a sysfs-verified manager.
inline std::string hostInterface;
inline bool allInterfaces=false;
inline std::atomic<bool> usbSelected{false};
struct Scanner {
  ableton::platforms::posix::ScanIpIfAddrs standard;
  Policy policy;
  std::vector<ableton::discovery::IpAddress> operator()() {
    auto all = standard();
    if(allInterfaces) { usbSelected.store(false);return all; }
    std::vector<ableton::discovery::IpAddress> usb;
    bool ipv4Ready = false;
#ifdef __linux__
    // S-4 OS 2.2.0's ECM gadget is usb0. Do not guess by private IP ranges,
    // rewrite routes, disable Wi-Fi or touch the Mac's interfaces.
    ableton::platforms::posix::detail::GetIfAddrs interfaces;
    interfaces.withIfAddrs([&](const struct ifaddrs& head) {
      for (auto* item = &head; item; item = item->ifa_next) {
        if (!item->ifa_addr || !item->ifa_name || (std::string(item->ifa_name) != "usb0" && std::string(item->ifa_name) != hostInterface) ||
            !(item->ifa_flags & IFF_UP) || !(item->ifa_flags & IFF_RUNNING)) continue;
        if (item->ifa_addr->sa_family == AF_INET) {
          const auto* address = reinterpret_cast<const sockaddr_in*>(item->ifa_addr);
          ableton::discovery::IpAddress ip = ableton::discovery::makeAddressFromBytes<ableton::discovery::IpAddressV4>(reinterpret_cast<const char*>(&address->sin_addr));
          if (!ip.is_unspecified() && !ip.is_loopback() && std::find(all.begin(), all.end(), ip) != all.end()) { usb.push_back(ip); ipv4Ready = true; }
        } else if (item->ifa_addr->sa_family == AF_INET6) {
          const auto* address = reinterpret_cast<const sockaddr_in6*>(item->ifa_addr);
          ableton::discovery::IpAddress ip = ableton::discovery::makeAddressFromBytes<ableton::discovery::IpAddressV6>(reinterpret_cast<const char*>(&address->sin6_addr), address->sin6_scope_id);
          if (std::find(all.begin(), all.end(), ip) != all.end()) usb.push_back(ip);
        }
      }
    });
#endif
    const auto now = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    const bool preferred = policy.update(ipv4Ready && !usb.empty(), peers.load(), now);
    usbSelected.store(preferred);
    return preferred ? usb : all;
  }
};
#if defined(LINK_PLATFORM_LINUX)
using IoContext = ableton::platforms::asio::Context<Scanner, ableton::util::NullLog, ableton::platforms::linux_::ThreadFactory>;
#else
using IoContext = ableton::platforms::asio::Context<Scanner, ableton::util::NullLog, ableton::platforms::darwin::ThreadFactory>;
#endif
}
namespace ableton {
namespace link {
template<class Clock> using ApiController = link_audio::SessionController<PeerCountCallback, TempoCallback,
  StartStopStateCallback, Clock, platform::Random, s4link::network::IoContext>;
}
using ChannelId = link_audio::Id;
using PeerId = link_audio::Id;
using SessionId = link_audio::Id;
}
#define LINK_API_CONTROLLER YES
#include <ableton/LinkAudio.hpp>
