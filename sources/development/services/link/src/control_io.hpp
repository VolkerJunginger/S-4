// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "atomic_file.hpp"
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sstream>
#include <stdexcept>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace s4link {
inline std::string jsonString(const std::string& value) {
  std::string out = "\"";
  constexpr char hex[] = "0123456789abcdef";
  for (unsigned char c : value) {
    if (c == '"' || c == '\\') { out += '\\'; out += char(c); }
    else if (c < 32) { out += "\\u00"; out += hex[c >> 4]; out += hex[c & 15]; }
    else out += char(c);
  }
  return out + '"';
}
// Contract verified in pinned s4launcher Splice.cpp: one complete MIDI message
// per datagram at Linux abstract socket @s4-midi-inject. This does not open an
// ALSA output or assume a virtual card number. Sender is never the JACK thread.
class MidiInjection {
  int fd_ = -1;
  bool running_ = false;
  bool stopOnExit_ = true;
public:
  explicit MidiInjection(bool enabled, bool stopOnExit = true) : stopOnExit_(stopOnExit) {
    if (!enabled) return;
#ifdef __linux__
    fd_ = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd_ < 0) throw std::runtime_error("Cannot open Launcher MIDI injection socket");
#else
    throw std::runtime_error("Launcher MIDI injection requires Linux");
#endif
  }
  ~MidiInjection() { if (fd_ >= 0) { if (running_ && stopOnExit_) { try { send(0xFC); } catch (...) {} } close(fd_); } }
  void send(uint8_t byte) {
    if (fd_ < 0) return;
    sockaddr_un address{}; address.sun_family = AF_UNIX;
    constexpr char name[] = "\0s4-midi-inject";
    std::memcpy(address.sun_path, name, sizeof(name) - 1);
    auto n = sendto(fd_, &byte, 1, MSG_DONTWAIT, reinterpret_cast<sockaddr*>(&address),
                    socklen_t(offsetof(sockaddr_un, sun_path) + sizeof(name) - 1));
    if (n != 1) throw std::runtime_error("Launcher MIDI hook unavailable or full; start the S-4 app with the MIDI hook");
    if (byte == 0xFA) running_ = true;
    if (byte == 0xFC) running_ = false;
  }
};
} // namespace s4link
