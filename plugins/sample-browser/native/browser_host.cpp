// Private OS2.2.0 host extension. Loaded by the launcher's existing hooks path.
// Does not patch S4 or install files. All host object writes happen on its GUI thread.
#include "host_layout.hpp"
#include "browser_api.hpp"
#include "start_visibility.hpp"
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <dlfcn.h>
#if defined(__linux__)
#include <link.h>
#include <sys/uio.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif
#define CF_API extern "C" __attribute__((visibility("default")))
namespace {
using namespace cornflakes;
using Clock=std::chrono::steady_clock;
struct Memory {
 bool operator()(uintptr_t address,void*dest,size_t bytes)const{
 #if defined(CF_HOST_TEST)
  return cf_host_test_memory(address,dest,bytes,false);
 #elif defined(__linux__)
  iovec local{dest,bytes},remote{reinterpret_cast<void*>(address),bytes};
  return syscall(SYS_process_vm_readv,getpid(),&local,1,&remote,1,0)==ssize_t(bytes);
 #else
  (void)address;(void)dest;(void)bytes;return false;
 #endif
 }
 bool write(uintptr_t address,const void*src,size_t bytes)const{
 #if defined(CF_HOST_TEST)
  return cf_host_test_memory(address,const_cast<void*>(src),bytes,true);
 #elif defined(__linux__)
  iovec local{const_cast<void*>(src),bytes},remote{reinterpret_cast<void*>(address),bytes};
  return syscall(SYS_process_vm_writev,getpid(),&local,1,&remote,1,0)==ssize_t(bytes);
 #else
  (void)address;(void)src;(void)bytes;return false;
 #endif
 }
};
uintptr_t imageBase(){
 uintptr_t value=0;
 #if defined(CF_HOST_TEST)
 value=cf_host_test_base;
 #elif defined(__linux__)
 dl_iterate_phdr([](dl_phdr_info*i,size_t,void*p){if(!i->dlpi_name||!*i->dlpi_name){*static_cast<uintptr_t*>(p)=i->dlpi_addr;return 1;}return 0;},&value);
 #endif
 return value;
}
bool pinned(){
 #if defined(CF_HOST_TEST)
 return true;
 #elif defined(__linux__) && defined(__aarch64__)
 std::ifstream input("/proc/self/exe",std::ios::binary);if(!input)return false;
 uint64_t hash=14695981039346656037ull,total=0;std::array<char,65536> bytes{};
 while(input){input.read(bytes.data(),bytes.size());auto count=input.gcount();total+=uint64_t(count);for(std::streamsize i=0;i<count;i++)hash=(hash^uint8_t(bytes[size_t(i)]))*1099511628211ull;}
 // Non-cryptographic runtime identity guard. Installer independently verifies SHA256.
 return input.eof()&&total==9341344&&hash==0xd2c44a37a5da3e8cull;
 #else
 return false;
 #endif
}
struct Lease {
 uint64_t id=0;uintptr_t pd=0;host::Context context{};int state=browser::Idle;
 bool requested=false,released=false,seen=false,closeRequested=false;std::string selected;
 Clock::time_point opened{};uintptr_t original=0;
 // Itanium vtable prefix retained; dtor/del-dtor/observer function follow it.
 std::array<uintptr_t,5> table{};
};
std::mutex mutex;
std::map<uint64_t,std::shared_ptr<Lease>> leases;
std::map<uintptr_t,std::shared_ptr<Lease>> observers;
std::map<void*,host::StartVisibility> startControls;
uint64_t nextId=1;uintptr_t base=0;bool identified=false,identity=false;
Memory memory;
using Destructor=void(*)(void*);
bool detach(const std::shared_ptr<Lease>&l){
 if(!l->original||!l->context.callback)return true;
 uintptr_t current=0;auto clone=reinterpret_cast<uintptr_t>(l->table.data()+2);
 if(memory(l->context.callback,&current,8)&&current==clone)
  if(!memory.write(l->context.callback,&l->original,8))return false;
 observers.erase(l->context.callback);l->original=0;return true;
}
bool gui();
bool selected(void* object,const void* nativePath){
 std::lock_guard<std::mutex> lock(mutex);
 auto found=observers.find(reinterpret_cast<uintptr_t>(object));if(found==observers.end())return false;
 auto l=found->second;
 if(!gui()){l->state=browser::Failed;return false;}
 try {
  auto string=host::pointer(memory,reinterpret_cast<uintptr_t>(nativePath));
  auto length=host::pointer(memory,reinterpret_cast<uintptr_t>(nativePath)+8);
  if(length==0||length>4095)throw std::runtime_error("Selected path length");
  std::string path(length,'\0');if(!memory(string,path.data(),path.size())||path.find('\0')!=std::string::npos)throw std::runtime_error("Selected path bytes");
  l->selected=std::move(path);l->state=browser::Selected;
 }catch(...){l->state=browser::Failed;}
 l->closeRequested=true;detach(l);return false;
}
void destroyed(void*object,bool deleting){
 Destructor original=nullptr;
 {
  std::lock_guard<std::mutex> lock(mutex);auto i=observers.find(reinterpret_cast<uintptr_t>(object));if(i==observers.end()){
   uintptr_t fn=0;auto native=base+host::kPathCallback;if(!memory(native+(deleting?8:0),&fn,8))return;
   memory.write(reinterpret_cast<uintptr_t>(object),&native,8);original=reinterpret_cast<Destructor>(fn);
  }else{
  auto l=i->second;// Native destructor addresses remain in the pinned read-only vtable.
  uintptr_t fn=0;if(!memory(l->original+(deleting?8:0),&fn,8))return;
  original=reinterpret_cast<Destructor>(fn);
  auto native=l->original;memory.write(reinterpret_cast<uintptr_t>(object),&native,8);
  l->original=0;l->context.callback=0;l->closeRequested=false;l->state=browser::Cancelled;observers.erase(i);}
 }
 if(original)original(object);
}
void completeDtor(void*p){destroyed(p,false);}
void deletingDtor(void*p){destroyed(p,true);}
bool gui(){
 #if defined(CF_HOST_TEST)
 return identity&&cf_host_test_gui;
 #else
 return identity&&reinterpret_cast<bool(*)()>(base+host::kGuiThread)();
 #endif
}
void updateStartControls(){
 for(auto it=startControls.begin();it!=startControls.end();){
  try{
   host::updateStartVisibility(it->second,base,memory,[](uintptr_t box,bool visible){
    #if defined(CF_HOST_TEST)
    unsigned char value=visible;
    memory.write(box+0x48,&value,1);
    #else
    reinterpret_cast<void(*)(void*,bool)>(base+host::kSetVisible)(reinterpret_cast<void*>(box),visible);
    #endif
   });
  }catch(const std::runtime_error&){}
  if(it->second.released)it=startControls.erase(it);
  else ++it;
 }
}
void pump(){
 std::lock_guard<std::mutex> lock(mutex);
 if(!identified&&!startControls.empty()){identity=pinned();base=imageBase();identified=true;}
 if(!identity||!gui())return;
 static auto lastUpdate=Clock::time_point{};
 const auto now=Clock::now();
 if(!startControls.empty()&&now-lastUpdate>=std::chrono::milliseconds(20)){
  updateStartControls();lastUpdate=now;
 }
 for(auto it=leases.begin();it!=leases.end();){
  auto l=it->second;
  if(l->released){if(detach(l)){it=leases.erase(it);continue;}++it;continue;}
  if(l->original&&l->state!=browser::Opening)detach(l);
  if(l->closeRequested){
   l->closeRequested=false;
   try{
    auto current=host::locate(l->pd,base,memory);
    if(current.view==l->context.view){
     unsigned char visible=0;if(memory(current.view+0x48,&visible,1)&&visible){
      #if defined(CF_HOST_TEST)
      cf_host_test_close(current.view);
      #else
      // Native close notification (ViewEvent7), never a raw visibility write.
      reinterpret_cast<void(*)(void*)>(base+host::kCloseView)(reinterpret_cast<void*>(current.view));
      // Complete the native hide lifecycle even if removal from the view stack
      // retained its visible bit. The owner/browser is retained in this slot.
      reinterpret_cast<void(*)(void*,bool)>(base+host::kSetVisible)(reinterpret_cast<void*>(current.view),false);
      #endif
     }
    }
   }catch(...){}
  }
  if(l->requested){
   l->requested=false;
   if(!observers.empty()){l->state=browser::Busy;++it;continue;}
   try{
    l->context=host::locate(l->pd,base,memory);
    // Never steal an already visible native browser.
    unsigned char visible=0;if(!memory(l->context.view+0x48,&visible,1)||visible){l->state=browser::Busy;++it;continue;}
    auto old=host::pointer(memory,l->context.callback);l->original=old;
    if(!memory(old-16,l->table.data(),l->table.size()*8))throw std::runtime_error("Native callback vtable");
    l->table[2]=reinterpret_cast<uintptr_t>(&completeDtor);l->table[3]=reinterpret_cast<uintptr_t>(&deletingDtor);l->table[4]=reinterpret_cast<uintptr_t>(&selected);
    auto clone=reinterpret_cast<uintptr_t>(l->table.data()+2);
    observers.emplace(l->context.callback,l);
    if(!memory.write(l->context.callback,&clone,8)){observers.erase(l->context.callback);l->original=0;throw std::runtime_error("Native callback lease");}
    l->seen=false;l->opened=Clock::now();l->state=browser::Opening;
    // The existing POLY browser retains native UI, preview and cancellation.
    // Its selected-path callback alone is leased; its processor is never called.
    #if defined(CF_HOST_TEST)
    cf_host_test_open(l->context.view);
    #else
    reinterpret_cast<void(*)(void*)>(base+host::kOpenView)(reinterpret_cast<void*>(l->context.view));
    #endif
   }catch(...){detach(l);l->state=browser::Unsupported;}
  }
  if(l->state==browser::Opening){
   unsigned char visible=0;
   if(!memory(l->context.view+0x48,&visible,1)){detach(l);l->state=browser::Failed;}
   else if(visible)l->seen=true;
   else if(l->seen || Clock::now()-l->opened>std::chrono::seconds(2)){detach(l);l->state=l->seen?browser::Cancelled:browser::Unsupported;}
  }
  ++it;
 }
}
}
CF_API uint64_t esc_cf_browser_create(void* pd){
 std::lock_guard<std::mutex> lock(mutex);
 if(!identified){identity=pinned();base=imageBase();identified=true;}
 if(!identity)return 0;
 try{auto c=host::locate(reinterpret_cast<uintptr_t>(pd),base,memory);auto l=std::make_shared<Lease>();l->id=nextId++;l->pd=reinterpret_cast<uintptr_t>(pd);l->context=c;leases.emplace(l->id,l);return l->id;}catch(...){return 0;}
}
CF_API int esc_cf_browser_open(uint64_t id){
 std::lock_guard<std::mutex> lock(mutex);auto i=leases.find(id);if(i==leases.end())return browser::Unsupported;
 auto l=i->second;if(l->released)return browser::Unsupported;if(l->state==browser::Opening)return browser::Busy;
 l->selected.clear();l->requested=true;l->state=browser::Opening;return browser::Opening;
}
CF_API int esc_cf_browser_poll(uint64_t id,char* path,size_t size){
 std::lock_guard<std::mutex> lock(mutex);auto i=leases.find(id);if(i==leases.end())return browser::Unsupported;
 auto l=i->second;if(l->state==browser::Selected){if(!path||size<=l->selected.size())return browser::Failed;std::memcpy(path,l->selected.c_str(),l->selected.size()+1);l->state=browser::Idle;return browser::Selected;}return l->state;
}
CF_API void esc_cf_browser_release(uint64_t id){
 std::lock_guard<std::mutex> lock(mutex);auto i=leases.find(id);if(i==leases.end())return;
 auto l=i->second;l->released=true;l->requested=false;
 // Pd unload on the GUI thread restores immediately, before native owners die.
 if(gui()&&detach(l))leases.erase(i);
}
CF_API void esc_cf_start_visibility(void* token,void* nativePdData,int loaded){
 if(!token)return;
 std::lock_guard<std::mutex> lock(mutex);
 auto found=startControls.find(token);
 if(!nativePdData){
  if(found!=startControls.end())found->second.released=true;
  return;
 }
 if(identified&&!identity)return;
 if(found!=startControls.end()){
  const auto pd=reinterpret_cast<uintptr_t>(nativePdData);
  if(found->second.pd!=pd)found->second={pd,0,loaded!=0,false};
  else{found->second.loaded=loaded!=0;found->second.released=false;}
  return;
 }
 if(startControls.size()>=32)return;
 try{startControls.emplace(token,host::StartVisibility{
      reinterpret_cast<uintptr_t>(nativePdData),0,loaded!=0,false});}
 catch(const std::bad_alloc&){}
}
// Pinned executable DT_NEEDED is libSDL3.so.0: SDL_PollEvent returns bool.
// SDL_Event remains opaque to this pass-through interceptor.
CF_API bool SDL_PollEvent(void* event){
 static auto real=reinterpret_cast<bool(*)(void*)>(dlsym(RTLD_NEXT,"SDL_PollEvent"));
 if(!real)return 0;
 pump();return real(event);
}
