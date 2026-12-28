// Exact, read-only object traversal for the SHA-pinned S-4 OS2.2.0 image.
#pragma once
#include <cstdint>
#include <cstddef>
#include <stdexcept>
namespace cornflakes::host {
constexpr uintptr_t kUserProcessor=0x8ce3a8,kUserMaterial=0x8b5828;
constexpr uintptr_t kPolyWrapper=0x8c8d00,kPolyImpl=0x8c9060,kPathCallback=0x8c91c8;
constexpr uintptr_t kOpenView=0x66ff30,kCloseView=0x66ffa0,kSetVisible=0x670010,kGuiThread=0x66fd00;
struct Context {uintptr_t user=0,owner=0,slot=0,poly=0,browser=0,view=0,callback=0;};
template<class R> uintptr_t pointer(R&read,uintptr_t p){uintptr_t value=0;if(!read(p,&value,sizeof value))throw std::runtime_error("Unreadable host pointer");return value;}
template<class R> Context locate(uintptr_t data,uintptr_t base,R read){
 if(data<0x3430)throw std::runtime_error("Not a native Pd instance");
 Context c;c.user=data-0x3430;
 if(pointer(read,c.user)!=base+kUserProcessor)throw std::runtime_error("Not the pinned USER processor");
 c.owner=pointer(read,c.user+0x80);
 if(c.owner!=c.user-0x20||pointer(read,c.owner)!=base+kUserMaterial)throw std::runtime_error("Native browser requires USER in MATERIAL");
 c.slot=pointer(read,c.owner+8);
 if(pointer(read,c.slot+0x5080)!=c.owner)throw std::runtime_error("USER material owner mismatch");
 auto wrapper=pointer(read,c.slot+0x5078);
 if(pointer(read,wrapper)!=base+kPolyWrapper||pointer(read,wrapper+8)!=c.slot)throw std::runtime_error("Native POLY owner mismatch");
 c.poly=pointer(read,wrapper+16);
 if(pointer(read,c.poly)!=base+kPolyImpl)throw std::runtime_error("Native POLY implementation mismatch");
 c.browser=c.poly+0x22188;c.view=c.browser+0x1dfd0;
 // Native FileBrowser first queues registrations in a deque, then moves them
 // into its active vector at first selection (0x5de174..0x5de228).
 // Search both bounded containers; the queued registration is not persistent.
 unsigned matches=0;
 auto inspect=[&](uintptr_t record){
  uint32_t event=~0u;if(!read(record,&event,4))throw std::runtime_error("Unreadable host callback event");
  auto callback=pointer(read,record+8);
  if(event==0 && callback && pointer(read,callback)==base+kPathCallback){
   if(pointer(read,callback+8)!=c.poly)throw std::runtime_error("Path observer owner mismatch");
   c.callback=callback;++matches;
  }
 };
 const auto active=c.poly+0x2bf38;
 auto first=pointer(read,active),end=pointer(read,active+8),capacity=pointer(read,active+16);
 if(end<first||capacity<end||(end-first)%32||(end-first)/32>128)throw std::runtime_error("Invalid host callback vector");
 for(auto record=first;record<end;record+=32)inspect(record);
 const auto queue=c.poly+0x2bf50;
 auto current=pointer(read,queue+0x10),last=pointer(read,queue+0x20),node=pointer(read,queue+0x28);
 const auto finish=pointer(read,queue+0x30),finishNode=pointer(read,queue+0x48);
 for(unsigned count=0;count<128;count++){
  if(node==finishNode&&current==finish){if(matches!=1)throw std::runtime_error("Native selected-path observer is not unique");return c;}
  if(!current||current>=last||last-current<32||node>finishNode)throw std::runtime_error("Invalid host callback deque");
  inspect(current);
  current+=32;
  if(current==last){node+=8;current=pointer(read,node);last=current+512;}
 }
 throw std::runtime_error("Host observer count exceeds bounded traversal");
}
}
