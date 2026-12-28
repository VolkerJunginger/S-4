// ESC_CODE S-4 adapter; Mutable Instruments DSP remains in upstream/.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <new>
#include "clouds/dsp/granular_processor.h"
#include "stmlib/utils/random.h"
namespace esc_clouds {
constexpr unsigned count=16;
constexpr float defaults[count]={50,50,0,75,50,50,0,0,50,20,1,0,0,0,0,0};
// Bounded causal polyphase FIR. No allocation, locks or I/O after construction.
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
 template<class Emit> void push(float sample,Emit emit){
  history[pushed%64]=sample;
  while(next/L<=pushed){unsigned phase=next%L;uint64_t at=next/L;float y=0;
   for(unsigned k=0;k<48;++k)if(at>=k)y+=history[(at-k)%64]*taps[phase][k];
   emit(y);next+=M;
  }++pushed;
 }
};
class Engine {
 // Value-initialization is essential: upstream firmware uses zeroed static RAM.
 alignas(clouds::GranularProcessor) unsigned char processorMemory[sizeof(clouds::GranularProcessor)]{};
 clouds::GranularProcessor& processor;
 alignas(16) std::array<uint8_t,118784> large{};
 alignas(16) std::array<uint8_t,65536-128> small{};
 Resampler<2,3> downL{.30},downR{.30};
 Resampler<3,2> upL{.45},upR{.45};
 clouds::ShortFrame input[32]{},output[32]{};
 float queueL[256]{},queueR[256]{};
 unsigned block=0;
 uint64_t read=0,write=0;
 float values[count][2]{};
 float inputGain[2]={1,1},outputGain[2]={1,1},mix[2]={.5f,.5f};
 float inputTarget[2]={1,1},outputTarget[2]={1,1};
 uint32_t randomState=0x21f0aaad;
 bool pendingTrigger=false;
 float common(unsigned i)const{return (values[i][0]+values[i][1])*.5f;}
 static float clean(float x){return std::isfinite(x)?x:0;}
 static int16_t pcm(float x){return int16_t(std::clamp(clean(x),-1.f,32767.f/32768.f)*32768.f);}
 void render(){
  // stmlib's firmware RNG is static. Save/restore it per instance and per
  // thread (portable overlay), so separate Pd audio threads cannot race.
  uint32_t saved=stmlib::Random::state();stmlib::Random::Seed(randomState);
  processor.set_playback_mode(clouds::PlaybackMode(int(values[10][0])-1));
  processor.set_quality(int(values[11][0]));
  processor.Prepare();
  auto* p=processor.mutable_parameters();
  p->position=common(0)*.01f;p->size=common(1)*.01f;p->pitch=common(2);
  p->density=common(3)*.01f;p->texture=common(4)*.01f;p->dry_wet=1;
  p->feedback=common(6)*.01f;p->freeze=values[7][0]>.5f;
  p->stereo_spread=common(8)*.01f;p->reverb=common(9)*.01f;
  p->gate=values[14][0]>.5f;p->trigger=pendingTrigger;pendingTrigger=false;
  processor.Process(input,output,32);
  randomState=stmlib::Random::state();stmlib::Random::Seed(saved);
  for(unsigned i=0;i<32;++i){
   float l[2]{},r[2]{};unsigned nl=0,nr=0;
   upL.push(output[i].l/32768.f,[&](float v){l[nl++]=v;});
   upR.push(output[i].r/32768.f,[&](float v){r[nr++]=v;});
   for(unsigned j=0;j<nl;++j){queueL[write%256]=l[j];queueR[write%256]=r[j];++write;}
  }
 }
 public:
 Engine():processor(*new(processorMemory) clouds::GranularProcessor){
  for(unsigned i=0;i<count;++i)values[i][0]=values[i][1]=defaults[i];
  processor.Init(large.data(),large.size(),small.data(),small.size());
  processor.set_playback_mode(clouds::PLAYBACK_MODE_GRANULAR);processor.Prepare();
  // Fixed initial delay keeps the output FIFO nonempty across 32-frame quanta.
  write=96;
 }
 ~Engine(){processor.~GranularProcessor();}
 Engine(const Engine&)=delete;Engine& operator=(const Engine&)=delete;
 void set(unsigned i,float l,float r){
  if(i>=count||!std::isfinite(l)||!std::isfinite(r))return;
  float lo=i==2?-24.f:(i==12||i==13)?-24.f:i==10?1.f:0.f;
  float hi=i==2?24.f:i==10?4.f:i==11?3.f:(i==7||i==14||i==15)?1.f:(i==12||i==13)?12.f:100.f;
  if(i==7||i==10||i==11||i==14||i==15){l=std::floor(l+.5f);r=std::floor(r+.5f);}
  values[i][0]=std::clamp(l,lo,hi);values[i][1]=std::clamp(r,lo,hi);
  if(i==12||i==13)for(unsigned s=0;s<2;++s)(i==12?inputTarget[s]:outputTarget[s])=std::pow(10.f,values[i][s]/20.f);
 }
 void trigger(){pendingTrigger=true;}
 bool toggleFreeze(){bool next=values[7][0]<.5f;set(7,float(next),float(next));return next;}
 void process(const float* l,const float* r,float* a,float* b,unsigned n){
  for(unsigned k=0;k<n;++k){float dry[2]={clean(l[k]),clean(r[k])};
   for(unsigned s=0;s<2;++s){inputGain[s]+=.002f*(inputTarget[s]-inputGain[s]);outputGain[s]+=.002f*(outputTarget[s]-outputGain[s]);mix[s]+=std::clamp(values[5][s]*.01f-mix[s],-1.f/480,1.f/480);}
   float dl[1]{},dr[1]{};unsigned nl=0;
   downL.push(dry[0]*inputGain[0],[&](float v){dl[nl++]=v;});
   downR.push(dry[1]*inputGain[1],[&](float v){dr[0]=v;});
   if(nl){input[block]={pcm(dl[0]),pcm(dr[0])};if(++block==32){render();block=0;}}
   float wet[2]={0,0};if(read<write){wet[0]=queueL[read%256];wet[1]=queueR[read%256];++read;}
   float out[2];for(unsigned s=0;s<2;++s){float m=mix[s];out[s]=values[15][0]>.5f?dry[s]:outputGain[s]*(m==0?dry[s]:std::cos(m*float(M_PI)*.5f)*dry[s]+std::sin(m*float(M_PI)*.5f)*wet[s]);}
   a[k]=out[0];b[k]=out[1];
  }
 }
};
}
