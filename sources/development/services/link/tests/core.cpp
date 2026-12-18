// SPDX-License-Identifier: GPL-2.0-or-later
#include "core.hpp"
#include "factory_tempo_core.hpp"
#include "clock_ownership.hpp"
#include "clock_worker.hpp"
#include "attachment.hpp"
#include <cassert>
#include <iostream>
#include <memory>
#include <thread>
#include <vector>

using namespace s4link;
struct State {
  double bpm = 120; bool playing = false; int64_t change = 0; int session = 1;
  double beatAtTime(std::chrono::microseconds t, double) const { return t.count() * bpm / 60000000.; }
  std::chrono::microseconds timeAtBeat(double b, double) const { return std::chrono::microseconds(int64_t(std::llround(b * 60000000. / bpm))); }
  std::chrono::microseconds timeForIsPlaying() const { return std::chrono::microseconds(change); }
  bool isPlaying() const { return playing; }
};
struct Info {
  size_t numFrames = 256, numChannels = 2;
  double start = 0, end = 0; int session = 1;
  std::optional<double> beginBeats(const State& s, double) const { return session == s.session ? std::optional<double>(start) : std::nullopt; }
  std::optional<double> endBeats(const State& s, double) const { return session == s.session ? std::optional<double>(end) : std::nullopt; }
};
static void queueTest() {
  Queue<uint64_t, 4> q;
  for (uint64_t i = 0; i < 3; ++i) { *q.reserve() = i; q.commit(); }
  assert(!q.reserve()); assert(*q.front() == 0); q.pop(); *q.reserve() = 3; q.commit();
  for (uint64_t i = 1; i < 4; ++i) { assert(*q.front() == i); q.pop(); }
  assert(!q.front());
  Queue<uint64_t, 257> concurrent;
  std::thread producer([&] { for (uint64_t i = 0; i < 200000; ++i) { uint64_t* p; while (!(p = concurrent.reserve())) std::this_thread::yield(); *p = i; concurrent.commit(); } });
  for (uint64_t i = 0; i < 200000; ++i) { const uint64_t* p; while (!(p = concurrent.front())) std::this_thread::yield(); assert(*p == i); concurrent.pop(); }
  producer.join();
}
static void clocks() {
  // Rounded Link deadlines need not coincide with a floating point beat floor.
  // At 120 BPM the first deadline is 20833 us (position is still < 1 there).
  Clock exact; State initial;
  assert(exact.tick(initial, 0, 4, 0));
  assert(exact.deadline(initial, 20000, 4, 0) == 20833);
  assert(!exact.tick(initial, 20832, 4, 0));
  assert(exact.tick(initial, 20833, 4, 0) == 20833);
  assert(!exact.tick(initial, 20833, 4, 0));
  for (double bpm : {60., 120., 180.}) {
    Clock c; State s; s.bpm = bpm; int count = 0;
    for (int64_t t = 0; t < 10000000; t += 250) if (c.tick(s, t, 4, 0)) ++count;
    assert(count == int(10 * bpm / 60 * 24)); assert(c.missed == 0);
    // Recorded S-4 scheduler delays exceed the old 2 ms cutoff. A late wake
    // must not remove one pulse and create a doubled interval at the receiver.
    Clock delayed; assert(delayed.tick(s, 0, 4, 0));
    for (int tick = 1; tick <= 480; ++tick) {
      const auto due = s.timeAtBeat(double(tick) / 24., 4).count();
      const auto wake = due + (tick % 2 ? 2500 : 3500);
      assert(delayed.tick(s, wake, 4, 0) == due);
      assert(!delayed.tick(s, wake, 4, 0));
    }
    assert(delayed.missed == 0); // 481 pulses, exactly 24 pulses per beat
  }
  Clock tooOld; State fast; fast.bpm = 400;
  assert(tooOld.tick(fast, 0, 4, 0));
  assert(!tooOld.tick(fast, 10000, 4, 0)); // > half a 6250 us period late
  assert(tooOld.missed == 1);
  Clock c; State s;
  assert(c.tick(s, 0, 4, 0));
  assert(!c.tick(s, 1000000, 4, 0).has_value() || c.missed > 0);
  assert(!c.tick(s, 1000000, 4, 0)); // never burst at one time
  auto missed = c.missed;
  s.bpm = 180; (void)c.tick(s, 1000250, 4, 0);
  assert(c.missed >= missed);
  Clock offset; assert(!offset.tick(s, 0, 4, 1000)); assert(offset.tick(s, 1000, 4, 1000));
  Transport t;
  s = State{}; s.playing = true;
  assert(t.update(s, 0, 4, 0) == 0xFA); // exact boundary does not add a bar
  assert(t.update(s, 500, 4, 0) == 0);
  s.playing = false; s.change = 1000;
  assert(t.update(s, 1000, 4, 0) == 0xFC);
  s.playing = true; s.change = 500000;
  assert(t.update(s, 500000, 4, 0) == 0);
  s.playing = false; s.change = 600000;
  assert(t.update(s, 600000, 4, 0) == 0); // cancels pending start
  assert(t.update(s, 2000000, 4, 0) == 0);
  s.playing = true; s.change = 2500000;
  assert(t.update(s, 2500000, 4, 0) == 0);
  assert(t.update(s, 4000000, 4, 0) == 0xFA);
  Transport late;
  assert(late.update(s, 4500000, 4, 0) == 0);
  assert(late.update(s, 6000000, 4, 0) == 0xFA);
  State running; running.playing = true;
  Transport delayedStart;
  assert(delayedStart.update(running, 2500, 4, 0) == 0xFA);
}
static void attachments() {
  struct Resource { int value = 42; };
  Attachment<Resource> midi, audio;
  bool available = false, healthy = true;
  auto make = [&] {
    if (!available) throw std::runtime_error("factory absent");
    return std::make_unique<Resource>();
  };
  auto check = [&](Resource& r) {
    assert(r.value == 42);
    if (!healthy) throw std::runtime_error("factory stopped");
  };
  audio.update(0, [] { return std::make_unique<Resource>(); }, check);
  midi.update(0, make, check);
  assert(audio.get() && !midi.get() && midi.error == "factory absent");
  available = true;
  midi.update(999999, make, check); assert(!midi.get() && midi.attempts == 1);
  midi.update(1000000, make, check); assert(midi.get() && midi.error.empty());
  healthy = false;
  midi.update(1100000, make, check); assert(!midi.get() && midi.error == "factory stopped");
  assert(audio.get()); // independent attachment stays alive
  healthy = true;
  midi.update(2100000, make, check); assert(midi.get() && midi.attempts == 3);
}
static void workerTest() {
  struct Link {
    State value;
    bool frozen = false;
    std::chrono::steady_clock::time_point epoch = std::chrono::steady_clock::now();
    Link& clock() { return *this; }
    std::chrono::microseconds micros() const {
      if (frozen) return std::chrono::microseconds(0);
      return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - epoch);
    }
    State captureAppSessionState() const { return value; }
  } link;
  std::atomic<int> pulses{0};
  auto send = [&](uint8_t b) { assert(b == 0xF8); ++pulses; };
  ClockWorker worker(true, link, send, false, 4., 0);
  // Model blocking discovery/status/file work on the application thread.
  // The actual production worker must continue sending while this thread stalls.
  const auto before = pulses.load();
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  const auto during = pulses.load() - before;
  worker.stop(); worker.check();
  assert(during >= 5); // would be zero with the old shared-loop architecture
  const auto stopped = pulses.load();
  std::this_thread::sleep_for(std::chrono::milliseconds(30));
  assert(pulses == stopped);
  std::cout << "Worker host timing: sent=" << worker.sent << " missed=" << worker.missed
            << " max_late_us=" << worker.maxLateUs << '\n';
  auto broken = [](uint8_t) { throw std::runtime_error("test send failure"); };
  ClockWorker failing(true, link, broken, false, 4., 0);
  bool failed = false;
  for (int i = 0; i < 100 && !failed; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    try { failing.check(); } catch (const std::runtime_error&) { failed = true; }
  }
  assert(failed); failing.stop();
  ClockWorker disabled(false, link, send, false, 4., 0);
  disabled.stop(); assert(disabled.sent == 0);
  const auto original=pulses.load();
  ClockWorker tempoLeader(true,link,send,false,4.,0,false);
  std::this_thread::sleep_for(std::chrono::milliseconds(80));tempoLeader.stop();
  assert(tempoLeader.sent==0 && pulses.load()==original); // no returning MIDI-clock feedback

  Link playing; playing.frozen = true; playing.value.playing = true;
  std::atomic<bool> started{false};
  std::vector<uint8_t> messages;
  auto record = [&](uint8_t b) { messages.push_back(b); if (b == 0xFA) started = true; };
  ClockWorker follower(true, playing, record, true, 4., 0);
  for (int i = 0; i < 100 && !started; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5));
  assert(started); follower.stop(); follower.check();
  std::atomic<uint64_t> actual{(uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count())<<1)|1};
  std::atomic<unsigned> echoed{0};
  auto echo=[&](uint8_t){++echoed;};
  ClockWorker noEcho(true,playing,echo,true,4.,0,false,&actual,false);
  std::this_thread::sleep_for(std::chrono::milliseconds(30));noEcho.stop();
  assert(echoed==0); // already-playing Factory must not get a returning Start
  actual=0;
  ClockWorker remote(true,playing,echo,true,4.,0,false,&actual,false);
  for(int i=0;i<100 && !echoed;++i)std::this_thread::sleep_for(std::chrono::milliseconds(1));
  remote.stop();assert(echoed==1); // disabling managed sync does not emit a Stop
  assert(messages.front() == 0xFA && messages.back() == 0xFC);
  assert(std::count(messages.begin(), messages.end(), 0xFC) == 1);
  struct PairedLink {
    std::atomic<bool> playing{false};
    PairedLink& clock(){return *this;}
    std::chrono::microseconds micros()const{return std::chrono::microseconds(0);}
    State captureAppSessionState()const{State s;s.playing=playing.load();return s;}
  } paired;
  std::atomic<uint64_t> pairRevision{0},pairActual{uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count())<<1};
  std::atomic<unsigned> pairCommands{0};
  auto pairedSend=[&](uint8_t b){assert(b==0xFC);++pairCommands;};
  ClockWorker pairedWorker(true,paired,pairedSend,true,4.,0,false,&pairActual,false,&pairRevision);
  std::this_thread::sleep_for(std::chrono::milliseconds(15));
  pairRevision=1;pairActual.fetch_or(1);
  std::this_thread::sleep_for(std::chrono::milliseconds(15));assert(pairCommands==0);
  paired.playing=true;pairRevision=2;
  std::this_thread::sleep_for(std::chrono::milliseconds(15));assert(pairCommands==0);
  paired.playing=false;
  for(int i=0;i<100 && !pairCommands;++i)std::this_thread::sleep_for(std::chrono::milliseconds(1));
  pairedWorker.stop();assert(pairCommands==1);
  std::atomic<int> attempts{0};
  auto startFails = [&](uint8_t b) { assert(b == 0xFA); ++attempts; throw std::runtime_error("Start failed"); };
  ClockWorker unowned(true, playing, startFails, true, 4., 0);
  failed = false;
  for (int i = 0; i < 100 && !failed; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    try { unowned.check(); } catch (const std::runtime_error&) { failed = true; }
  }
  assert(failed); unowned.stop(); assert(attempts == 1); // no Stop for an unsent Start
}
static void receive() {
  State s;
  // Several seconds of 44.1 kHz source at a slightly drifting hardware rate,
  // rendered at 48 kHz, in BOTH factory and upstream test block sizes.
  for (size_t block : {128u, 256u}) {
    auto rx = std::make_unique<Receiver<Info>>();
    constexpr double inputRate = 44100. * 1.0001;
    constexpr size_t total = 96000;
    std::vector<float> l(total), r(total);
    size_t produced = 0;
    for (size_t offset = 0; offset < total; offset += block) {
      const auto until = (double(offset + block) / 48000. + .05) * inputRate;
      while (produced < until) {
        auto p = rx->queue.reserve(); assert(p);
        p->info.start = produced / inputRate * 2;
        p->info.end = (produced + 256) / inputRate * 2;
        for (size_t j = 0; j < 256; ++j) {
          auto v = pcm(float(.5 * std::sin((produced + j) / inputRate * 440. * 6.283185307179586)));
          p->samples[2*j] = v; p->samples[2*j+1] = -v;
        }
        rx->queue.commit(); produced += 256;
      }
      rx->render(l.data()+offset, r.data()+offset, block, s, int64_t(double(offset) / 48000. * 1e6), 48000, 4, 0);
    }
    double error = 0;
    for (size_t i = 128; i < total; ++i) {
      const auto ideal = .5 * std::sin(double(i) / 48000. * 440 * 6.283185307179586);
      error += std::abs(l[i] - ideal); assert(std::abs(l[i]+r[i]) < .00004);
    }
    assert(error / (total - 128) < .001); assert(rx->silentFrames == 0);
    s.session = 2;
    rx->render(l.data(), r.data(), 256, s, 3000000, 48000, 4, 0);
    assert(l[255] == 0 && r[255] == 0); assert(rx->silentFrames == 256);
    assert(!rx->queue.front()); s.session = 1;
    assert(rx->sessionDropped > 0);
  }
  auto rx = std::make_unique<Receiver<Info>>();
  auto p = rx->queue.reserve(); p->info.numChannels = 1; p->info.start = 2; p->info.end = 3;
  p->samples.fill(16384); rx->queue.commit();
  float l[128]{}, r[128]{};
  rx->render(l,r,128,s,0,48000,4,0); assert(rx->silentFrames == 128); // future buffers wait
  assert(rx->futureFrames == 128 && rx->packetTimeValid);
  rx->render(l,r,128,s,1000000,48000,4,0); assert(l[127] == .5f && r[127] == .5f);
  assert(rx->renderedFrames == 128);
  rx->render(l,r,128,s,3000000,48000,4,0); assert(rx->expiredDropped == 1);
}
static void timingOnce() {
  auto receiver = std::make_unique<Receiver<Info>>();
  auto* p = receiver->queue.reserve();
  p->info.start = 2.; p->info.end = 2.01; p->arrivalTimeUs = 1040000; p->timingSerial = 1;
  receiver->queue.commit(); float l[128], r[128]; State state;
  for (int i = 0; i < 10; ++i) receiver->render(l, r, 128, state, 1050000, 48000, 4., 50000, [] { return int64_t(1050000); });
  assert(receiver->timing.json().find("\"valid_packets\":1") != std::string::npos); // once per packet, not once per frame/callback
  assert(receiver->timing.json().find("\"max_us\":40000") != std::string::npos);
}
static void factoryTempoTest() {
  for(unsigned rate:{44100u,48000u})for(double bpm:{24.,91.25,137.5,240.}) {
    RampTempo estimator;float block[128];float measured=0;uint64_t position=0;
    for(int k=0;k<200;++k) {
      for(auto& value:block) { value=float(std::fmod(position*bpm/(60.*rate),1.));++position; }
      if(auto value=estimator.process(block,128,rate))measured=value;
    }
    assert(std::abs(measured-bpm)<.02);
    std::fill(std::begin(block),std::end(block),NAN);
    assert(estimator.process(block,128,rate)==0);
  }
  TempoPublisher publisher;
  assert(!publisher.update(137.5f,1,true,120));
  assert(!publisher.update(137.5f,1,true,120)); // repeated control read is not a new estimate
  assert(publisher.update(137.5f,2,true,120)==137.5);
  assert(!publisher.update(137.5f,3,true,137.5));
  assert(publisher.update(137.5f,4,true,180)==137.5);
  assert(!publisher.update(137.5f,5,false,180));
  assert(!publisher.update(91.25f,6,true,180));
  assert(publisher.update(91.25f,7,true,180)==91.25);
}
static void ownership() {
  char folder[]="/tmp/s4-clock-owner-test-XXXXXX";assert(mkdtemp(folder));
  const std::string path=std::string(folder)+"/owner";
  {
    midi::Owner owner(true,path);const auto now=midi::monotonicUs();
    assert(midi::owner(now,path.c_str())==getpid());
    assert(!midi::owner(now+3000001,path.c_str()));
    assert(!midi::owner(0,path.c_str()));
    bool refused=false;
    try { midi::Owner second(true,path); } catch(const std::exception&) { refused=true; }
    assert(refused);
    owner.update(false);assert(!midi::owner(midi::monotonicUs(),path.c_str()));
    uint8_t bytes[]={0x90,60,0xF8,100,0xFA,0xFB,0xFC,0xF0,1,0xF8,0xF7,0xFE};
    assert(midi::filter(bytes,sizeof(bytes))==7);
    const uint8_t expected[]={0x90,60,100,0xF0,1,0xF7,0xFE};
    assert(!std::memcmp(bytes,expected,sizeof(expected)));
  }
  unlink((path+".lock").c_str());rmdir(folder);
}
int main() {
  ownership();factoryTempoTest();
  assert(pcm(2) == 32767 && pcm(-2) == -32768 && pcm(0) == 0);
  assert(pcm(std::numeric_limits<float>::quiet_NaN()) == 0);
  timingOnce(); queueTest(); clocks(); attachments(); workerTest(); receive();
  std::cout << "PASS: PCM, concurrent queue, 24 PPQN, transport, 44.1/48k drift, stereo, session loss, silence (128/256 frames)\n";
}
