// ESC_CODE; Pd 0.56 float32 ABI. All engine memory is allocated at creation.
#include "m_pd.h"
#include "engine.hpp"
#include "../../../shared/pd_grain_sample.hpp"
#include <new>
#include "../clock/reader.hpp"
namespace {
constexpr unsigned waveformBins=esc_dsp::liveWaveformBins;
using Runtime=esc_dsp::PdGrainSample<esc_beads::Engine,waveformBins,32*48000,esc_beads::count>;
constexpr std::array<const char*,15> viewKeys{{
 "beads_sample","beads_playing","beads_playhead","beads_target","beads_window_start","beads_window_end",
 "beads_grain0","beads_grain1","beads_grain2","beads_grain3",
 "beads_grain4","beads_grain5","beads_grain6","beads_grain7","beads_live",
}};
struct Object{
 t_object object;
 t_float signal;
 Runtime* sample;
 t_clock* sampleTimer;
 t_outlet* messages;
 t_outlet* view;
 t_symbol* list;
 bool active;
 beadsclock::Reader* clock;
 std::array<t_symbol*,viewKeys.size()> symbols;
 std::array<float,viewKeys.size()> previous;
 unsigned viewTick;
};

t_class* klass;
void parameter(Object* o,t_symbol*,int n,t_atom* a){
 if(n!=3||a[0].a_type!=A_FLOAT||a[1].a_type!=A_FLOAT||a[2].a_type!=A_FLOAT)return;
 float i=atom_getfloat(a);if(!std::isfinite(i)||i<0||i>=esc_beads::count||i!=std::floor(i))return;
 o->sample->set(unsigned(i),atom_getfloat(a+1),atom_getfloat(a+2));
 if(i==13&&std::isfinite(atom_getfloat(a+1))){
  const bool clock=atom_getfloat(a+1)>=1.5f;
  o->sample->set(15,float(clock),float(clock));
  o->clock->enable(clock);
 }
}
void trigger(Object* o){o->sample->engine().trigger();}
void freeze(Object* o){float value=float(o->sample->engine().toggleFreeze());o->sample->set(14,value,value);t_atom a[3];SETSYMBOL(a,gensym("Freeze"));SETSYMBOL(a+1,gensym("value"));SETFLOAT(a+2,value);outlet_list(o->messages,gensym("list"),3,a);}
t_int* perform(t_int* w){auto* o=reinterpret_cast<Object*>(w[1]);auto* l=reinterpret_cast<float*>(w[2]);auto* r=reinterpret_cast<float*>(w[3]);auto* a=reinterpret_cast<float*>(w[4]);auto* b=reinterpret_cast<float*>(w[5]);unsigned n=unsigned(w[6]);if(o->active){auto clock=o->clock->read();o->sample->engine().hostClock(clock.bpm,clock.phase,clock.valid);o->sample->process(l,r,a,b,n);}else for(unsigned i=0;i<n;++i){float x=l[i],y=r[i];a[i]=x;b[i]=y;}return w+7;}
void load(Object* o){o->sample->load();}
void transport(Object* o,t_float playing){if(std::isfinite(playing))o->sample->transport(playing>=.5f);}
void clearSample(Object* o){o->sample->clear();}
void sampleTick(Object* o){
 o->sample->tick(o->messages);
 if(++o->viewTick%2==0){
  const bool loaded=o->sample->sampleLoaded(),playing=o->sample->samplePlaying();
  auto frame=o->sample->engine().sampleView(playing);
  bool live=false;
  if(!loaded&&o->active){
   esc_dsp::LivePeaks peaks;
   frame=o->sample->engine().liveView(peaks);
   live=o->sample->publishLiveWaveform(o->messages,peaks);
  }
  std::array<float,viewKeys.size()> values{{float(loaded),float(playing||live),frame.playhead,frame.target,frame.windowStart,frame.windowEnd}};
  std::copy(frame.grains.begin(),frame.grains.end(),values.begin()+6);
  values.back()=float(live);
  for(unsigned i=0;i<values.size();++i){
   if(values[i]==o->previous[i])continue;
   o->previous[i]=values[i];
   t_atom args[2];
   SETSYMBOL(args,o->symbols[i]);
   SETFLOAT(args+1,values[i]);
   outlet_list(o->view,o->list,2,args);
  }
 }
 clock_delay(o->sampleTimer,25);
}
void dsp(Object* o,t_signal** s){o->active=s[0]->s_sr==48000;if(!o->active)pd_error(o,"BEADS requires 48000 Hz; passing dry");dsp_add(perform,6,o,s[0]->s_vec,s[1]->s_vec,s[2]->s_vec,s[3]->s_vec,s[0]->s_n);}
void release(Object* o){delete o->clock;if(o->sampleTimer)clock_free(o->sampleTimer);delete o->sample;}
void* create(){auto* o=reinterpret_cast<Object*>(pd_new(klass));o->sample=nullptr;o->sampleTimer=nullptr;o->clock=nullptr;o->active=false;
 try{o->sample=new Runtime("BEADS_SamplePath");o->clock=new beadsclock::Reader;}catch(...){pd_free(reinterpret_cast<t_pd*>(o));return nullptr;}
 signalinlet_new(&o->object,0);outlet_new(&o->object,gensym("signal"));outlet_new(&o->object,gensym("signal"));o->list=gensym("list");o->messages=outlet_new(&o->object,o->list);o->view=outlet_new(&o->object,o->list);
 o->viewTick=0;o->previous.fill(-2.f);
 for(unsigned i=0;i<viewKeys.size();++i)o->symbols[i]=gensym(viewKeys[i]);
 o->sampleTimer=clock_new(o,reinterpret_cast<t_method>(sampleTick));
 clock_delay(o->sampleTimer,25);
 return o;
}
}
extern "C" __attribute__((visibility("default"))) void esc_beads_v013_tilde_setup(){
 static_assert(sizeof(t_float)==4,"Pd32 ABI");klass=class_new(gensym("esc_beads_v013~"),reinterpret_cast<t_newmethod>(create),reinterpret_cast<t_method>(release),sizeof(Object),CLASS_DEFAULT,A_NULL);
 CLASS_MAINSIGNALIN(klass,Object,signal);class_addmethod(klass,reinterpret_cast<t_method>(parameter),gensym("p"),A_GIMME,A_NULL);class_addmethod(klass,reinterpret_cast<t_method>(trigger),gensym("trigger"),A_NULL);class_addmethod(klass,reinterpret_cast<t_method>(freeze),gensym("freeze"),A_NULL);class_addmethod(klass,reinterpret_cast<t_method>(load),gensym("load"),A_NULL);class_addmethod(klass,reinterpret_cast<t_method>(transport),gensym("transport"),A_FLOAT,A_NULL);class_addmethod(klass,reinterpret_cast<t_method>(clearSample),gensym("clear_sample"),A_NULL);class_addmethod(klass,reinterpret_cast<t_method>(dsp),gensym("dsp"),A_CANT,A_NULL);
}
