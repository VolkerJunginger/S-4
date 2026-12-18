// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "atomic_file.hpp"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sstream>
#include <stdexcept>
#include <string>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

namespace s4link::midi {
#ifndef S4_CLOCK_OWNER_PATH
#define S4_CLOCK_OWNER_PATH "/tmp/s4-link.clock-owner"
#endif
inline constexpr const char* ownerPath = S4_CLOCK_OWNER_PATH;
inline uint64_t monotonicUs() {
  timespec t{}; clock_gettime(CLOCK_MONOTONIC, &t);
  return uint64_t(t.tv_sec)*1000000+uint64_t(t.tv_nsec)/1000;
}
inline bool clockByte(uint8_t b) { return b==0xF8 || b==0xFA || b==0xFB || b==0xFC; }
inline size_t filter(uint8_t* bytes, size_t count) {
  size_t kept=0;
  for(size_t i=0;i<count;++i) if(!clockByte(bytes[i])) bytes[kept++]=bytes[i];
  return kept;
}
inline size_t filterFrames(uint8_t* bytes, size_t count) {
  if(count%32) return count; // never reinterpret a partial framing record
  size_t kept=0;
  for(size_t i=0;i<count;i+=32) {
    auto* f=bytes+i;
    if(f[0]==0 && f[1]<=16) {
      f[1]=uint8_t(filter(f+16,f[1]));
      if(!f[1]) continue;
    }
    std::memmove(bytes+kept,f,32); kept+=32;
  }
  return kept;
}
inline int owner(uint64_t now, const char* path=ownerPath) {
  const int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
  if(fd<0) return 0;
  struct stat st{}; char text[96]{};
  const bool safe=!fstat(fd,&st) && S_ISREG(st.st_mode) && st.st_uid==geteuid() && !(st.st_mode&077);
  const auto n=safe?read(fd,text,sizeof(text)-1):-1; close(fd);
  if(n<=0) return 0;
  std::istringstream input(std::string(text,size_t(n))); uint64_t pid=0,stamp=0; std::string extra;
  if(!(input>>pid>>stamp) || input>>extra || !pid || pid>0x7fffffff || stamp>now || now-stamp>3000000) return 0;
  return int(pid);
}
// App/control thread only. One injector may own clock; a stale/crashed owner's
// heartbeat expires without permanently disabling ordinary MIDI clock input.
class Owner {
  int lock_=-1; std::string path_;
public:
  explicit Owner(bool enabled, std::string path=ownerPath):path_(std::move(path)) {
    if(!enabled) return;
    lock_=open((path_+".lock").c_str(),O_RDWR|O_CREAT|O_CLOEXEC|O_NOFOLLOW,0600);
    if(lock_<0 || flock(lock_,LOCK_EX|LOCK_NB)) {
      if(lock_>=0)close(lock_);
      lock_=-1;
      throw std::runtime_error("Another Link MIDI injector owns the clock");
    }
    try { update(true); } catch(...) { close(lock_);lock_=-1;throw; }
  }
  void update(bool active) {
    if(lock_<0)return;
    if(!active) { unlink(path_.c_str());return; }
    writeAtomicFile(path_, std::to_string(getpid())+" "+std::to_string(monotonicUs())+"\n");
  }
  ~Owner() { if(lock_>=0) { unlink(path_.c_str());close(lock_); } }
  Owner(const Owner&)=delete;
  Owner& operator=(const Owner&)=delete;
};
}
