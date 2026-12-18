// Actual production JACK observer/publisher + three real SDK participants.
#include "../src/link_sdk.hpp"
#include "../src/factory_tempo.hpp"
#include <cassert>
#include <chrono>
#include <iostream>
#include <thread>
int main() {
  void* library=dlopen("libjack.so.0",RTLD_NOW|RTLD_LOCAL);assert(library);
  auto available=reinterpret_cast<void(*)(int)>(dlsym(library,"factory_test_available"));
  auto tempo=reinterpret_cast<void(*)(float)>(dlsym(library,"factory_test_tempo"));
  assert(available && tempo); // refuse to use an actual JACK library for this fixture
  s4link::network::allInterfaces=true;
  ableton::LinkAudio s4(120.,"CI S4 tempo"),op1(120.,"CI OP1 tempo"),live(120.,"CI Live tempo");
  s4.enable(true);op1.enable(true);live.enable(true);
  s4link::FactoryTempo source;s4link::TempoPublisher publisher;
  uint64_t commits=0;bool sawStale=false;
  auto pump=[&](double target,int milliseconds,bool expectFresh=true){
    auto end=std::chrono::steady_clock::now()+std::chrono::milliseconds(milliseconds);
    bool converged=false;
    while(std::chrono::steady_clock::now()<end) {
      source.check();auto now=s4.clock().micros();auto reading=source.reading(now.count());
      auto state=s4.captureAppSessionState();
      if(auto bpm=publisher.update(reading.bpm,reading.serial,reading.fresh,state.tempo())) {
        state.setTempo(*bpm,now);s4.commitAppSessionState(state);++commits;
      }
      if(!reading.fresh)sawStale=true;
      converged=s4.numPeers()==2 && op1.numPeers()==2 && live.numPeers()==2 &&
        std::abs(op1.captureAppSessionState().tempo()-target)<.05 && std::abs(live.captureAppSessionState().tempo()-target)<.05 && reading.fresh==expectFresh;
      if(converged && expectFresh)break;
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(converged);
  };
  pump(137.5,8000);tempo(91.25);pump(91.25,3000);
  available(0);sawStale=false;pump(91.25,700,false);assert(sawStale);
  const auto held=commits;pump(91.25,400,false);assert(commits==held);
  available(1);tempo(123.4);pump(123.4,3000);
  s4.enable(false);op1.enable(false);live.enable(false);
  std::cout<<"PASS: actual Factory JACK observer with synthetic ramp, stale clock hold/recovery and tempo publication to two real SDK peers at137.5/91.25/123.4 BPM; all-interface policy, same CI network, no physical USB/Wi-Fi/S-4/OP-1/Live\n";
}
