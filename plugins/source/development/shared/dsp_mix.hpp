// SPDX-License-Identifier: MIT
#pragma once
#include <cmath>
namespace esc_dsp {
// Cache the original trig expressions; share coefficients for identical stereo Mix.
struct MixGains {
 float previous[2]={-1,-1},dry[2]{},wet[2]{};
 float apply(unsigned channel,float mix,float input,float effect){
  if(mix==0)return input;
  if(mix!=previous[channel]){
   if(channel==1&&mix==previous[0]){dry[1]=dry[0];wet[1]=wet[0];}
   else{dry[channel]=std::cos(mix*float(M_PI)*.5f);wet[channel]=std::sin(mix*float(M_PI)*.5f);}
   previous[channel]=mix;
  }
  return dry[channel]*input+wet[channel]*effect;
 }
};
}
