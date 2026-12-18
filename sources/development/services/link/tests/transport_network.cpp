// Real SDK peers and production mapped native transport/worker, no Pd receiver.
#include "../src/link_sdk.hpp"
#include "../src/clock_worker.hpp"
#include "../src/factory_transport.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>
#include <thread>
#include <sys/prctl.h>
int main() {
  assert(!prctl(PR_SET_NAME,"GUI"));
  char pattern[]="/tmp/s4-transport-sdk-XXXXXX";const std::string root=mkdtemp(pattern),path=root+"/native";
  auto native=std::make_unique<s4link::factory::Writer>(path.c_str());
  s4link::network::allInterfaces=true;
  ableton::LinkAudio s4(120.,"CI S4 transport"),a(120.,"CI peer A"),b(120.,"CI peer B");
  for(auto* link:{&s4,&a,&b}) { link->enableStartStopSync(true);link->enable(true); }
  std::atomic<bool> factoryPlaying{false};
  std::atomic<uint64_t> factoryObserved{0},revision{0};
  std::atomic<unsigned> starts{0},stops{0};
  std::mutex nativeMutex;
  auto factoryEvent=[&](uint8_t message){
    std::lock_guard<std::mutex> guard(nativeMutex);
    factoryPlaying=message!=0xFC;
    native->bytes(&message,1,s4link::factory::nowUs());
  };
  auto send=[&](uint8_t message){
    assert(message==0xFA || message==0xFC);
    if(message==0xFA)++starts;else ++stops;
    factoryEvent(message);
  };
  s4link::ClockWorker worker(true,s4,send,true,1.,0,false,&factoryObserved,false,&revision);
  s4link::factory::Edges edges;
  unsigned sent=0;bool report=true;
  auto tick=[&]{
    const auto host=s4link::factory::nowUs();
    auto observed=report?s4link::factory::observe(host,path.c_str()).sample:std::nullopt;
    revision.fetch_add(1);
    factoryObserved=observed?((observed->seen<<1)|uint64_t(observed->playing)):0;
    if(s4link::factory::publish(s4,edges,observed,host,s4.clock().micros().count()))++sent;
    revision.fetch_add(1);
  };
  auto wait=[&](auto predicate,int milliseconds=5000){
    const auto end=std::chrono::steady_clock::now()+std::chrono::milliseconds(milliseconds);
    while(std::chrono::steady_clock::now()<end) { tick();if(predicate())return;std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
    throw std::runtime_error("Transport network convergence timed out");
  };
  auto allPlaying=[&](bool playing){return s4.captureAppSessionState().isPlaying()==playing && a.captureAppSessionState().isPlaying()==playing && b.captureAppSessionState().isPlaying()==playing;};
  wait([&]{return s4.numPeers()==2 && a.numPeers()==2 && b.numPeers()==2;},8000);
  assert(sent==0 && starts==0 && stops==0); // port setup/join cannot create commands
  factoryEvent(0xFA);wait([&]{return allPlaying(true);});
  assert(sent==1 && starts==0 && stops==0); // local Start has no returning MIDI Start
  factoryEvent(0xFA);tick();assert(sent==1); // multiple native output ports
  auto state=a.captureAppSessionState();state.setIsPlaying(false,a.clock().micros());a.commitAppSessionState(state);
  wait([&]{return !factoryPlaying && allPlaying(false);});tick();
  assert(sent==1 && stops==1);
  state=b.captureAppSessionState();state.setIsPlaying(true,b.clock().micros());b.commitAppSessionState(state);
  wait([&]{return factoryPlaying && allPlaying(true);});tick();
  assert(sent==1 && starts==1);
  report=false;
  for(int i=0;i<60;++i){tick();std::this_thread::sleep_for(std::chrono::milliseconds(5));}
  assert(allPlaying(true) && sent==1 && starts==1 && stops==1);
  report=true;edges=s4link::factory::Edges();tick();assert(sent==1); // daemon restart skips retained edge
  factoryEvent(0xFC);wait([&]{return allPlaying(false);});
  assert(sent==2 && stops==1);
  // Reopening native Factory telemetry is a baseline without Stop commands.
  { std::lock_guard<std::mutex> guard(nativeMutex);native=std::make_unique<s4link::factory::Writer>(path.c_str()); }
  tick();assert(sent==2 && starts==1 && stops==1);
  factoryEvent(0xFB);wait([&]{return allPlaying(true);});assert(sent==3 && starts==1);
  worker.stop();assert(stops==1 && worker.transportStarts==1 && worker.transportStops==1); // disabling sync leaves transport alone
  for(auto* link:{&s4,&a,&b})link->enable(false);
  native.reset();std::filesystem::remove_all(root);
  std::cout<<"PASS: three real SDK peers, native-output S-4 Start/Stop/Continue with GUI thread and without Receiver, incoming commands from both peers, one MIDI delivery, no return echoes, observer loss/restart, Factory restart and no shutdown Stop; synthetic native output, no hardware\n";
}
