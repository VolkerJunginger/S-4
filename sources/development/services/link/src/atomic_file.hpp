// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef S4LINK_ATOMIC_FILE_HPP
#define S4LINK_ATOMIC_FILE_HPP
// The exported MIDI integration and standalone tests may include verified
// copies from different paths; one definition per translation unit is required.
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <stdexcept>
#include <string>
#include <unistd.h>
namespace s4link {
// App-thread only. No filesystem operation occurs in the JACK callback.
inline void writeAtomicFile(const std::string& path, const std::string& data) {
  if (path.empty()) return;
  std::string pattern = path + ".tmp.XXXXXX";
  int fd = mkstemp(pattern.data());
  if (fd < 0) throw std::runtime_error("Cannot create Link status file");
  if (fcntl(fd, F_SETFD, FD_CLOEXEC) < 0) {
    close(fd); unlink(pattern.c_str());
    throw std::runtime_error("Cannot protect Link status descriptor");
  }
  size_t offset = 0;
  while (offset < data.size()) {
    auto n = write(fd, data.data() + offset, data.size() - offset);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) { close(fd); unlink(pattern.c_str()); throw std::runtime_error("Cannot write Link status"); }
    offset += size_t(n);
  }
  const bool closed = close(fd) == 0;
  if (!closed || rename(pattern.c_str(), path.c_str())) {
    unlink(pattern.c_str()); throw std::runtime_error("Cannot publish Link status");
  }
}

} // namespace s4link
#endif
