// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdio>
#include <cstring>
#include <csignal>
#include <sys/prctl.h>
#include <unistd.h>
int main(int argc, char** argv) {
  if (argc == 2 && !std::strcmp(argv[1], "--help")) {
    std::puts("Run a foreground IPv4LL child with parent-death cleanup"); return 0;
  }
  if (argc < 2) return 2;
  const auto parent = getppid();
  if (parent == 1 || prctl(PR_SET_PDEATHSIG, SIGTERM) || getppid() != parent) return 1;
  execv(argv[1], argv + 1);
  return 1;
}
