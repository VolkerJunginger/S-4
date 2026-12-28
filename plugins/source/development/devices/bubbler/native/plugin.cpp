// S-4 Pd 0.56 float ABI wrapper. All buffers allocate before DSP starts.
#include "m_pd.h"
#include "core.hpp"
#include "../BUBBLER.torsoplugin/tables.hpp"
#include <new>
namespace {
struct Object { t_object object; t_float signal; bubbler::Engine* engine; double sr; t_outlet* messages; t_outlet* display; t_clock* timer; t_symbol* arrayName; uint64_t lastFrame; unsigned received[16][2]; bool initialized[16],active; };
t_class* klass;
void publish(Object* o,unsigned i,const char* field,float value) {
 t_atom a[3];SETSYMBOL(a,gensym(bubbler::labels[i]));SETSYMBOL(a+1,gensym(field));SETFLOAT(a+2,value);
 outlet_list(o->messages,gensym("list"),3,a);
}
void init(Object* o,t_floatarg raw) {
 if(!std::isfinite(raw)||raw<0||raw>15||raw!=std::floor(raw))return;
 unsigned i=unsigned(raw);if(o->initialized[i])return;o->initialized[i]=true;
 publish(o,i,"default",float(bubbler::defaultIndices[i]));
  // Set a fresh value before raising min: a host can synchronously echo the
  // newly clamped minimum back to this object while handling the message.
  if(o->received[i][0]==0&&o->received[i][1]==0){
   o->engine->set(i,bubbler::defaults[i],bubbler::defaults[i]);
   publish(o,i,"value",float(bubbler::defaultIndices[i]));
  }
  publish(o,i,"min",1);
}
void parameter(Object* o,t_symbol*,int count,t_atom* a) {
 if(count!=3||a[0].a_type!=A_FLOAT||a[1].a_type!=A_FLOAT||a[2].a_type!=A_FLOAT)return;
 float i=atom_getfloat(a);if(!std::isfinite(i)||i<0||i>15||i!=std::floor(i))return;
 float l=atom_getfloat(a+1),r=atom_getfloat(a+2);
 if(!std::isfinite(l)||!std::isfinite(r))return;
 unsigned index=unsigned(i);
 auto decode=[&](float v,unsigned side){
  unsigned n=unsigned(std::floor(std::clamp(v,0.f,float(bubbler::counts[index]))+.5f));
  o->received[index][side]=n;
  return n?bubbler::values[index][n-1]:bubbler::defaults[index];
 };
 float left=decode(l,0),right=decode(r,1);o->engine->set(index,left,right);
}
t_int* perform(t_int* w) {
 auto* o=reinterpret_cast<Object*>(w[1]);
 if(!o->active){auto* l=reinterpret_cast<float*>(w[2]);auto* r=reinterpret_cast<float*>(w[3]);auto* a=reinterpret_cast<float*>(w[4]);auto* b=reinterpret_cast<float*>(w[5]);for(int i=0;i<int(w[6]);++i){float x=l[i],y=r[i];a[i]=x;b[i]=y;}return w+7;}
 o->engine->process(reinterpret_cast<float*>(w[2]),reinterpret_cast<float*>(w[3]),reinterpret_cast<float*>(w[4]),reinterpret_cast<float*>(w[5]),unsigned(w[6]));
 return w+7;
}
void dsp(Object* o,t_signal** s) {
 o->active=s[0]->s_sr==o->sr;
 if(!o->active)pd_error(o,"BUBBLER requires 48000 Hz; passing dry");
 dsp_add(perform,6,o,s[0]->s_vec,s[1]->s_vec,s[2]->s_vec,s[3]->s_vec,s[0]->s_n);
}
// Pd clocks and signal methods use the same libpd scheduler (Clouds/Beads).
// Re-announce after the complete copy, not from the per-sample DSP path.
void displayTick(Object* o){
 const auto frames=o->engine->framesProcessed();
 if(frames!=o->lastFrame){
  auto* array=reinterpret_cast<t_garray*>(pd_findbyclass(o->arrayName,garray_class));
  int count=0;t_word* data=nullptr;
  if(array&&garray_getfloatwords(array,&count,&data)&&count==int(bubbler::viewCount)){
   auto view=o->engine->view();
   for(unsigned i=0;i<view.size();++i)data[i].w_float=view[i];
   t_atom a;SETSYMBOL(&a,o->arrayName);
   outlet_list(o->display,gensym("list"),1,&a);
   o->lastFrame=frames;
  }
 }
 clock_delay(o->timer,50);
}
void release(Object* o){if(o->timer)clock_free(o->timer);delete o->engine;}
void* create() {
 auto* o=reinterpret_cast<Object*>(pd_new(klass));o->engine=nullptr;o->timer=nullptr;o->sr=48000;o->active=false;o->lastFrame=0;
 for(bool& initialized:o->initialized)initialized=false;
 for(auto& row:o->received)row[0]=row[1]=0;
 try{o->engine=new bubbler::Engine(o->sr);}catch(...){pd_free(reinterpret_cast<t_pd*>(o));return nullptr;}
 signalinlet_new(&o->object,0);outlet_new(&o->object,gensym("signal"));outlet_new(&o->object,gensym("signal"));
 o->messages=outlet_new(&o->object,gensym("list"));
 o->display=outlet_new(&o->object,gensym("list"));o->arrayName=gensym("BUBBLER_View");
 o->timer=clock_new(o,reinterpret_cast<t_method>(displayTick));clock_delay(o->timer,50);
 return o;
}
}
extern "C" __attribute__((visibility("default"))) void esc_bubbler_v003_tilde_setup() {
 static_assert(sizeof(t_float)==4,"Pinned Pd float ABI");
 klass=class_new(gensym("esc_bubbler_v003~"),reinterpret_cast<t_newmethod>(create),reinterpret_cast<t_method>(release),sizeof(Object),CLASS_DEFAULT,A_NULL);
 CLASS_MAINSIGNALIN(klass,Object,signal);
 class_addmethod(klass,reinterpret_cast<t_method>(parameter),gensym("p"),A_GIMME,A_NULL);
 class_addmethod(klass,reinterpret_cast<t_method>(init),gensym("init"),A_FLOAT,A_NULL);
 class_addmethod(klass,reinterpret_cast<t_method>(dsp),gensym("dsp"),A_CANT,A_NULL);
}
