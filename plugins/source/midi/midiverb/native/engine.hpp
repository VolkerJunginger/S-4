// SPDX-License-Identifier: GPL-3.0-only
// S-4 adapter; DASP execution and LFOs are thement's unmodified reference.
#pragma once
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#define ARRAY_SIZE(x) (sizeof(x)/sizeof((x)[0]))
#include "../reference/dasp16.h"
#include "../reference/lfo.h"
#undef ARRAY_SIZE
namespace mv {
struct Bank { const char* file; size_t size; uint32_t crc; int first,count,offset,shift; };
inline constexpr Bank banks[]={{"midiverb.bin",16384,0xde8ca203,1,63,0,2},{"midiverb2.bin",32768,0x2dd24b56,0,100,0x1c00,1},{"midifex.bin",16384,0x098cc1b4,1,64,0,2}};
inline uint32_t crc32(const uint8_t* bytes,size_t n) {
 uint32_t crc=~0u;
 for(size_t i=0;i<n;++i){crc^=bytes[i];for(int bit=0;bit<8;++bit)crc=(crc>>1)^(0xedb88320u&(0u-(crc&1)));}
 return ~crc;
}
struct Roms {
 std::array<std::array<uint8_t,32768>,3> data{}; std::array<bool,3> ready{};
 // Construction/loading only: never called from a DSP callback.
 bool load(int bank,const std::string& folder) {
  ready[bank]=false; const auto& b=banks[bank];
  std::ifstream f(folder+"/"+b.file,std::ios::binary);
  if(!f.read(reinterpret_cast<char*>(data[bank].data()),b.size))return false;
  char extra;if(f.get(extra))return false;
  return ready[bank]=crc32(data[bank].data(),b.size)==b.crc;
 }
 void loadAll(const std::string& folder){for(int i=0;i<3;++i)load(i,folder);}
};
inline float finite(float x){return std::isfinite(x)?x:0.f;}
inline int bounded(float x,int lo,int hi){return int(std::round(std::clamp(finite(x),float(lo),float(hi))));}
struct Filter {
 double z1=0,z2=0,b0=1,b1=0,b2=0,a1=0,a2=0;
 void set(double hz,double rate){double k=std::tan(3.141592653589793*hz/rate),n=1/(1+1.4142135623730951*k+k*k);b0=k*k*n;b1=2*b0;b2=b0;a1=2*(k*k-1)*n;a2=(1-1.4142135623730951*k+k*k)*n;}
 float run(float x){double y=b0*x+z1;z1=b1*x-a1*y+z2;z2=b2*x-a2*y;return float(y);}
 void clear(){z1=z2=0;}
};
struct Voice {
 Machine machine{}; Lfo lfo1{},lfo2{};LfoPatch* patch=nullptr;unsigned ticks=0;
 void select(const Roms& roms,int bank,int program) {
  machine={};patch=nullptr;ticks=0;
  const auto& b=banks[bank];machine.memory_shift=b.shift;
  std::memcpy(machine.program,roms.data[bank].data()+b.offset+program*256,256);
  if(bank==1){std::memcpy(machine.interpolation_patch_table,roms.data[bank].data()+0x1b00,256);init_lfo_for_program(program,&lfo1,&lfo2,&patch);}
 }
 Sample tick(float input) {
  Sample out{};int16_t in=int16_t(std::round(std::clamp(input,-1.f,4095.f/4096)*4096));
  run_machine_tick(&machine,in,&out);
  if(patch && (++ticks%8)==0){auto a=lfo1.update(&lfo1)|(uint32_t(patch->top1)<<16);auto b=lfo2.update(&lfo2)|(uint32_t(patch->top2)<<16);patch_machine(&machine,a,b,patch->next_instr_opcode);}
  return out;
 }
};
// Shared bank/program are discrete; remaining controls accept stereo modulation.
// bank, program index, feedback %, cutoff Hz, wet %, width %, input dB, output dB.
struct Engine {
 Roms roms; Voice voice[2]; float parameter[8][2]={{0,0},{0,0},{0,0},{10000,10000},{50,50},{100,100},{0,0},{0,0}};
 Filter input[2],output[2],tone[2];
 int bank=-1,program=-1;double phase=0,rate=48000;float priorInput[2]{},wet[2]{},feedback[2]{},mix[2]{.5,.5};float cutoff[2]{};
 bool valid=false;
 void sampleRate(double sr){rate=sr;valid=bank>=0 && roms.ready[bank] && sr>=32000;for(auto& f:input)f.set(std::min(9000.,sr*.2),sr);for(auto& f:output)f.set(std::min(9000.,sr*.2),sr);cutoff[0]=cutoff[1]=0;}
 void select(){
  int b=bounded(parameter[0][0],0,2),p=bounded(parameter[1][0],0,banks[b].count-1);
  if(b==bank && p==program)return;
  bank=b;program=p;valid=roms.ready[b] && rate>=32000;phase=0;
  for(int c=0;c<2;++c){if(valid)voice[c].select(roms,b,p);input[c].clear();output[c].clear();tone[c].clear();priorInput[c]=wet[c]=feedback[c]=0;}
 }
 void process(const float* inL,const float* inR,float* outL,float* outR,int n){
  select();
  for(int c=0;c<2;++c){float hz=std::clamp(finite(parameter[3][c]),200.f,11000.f);if(hz!=cutoff[c]){tone[c].set(std::min(double(hz),rate*.45),rate);cutoff[c]=hz;}}
  float gain[2],level[2],fb[2],target[2],width[2];
  for(int c=0;c<2;++c){gain[c]=std::pow(10.f,std::clamp(finite(parameter[6][c]),-24.f,12.f)/20);level[c]=std::pow(10.f,std::clamp(finite(parameter[7][c]),-24.f,6.f)/20);fb[c]=std::clamp(finite(parameter[2][c]),0.f,95.f)*.01f;target[c]=std::clamp(finite(parameter[4][c]),0.f,100.f)*.01f;width[c]=std::clamp(finite(parameter[5][c]),0.f,100.f)*.01f;}
  double step=23437.5/rate;
  for(int i=0;i<n;++i){
   // Snapshot both before writing: Pd may alias buffers.
   float dry[2]={finite(inL[i]),finite(inR[i])};
   if(!valid){outL[i]=dry[0];outR[i]=dry[1];continue;}
   float filtered[2]={input[0].run(dry[0]*gain[0]),input[1].run(dry[1]*gain[1])};
   phase+=step;
   if(phase>=1){phase-=1;float t=float(1-phase/step);Sample a=voice[0].tick(priorInput[0]+t*(filtered[0]-priorInput[0])+fb[0]*feedback[0]);Sample b=voice[1].tick(priorInput[1]+t*(filtered[1]-priorInput[1])+fb[1]*feedback[1]);
    // Two independent input histories, original left/right output tap orientation.
    wet[0]=std::clamp(float(a.s[0])/4096,-1.f,1.f);wet[1]=std::clamp(float(b.s[1])/4096,-1.f,1.f);feedback[0]=wet[0];feedback[1]=wet[1];
   }
   priorInput[0]=filtered[0];priorInput[1]=filtered[1];
   float l=tone[0].run(output[0].run(wet[0])),r=tone[1].run(output[1].run(wet[1])),mid=(l+r)*.5f;
   float w[2]={width[0]==1?l:mid+width[0]*(l-mid),width[1]==1?r:mid+width[1]*(r-mid)};
   for(int c=0;c<2;++c){mix[c]+=.002f*(target[c]-mix[c]);if(target[c]==0 && mix[c]<1e-6f)mix[c]=0;float result=(dry[c]*(1-mix[c])+w[c]*mix[c])*level[c];(c?outR:outL)[i]=result;}
  }
 }
};
}
