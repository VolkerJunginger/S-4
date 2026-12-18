// SPDX-License-Identifier: GPL-2.0-or-later
// Synthetic CI peer: advertises a channel; no factory/JACK/MIDI or user audio.
#include <ableton/LinkAudio.hpp>
#include <csignal>
#include <chrono>
#include <thread>
static volatile std::sig_atomic_t stopped = 0;
int main() {
  std::signal(SIGTERM, [](int) { stopped = 1; });
  std::signal(SIGINT, [](int) { stopped = 1; });
  ableton::LinkAudio link(120., "CI LinkAudio probe");
  link.enableLinkAudio(true); link.enable(true);
  ableton::LinkAudioSink channel(link, "CI channel", 8192);
  while (!stopped) std::this_thread::sleep_for(std::chrono::milliseconds(20));
}
