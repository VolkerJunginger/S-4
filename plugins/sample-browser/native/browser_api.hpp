#pragma once
#include <cstdint>
#include <cstddef>
namespace cornflakes::browser {
enum State:int {Idle=0,Opening=1,Selected=2,Cancelled=3,Unsupported=4,Busy=5,Failed=6};
// All calls belong to setup/control/worker code, never the audio callback.
using Create=uint64_t(*)(void* nativePdData);
using Open=int(*)(uint64_t);
using Poll=int(*)(uint64_t,char*,size_t);
using Release=void(*)(uint64_t);
}
