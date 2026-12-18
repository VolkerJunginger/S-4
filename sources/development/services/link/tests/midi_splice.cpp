// Actual patched MIDI hook, synthetic pipes/socket only; never opens ALSA.
#include S4_MIDI_SPLICE
#include "control_io.hpp"
#include <cassert>
#include <thread>
#include <sys/wait.h>
#include <sys/prctl.h>
int main(int argc,char** argv) {
  char name[]="S4";program_invocation_short_name=name;assert(!prctl(PR_SET_NAME,"GUI"));
  if(argc==2 && !std::strcmp(argv[1],"--reject-impostor")) {
    assert(!prctl(PR_SET_NAME,"S4")); // misleading comm must not be trusted
    s4link::factory::Writer writer;
    const uint8_t start=0xFA;writer.bytes(&start,1,s4link::factory::nowUs());
    assert(!s4link::factory::observe(s4link::factory::nowUs()).available);
    unlink(S4_FACTORY_TRANSPORT_PATH);puts("PASS: unrelated executable rejected despite S4 thread name");return 0;
  }
  int descriptors[2];assert(!pipe(descriptors));
  const int input=descriptors[0],output=descriptors[1];
  fcntl(input,F_SETFL,O_NONBLOCK);
  trackOpen(input,"/dev/snd/midiC1D0",O_RDONLY);
  targetCard=1;targetChecked=nowMs();framingByCard[1]=0;
  s4link::midi::Owner ownership(true);
  assert(s4link::midi::owner(s4link::midi::monotonicUs())==getpid());
  bool refused=false;
  try { s4link::midi::Owner second(true); } catch(const std::exception&) { refused=true; }
  assert(refused);
  uint8_t bytes[128]{};
  const uint8_t realBytes[]={0xF8,0x90,60,100,0xFA,0xFB,0xFC,0xFE};
  assert(write(output,realBytes,sizeof(realBytes))==ssize_t(sizeof(realBytes)));
  assert(read(input,bytes,sizeof(bytes))==4);
  assert(bytes[0]==0x90 && bytes[1]==60 && bytes[2]==100 && bytes[3]==0xFE);
  const uint8_t clock=0xF8;
  assert(write(output,&clock,1)==1);
  assert(read(input,bytes,sizeof(bytes))==-1 && errno==EAGAIN);
  // Kernel sender credentials distinguish Link from another socket injector.
  pid_t child=fork();assert(child>=0);
  if(!child) {
    s4link::MidiInjection other(true);other.send(0xF8);
    sockaddr_un address{};address.sun_family=AF_UNIX;
    const char socketName[]="\0s4-midi-inject";
    std::memcpy(address.sun_path,socketName,sizeof(socketName)-1);
    const int fd=socket(AF_UNIX,SOCK_DGRAM,0);
    const uint8_t note[]={0x90,62,90};
    assert(sendto(fd,note,3,0,reinterpret_cast<sockaddr*>(&address),offsetof(sockaddr_un,sun_path)+sizeof(socketName)-1)==3);
    _exit(0);
  }
  int status=0;assert(waitpid(child,&status,0)==child && WIFEXITED(status) && WEXITSTATUS(status)==0);
  assert(read(input,bytes,sizeof(bytes))==3 && bytes[0]==0x90 && bytes[1]==62);
  s4link::MidiInjection link(true);link.send(0xF8);
  assert(read(input,bytes,sizeof(bytes))==1 && bytes[0]==0xF8);
  // Timestamped ALSA records retain their note payload/header.
  framingByCard[1]=1;
  uint8_t frames[64]{};frames[1]=1;frames[16]=0xF8;
  frames[33]=3;frames[40]=123;frames[48]=0x90;frames[49]=64;frames[50]=88;
  assert(write(output,frames,sizeof(frames))==ssize_t(sizeof(frames)));
  assert(read(input,bytes,sizeof(bytes))==32);
  assert(bytes[1]==3 && bytes[8]==123 && bytes[16]==0x90 && bytes[17]==64);
  framingByCard[1]=0;
  // A filtered blocking physical read must return to the injection-aware wait.
  fcntl(input,F_SETFL,0);assert(write(output,&clock,1)==1);
  std::thread producer([&]{usleep(120000);link.send(0xF8);});
  assert(read(input,bytes,sizeof(bytes))==1 && bytes[0]==0xF8);producer.join();
  ownership.update(false);usleep(120000);
  assert(write(output,&clock,1)==1);
  assert(read(input,bytes,sizeof(bytes))==1 && bytes[0]==0xF8);
  assert(s4link::midi::owner(s4link::midi::monotonicUs()+4000000)==0);
  // Observe the actual native write wrapper, with no Pd receiver or source.
  trackOpen(output,"/dev/snd/midiC0D0",O_WRONLY);
  auto reading=s4link::factory::observe(s4link::factory::nowUs());
  assert(reading.available && !reading.sample); // port setup is not Stop
  s4link::factory::Edges edges(0); // empty baseline verified above; deterministic cutoff
  const uint8_t nativeStart[]={0x90,60,100,0xFA,0xF8,0xFE};
  assert(write(output,nativeStart,sizeof(nativeStart))==sizeof(nativeStart));
  reading=s4link::factory::observe(s4link::factory::nowUs());
  assert(reading.sample && reading.sample->playing && reading.sample->serial==1);
  assert(edges.update(reading.sample));
  assert(write(output,nativeStart,sizeof(nativeStart))==sizeof(nativeStart));
  assert(!edges.update(s4link::factory::observe(s4link::factory::nowUs()).sample));
  const uint8_t stop=0xFC;assert(write(output,&stop,1)==1);
  reading=s4link::factory::observe(s4link::factory::nowUs());
  assert(reading.sample && !reading.sample->playing && reading.sample->serial==2);
  assert(edges.update(reading.sample));
  // A stopped state remains valid while the native Factory process lives.
  usleep(550000);assert(s4link::factory::observe(s4link::factory::nowUs()).sample);
  // Restarting the daemon does not replay a retained Start/Stop.
  s4link::factory::Edges restarted;
  assert(!restarted.update(s4link::factory::observe(s4link::factory::nowUs()).sample));
  close(output);assert(!maybeOutput(output));
  assert(write(output,&stop,1)==-1 && errno==EBADF); // failed writes are not observed
  close(input);unlink(S4_FACTORY_TRANSPORT_PATH);
  puts("PASS: actual MIDI hook single Link clock owner, foreign/physical clock suppression, raw/framed notes, authenticated Link ticks, blocking wake and ordinary-clock fallback, native output Start/Stop with GUI main-thread name, no receiver, duplicate/restart suppression and stopped-state persistence; synthetic pipes/socket, no S-4");
}
