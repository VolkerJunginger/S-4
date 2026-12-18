// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <jack/jack.h>
#include <dlfcn.h>
#include <stdexcept>

// JACK is loaded at runtime: --sdk-check and --list need no audio server.
// Function signatures come from the pinned official JACK headers, never a
// hand-written approximation of the platform ABI.
class Jack {
  void* library_ = nullptr;
public:
#define S4_JACK_FUNCTIONS(X) \
  X(client_open) X(client_close) X(activate) X(deactivate) X(port_register) \
  X(port_get_buffer) X(port_name) X(set_process_callback) X(get_sample_rate) \
  X(get_buffer_size) X(get_cycle_times) X(get_time) X(connect) X(port_by_name) \
  X(port_get_all_connections) X(free) X(on_shutdown) X(set_xrun_callback) \
  X(port_get_latency_range)
#define DECLARE(name) decltype(&jack_##name) name = nullptr;
  S4_JACK_FUNCTIONS(DECLARE)
#undef DECLARE
  Jack() {
#ifdef __APPLE__
    library_ = dlopen("libjack.0.dylib", RTLD_NOW | RTLD_LOCAL);
#else
    library_ = dlopen("libjack.so.0", RTLD_NOW | RTLD_LOCAL);
#endif
    if (!library_) throw std::runtime_error("JACK library unavailable");
    try {
#define LOAD(name) name = reinterpret_cast<decltype(name)>(dlsym(library_, "jack_" #name)); if (!name) throw std::runtime_error("JACK missing " #name);
      S4_JACK_FUNCTIONS(LOAD)
#undef LOAD
    } catch (...) { dlclose(library_); library_ = nullptr; throw; }
  }
  ~Jack() { if (library_) dlclose(library_); }
  Jack(const Jack&) = delete;
  Jack& operator=(const Jack&) = delete;
};
