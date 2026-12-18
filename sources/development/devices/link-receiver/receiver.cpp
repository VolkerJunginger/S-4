// SPDX-License-Identifier: GPL-2.0-or-later
#include <clap/entry.h>
#include <clap/factory/plugin-factory.h>
#include <clap/ext/audio-ports.h>
#include <clap/ext/params.h>
#include <clap/plugin-features.h>
#include "plugin_bus.hpp"
#include <atomic>
#include <cstdlib>
#include <memory>
#include <new>
#include <thread>

namespace {
using namespace s4link;
const char* features[] = {CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_STEREO, nullptr};
const clap_plugin_descriptor_t descriptor = {CLAP_VERSION, "esc.link.receiver", "LINK Receiver", "ESC_CODE",
  "", "", "", "0.1.0", "Stereo Link Audio input; source and latency selected in the Launcher", features};
struct Receiver {
  clap_plugin_t plugin{};
  uint32_t rate = 0;
  std::atomic<bool> stop{false};
  std::thread mapper;
  std::unique_ptr<bus::Mapping> mapping;
  std::atomic<const bus::Shared*> shared{nullptr};
  bus::Reader reader;
};
Receiver& self(const clap_plugin_t* p) { return *static_cast<Receiver*>(p->plugin_data); }
bool CLAP_ABI init(const clap_plugin_t*) { return true; }
void CLAP_ABI deactivate(const clap_plugin_t* p) {
  auto& s = self(p); s.stop.store(true);
  if (s.mapper.joinable()) s.mapper.join();
  s.shared.store(nullptr); s.mapping.reset(); s.reader = bus::Reader{};
}
void CLAP_ABI destroy(const clap_plugin_t* p) { deactivate(p); delete &self(p); }
bool CLAP_ABI activate(const clap_plugin_t* p, double rate, uint32_t minimum, uint32_t maximum) {
  auto& s = self(p);
  if (!std::isfinite(rate) || rate < 8000 || rate > 192000 || rate != std::floor(rate)
      || minimum < 1 || maximum < minimum || maximum > bus::maxFrames || s.mapper.joinable()) return false;
  s.rate = uint32_t(rate); s.stop.store(false);
  // File access and mapping occur on this control worker, never in process().
  // Once attached, the mapping stays alive until host deactivation. A daemon
  // restart reuses the same inode and advances its generation.
  const char* configured = std::getenv("S4_LINK_RECEIVER_BUS");
  const std::string name = configured ? configured : bus::path;
  try {
    s.mapper = std::thread([&s, name] {
      while (!s.stop.load()) {
        try {
          s.mapping = std::make_unique<bus::Mapping>(name, false);
          s.shared.store(s.mapping->get(), std::memory_order_release); return;
        } catch (const std::exception&) {}
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
      }
    });
  } catch (...) { return false; }
  return true;
}
bool CLAP_ABI start(const clap_plugin_t*) { return true; }
void CLAP_ABI stop(const clap_plugin_t*) {}
void CLAP_ABI reset(const clap_plugin_t* p) { self(p).reader = bus::Reader{}; }
clap_process_status CLAP_ABI process(const clap_plugin_t* p, const clap_process_t* audio) {
  if (!audio || !audio->audio_outputs_count || !audio->audio_outputs) return CLAP_PROCESS_ERROR;
  auto& out = audio->audio_outputs[0];
  if (!out.data32 || out.channel_count != 2 || !out.data32[0] || !out.data32[1]) return CLAP_PROCESS_ERROR;
  auto& s = self(p);
  s.reader.render(s.shared.load(std::memory_order_acquire), out.data32[0], out.data32[1], audio->frames_count, s.rate, bus::now());
  out.constant_mask = 0;
  return CLAP_PROCESS_CONTINUE; // remain live even when the network is silent
}
uint32_t CLAP_ABI portCount(const clap_plugin_t*, bool) { return 1; }
bool CLAP_ABI portInfo(const clap_plugin_t*, uint32_t index, bool input, clap_audio_port_info_t* info) {
  if (index || !info) return false;
  *info = {}; info->id = input ? 0 : 1; info->flags = CLAP_AUDIO_PORT_IS_MAIN;
  info->channel_count = 2; info->port_type = CLAP_PORT_STEREO; info->in_place_pair = CLAP_INVALID_ID;
  std::strncpy(info->name, input ? "Unused slot input" : "Link stereo", sizeof(info->name) - 1); return true;
}
const clap_plugin_audio_ports_t ports = {portCount, portInfo};
// OS 2.2.0 sends zero-valued CLAP parameter events. Expose no nonfunctional
// controls; all incoming events and the slot's audio input are intentionally unused.
uint32_t CLAP_ABI paramCount(const clap_plugin_t*) { return 0; }
bool CLAP_ABI paramInfo(const clap_plugin_t*, uint32_t, clap_param_info_t*) { return false; }
bool CLAP_ABI paramValue(const clap_plugin_t*, clap_id, double*) { return false; }
bool CLAP_ABI paramText(const clap_plugin_t*, clap_id, double, char*, uint32_t) { return false; }
bool CLAP_ABI paramParse(const clap_plugin_t*, clap_id, const char*, double*) { return false; }
void CLAP_ABI paramFlush(const clap_plugin_t*, const clap_input_events_t*, const clap_output_events_t*) {}
const clap_plugin_params_t params = {paramCount, paramInfo, paramValue, paramText, paramParse, paramFlush};
const void* CLAP_ABI extension(const clap_plugin_t*, const char* id) {
  if (!id) return nullptr;
  if (!std::strcmp(id, CLAP_EXT_PARAMS)) return &params;
  if (!std::strcmp(id, CLAP_EXT_AUDIO_PORTS)) return &ports;
  return nullptr;
}
void CLAP_ABI mainThread(const clap_plugin_t*) {}
uint32_t CLAP_ABI count(const clap_plugin_factory_t*) { return 1; }
const clap_plugin_descriptor_t* CLAP_ABI describe(const clap_plugin_factory_t*, uint32_t index) { return index ? nullptr : &descriptor; }
const clap_plugin_t* CLAP_ABI create(const clap_plugin_factory_t*, const clap_host_t* host, const char* id) {
  if (!host || !id || !clap_version_is_compatible(host->clap_version) || std::strcmp(id, descriptor.id)) return nullptr;
  auto* s = new (std::nothrow) Receiver;
  if (!s) return nullptr;
  s->plugin = {&descriptor, s, init, destroy, activate, deactivate, start, stop, reset, process, extension, mainThread};
  return &s->plugin;
}
const clap_plugin_factory_t factory = {count, describe, create};
bool CLAP_ABI entryInit(const char*) { return true; }
void CLAP_ABI entryDeinit() {}
const void* CLAP_ABI getFactory(const char* id) { return id && !std::strcmp(id, CLAP_PLUGIN_FACTORY_ID) ? &factory : nullptr; }
}
extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry = {CLAP_VERSION, entryInit, entryDeinit, getFactory};
