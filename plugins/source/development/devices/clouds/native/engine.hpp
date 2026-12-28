// ESC_CODE S-4 adapter; Mutable Instruments DSP remains in upstream/.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <new>
#include "../../../shared/dsp_resampler.hpp"
#include "../../../shared/dsp_mix.hpp"
#include "../../../shared/grain_sample_audio.hpp"
#include "../../../shared/grain_sample_window.hpp"
#include "../../../shared/grain_sample_view.hpp"
#include "../../../shared/grain_sample_live_view.hpp"
#include "clouds/dsp/granular_processor.h"
#include "stmlib/utils/random.h"
namespace esc_clouds {
using esc_dsp::SampleView;
using esc_dsp::SampleWindow;
constexpr unsigned count=17;
constexpr unsigned startControl=16;
constexpr float defaults[startControl]={50,50,0,75,50,50,0,0,50,20,1,0,0,0,0,0};
template<unsigned L,unsigned M> using Resampler=esc_dsp::Resampler<L,M>;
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
 float values[startControl][2]{};
 float inputGain[2]={1,1},outputGain[2]={1,1},mix[2]={.5f,.5f};
 float inputTarget[2]={1,1},outputTarget[2]={1,1};
 esc_dsp::MixGains mixGains;
 uint32_t randomState=0x21f0aaad;
 bool pendingTrigger=false;
 const esc_dsp::GrainSample* sample=nullptr;
 unsigned dryCursor=0;
 unsigned imported=0,spectralCursor=0;
 int sampleQuality=-1;
 bool sampleSpectral=false,wetReady=false;
 float windowControl=-1.f,start=0.f;
 SampleWindow window;
 float wetGain=0.f,wetHold[2]{};

 // The phase vocoder has no granular recording ring. Accumulate a
 // fixed-scale input envelope only when the live spectral mode is active.
 static constexpr unsigned liveDisplaySeconds=8;
 esc_dsp::LiveHistory<liveDisplaySeconds> liveHistory;
 esc_dsp::LivePeaks spectralDisplay{};
 unsigned spectralDisplayHead=0,spectralDisplayFrames=0;
 float spectralDisplayMin=0.f,spectralDisplayMax=0.f;
 bool spectralDisplayActive=false;

 void captureSpectralDisplay(bool spectral,bool frozen){
  if(spectral!=spectralDisplayActive){
   spectralDisplay.fill(0.f);
   spectralDisplayHead=spectralDisplayFrames=0;
   spectralDisplayMin=spectralDisplayMax=0.f;
   spectralDisplayActive=spectral;
  }
  if(!spectral||frozen)return;
  for(const auto& frame:input){
   spectralDisplayMin=std::min({spectralDisplayMin,frame.l/32768.f,frame.r/32768.f});
   spectralDisplayMax=std::max({spectralDisplayMax,frame.l/32768.f,frame.r/32768.f});
   if(++spectralDisplayFrames==liveDisplaySeconds*32000/esc_dsp::liveWaveformBins){
    spectralDisplay[2*spectralDisplayHead]=spectralDisplayMin;
    spectralDisplay[2*spectralDisplayHead+1]=spectralDisplayMax;
    spectralDisplayHead=(spectralDisplayHead+1)%esc_dsp::liveWaveformBins;
    spectralDisplayFrames=0;
    spectralDisplayMin=spectralDisplayMax=0.f;
   }
  }
 }

 SampleWindow selectedWindow(int quality,bool spectral) const {
  const unsigned bytes=quality&1?large.size():small.size();
  const unsigned rate=spectral?32000:(quality&2?16000:32000);
  const unsigned capacity=spectral?4*32000:(quality&2?bytes:bytes/2)-kInterpolationTail;
  return SampleWindow::select(unsigned(sample->pcm.left.size()),rate,capacity,start*.01f,0.f);
 }

