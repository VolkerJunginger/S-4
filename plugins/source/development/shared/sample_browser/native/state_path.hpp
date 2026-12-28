#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <cstring>
namespace cornflakes::state {
constexpr size_t count=4104;
inline uint32_t hash(const char*p,size_t n){uint32_t h=2166136261u;for(size_t i=0;i<n;i++)h=(h^uint8_t(p[i]))*16777619u;return h?h:1;}
template<class Put> uint32_t encode(const char*p,Put put){
 size_t n=0;while(n<4096&&p[n])n++;if(n==0||n>=4096)return 0;
 uint32_t h=hash(p,n);for(size_t i=0;i<count;i++)put(i,0.f);
 put(0,67);put(1,70);put(2,80);put(3,1);put(4,float(n));put(6,float(h&65535));put(7,float(h>>16));
 for(size_t i=0;i<n;i++)put(8+i,float(uint8_t(p[i])));return h;
}
template<class Get> uint32_t decode(Get get,std::array<char,4096>&out){
 if(get(0)!=67||get(1)!=70||get(2)!=80||get(3)!=1)return 0;
 auto integer=[&](size_t i,int maximum){float v=get(i);if(!std::isfinite(v)||v<0||v>maximum||v!=std::floor(v))return -1;return int(v);};
 int n=integer(4,4095),a=integer(6,65535),b=integer(7,65535);if(n<1||a<0||b<0)return 0;
 for(int i=0;i<n;i++){int v=integer(8+size_t(i),255);if(v<=0)return 0;out[size_t(i)]=char(v);}out[size_t(n)]=0;
 uint32_t h=hash(out.data(),size_t(n));return h==(uint32_t(a)|(uint32_t(b)<<16))?h:0;
}
}
