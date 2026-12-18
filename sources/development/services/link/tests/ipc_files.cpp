// SPDX-License-Identifier: GPL-2.0-or-later
// Failure-path regression: opening bad IPC paths must not wait for a FIFO peer.
#include "../src/plugin_bus.hpp"
#include "../src/atomic_file.hpp"
#ifdef S4_ATOMIC_COPY
#include S4_ATOMIC_COPY
#endif
#include "../src/factory_transport.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>
int main() {
  char pattern[]="/tmp/s4-ipc-audit-XXXXXX";const std::string root=mkdtemp(pattern);
  const auto fifo=root+"/fifo";assert(!mkfifo(fifo.c_str(),0600));
  bool rejected=false;
  try { s4link::bus::Mapping mapping(fifo,false); }catch(const std::runtime_error&){rejected=true;}
  assert(rejected);
  assert(!s4link::factory::observe(s4link::factory::nowUs(),fifo.c_str()).available);
  const auto audio=root+"/audio";
  { s4link::bus::Writer writer(48000,audio);s4link::bus::Mapping reader(audio,false); }
  assert(!chmod(audio.c_str(),0644));rejected=false;
  try { s4link::bus::Mapping reader(audio,false); }catch(const std::runtime_error&){rejected=true;}
  assert(rejected);assert(!chmod(audio.c_str(),0600));
  assert(!link(audio.c_str(),(root+"/alias").c_str()));rejected=false;
  try { s4link::bus::Mapping reader(audio,false); }catch(const std::runtime_error&){rejected=true;}
  assert(rejected);
  std::filesystem::remove_all(root);
  std::cout<<"PASS: audio and transport FIFO paths rejected without blocking; private regular IPC works, public/hard-linked audio rejected\n";
}
