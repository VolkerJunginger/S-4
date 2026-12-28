// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "engine.hpp"
#include <zlib.h>
#include <fstream>
#include <vector>
namespace mv {
struct TextAtlas {
 static constexpr size_t width=512,height=48,pixels=width*height,count=227;
 std::vector<uint8_t> image;
 bool ready=false;
 static uint32_t le(const uint8_t* p){return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);}
 bool load(const std::string& path){
  ready=false;image.clear();std::ifstream stream(path,std::ios::binary|std::ios::ate);
  if(!stream)return false;auto size=stream.tellg();if(size<28||size>1024*1024)return false;
  std::vector<uint8_t> data(static_cast<size_t>(size));stream.seekg(0);
  if(!stream.read(reinterpret_cast<char*>(data.data()),size))return false;
  if(std::memcmp(data.data(),"MVTXT002",8)||le(data.data()+8)!=width||le(data.data()+12)!=height||le(data.data()+16)!=count||le(data.data()+20)!=pixels*count)return false;
  image.resize(pixels*count);uLongf decoded=image.size();
  if(uncompress(image.data(),&decoded,data.data()+28,data.size()-28)!=Z_OK||decoded!=image.size()||mv::crc32(image.data(),image.size())!=le(data.data()+24)){image.clear();return false;}
  return ready=true;
 }
 const uint8_t* frame(int bank,int program)const{
  if(!ready||bank<0||bank>2||program<0||program>=banks[bank].count)return nullptr;
  size_t offset=(bank==0?0:bank==1?63:163)+size_t(program);return image.data()+offset*pixels;
 }
};
}
