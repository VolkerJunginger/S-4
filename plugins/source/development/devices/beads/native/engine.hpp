// ESC_CODE S-4 adapter around the pinned original Beads stereo processor.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <new>
#include "../../../shared/dsp_mix.hpp"
#include "beads/dsp/processor.h"
#include "stmlib/utils/random.h"
#include "resampler.hpp"
#include "../../../shared/grain_sample_view.hpp"
#include "../../../shared/grain_sample_live_view.hpp"
#include "../../../shared/grain_sample_window.hpp"
#include "../../../shared/grain_sample_audio.hpp"
namespace esc_beads {
using esc_dsp::SampleView;
using esc_dsp::SampleWindow;
constexpr unsigned count=17;
constexpr float defaults[count]={15,70,0,85,50,50,0,15,0,0,0,0,1,0,0,0,0};
class Engine {
 alignas(beads::Processor) unsigned char storage[sizeof(beads::Processor)]{};
 beads::Processor& processor;
 alignas(16) std::array<uint8_t,512*1024> large{};
 alignas(16) std::array<uint8_t,256*1024> small{};
 alignas(16) std::array<uint16_t,32768> reverb{};
 Resampler<2,3> down32L{.30},down32R{.30};
 Resampler<3,2> up32L{.45},up32R{.45};
 Resampler<1,2> down24L{.225},down24R{.225};
 Resampler<2,1> up24L{.45},up24R{.45};
 beads::FloatFrame input[12]{},output[12]{};
 float queueL[256]{},queueR[256]{};
 unsigned block=0,blockSize=12;
 uint64_t read=0,write=48;
 int quality=0;
 float sampleRate=48000;
 float values[count][2]{};
 float mix[2]={.5f,.5f};
 esc_dsp::MixGains mixGains;
 uint32_t randomState=0x21f0aaad;
 double clockPhase=0;
 float clockBpm=0;bool clockValid=false;
 stmlib::GateFlags previousClock=stmlib::GATE_FLAG_LOW;
 unsigned seedSamples=0;
 const esc_dsp::GrainSample* sample=nullptr;
 unsigned dryCursor=0;
 unsigned imported=0;
 SampleWindow window;
 esc_dsp::LiveHistory<32> liveHistory;

 bool wetReady=false;
 float windowControl=-1.f;
 float wetGain=0.f,wetHold[2]{};

 SampleWindow selectedWindow(unsigned rate) const {
  const float safety=float(beads::DelayGrain::head_crossing_safety_zone+1);
  return SampleWindow::select(unsigned(sample->pcm.left.size()),rate,processor.SampleCapacity(),
                              common(16)*.01f,safety);
 }

