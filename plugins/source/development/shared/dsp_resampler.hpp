// SPDX-License-Identifier: MIT
#pragma once
#include <array>
#include <cmath>
namespace esc_dsp {
// Same48-tap FIR and summation order; mirrored contiguous newest-to-oldest window.
template<unsigned L,unsigned M> class Resampler {
 std::array<float,128> history{};
 float taps[L][48]{};
 unsigned head=0,phase=0;
public:
 explicit Resampler(double cutoff){
  static_assert(L>0&&M>0,"positive conversion ratio");
  for(unsigned p=0;p<L;++p){double total=0;
   for(unsigned k=0;k<48;++k){double t=double(k)-23.0+double(p)/L;
    double sinc=std::abs(t)<1e-10?2*cutoff:std::sin(2*M_PI*cutoff*t)/(M_PI*t);
    double window=.42-.5*std::cos(2*M_PI*k/47)+.08*std::cos(4*M_PI*k/47);
    taps[p][k]=float(sinc*window);total+=taps[p][k];}
   for(float& tap:taps[p])tap/=float(total);
  }
 }
 void reset(){history.fill(0);head=phase=0;}
 template<class Emit> void push(float sample,Emit emit){
  head=(head-1)&63;history[head]=history[head+64]=sample;
  const float* window=history.data()+head;
  while(phase<L){float y=0;
#if defined(__clang__)
#pragma clang loop vectorize(disable) interleave(disable)
#elif defined(__GNUC__)
#pragma GCC novector
#endif
   for(unsigned k=0;k<48;++k)y+=window[k]*taps[phase][k];
   emit(y);phase+=M;
  }
  phase-=L;
 }
};
}
