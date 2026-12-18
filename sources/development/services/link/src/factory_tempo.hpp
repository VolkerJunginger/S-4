// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "factory_tempo_core.hpp"
#include "jack.hpp"
namespace s4link {
class FactoryTempo {
  Jack jack_;
  jack_client_t* client_=nullptr;
  jack_port_t* phase_=nullptr;
  unsigned rate_=0;
  RampTempo estimator_;
  std::atomic<bool> failed_{false};
  std::atomic<float> bpm_{0};
  std::atomic<uint64_t> serial_{0};
  uint64_t seen_=0;
  int64_t last_=0;
  bool active_=false;
  int process(jack_nframes_t n) noexcept {
    if(failed_.load())return 0;
    if(jack_.get_sample_rate(client_)!=rate_) { failed_.store(true);return 0; }
    const auto* phase=static_cast<const float*>(jack_.port_get_buffer(phase_,n));
    const auto bpm=estimator_.process(phase,n,rate_);
    if(bpm>0) { bpm_.store(bpm);serial_.fetch_add(1); }
    return 0;
  }
public:
  explicit FactoryTempo() {
    static_assert(std::atomic<float>::is_always_lock_free);
    jack_status_t status{};
    client_=jack_.client_open("s4-link-tempo",static_cast<jack_options_t>(JackNoStartServer|JackUseExactName),&status);
    if(!client_)throw std::runtime_error("Waiting for Factory JACK clock");
    try {
      rate_=jack_.get_sample_rate(client_);
      phase_=jack_.port_register(client_,"phase",JACK_DEFAULT_AUDIO_TYPE,JackPortIsInput,0);
      if(!rate_ || !phase_)throw std::runtime_error("Cannot register Factory clock monitor");
      if(jack_.set_process_callback(client_,[](jack_nframes_t n,void* p){return static_cast<FactoryTempo*>(p)->process(n);},this))
        throw std::runtime_error("Cannot register Factory clock callback");
      jack_.on_shutdown(client_,[](void* p){static_cast<FactoryTempo*>(p)->failed_.store(true);},this);
      if(jack_.activate(client_))throw std::runtime_error("Cannot activate Factory clock monitor");
      active_=true;
    } catch(...) { jack_.client_close(client_);client_=nullptr;throw; }
  }
  ~FactoryTempo() { if(client_) { if(active_ && !failed_.load())jack_.deactivate(client_);jack_.client_close(client_); } }
  void check() {
    if(failed_.load())throw std::runtime_error("Factory clock monitor disconnected/rate changed");
    if(jack_.port_by_name(client_,"clock:out_1"))
      jack_.connect(client_,"clock:out_1",jack_.port_name(phase_));
  }
  struct Reading { float bpm;uint64_t serial;bool fresh; };
  Reading reading(int64_t now) {
    const auto serial=serial_.load();
    if(serial!=seen_) { seen_=serial;last_=now; }
    return {bpm_.load(),serial,serial && now>=last_ && now-last_<300000};
  }
};
}