 bool prepareSample(unsigned rate){
  const float requested=common(16);
  if(!window.capacity||requested!=windowControl){
   const auto next=selectedWindow(rate);
   windowControl=requested;
   if(window.capacity!=next.capacity||window.offset!=next.offset){
    window=next;
    imported=0;
    wetReady=false;
    processor.BeginSampleWindow();
   }
  }
  if(imported==window.capacity)return true;
  const unsigned end=std::min(window.capacity,imported+512);
  for(;imported<end;++imported){
   unsigned frame=window.offset+imported%window.length;
   processor.WriteSampleFrame({sample->read(frame,rate,false),sample->read(frame,rate,true)});
  }
  return imported==window.capacity;
 }
 float common(unsigned i)const{return (values[i][0]+values[i][1])*.5f;}
 static float clean(float x){return std::isfinite(x)?x:0;}
 void configure(int q){
  imported=0;window={};wetReady=false;
  quality=q;processor.Configure(beads::Processor::Media(3-q/2),q&1);
  sampleRate=processor.sample_rate();blockSize=unsigned(sampleRate)/4000;
  block=0;read=0;write=48;std::fill_n(queueL,256,0);std::fill_n(queueR,256,0);
  down32L.reset();down32R.reset();up32L.reset();up32R.reset();
  down24L.reset();down24R.reset();up24L.reset();up24R.reset();
  previousClock=stmlib::GATE_FLAG_LOW;clockPhase=0;
 }
 template<unsigned Rate> void render(){
  uint32_t saved=stmlib::Random::state();stmlib::Random::Seed(randomState);
  beads::Parameters p{};
  p.time={common(0)*.01f,common(8)*.01f,0,false};
  p.size={common(1)*.01f,common(9)*.01f,0,false};
  p.pitch={common(2),common(10)*.01f,0,false};
  p.shape={common(4)*.01f,common(11)*.01f,0,false};
  p.monophonic_mode=false;
  beads::ModulatedParameter density{common(3)*.01f,0};
  beads::Processor::MixParameters blend{common(6)*.01f,1,common(7)*.01f,false};
  bool frozen[12]{};stmlib::GateFlags clock[12]{};
  for(unsigned i=0;i<blockSize;++i){
   frozen[i]=sample||values[14][0]>.5f;
   clockPhase+=clockBpm/(60*sampleRate);if(clockPhase>=1)clockPhase-=1;
   bool high=clockPhase<.01;
   clock[i]=previousClock=stmlib::ExtractGateFlags(previousClock,high);
  }
  auto state=values[13][0]==1?(seedSamples?beads::SEED_BUTTON_STATE_ON:beads::SEED_BUTTON_STATE_OFF):beads::SEED_BUTTON_STATE_LOCKED;
  if(!sample||prepareSample(Rate/processor.ratio())){
   if(sample){
    wetReady=true;
    if(!processor.IsSampleDelayMode())p.time.base=window.time(p.time.base,dryCursor,values[14][0]>.5f);
    p.sample_delay_start=window.capacity-window.first;
    p.sample_delay_end=window.capacity-window.last;
   }
   processor.Process(state,values[15][0]>.5f&&clockValid?clock:nullptr,frozen,density,p,blend,input,output,blockSize);
   seedSamples=seedSamples>12?seedSamples-12:0;
  }else std::fill_n(output,blockSize,beads::FloatFrame{}); // 4kHz blocks,125ms at6000/12.
  randomState=stmlib::Random::state();stmlib::Random::Seed(saved);
  for(unsigned i=0;i<blockSize;++i){
   float l[2]{},r[2]{};unsigned nl=0,nr=0;
   if constexpr(Rate==32000){up32L.push(output[i].l,[&](float v){l[nl++]=v;});up32R.push(output[i].r,[&](float v){r[nr++]=v;});}
   else if constexpr(Rate==24000){up24L.push(output[i].l,[&](float v){l[nl++]=v;});up24R.push(output[i].r,[&](float v){r[nr++]=v;});}
   else {l[nl++]=output[i].l;r[nr++]=output[i].r;}
   for(unsigned j=0;j<nl;++j){queueL[write%256]=l[j];queueR[write%256]=r[j];++write;}
  }
 }
 public:
 Engine():processor(*new(storage) beads::Processor){
  for(unsigned i=0;i<count;++i)values[i][0]=values[i][1]=defaults[i];
  uint8_t* buffers[]={large.data(),large.data()+256*1024,small.data()};
  auto saved=stmlib::Random::state();stmlib::Random::Seed(randomState);
  processor.Init(buffers,reverb.data());configure(0);
  randomState=stmlib::Random::state();stmlib::Random::Seed(saved);
 }
 ~Engine(){processor.~Processor();}
 Engine(const Engine&)=delete;Engine& operator=(const Engine&)=delete;
 void set(unsigned i,float l,float r){
  if(i>=count||!std::isfinite(l)||!std::isfinite(r))return;
  float lo=i==2?-24:i>=8&&i<=11?-100:i==12?1:0;
  float hi=i==2?24:i==12?8:i==13?2:(i==14||i==15)?1:100;
  if(i>=12&&i<=15){l=std::floor(l+.5f);r=std::floor(r+.5f);}
  values[i][0]=std::clamp(l,lo,hi);values[i][1]=std::clamp(r,lo,hi);
 }
 void hostClock(float bpm,double phase,bool valid){
  valid=valid&&std::isfinite(bpm)&&bpm>=5&&bpm<=999&&std::isfinite(phase);
  if(valid){phase-=std::floor(phase);double error=phase-clockPhase;error-=std::floor(error+.5);
   clockPhase=clockValid?clockPhase+std::clamp(error,-.002,.002):phase;clockPhase-=std::floor(clockPhase);clockBpm=bpm;
  }clockValid=valid;
 }
 void useSample(const esc_dsp::GrainSample& source){sample=&source;dryCursor=0;window={};wetReady=false;}
 SampleView sampleView(bool playing) const {
  SampleView view;
  if(!sample)return view;
  const int wanted=int(values[12][0])-1;
  const unsigned rate=unsigned(sampleRate)/processor.ratio();
  const auto selected=selectedWindow(rate);
  const unsigned frames=unsigned(sample->pcm.left.size());
  const auto range=selected.playbackRange(frames);
  const unsigned position=range.constrain(dryCursor);
  view.playhead=float(position)/float(frames);
  view.windowStart=selected.position(0.f);
  view.windowEnd=selected.position(float(selected.length));
  view.target=processor.IsSampleDelayMode()?-1.f:selected.target(selected.time(common(0)*.01f,position,values[14][0]>.5f));
  if(!playing||!wetReady||wanted!=quality||selected.offset!=window.offset)return view;
  size_t slot=0;
  processor.VisitActiveGrains([&](float first,float head,float last){
   if(slot<view.grains.size())view.grains[slot++]=SampleView::packGrain(
       first,head,last,float(window.capacity),float(window.length),window.axis,float(window.offset));
  });
  return view;
 }
 SampleView liveView(esc_dsp::LivePeaks& peaks) const {
  SampleView view;
  view.target=-1.f;
  processor.VisitRecording([&](const auto& recording,unsigned decimation){
   const unsigned capacity=recording.MAX_DELAY;
   const unsigned axis=32*unsigned(sampleRate)/decimation;
   esc_dsp::readLivePeaks(peaks,capacity,axis,[&](unsigned delay){
    return recording.template Read<beads::INTERPOLATION_ZOH>(int(delay),0.f);
   });
   view.playhead=1.f;
   view.windowStart=1.f-float(capacity)/float(axis);
   liveHistory.readOlder(peaks,view.windowStart);
   size_t slot=0;
   processor.VisitActiveGrains([&](float,float head,float last){
    if(slot<view.grains.size())view.grains[slot++]=SampleView::packGrain(
        head,head,last,float(capacity),float(capacity),float(axis),float(axis-capacity));
   });
  });
  return view;
 }
 void trigger(){seedSamples=6000;}
 bool toggleFreeze(){bool next=values[14][0]<.5f;set(14,float(next),float(next));return next;}
 void process(const float* l,const float* r,float* a,float* b,unsigned n){
  if(!sample&&values[14][0]<.5f)liveHistory.capture(l,r,n);
  int wanted=int(values[12][0])-1;if(wanted!=quality)configure(wanted);
  if(sampleRate==48000)processRate<48000>(l,r,a,b,n);
  else if(sampleRate==32000)processRate<32000>(l,r,a,b,n);
  else processRate<24000>(l,r,a,b,n);
 }
private:
 template<unsigned Rate> void processRate(const float* l,const float* r,float* a,float* b,unsigned n){
  esc_dsp::SamplePlaybackRange range;
  if(sample){
   range=selectedWindow(Rate/processor.ratio()).playbackRange(unsigned(sample->pcm.left.size()));
   dryCursor=range.constrain(dryCursor);
  }
  const float mixTarget[2]={values[5][0]*.01f,values[5][1]*.01f};
  for(unsigned k=0;k<n;++k){float dry[2]={clean(l[k]),clean(r[k])};
   for(unsigned s=0;s<2;++s)mix[s]+=std::clamp(mixTarget[s]-mix[s],-1.f/480,1.f/480);
   float dl[1]{},dr[1]{};unsigned nl=0;
   if constexpr(Rate==32000){down32L.push(std::clamp(dry[0],-1.f,1.f),[&](float v){dl[nl++]=v;});down32R.push(std::clamp(dry[1],-1.f,1.f),[&](float v){dr[0]=v;});}
   else if constexpr(Rate==24000){down24L.push(std::clamp(dry[0],-1.f,1.f),[&](float v){dl[nl++]=v;});down24R.push(std::clamp(dry[1],-1.f,1.f),[&](float v){dr[0]=v;});}
   else {dl[nl++]=std::clamp(dry[0],-1.f,1.f);dr[0]=std::clamp(dry[1],-1.f,1.f);}
   if(nl){input[block]={dl[0],dr[0]};if(++block==blockSize){render<Rate>();block=0;}}
   float wet[2]={0,0};if(read<write){wet[0]=queueL[read%256];wet[1]=queueR[read%256];++read;}
   // Keep the original-file playback at 48 kHz regardless of wet quality.
   if(sample){
    sample->nextDryFrame(dryCursor,range.begin,range.end,dry);
    // Keep the dry loop continuous while the selected wet window is filled.
    wetGain=std::clamp(wetGain+(wetReady?1.f:-1.f)/240.f,0.f,1.f);
    for(unsigned s=0;s<2;++s){
     if(wetReady)wetHold[s]=wet[s];
     wet[s]=wetHold[s]*wetGain;
    }
   }
   float out[2];for(unsigned s=0;s<2;++s){float m=mix[s];out[s]=mixGains.apply(s,m,dry[s],wet[s]);}
   a[k]=out[0];b[k]=out[1];
  }
 }
};
}
