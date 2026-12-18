// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atomic>
#include <cmath>
#include <cstdint>
#include <optional>
#include <stdexcept>

namespace s4link {
// Documented Factory clock:out_1 is a 0..1 phase ramp per beat, including
// while stopped. Estimate from sample slope, never callback arrival timing.
class RampTempo {
  float previous_=0;
  bool primed_=false;
  double sum_=0;
  unsigned count_=0;
public:
  void reset() { primed_=false;sum_=0;count_=0; }
  float process(const float* phase,size_t frames,unsigned rate) {
    if(!phase || rate<1000) { reset();return 0; }
    float result=0;
    for(size_t i=0;i<frames;++i) {
      const auto value=phase[i];
      if(!std::isfinite(value) || value<0 || value>1) { reset();continue; }
      if(!primed_) { previous_=value;primed_=true;continue; }
      double delta=double(value)-previous_;previous_=value;
      if(delta<-.5)delta+=1;
      if(delta<0 || delta>1000./(60.*rate)) { sum_=0;count_=0;continue; }
      sum_+=delta;++count_;
      if(count_>=rate/20) {
        const auto bpm=sum_*rate*60/count_;
        result=bpm>=20 && bpm<=999?float(bpm):0;
        sum_=0;count_=0;
      }
    }
    return result;
  }
};
class TempoPublisher {
  float candidate_=0,stable_=0;
  uint64_t previous_=0;
  unsigned consistent_=0;
public:
  std::optional<double> update(float bpm,uint64_t serial,bool fresh,double linkBpm) {
    if(!fresh) { consistent_=0;stable_=0;candidate_=0;return {}; }
    if(serial!=previous_) {
      previous_=serial;
      const auto rounded=float(std::round(bpm*100.)/100.);
      if(rounded<20 || rounded>999 || !std::isfinite(rounded))return {};
      if(std::abs(rounded-candidate_)>.02f) { candidate_=rounded;consistent_=1;stable_=0; }
      else if(++consistent_>=2)stable_=candidate_;
    }
    // Explicit S-4 tempo authority: keep its stable tempo if another peer
    // changes Link. No return MIDI-clock ticks are emitted in this mode.
    if(stable_ && std::abs(linkBpm-stable_)>.02)return stable_;
    return {};
  }
};
}
