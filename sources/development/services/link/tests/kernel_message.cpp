// SPDX-License-Identifier: GPL-2.0-or-later
// Actual pinned SDK serialization fixture; no network or audio devices.
#include "../src/link_sdk.hpp"
#include <iostream>
#include <iomanip>
int main() {
  ableton::link_audio::AudioBuffer buffer{};
  buffer.channelId.fill(2); buffer.sessionId.fill(3);
  buffer.chunks.push_back({456, 128, ableton::link::Beats{1.}, ableton::link::Tempo{120.}});
  buffer.codec = ableton::link_audio::kPCM_i16; buffer.sampleRate = 48000;
  buffer.numChannels = 2; buffer.numBytes = 512; buffer.bytes.fill(0);
  ableton::link::NodeId sender{}; sender.fill(1);
  std::array<uint8_t, 1200> bytes{};
  const auto end = ableton::link_audio::v1::audioBufferMessage(sender, buffer, bytes.begin());
  for (auto it = bytes.begin(); it != end; ++it) std::cout << std::hex << std::setfill('0') << std::setw(2) << int(*it);
  std::cout << '\n';
}
