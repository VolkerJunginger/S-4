// SPDX-License-Identifier: BSD-3-Clause
#pragma once
#include <jack/jack.h>
#include "estimator.hpp"
#include <atomic>
#include <thread>
#include <chrono>
#include <dlfcn.h>
#include <stdexcept>
namespace beadsclock {
using namespace std::chrono_literals;
struct Jack {
  void* library = nullptr;
#define FUNCTIONS(X) X(client_open) X(client_close) X(activate) X(deactivate) X(port_register) X(port_get_buffer) X(port_name) X(set_process_callback) X(get_sample_rate) X(connect) X(port_by_name) X(on_shutdown)
#define DECLARE(n) decltype(&jack_##n) n = nullptr;
  FUNCTIONS(DECLARE)
#undef DECLARE
  Jack() {
#ifdef __APPLE__
    library = dlopen("libjack.0.dylib", RTLD_NOW | RTLD_LOCAL);
#else
    library = dlopen("libjack.so.0", RTLD_NOW | RTLD_LOCAL);
#endif
    if (!library) throw std::runtime_error("JACK unavailable");
    try {
#define LOAD(n) n = reinterpret_cast<decltype(n)>(dlsym(library, "jack_" #n)); if (!n) throw std::runtime_error("JACK API missing");
      FUNCTIONS(LOAD)
#undef LOAD
    } catch (...) { dlclose(library); library = nullptr; throw; }
  }
  ~Jack() { if (library) dlclose(library); }
};
static_assert(std::atomic<float>::is_always_lock_free, "clock BPM must be lock-free");
static_assert(std::atomic<unsigned>::is_always_lock_free, "clock age must be lock-free");

inline uint64_t now(){return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();}
struct Snapshot { float bpm=0; double phase=0; bool valid=false; };
class Reader {
 std::atomic<bool> stop{false},shutdown{false},enabled{false};
 std::atomic<unsigned> sequence{0};
 std::atomic<float> bpm{0},phase{0};
 std::atomic<uint64_t> timestamp{0},lastEstimate{0};
 Jack* jack=nullptr;jack_port_t* port=nullptr;unsigned rate=48000;
 bitsclock::Estimator estimator;std::thread worker;
 static int process(jack_nframes_t n,void* context){
  auto& s=*static_cast<Reader*>(context);
  const auto* input=static_cast<const float*>(s.jack->port_get_buffer(s.port,n));
  const uint64_t time=now();float value=s.estimator.process(input,n,s.rate);
  s.sequence.fetch_add(1);
  if(value>0){s.bpm.store(value);s.lastEstimate.store(time);}
  if(input&&n&&std::isfinite(input[0])&&input[0]>=0&&input[0]<=1){s.phase.store(input[0]);s.timestamp.store(time);}
  s.sequence.fetch_add(1);return 0;
 }
 static void stopped(void* context){static_cast<Reader*>(context)->shutdown.store(true);}
 void pause(){for(int i=0;i<5&&!stop.load();++i)std::this_thread::sleep_for(20ms);}
 void work(){
  while(!stop.load()){
   if(!enabled.load()){pause();continue;}
   try{
    Jack api;jack_status_t status{};
    auto* client=api.client_open("esc-beads-clock",JackNoStartServer,&status);
    if(!client)throw std::runtime_error("JACK not running");
    jack=&api;shutdown.store(false);estimator.reset();
    port=api.port_register(client,"phase",JACK_DEFAULT_AUDIO_TYPE,JackPortIsInput,0);bool active=false;
    try{
     if(!port)throw std::runtime_error("Clock registration failed");rate=api.get_sample_rate(client);
     if(api.set_process_callback(client,process,this))throw std::runtime_error("Clock callback failed");
     api.on_shutdown(client,stopped,this);
     if(api.activate(client))throw std::runtime_error("Clock activation failed");active=true;
     while(!stop.load()&&enabled.load()&&!shutdown.load()){
      if(api.port_by_name(client,"clock:out_1"))api.connect(client,"clock:out_1",api.port_name(port));
      pause();
     }
    }catch(...){}
    if(active&&!shutdown.load())api.deactivate(client);
    api.client_close(client);jack=nullptr;port=nullptr;
   }catch(...){}
   lastEstimate.store(0);timestamp.store(0);pause();
  }
 }
public:
 Reader():worker([this]{work();}){static_assert(std::atomic<uint64_t>::is_always_lock_free,"timestamp must be lock-free");}
 ~Reader(){stop.store(true);worker.join();}
 void enable(bool value){enabled.store(value);}
 Snapshot read()const{
  Snapshot result;if(!enabled.load())return result;
  const unsigned before=sequence.load();if(before&1)return result;
  const float tempo=bpm.load(),p=phase.load();const uint64_t time=timestamp.load(),estimate=lastEstimate.load();
  if(sequence.load()!=before)return result; // bounded; never spin on audio thread
  const auto current=now();
  if(!time||!estimate||current<time||current<estimate||current-time>300000000||current-estimate>300000000)return result;
  result.bpm=tempo;result.phase=p+double(current-time)*1e-9*tempo/60;result.phase-=std::floor(result.phase);result.valid=tempo>0;return result;
 }
};
}