 bool prepareSample(int quality,bool spectral){
  const float requested=start;
  if(!window.capacity||requested!=windowControl||quality!=sampleQuality||spectral!=sampleSpectral){
   const auto next=selectedWindow(quality,spectral);
   const bool reconfigure=quality!=sampleQuality||spectral!=sampleSpectral;
   if(reconfigure||next.offset!=window.offset){
    imported=spectralCursor=0;
    wetReady=false;
    if(!spectral)processor.BeginSampleWindow();
   }
   window=next;
   windowControl=requested;
   sampleQuality=quality;
   sampleSpectral=spectral;
  }
  if(spectral){
   for(auto& frame:input){
    const unsigned source=window.offset+spectralCursor;
    frame={pcm(sample->read(source,32000,false)*inputGain[0]),
           pcm(sample->read(source,32000,true)*inputGain[1])};
    if(++spectralCursor==window.length) spectralCursor=0;
   }
   return true;
  }
  processor.SetSampleInputGain(inputGain[0],inputGain[1]);
  const unsigned rate=processor.SampleRate();
  const unsigned end=std::min(window.capacity,imported+512);
  for(;imported<end;++imported){
   unsigned frame=window.offset+imported%window.length;
   processor.WriteSampleFrame(sample->read(frame,rate,false),sample->read(frame,rate,true));
  }
  return imported==window.capacity;
 }
 // The frozen sample buffer head is zero. Invert the original Clouds
 // scheduler's head-relative position to place the grain at a file frame.
 float sampleGrainPosition(clouds::Parameters& p,unsigned source) const {
  const float capacity=float(window.capacity);
  const float ratio=stmlib::SemitonesToRatio(p.pitch);
  float size=stmlib::Interpolate(clouds::lut_grain_size,p.size,256.f);
  if(ratio>1.f)size=std::min(size,capacity*.25f*stmlib::SemitonesToRatio(-p.pitch));
  // At maximum size and near unity pitch, the smallest buffer has
  // almost no head-relative position range. Leave room for the inverse.
  if((capacity-size*ratio)-size<32.f){
   p.size=.99f;
   size=stmlib::Interpolate(clouds::lut_grain_size,p.size,256.f);
  }
  const float travel=size*ratio;
  const float available=(capacity-travel)-size;
  return (capacity-float(source)+.25f-travel)/available;
 }
 float common(unsigned i)const{return (values[i][0]+values[i][1])*.5f;}
 static float clean(float x){return std::isfinite(x)?x:0;}
 static int16_t pcm(float x){return int16_t(std::clamp(clean(x),-1.f,32767.f/32768.f)*32768.f);}
 template<bool hasSample> void render(){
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
  p->gate=values[14][0]>.5f;p->trigger=pendingTrigger;
  if constexpr(hasSample){
   const bool spectral=processor.playback_mode()==clouds::PLAYBACK_MODE_SPECTRAL;
   wetReady=prepareSample(int(values[11][0]),spectral);
   if(!spectral){
    p->freeze=true;
    const float time=window.time(p->position,dryCursor,values[7][0]>.5f);
    const float source=window.first+(window.last-window.first)*time;
    if(processor.playback_mode()==clouds::PLAYBACK_MODE_GRANULAR){
     p->position=sampleGrainPosition(*p,unsigned(source));
    }else{
     // Alternate modes retain their mode-specific interpolation and timing.
     p->position=1.f-source/float(window.capacity);
    }
   }
   if(wetReady){pendingTrigger=false;processor.Process(input,output,32);}
   else std::fill_n(output,32,clouds::ShortFrame{});
  }else{
   pendingTrigger=false;processor.Process(input,output,32);
   captureSpectralDisplay(processor.playback_mode()==clouds::PLAYBACK_MODE_SPECTRAL,p->freeze);
  }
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
  for(unsigned i=0;i<startControl;++i)values[i][0]=values[i][1]=defaults[i];
  processor.Init(large.data(),large.size(),small.data(),small.size());
  processor.set_playback_mode(clouds::PLAYBACK_MODE_GRANULAR);processor.Prepare();
  // Fixed initial delay keeps the output FIFO nonempty across 32-frame quanta.
  write=96;
 }
 ~Engine(){processor.~GranularProcessor();}
 Engine(const Engine&)=delete;Engine& operator=(const Engine&)=delete;
 void set(unsigned i,float l,float r){
  if(i>=count||!std::isfinite(l)||!std::isfinite(r))return;
  if(i==startControl){
   start=(std::clamp(l,0.f,100.f)+std::clamp(r,0.f,100.f))*.5f;
   return;
  }
  float lo=i==2?-24.f:(i==12||i==13)?-24.f:i==10?1.f:0.f;
  float hi=i==2?24.f:i==10?4.f:i==11?3.f:(i==7||i==14||i==15)?1.f:(i==12||i==13)?12.f:100.f;
  if(i==7||i==10||i==11||i==14||i==15){l=std::floor(l+.5f);r=std::floor(r+.5f);}
  values[i][0]=std::clamp(l,lo,hi);values[i][1]=std::clamp(r,lo,hi);
  if(i==12||i==13)for(unsigned s=0;s<2;++s)(i==12?inputTarget[s]:outputTarget[s])=std::pow(10.f,values[i][s]/20.f);
 }
 void useSample(const esc_dsp::GrainSample& source){sample=&source;dryCursor=0;}
 SampleView sampleView(bool playing) const {
  SampleView view;
  if(!sample)return view;
  const int quality=int(values[11][0]);
  const auto mode=clouds::PlaybackMode(int(values[10][0])-1);
  const bool granular=mode==clouds::PLAYBACK_MODE_GRANULAR;
  const auto selected=selectedWindow(quality,mode==clouds::PLAYBACK_MODE_SPECTRAL);
  const unsigned frames=unsigned(sample->pcm.left.size());
  const auto range=selected.playbackRange(frames);
  const unsigned position=range.constrain(dryCursor);
  view.playhead=float(position)/float(frames);
  view.windowStart=selected.position(0.f);
  view.windowEnd=selected.position(float(selected.length));
  view.target=granular?selected.target(selected.time(common(0)*.01f,position,values[7][0]>.5f)):-1.f;
  if(!granular||!playing||!wetReady||sampleQuality!=quality||selected.offset!=window.offset)return view;
  size_t slot=0;
  processor.VisitActiveGrains([&](float first,float head,float last){
   if(slot<view.grains.size())view.grains[slot++]=SampleView::packPositions(
       first,head,last,float(window.capacity),float(window.length),window.axis,float(window.offset));
  });
  return view;
 }
 SampleView liveView(esc_dsp::LivePeaks& peaks) const {
  SampleView view;
  view.target=-1.f;
  view.playhead=1.f;
  if(processor.playback_mode()==clouds::PLAYBACK_MODE_SPECTRAL){
   for(unsigned bin=0;bin<esc_dsp::liveWaveformBins;++bin){
    const unsigned source=2*((spectralDisplayHead+bin)%esc_dsp::liveWaveformBins);
    peaks[2*bin]=spectralDisplay[source];
    peaks[2*bin+1]=spectralDisplay[source+1];
   }
   return view;
  }
  processor.VisitRecording([&](const auto* recording){
   const unsigned capacity=recording[0].size(),head=recording[0].head();
   const bool mono=(processor.quality()&1)!=0;
   const unsigned axis=liveDisplaySeconds*processor.SampleRate();
   view.windowStart=1.f-float(capacity)/float(axis);
   esc_dsp::readLivePeaks(peaks,capacity,axis,[&](unsigned delay){
    const unsigned i=(head+capacity-1-delay)%capacity;
    const float l=recording[0].ReadZOH(i,0);
    return clouds::FloatFrame{l,mono?l:recording[1].ReadZOH(i,0)};
   });
   liveHistory.readOlder(peaks,view.windowStart,(inputGain[0]+inputGain[1])*.5f);
   size_t slot=0;
   processor.VisitActiveGrains([&](float first,float current,float last){
    if(slot<view.grains.size())view.grains[slot++]=SampleView::packPositions(
        first-head,current-head,last-head,float(capacity),float(capacity),float(axis),float(axis-capacity));
   });
  });
  return view;
 }
 void trigger(){pendingTrigger=true;}
 bool toggleFreeze(){bool next=values[7][0]<.5f;set(7,float(next),float(next));return next;}
 void process(const float* l,const float* r,float* a,float* b,unsigned n){
  if(!sample&&values[7][0]<.5f)liveHistory.capture(l,r,n);
  if(sample)processAudio<true>(l,r,a,b,n);
  else processAudio<false>(l,r,a,b,n);
 }
 private:
 template<bool hasSample> void processAudio(const float* l,const float* r,float* a,float* b,unsigned n){
  esc_dsp::SamplePlaybackRange range;
  if constexpr(hasSample){
   range=selectedWindow(int(values[11][0]),int(values[10][0])-1==clouds::PLAYBACK_MODE_SPECTRAL).playbackRange(unsigned(sample->pcm.left.size()));
   dryCursor=range.constrain(dryCursor);
  }
  const float mixTarget[2]={values[5][0]*.01f,values[5][1]*.01f};
  for(unsigned k=0;k<n;++k){float dry[2]={clean(l[k]),clean(r[k])};
   for(unsigned s=0;s<2;++s){inputGain[s]+=.002f*(inputTarget[s]-inputGain[s]);outputGain[s]+=.002f*(outputTarget[s]-outputGain[s]);mix[s]+=std::clamp(mixTarget[s]-mix[s],-1.f/480,1.f/480);}
   float dl[1]{},dr[1]{};unsigned nl=0;
   downL.push(dry[0]*inputGain[0],[&](float v){dl[nl++]=v;});
   downR.push(dry[1]*inputGain[1],[&](float v){dr[0]=v;});
   if(nl){input[block]={pcm(dl[0]),pcm(dr[0])};if(++block==32){render<hasSample>();block=0;}}
   float wet[2]={0,0};if(read<write){wet[0]=queueL[read%256];wet[1]=queueR[read%256];++read;}
   // Keep the original-file playback at 48 kHz regardless of wet quality.
   if constexpr(hasSample){
    sample->nextDryFrame(dryCursor,range.begin,range.end,dry);
    wetGain=std::clamp(wetGain+(wetReady?1.f:-1.f)/240.f,0.f,1.f);
    for(unsigned s=0;s<2;++s){
     if(wetReady)wetHold[s]=wet[s];
     wet[s]=wetHold[s]*wetGain;
    }
   }
   float out[2];for(unsigned s=0;s<2;++s){float m=mix[s];out[s]=values[15][0]>.5f?dry[s]:outputGain[s]*(mixGains.apply(s,m,dry[s],wet[s]));}
   a[k]=out[0];b[k]=out[1];
  }
 }
};
}
