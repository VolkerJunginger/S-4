// SPDX-License-Identifier: GPL-2.0-or-later
#include "control_io.hpp"
#include <cassert>
#include <fstream>
#include <iterator>
#include <sys/stat.h>
#ifdef __linux__
#include <sys/time.h>
#endif
int main(int argc, char** argv) {
  assert(argc == 2);
  assert(s4link::jsonString("a\n\t\"\\") == "\"a\\u000a\\u0009\\\"\\\\\"");
  s4link::writeAtomicFile(argv[1], "{\"state\":\"running\"}\n");
  s4link::writeAtomicFile(argv[1], "{\"state\":\"stopped\"}\n");
  std::ifstream input(argv[1]);
  assert(std::string(std::istreambuf_iterator<char>(input), {}) == "{\"state\":\"stopped\"}\n");
  struct stat st{}; assert(stat(argv[1], &st) == 0 && (st.st_mode & 0777) == 0600);
#ifdef __linux__
  int server = socket(AF_UNIX, SOCK_DGRAM, 0); assert(server >= 0);
  sockaddr_un address{}; address.sun_family = AF_UNIX;
  constexpr char name[] = "\0s4-midi-inject";
  std::memcpy(address.sun_path, name, sizeof(name) - 1);
  // Bind exclusively BEFORE sending: never send to another process's endpoint.
  assert(bind(server, reinterpret_cast<sockaddr*>(&address), socklen_t(offsetof(sockaddr_un, sun_path) + sizeof(name) - 1)) == 0);
  timeval timeout{1, 0}; assert(setsockopt(server, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == 0);
  auto receive = [&]() { uint8_t bytes[8]{}; assert(recv(server, bytes, sizeof(bytes), 0) == 1); return bytes[0]; };
  {
    s4link::MidiInjection sender(true);
    sender.send(0xF8); assert(receive() == 0xF8);
    sender.send(0xFA); assert(receive() == 0xFA);
  }
  assert(receive() == 0xFC); // orderly/error teardown stops owned transport
  close(server);
#else
  bool rejected = false; try { s4link::MidiInjection sender(true); } catch (...) { rejected = true; }
  assert(rejected);
#endif
}
