// BUBBLER: stereo adaptation of Tom Erbe's +bubbler~. See ../LICENSE.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace bubbler {
constexpr double pi=3.14159265358979323846;
constexpr unsigned grainCount=8;
constexpr unsigned waveBins=300;
constexpr unsigned viewCount=2*waveBins+4*grainCount+2;
constexpr float viewSeconds=1.5f;
using View=std::array<float,viewCount>;
constexpr float defaults[16]={640,20,65,0,35,8000,15,50,0,0,0,0,0,0,.2f,0};
constexpr float minima[16]={20,1,0,-24,0,20,0,0,0,0,0,0,0,0,.01f,0};
constexpr float maxima[16]={10000,50,100,24,95,20000,100,100,100,100,100,100,100,100,20,100};
struct Grain { double pos=0, step=1; unsigned age=0,length=0,wait=0,fade=1; bool active=false; };
struct Filter {
 double x1=0,x2=0,y1=0,y2=0,dcIn=0,dcOut=0;
 double a1=1,a2=0,b1=0,b2=0;
 void coefficients(float hz,float resonance,double sr) {
  double f=std::clamp(double(hz),20.,sr*.45)/sr;
  double c=1/std::tan(pi*f),r=(1-resonance/100.)*(std::sqrt(2.)-.1)+.1;
  a1=1/(1+r*c+c*c);a2=2*a1;b1=2*(1-c*c)*a1;b2=(1-r*c+c*c)*a1;
 }
 float process(float v,double sr) {
  double y=a1*v+a2*x1+a1*x2-b1*y1-b2*y2;
  x2=x1;x1=v;y2=y1;y1=y;
  double dc=y-dcIn+(1-126/sr)*dcOut;dcIn=y;dcOut=dc;
  if(std::abs(dcOut)<1e-20)dcOut=0;
  return float(std::atan(dc));
 }
};
struct Channel {
 std::vector<float> ring;
 std::array<Grain,grainCount> grains{};
 unsigned write=0,mask=0;
 uint64_t filled=0,event=0;
 double countdown=0,phase=0;
 Filter filter;
 explicit Channel(unsigned size):ring(size,0),mask(size-1){}
};
// Matching events are correlated at Spread=0; independent stereo modulation may
// change their event counts/timing. Never uses process-global rand().
inline float noise(uint64_t event,unsigned lane,unsigned seed) {
 uint32_t n=uint32_t(event)^uint32_t(event>>32)^seed^(lane*0x9e3779b9u);
 n^=n>>16;n*=0x7feb352du;n^=n>>15;n*=0x846ca68bu;n^=n>>16;
 return float(n>>8)*(1.f/16777216.f);
}
inline float stereoNoise(unsigned side,uint64_t event,unsigned lane,float spread) {
 // Select shared/independent event streams instead of blending random numbers:
 // blending uniforms would narrow scatter and change reverse probabilities.
 bool independent=side&&noise(event,0,0x53505244u)<spread;
 return noise(event,lane,independent?0x53345231u:0x42554242u);
}
class Engine {
 double sr_;
 std::array<Channel,2> channels;
 std::array<std::array<float,2>,16> target{},current{};
 // Rolling stereo extrema of exactly the signal written to the delay rings.
 std::array<std::array<float,2>,waveBins+1> peaks{};
 unsigned peakWrite=0,peakFrames=0;
 uint64_t processed=0;
 void recordPeak(float l,float r){
  auto& peak=peaks[peakWrite];
  peak[0]=std::min({peak[0],l,r});peak[1]=std::max({peak[1],l,r});
  ++processed;
  if(++peakFrames>=unsigned(sr_*viewSeconds/waveBins)){
   peakFrames=0;peakWrite=(peakWrite+1)%peaks.size();peaks[peakWrite]={};
  }
 }
 static unsigned ringSize(double sr) {unsigned n=1;while(n<unsigned(sr*22))n<<=1;return n;}
 float random(unsigned side,uint64_t event,unsigned lane,float spread) const {
  return stereoNoise(side,event,lane,spread);
 }
 void spawn(unsigned side,Channel& c,const float* p,double delay,double length,double spacing) {
  Grain* g=nullptr;for(auto& candidate:c.grains)if(!candidate.active){g=&candidate;break;}
  // Finite voice pool: skip this event if all eight grains are occupied.
  uint64_t event=c.event++;if(!g)return;
  float spread=p[13]*.01f;
  auto r=[&](unsigned lane){return random(side,event,lane,spread);};
  int octave=r(2)<p[10]*.01f?(r(3)<.5f?-12:12):0;
  double step=std::exp2((p[3]+octave)/12.);
  bool reverse=r(4)<p[12]*.01f;
  length*=1+(2*r(0)-1)*p[9]*.005;
  // Keep the entire future read trajectory behind the writer and within ring.
  double maxLength=(c.ring.size()-16)/(1+step);
  unsigned len=unsigned(std::clamp(length,16.,maxLength));
  double travel=reverse?len*(1+step):0;
  double low=reverse?4.:std::max(4.,len*(step-1)+4.);
  double high=c.ring.size()-travel-4.;
  double lag=std::clamp(delay*(1+(2*r(1)-1)*p[8]*.01),low,high);
  unsigned wait=unsigned(r(5)*spacing*p[11]*.01);
  // Read position is measured against the writer at actual grain start.
  double pos=double(c.write)+wait-lag;
  pos-=std::floor(pos/c.ring.size())*c.ring.size();
  *g=Grain{pos,reverse?-step:step,0,len,wait,std::max(1u,std::min(len/2,unsigned(sr_*.05))),true};
 }
 float read(const Channel& c,double pos) const {
  unsigned index=unsigned(pos);float x=float(pos-index),v[4];
  for(int j=0;j<4;++j){unsigned tap=(index+unsigned(j)-1)&c.mask;
   unsigned age=(c.write-tap)&c.mask;
   // Zero unrecorded history and the not-yet-written current frame.
   v[j]=(age&&uint64_t(age)<=c.filled)?c.ring[tap]:0;
  }
  float c0=v[1],c1=.5f*(v[2]-v[0]),c3=1.5f*(v[1]-v[2])+.5f*(v[3]-v[0]);
  float c2=v[0]-v[1]+c1-c3;
  return ((c3*x+c2)*x+c1)*x+c0;
 }
 float sample(unsigned side,float input,const float* p) {
  Channel& c=channels[side];
  double delay=std::clamp(p[0]*(1+std::sin(c.phase)*p[15]*.0025),20.,10000.)*sr_/1000.;
  c.phase+=2*pi*p[14]/sr_;if(c.phase>=2*pi)c.phase-=2*pi;
  double length=std::max(16.,delay*p[1]*.01),density=p[2]*.01;
  double spacing=density>0?std::clamp(length/(8*density),2.,sr_*22):sr_*22;
  if(density>0&&c.countdown<=0){spawn(side,c,p,delay,length,spacing);c.countdown=spacing;}
  if(density==0)c.countdown=0;else c.countdown=std::min(c.countdown,spacing)-1;
  float wet=0;
  for(auto& g:c.grains)if(g.active) {
   if(g.wait){--g.wait;continue;}
   // Raised cosine attack/release, 50ms maximum per edge, as in +bubbler~.
   float env=1;
   if(g.age<g.fade)env=float(.5-.5*std::cos(pi*g.age/g.fade));
   else if(g.age>=g.length-g.fade)env=float(.5-.5*std::cos(pi*(g.length-g.age)/g.fade));
   wet+=.5f*read(c,g.pos)*env;
   g.pos+=g.step;if(g.pos<0)g.pos+=c.ring.size();else if(g.pos>=c.ring.size())g.pos-=c.ring.size();
   if(++g.age>=g.length)g.active=false;
  }
  c.ring[c.write]=c.filter.process(input+wet*p[4]*.01f,sr_);
  c.write=(c.write+1)&c.mask;c.filled=std::min(c.filled+1,uint64_t(c.mask));
  float mix=p[7]*.01f;
  return mix<=0?input:input+(wet-input)*mix;
 }
public:
 explicit Engine(double sr=48000):sr_(sr),channels{Channel(ringSize(sr)),Channel(ringSize(sr))} {
  for(unsigned i=0;i<16;++i)for(unsigned s=0;s<2;++s)current[i][s]=target[i][s]=defaults[i];
 }
 uint64_t framesProcessed() const { return processed; }
 View view() const {
  View v{};
  const unsigned newest=(peakWrite+peaks.size()-(peakFrames==0?1:0))%peaks.size();
  for(unsigned i=0;i<waveBins;++i){
   const auto& peak=peaks[(newest+peaks.size()+1-waveBins+i)%peaks.size()];
   v[2*i]=peak[0];v[2*i+1]=peak[1];
  }
  for(unsigned side=0;side<2;++side){
   const auto& c=channels[side];
   for(unsigned i=0;i<grainCount;++i){
    const auto& g=c.grains[i];unsigned k=2*waveBins+2*(side*grainCount+i);
    v[k]=v[k+1]=-100.f;
    if(!g.active||g.wait||!g.age)continue;
    double lag=double(c.write)-g.pos;
    if(lag<0)lag+=c.ring.size();
    if(lag>c.filled)continue;
    // Fixed source-time axis, not the future position relative to a moving writer.
    double x=1.-lag/(sr_*viewSeconds);
    double end=x+g.step*(g.length-g.age)/(sr_*viewSeconds);
    v[k]=float(x);v[k+1]=float(end);
   }
  }
  v[viewCount-2]=.5f*(current[0][0]+current[0][1])/1000.f;
  v[viewCount-1]=1.f;
  return v;
 }
 bool set(unsigned index,float left,float right) {
  if(index>=16||!std::isfinite(left)||!std::isfinite(right))return false;
  for(unsigned s=0;s<2;++s){float v=std::clamp(s?right:left,minima[index],maxima[index]);
   // Host states are index-coded percentages except Size, whose first state is 1%.
   if(index==1)v=std::round(v);else if(index!=0&&index!=5&&index!=14)v=std::round(v);
   target[index][s]=v;
  }return true;
 }
 void process(const float* l,const float* r,float* a,float* b,unsigned n) {
  // Coefficients are bounded and calculated once per Pd block, outside sample loop.
  for(unsigned s=0;s<2;++s)channels[s].filter.coefficients(current[5][s],current[6][s],sr_);
  constexpr float smoothing=1.f/256;
  for(unsigned frame=0;frame<n;++frame){float input[2]={l[frame],r[frame]},out[2];
   for(unsigned s=0;s<2;++s){float p[16];for(unsigned j=0;j<16;++j){
    float& v=current[j][s];v+=(target[j][s]-v)*smoothing;if(std::abs(v-target[j][s])<1e-5f)v=target[j][s];p[j]=v;}
    if(!std::isfinite(input[s]))input[s]=0;
    out[s]=sample(s,input[s],p);
   }recordPeak(channels[0].ring[(channels[0].write-1)&channels[0].mask],channels[1].ring[(channels[1].write-1)&channels[1].mask]);
   a[frame]=out[0];b[frame]=out[1];
  }
 }
};
}
