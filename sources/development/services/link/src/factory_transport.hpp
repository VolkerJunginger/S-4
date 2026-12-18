// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <optional>
#include <signal.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __linux__
#include <cstdio>
#endif
#ifndef S4_FACTORY_TRANSPORT_PATH
#define S4_FACTORY_TRANSPORT_PATH "/tmp/s4-link-factory-transport-v1"
#endif
namespace s4link::factory {
inline uint64_t nowUs() {
  return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}
struct alignas(8) Shared { uint64_t revision=0,pid=0,edge=0,serial=0,playing=0; };
static_assert(__atomic_always_lock_free(8,nullptr),"Factory transport requires lock-free 64-bit telemetry");
struct Sample { uint64_t seen=0,edge=0,serial=0;bool playing=false; };
struct Reading { bool available=false;std::optional<Sample> sample; };
inline bool safe(int fd) {
  struct stat st{};
  return !fstat(fd,&st) && S_ISREG(st.st_mode) && st.st_uid==geteuid() && !(st.st_mode&077) && st.st_nlink==1;
}
// Created during native MIDI port setup. write() only updates this mapping;
// it performs no file I/O, allocation or clock/transport injection.
class Writer {
  Shared* memory_=nullptr;
public:
  explicit Writer(const char* path=S4_FACTORY_TRANSPORT_PATH) {
    const int fd=open(path,O_RDWR|O_CREAT|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK,0600);
    if(fd<0)return;
    struct stat st{};
    if(!safe(fd) || fstat(fd,&st) || (st.st_size!=0 && st.st_size!=sizeof(Shared)) ||
       (!st.st_size && ftruncate(fd,sizeof(Shared)))) { close(fd);return; }
    void* memory=mmap(nullptr,sizeof(Shared),PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);close(fd);
    if(memory==MAP_FAILED)return;
    memory_=static_cast<Shared*>(memory);
    // New Factory process: clear old state without manufacturing a Stop edge.
    __atomic_store_n(&memory_->revision,1,__ATOMIC_SEQ_CST);
    __atomic_store_n(&memory_->pid,uint64_t(getpid()),__ATOMIC_SEQ_CST);
    __atomic_store_n(&memory_->edge,0,__ATOMIC_SEQ_CST);
    __atomic_store_n(&memory_->serial,0,__ATOMIC_SEQ_CST);
    __atomic_store_n(&memory_->playing,0,__ATOMIC_SEQ_CST);
    __atomic_store_n(&memory_->revision,2,__ATOMIC_SEQ_CST);
  }
  Writer(const Writer&)=delete;
  ~Writer(){if(memory_)munmap(memory_,sizeof(Shared));}
  // Caller serializes MIDI output notifications. Realtime statuses are valid
  // anywhere in the MIDI byte stream, including inside SysEx/running status.
  void bytes(const uint8_t* bytes,size_t count,uint64_t stamp) {
    if(!memory_)return;
    for(size_t i=0;i<count;++i) {
      const auto b=bytes[i];if(b!=0xFA && b!=0xFB && b!=0xFC)continue;
      const bool playing=b!=0xFC;
      const auto edge=__atomic_load_n(&memory_->edge,__ATOMIC_SEQ_CST);
      if(stamp<edge || (edge && bool(__atomic_load_n(&memory_->playing,__ATOMIC_SEQ_CST))==playing))continue;
      __atomic_add_fetch(&memory_->revision,1,__ATOMIC_SEQ_CST);
      __atomic_store_n(&memory_->playing,uint64_t(playing),__ATOMIC_SEQ_CST);
      __atomic_store_n(&memory_->edge,stamp,__ATOMIC_SEQ_CST);
      __atomic_add_fetch(&memory_->serial,1,__ATOMIC_SEQ_CST);
      __atomic_add_fetch(&memory_->revision,1,__ATOMIC_SEQ_CST);
    }
  }
};
// Control-thread-only reader. No receiver instance or audio subscription.
inline Reading observe(uint64_t now,const char* path=S4_FACTORY_TRANSPORT_PATH) {
  const int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);if(fd<0)return {};
  struct stat st{};bool valid=safe(fd) && !fstat(fd,&st) && st.st_size==sizeof(Shared);
  void* memory=valid?mmap(nullptr,sizeof(Shared),PROT_READ,MAP_SHARED,fd,0):MAP_FAILED;close(fd);
  if(memory==MAP_FAILED)return {};
  auto* s=static_cast<const Shared*>(memory);
  const auto revision=__atomic_load_n(&s->revision,__ATOMIC_SEQ_CST);
  const auto pid=__atomic_load_n(&s->pid,__ATOMIC_SEQ_CST);
  const auto edge=__atomic_load_n(&s->edge,__ATOMIC_SEQ_CST);
  const auto serial=__atomic_load_n(&s->serial,__ATOMIC_SEQ_CST);
  const auto playing=__atomic_load_n(&s->playing,__ATOMIC_SEQ_CST);
  valid=!(revision&1) && revision==__atomic_load_n(&s->revision,__ATOMIC_SEQ_CST);
  munmap(memory,sizeof(Shared));
  if(!valid || !pid || pid>0x7fffffff || kill(pid_t(pid),0) || playing>1 || edge>now || bool(edge)!=bool(serial))return {};
#ifdef __linux__
  // Factory renames its main thread to GUI. comm is a thread label, not
  // executable identity (confirmed by the device diagnostics).
  char proc[64],executable[4096]{};std::snprintf(proc,sizeof(proc),"/proc/%u/exe",unsigned(pid));
  const auto length=readlink(proc,executable,sizeof(executable)-1);
  if(length<=0 || size_t(length)>=sizeof(executable)-1)return {};
  executable[length]='\0';
  constexpr char deleted[]=" (deleted)";
  if(size_t(length)>=sizeof(deleted)-1 && !std::strcmp(executable+length-(sizeof(deleted)-1),deleted))
    executable[length-(sizeof(deleted)-1)]='\0';
  const auto* basename=std::strrchr(executable,'/');
  if(!basename || std::strcmp(basename+1,"S4"))return {};
#endif
  return {true,edge?std::optional<Sample>{{now,edge,serial,bool(playing)}}:std::nullopt};
}
class Edges {
  uint64_t last_;
public:
  explicit Edges(uint64_t since=nowUs()):last_(since){}
  std::optional<Sample> update(std::optional<Sample> sample) {
    if(!sample || !sample->serial || sample->edge<=last_)return {};
    last_=sample->edge;return sample;
  }
};
template<class Link> bool publish(Link& link,Edges& edges,std::optional<Sample> sample,uint64_t host,int64_t now) {
  auto event=edges.update(sample);if(!event)return false;
  auto state=link.captureAppSessionState();
  const auto time=now-int64_t(host-event->edge);
  if(state.isPlaying()==event->playing || time<state.timeForIsPlaying().count()-2000)return false;
  state.setIsPlaying(event->playing,std::chrono::microseconds(time));
  link.commitAppSessionState(state);return true;
}
}
