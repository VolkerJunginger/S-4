#pragma once
#include <array>
#include <cmath>
#include <cstdint>
namespace esc_beads {
template<unsigned L,unsigned M> class Resampler {
 std::array<float,64> history{};
 float taps[L][48]{};
 uint64_t pushed=0,next=0;
 public:
 explicit Resampler(double cutoff) {
  for(unsigned phase=0;phase<L;++phase){double total=0;
   for(unsigned k=0;k<48;++k){double t=double(k)-23.0+double(phase)/L;
    double sinc=std::abs(t)<1e-10?2*cutoff:std::sin(2*M_PI*cutoff*t)/(M_PI*t);
    double window=.42-.5*std::cos(2*M_PI*k/47)+.08*std::cos(4*M_PI*k/47);
    taps[phase][k]=float(sinc*window);total+=taps[phase][k];}
   for(float& tap:taps[phase])tap/=float(total);
  }
 }
 void reset(){history.fill(0);pushed=next=0;}
 template<class Emit> void push(float sample,Emit emit){
  history[pushed%64]=sample;
  while(next/L<=pushed){unsigned phase=next%L;uint64_t at=next/L;float y=0;
   for(unsigned k=0;k<48;++k)if(at>=k)y+=history[(at-k)%64]*taps[phase][k];
   emit(y);next+=M;
  }++pushed;
 }
};
}
