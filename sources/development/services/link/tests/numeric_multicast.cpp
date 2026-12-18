// SPDX-License-Identifier: GPL-2.0-or-later
#include "../src/numeric_multicast.hpp"
#include <cassert>
#include <iostream>
#ifdef __linux__
static unsigned numericScopeLookups = 0;
// Test-process-only interposition: count the actual pinned parser lookup
// without asking the kernel to autoload a numeric interface name.
extern "C" unsigned int if_nametoindex(const char*) noexcept {
  ++numericScopeLookups;
  return 0;
}
#endif
static void numericMulticast() {
#ifdef __linux__
  const auto original = ableton::discovery::s4OriginalTextMulticastEndpointV6(2);
  assert(original.address().to_v6().scope_id() == 2 && numericScopeLookups == 1);
  numericScopeLookups = 0;
#endif
  using namespace ableton::discovery;
  for (uint64_t scope : {uint64_t(0), uint64_t(1), uint64_t(2), uint64_t(7), uint64_t(0xffffffff)}) {
    const auto endpoint = s4link::numericMulticastEndpointV6(scope);
    const auto address = endpoint.address().to_v6();
    const auto bytes = address.to_bytes();
    assert(endpoint.port() == 20808 && address.scope_id() == scope);
    assert(bytes[0] == 0xff && bytes[1] == 0x12 && bytes[14] == 0x80 && bytes[15] == 0x80);
    for (size_t i = 2; i < 14; ++i) assert(bytes[i] == 0);
#ifdef __linux__
    assert(multicastEndpointV6(scope) == endpoint);
#endif
  }
#ifdef __linux__
  for (size_t i = 0; i < 1000; ++i) (void)ableton::discovery::multicastEndpointV6(2);
  assert(numericScopeLookups == 0);
#endif
  std::cout << "PASS: numeric IPv6 multicast bytes, port and scope preservation\n";
}

int main() { numericMulticast(); }
