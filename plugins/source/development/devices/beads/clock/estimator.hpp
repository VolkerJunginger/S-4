// SPDX-License-Identifier: BSD-3-Clause
#pragma once
#include <cmath>
#include <cstddef>

namespace bitsclock {
// Factory clock:out_1 is the observed 0..1 ramp per beat. Do not infer BPM
// from arrival times or assume clock:out_2's counting format.
class Estimator {
  float previous_ = 0;
  bool primed_ = false;
  double sum_ = 0;
  unsigned count_ = 0;
public:
  void reset() { primed_ = false; sum_ = 0; count_ = 0; }
  float process(const float* phase, size_t frames, unsigned rate) {
    if (!phase || !rate) { reset(); return 0; }
    float result = 0;
    for (size_t i = 0; i < frames; ++i) {
      const float value = phase[i];
      if (!std::isfinite(value) || value < 0 || value > 1) { reset(); continue; }
      if (!primed_) { previous_ = value; primed_ = true; continue; }
      double delta = double(value) - previous_;
      previous_ = value;
      if (delta < -.5) delta += 1;
      if (delta < 0 || delta > 1000. / (60. * rate)) {
        sum_ = 0; count_ = 0; continue;
      }
      sum_ += delta; ++count_;
      if (count_ >= rate / 20) {
        const double bpm = sum_ * rate * 60 / count_;
        result = bpm >= 5 && bpm <= 999 ? float(bpm) : 0;
        sum_ = 0; count_ = 0;
      }
    }
    return result;
  }
};
}
