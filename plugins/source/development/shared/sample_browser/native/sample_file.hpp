// Bounded WAV import on a worker thread; never used by process().
#pragma once
#include <array>
#include <vector>
#include <string>
#include <fstream>
#include <cstdint>
#include <cstring>
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace cornflakes {
struct SampleFile {std::vector<float> left,right;unsigned rate=0;uint64_t sourceFrames=0;bool trimmed=false;std::vector<unsigned> cues;};
// One gain for both channels, measured after resampling and trimming.
inline void normalizeSamplePeak(SampleFile& sample){
 constexpr double target = 0.7079457843841379; // 10^(-3/20)
 float peak = 0.f;
 for(auto* channel : {&sample.left, &sample.right}){
  for(float& value : *channel){
   if(!std::isfinite(value)) value = 0.f;
   peak = std::max(peak, std::abs(value));
  }
 }
 if(peak == 0.f) return;
 const double gain = target / peak;
 for(auto* channel : {&sample.left, &sample.right})
  for(float& value : *channel) value = float(value * gain);
}
inline uint32_t le(const unsigned char*p,unsigned n){uint32_t x=0;for(unsigned i=0;i<n;i++)x|=uint32_t(p[i])<<(8*i);return x;}
inline SampleFile loadSample(const std::string& path, bool readCues=false, unsigned maxFrames=2000000){
 std::ifstream f(path,std::ios::binary);if(!f)throw std::runtime_error("Sample file cannot be opened");
 f.seekg(0,std::ios::end);auto end=f.tellg();if(end<12)throw std::runtime_error("Sample file is too short");uint64_t size=uint64_t(end);f.seekg(0);
 std::array<unsigned char,40> h{};f.read(reinterpret_cast<char*>(h.data()),12);
 if(std::memcmp(h.data(),"RIFF",4)||std::memcmp(h.data()+8,"WAVE",4))throw std::runtime_error("Use a PCM or float WAV sample");
 uint64_t limit=uint64_t(le(h.data()+4,4))+8;if(limit<12||limit>size)throw std::runtime_error("Truncated WAV container");
 unsigned format=0,channels=0,rate=0,bits=0,align=0;uint64_t audio=0,bytes=0;std::vector<uint32_t> cues;
 for(uint64_t pos=12;pos+8<=limit;){
  f.seekg(std::streamoff(pos));f.read(reinterpret_cast<char*>(h.data()),8);if(!f)throw std::runtime_error("WAV chunk header");
  uint64_t length=le(h.data()+4,4);if(length>limit-pos-8)throw std::runtime_error("Truncated WAV chunk");
  if(!std::memcmp(h.data(),"fmt ",4)){
   if(length<16)throw std::runtime_error("Invalid WAV format");
   f.read(reinterpret_cast<char*>(h.data()),std::streamsize(std::min<uint64_t>(40,length)));if(!f)throw std::runtime_error("WAV format read");
   format=le(h.data(),2);channels=le(h.data()+2,2);rate=le(h.data()+4,4);align=le(h.data()+12,2);bits=le(h.data()+14,2);
   if(format==65534){
    const unsigned char tail[14]={0,0,0,0,0x10,0,0x80,0,0,0xaa,0,0x38,0x9b,0x71};
    if(length<40||le(h.data()+16,2)<22||le(h.data()+18,2)!=bits||std::memcmp(h.data()+26,tail,14))throw std::runtime_error("Unsupported extensible WAV");
    format=le(h.data()+24,2);
   }
  }else if(!std::memcmp(h.data(),"data",4)&&!audio){audio=pos+8;bytes=length;}
  if(readCues && !std::memcmp(h.data(),"cue ",4) && length>=4){
   f.read(reinterpret_cast<char*>(h.data()),4);
   const auto count=std::min<uint64_t>({le(h.data(),4),(length-4)/24,4096-cues.size()});
   for(uint64_t i=0;i<count;i++){
    f.read(reinterpret_cast<char*>(h.data()),24);if(!f)throw std::runtime_error("Invalid WAV cue");
    const bool dataCue = !std::memcmp(h.data()+8, "data", 4);
    const bool unspecifiedChunk = le(h.data()+8, 4) == 0;
    if ((dataCue || unspecifiedChunk) && le(h.data()+12, 4) == 0 && le(h.data()+16, 4) == 0) {
     const auto offset = le(h.data()+20, 4);
     cues.push_back(offset ? offset : le(h.data()+4, 4));
    }
   }
  }
  pos+=8+length+(length&1);
 }
 if(!audio||channels<1||channels>2||rate<8000||rate>384000||align!=channels*(bits/8)||bits%8||!((format==1&&(bits==8||bits==16||bits==24||bits==32))||(format==3&&bits==32)))throw std::runtime_error("Unsupported WAV encoding, channels or sample rate");
 uint64_t frames=bytes/align;if(bytes%align||frames<2)throw std::runtime_error("Invalid WAV frame count");
 uint64_t wanted=frames*48000/rate;if(wanted<2||maxFrames<2)throw std::runtime_error("Sample is too short at48kHz");
 size_t count=size_t(std::min<uint64_t>(wanted,maxFrames));SampleFile result;result.left.resize(count);result.right.resize(count);result.rate=rate;result.sourceFrames=frames;result.trimmed=wanted>count;
 std::array<unsigned char,65536> cache{};uint64_t first=frames,cached=0;
 auto frame=[&](uint64_t index,unsigned channel){
  index=std::min(index,frames-1);
  if(index<first||index>=first+cached){
   first=index;cached=std::min<uint64_t>(frames-index,cache.size()/align);f.clear();f.seekg(std::streamoff(audio+index*align));f.read(reinterpret_cast<char*>(cache.data()),std::streamsize(cached*align));if(!f)throw std::runtime_error("Sample data read failed");
  }
  auto*p=cache.data()+(index-first)*align+std::min(channel,channels-1)*(bits/8);float value;
  if(format==3){uint32_t raw=le(p,4);std::memcpy(&value,&raw,4);if(!std::isfinite(value))value=0;}
  else if(bits==8)value=(float(p[0])-128.f)/128.f;
  else{uint32_t raw=le(p,bits/8);int64_t signedValue=(raw&(uint32_t(1)<<(bits-1)))?int64_t(raw)-(int64_t(1)<<bits):int64_t(raw);value=float(double(signedValue)/double(uint64_t(1)<<(bits-1)));}
  return value;
 };
 for(size_t i=0;i<count;i++){
  uint64_t position=uint64_t(i)*rate,index=position/48000;float fraction=float(position%48000)/48000.f;
  auto l=frame(index,0),r=frame(index,1),nl=frame(index+1,0),nr=frame(index+1,1);
  // Float WAVs can contain finite values near FLT_MAX with opposite signs.
  // Widen the difference so interpolation cannot overflow before normalization.
  result.left[i]=format==3?float(double(l)+(double(nl)-l)*fraction):l+(nl-l)*fraction;
  result.right[i]=format==3?float(double(r)+(double(nr)-r)*fraction):r+(nr-r)*fraction;
 }
 for(auto cue:cues){
  auto index=uint64_t(cue)*48000/rate;
  if(index>0 && index<count)result.cues.push_back(unsigned(index));
 }
 std::sort(result.cues.begin(),result.cues.end());
 result.cues.erase(std::unique(result.cues.begin(),result.cues.end()),result.cues.end());
 return result;
}
}
