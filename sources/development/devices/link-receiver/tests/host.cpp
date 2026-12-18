// SPDX-License-Identifier: GPL-2.0-or-later
#include "plugin_bus.hpp"
#include <clap/entry.h>
#include <clap/factory/plugin-factory.h>
#include <clap/ext/params.h>
#include <cassert>
#include <dlfcn.h>
#include <iostream>
#include <memory>
#include <thread>
#include <vector>
#include <sys/wait.h>
#include <csignal>

using namespace s4link;
static void busTests(const std::string& path) {
  std::array<float, 4096> left{}, right{}, outL{}, outR{};
  for (size_t i = 0; i < left.size(); ++i) { left[i] = float(i) / 8192; right[i] = -left[i]; }
  auto writer = std::make_unique<bus::Writer>(48000, path);
  bool exclusive = false;
  try { bus::Writer other(48000, path); } catch (const std::exception&) { exclusive = true; }
  assert(exclusive);
  bus::Mapping mapping(path, false); bus::Reader a, b;
  writer->write(left.data(), right.data(), 1024, 1000000);
  a.render(mapping.get(), outL.data(), outR.data(), 128, 48000, 1000001);
  for (size_t i = 96; i < 128; ++i) { assert(outL[i] == left[512 + i]); assert(outR[i] == right[512 + i]); }
  b.render(mapping.get(), outL.data(), outR.data(), 128, 48000, 1000001);
  for (size_t i = 96; i < 128; ++i) assert(outL[i] == left[512 + i]); // independent readers
  // Overrun jumps to a bounded fresh window; it never replays an old ring.
  for (int i = 0; i < 20; ++i) writer->write(left.data(), right.data(), 4096, 1000002);
  a.render(mapping.get(), outL.data(), outR.data(), 128, 48000, 1000003);
  assert(a.resyncs == 1);
  for (size_t i = 0; i < 128; ++i) assert(outL[i] == left[3584 + i]);
  // A stale producer or a sample-rate mismatch fades to silence, not held audio.
  a.render(mapping.get(), outL.data(), outR.data(), 128, 48000, 2000000);
  for (size_t i = 96; i < 128; ++i) assert(outL[i] == 0.f && outR[i] == 0.f);
  a.render(mapping.get(), outL.data(), outR.data(), 128, 44100, 1000003);
  for (size_t i = 0; i < 128; ++i) assert(outL[i] == 0.f);
  writer.reset();
  a.render(mapping.get(), outL.data(), outR.data(), 128, 48000, 1000004);
  for (size_t i = 0; i < 128; ++i) assert(outL[i] == 0.f);
  // Restart without replacing the inode: existing plugin maps see new generation.
  writer = std::make_unique<bus::Writer>(48000, path);
  std::fill(left.begin(), left.end(), .25f); std::fill(right.begin(), right.end(), -.125f);
  writer->write(left.data(), right.data(), 1024, 3000000);
  a.render(mapping.get(), outL.data(), outR.data(), 128, 48000, 3000001);
  for (size_t i = 96; i < 128; ++i) assert(outL[i] == .25f && outR[i] == -.125f);
}
static const void* CLAP_ABI noExtension(const clap_host_t*, const char*) { return nullptr; }
static void crossProcess(const std::string& path) {
  const pid_t child = fork(); assert(child >= 0);
  if (!child) {
    bus::Writer writer(48000, path); float left[128], right[128];
    for (int block = 0; block < 1000; ++block) {
      for (int i = 0; i < 128; ++i) { left[i] = float(block * 128 + i) / 100000.f; right[i] = -left[i]; }
      writer.write(left, right, 128, bus::now());
      std::this_thread::sleep_for(std::chrono::microseconds(250));
    }
    // Let the normal destructor explicitly mark the producer inactive.
    return;
  }
  std::unique_ptr<bus::Mapping> mapping;
  for (int i = 0; i < 1000 && !mapping; ++i) {
    try { mapping = std::make_unique<bus::Mapping>(path, false); } catch (const std::exception&) {}
    if (!mapping) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  assert(mapping); bus::Reader reader; float left[128], right[128]; bool observed = false;
  int status = 0; bool reaped = false;
  for (int i = 0; i < 10000; ++i) {
    reader.render(mapping->get(), left, right, 128, 48000, bus::now());
    for (int frame = 0; frame < 128; ++frame) {
      assert(std::isfinite(left[frame]) && left[frame] == -right[frame]);
      observed = observed || left[frame] != 0.f;
    }
    if (waitpid(child, &status, WNOHANG) == child) { reaped = true; break; }
    std::this_thread::sleep_for(std::chrono::microseconds(250));
  }
  if (!reaped) { kill(child, SIGKILL); waitpid(child, &status, 0); }
  assert(reaped && WIFEXITED(status) && WEXITSTATUS(status) == 0 && observed);
}
static void CLAP_ABI noRequest(const clap_host_t*) {}
static uint32_t CLAP_ABI eventSize(const clap_input_events_t*) { return 0; }
static const clap_event_header_t* CLAP_ABI eventGet(const clap_input_events_t*, uint32_t) { return nullptr; }
static void pluginTests(const std::string& library, const std::string& path) {
  setenv("S4_LINK_RECEIVER_BUS", path.c_str(), 1);
  void* module = dlopen(library.c_str(), RTLD_NOW | RTLD_LOCAL);
  if (!module) { std::cerr << dlerror() << '\n'; std::abort(); }
  auto* entry = static_cast<const clap_plugin_entry_t*>(dlsym(module, "clap_entry"));
  assert(entry && entry->init(library.c_str()));
  auto* factory = static_cast<const clap_plugin_factory_t*>(entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
  assert(factory && factory->get_plugin_count(factory) == 1);
  const auto* descriptor = factory->get_plugin_descriptor(factory, 0);
  clap_host_t host = {{1, 2, 5}, nullptr, "S-4 contract test", "ESC_CODE", "", "0.1", noExtension, noRequest, noRequest, noRequest};
  std::vector<const clap_plugin_t*> plugins;
  for (int i = 0; i < 2; ++i) {
    auto* p = factory->create_plugin(factory, &host, descriptor->id);
    assert(p && p->init(p));
    // Match the observed factory contract: only params queried; no transport,
    // state, notes or audio-port query. Controls are intentionally absent.
    auto* params = static_cast<const clap_plugin_params_t*>(p->get_extension(p, CLAP_EXT_PARAMS));
    assert(params && params->count(p) == 0);
    assert(p->activate(p, 48000, 128, 128) && p->start_processing(p));
    plugins.push_back(p);
  }
  float left[128]{}, right[128]{}, inputL[128], inputR[128];
  std::fill_n(inputL, 128, .9f); std::fill_n(inputR, 128, .9f);
  float* input[] = {inputL, inputR}; float* output[] = {left, right};
  clap_audio_buffer_t in{}; in.data32 = input; in.channel_count = 2;
  clap_audio_buffer_t out{}; out.data32 = output; out.channel_count = 2;
  clap_input_events_t events = {nullptr, eventSize, eventGet};
  clap_process_t process{}; process.steady_time = -1; process.frames_count = 128;
  process.audio_inputs = &in; process.audio_inputs_count = 1;
  process.audio_outputs = &out; process.audio_outputs_count = 1; process.in_events = &events;
  for (auto* p : plugins) {
    assert(p->process(p, &process) == CLAP_PROCESS_CONTINUE);
    for (size_t i = 0; i < 128; ++i) assert(left[i] == 0.f && right[i] == 0.f); // no dry passthrough
  }
  float sourceL[128], sourceR[128]; std::fill_n(sourceL, 128, .25f); std::fill_n(sourceR, 128, -.125f);
  auto writer = std::make_unique<bus::Writer>(48000, path);
  bool audible = false;
  for (int block = 0; block < 200; ++block) {
    writer->write(sourceL, sourceR, 128, bus::now());
    bool both = true;
    for (auto* p : plugins) { assert(p->process(p, &process) == CLAP_PROCESS_CONTINUE); both = both && left[127] == .25f && right[127] == -.125f; }
    if (both) { audible = true; break; }
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  assert(audible); writer.reset();
  for (auto* p : plugins) {
    p->process(p, &process); p->process(p, &process);
    for (size_t i = 0; i < 128; ++i) assert(left[i] == 0.f && right[i] == 0.f);
  }
  writer = std::make_unique<bus::Writer>(48000, path);
  for (int block = 0; block < 12; ++block) {
    writer->write(sourceL, sourceR, 128, bus::now());
    for (auto* p : plugins) p->process(p, &process);
  }
  assert(left[127] == .25f && right[127] == -.125f); // daemon restart recovery
  for (auto* p : plugins) { p->stop_processing(p); p->deactivate(p); p->destroy(p); }
  entry->deinit(); dlclose(module); unsetenv("S4_LINK_RECEIVER_BUS");
}
int main(int argc, char** argv) {
  assert(argc == 2);
  char pattern[] = "/tmp/s4-link-receiver-test-XXXXXX";
  char* directory = mkdtemp(pattern); assert(directory);
  const auto base = std::string(directory);
  busTests(base + "/unit");
  // Keep the child out of plugin lifecycle tests after its writer exits.
  const pid_t parent = getpid();
  crossProcess(base + "/cross");
  if (getpid() != parent) _exit(0);
  pluginTests(argv[1], base + "/plugin");
  unlink((base + "/unit").c_str()); unlink((base + "/cross").c_str()); unlink((base + "/plugin").c_str()); rmdir(base.c_str());
  std::cout << "PASS: actual CLAP load/process stereo IPC across processes, no dry passthrough, two instances, absent producer, restart, stale/rate mismatch silence, overrun and writer exclusion; synthetic source, no S-4 hardware\n";
}
