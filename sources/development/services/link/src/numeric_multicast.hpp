// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <ableton/discovery/AsioTypes.hpp>

namespace s4link {
// Link already has the numeric interface index. Constructing ff12::8080%N as
// text sends N through Asio's if_nametoindex before its numeric fallback. On
// Linux an unknown interface name can invoke module autoload synchronously.
inline ableton::discovery::UdpEndpoint numericMulticastEndpointV6(uint64_t scope) {
  ableton::discovery::IpAddressV6::bytes_type bytes{};
  bytes[0] = 0xff; bytes[1] = 0x12; bytes[14] = 0x80; bytes[15] = 0x80;
  ableton::discovery::IpAddressV6 address{bytes};
  address.scope_id(static_cast<decltype(address.scope_id())>(scope));
  return {address, 20808};
}
}

#ifdef __linux__
// Import the pinned header once, preserving its interface types and all other
// behavior. Only rename the original inline endpoint helper in this import;
// later SDK headers see the direct numeric implementation below. No SDK cache
// edits, version migration or global Asio/address-parser interposition.
#define multicastEndpointV6 s4OriginalTextMulticastEndpointV6
#include <ableton/discovery/IpInterface.hpp>
#undef multicastEndpointV6
namespace ableton::discovery {
inline UdpEndpoint multicastEndpointV6(uint64_t scope) {
  return s4link::numericMulticastEndpointV6(scope);
}
}
#endif
