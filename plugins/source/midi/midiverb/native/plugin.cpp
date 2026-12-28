// SPDX-License-Identifier: GPL-3.0-only
#include "m_pd.h"
#include "engine.hpp"
#include "text_atlas.hpp"
namespace {
t_class* klass;
struct Object {t_object object;t_float signal;mv::Engine* engine;mv::TextAtlas* atlas;t_symbol* textArray;int shownProgram;t_outlet* status;t_outlet* image;t_clock* clock;int shownBank;};
void parameter(Object* o,t_symbol*,int count,t_atom* a){if(count!=3)return;float index=atom_getfloat(a),l=atom_getfloat(a+1),r=atom_getfloat(a+2);if(!std::isfinite(index)||index<0||index>=8||std::floor(index)!=index||!std::isfinite(l)||!std::isfinite(r))return;o->engine->parameter[int(index)][0]=l;o->engine->parameter[int(index)][1]=r;}
void status(Object* o){
 t_atom a[102];SETSYMBOL(a,gensym("ROM"));SETSYMBOL(a+1,gensym("states"));
 const char* labels[3]={"Verb-I","Verb-II","Fex"};
 for(int i=0;i<3;++i){std::string label=labels[i];if(!o->engine->roms.ready[i])label+="-MISSING";SETSYMBOL(a+i+2,gensym(label.c_str()));}
 outlet_list(o->status,gensym("list"),5,a);
 int bank=mv::bounded(o->engine->parameter[0][0],0,2);
 SETSYMBOL(a,gensym("Program"));SETSYMBOL(a+1,gensym("states"));
 for(int i=0;i<mv::banks[bank].count;++i){char label[120];snprintf(label,sizeof(label),"%02d",i+mv::banks[bank].first);SETSYMBOL(a+i+2,gensym(label));}
 outlet_list(o->status,gensym("list"),mv::banks[bank].count+2,a);o->shownBank=bank;
}
void paint(Object* o,int bank,int program){
 auto* array=reinterpret_cast<t_garray*>(pd_findbyclass(o->textArray,garray_class));int size=0;t_word* words=nullptr;
 if(!array||!garray_getfloatwords(array,&size,&words)||size!=int(mv::TextAtlas::pixels))return;
 const auto* mask=o->atlas->frame(bank,program);
 for(size_t i=0;i<mv::TextAtlas::pixels;++i)words[i].w_float=mask?float(mask[i])*(1.f/255.f):0.f;
 // The S-4 copies array data on _torso_array receipt, not continuously.
 // Publish only after every pixel is ready, outside perform().
 o->shownProgram=program;
 t_atom name;SETSYMBOL(&name,o->textArray);outlet_list(o->image,gensym("list"),1,&name);
}
void tick(Object* o){int bank=mv::bounded(o->engine->parameter[0][0],0,2);int program=mv::bounded(o->engine->parameter[1][0],0,mv::banks[bank].count-1);bool changed=bank!=o->shownBank;if(changed)status(o);if(changed||program!=o->shownProgram)paint(o,bank,program);clock_delay(o->clock,25);}
t_int* perform(t_int* w){auto* o=reinterpret_cast<Object*>(w[1]);o->engine->process(reinterpret_cast<float*>(w[2]),reinterpret_cast<float*>(w[3]),reinterpret_cast<float*>(w[4]),reinterpret_cast<float*>(w[5]),int(w[6]));return w+7;}
void dsp(Object* o,t_signal** s){o->engine->sampleRate(s[0]->s_sr);dsp_add(perform,6,o,s[0]->s_vec,s[1]->s_vec,s[2]->s_vec,s[3]->s_vec,s[0]->s_n);}
void release(Object* o){if(o->clock)clock_free(o->clock);delete o->engine;delete o->atlas;}
void* create(t_symbol*,int argc,t_atom* argv){
 auto* o=reinterpret_cast<Object*>(pd_new(klass));o->engine=nullptr;o->atlas=nullptr;o->clock=nullptr;o->shownBank=-1;o->shownProgram=-1;
 o->textArray=argc>1&&argv[1].a_type==A_SYMBOL?atom_getsymbol(argv+1):gensym("mv-text");
 try{
  o->engine=new mv::Engine;o->atlas=new mv::TextAtlas;
  std::string base=canvas_getdir(canvas_getcurrent())->s_name;
  std::string folder=argc&&argv[0].a_type==A_SYMBOL?atom_getsymbol(argv)->s_name:"roms";
  o->engine->roms.loadAll(base+"/"+folder);o->engine->sampleRate(48000);
  if(!o->atlas->load(base+"/program-names.mvtxt"))pd_error(o,"MidiReverb: program-name atlas missing or invalid");
  signalinlet_new(&o->object,0);outlet_new(&o->object,gensym("signal"));outlet_new(&o->object,gensym("signal"));o->status=outlet_new(&o->object,gensym("list"));o->image=outlet_new(&o->object,gensym("list"));o->clock=clock_new(o,reinterpret_cast<t_method>(tick));clock_delay(o->clock,1);return o;
 }catch(...){pd_free(reinterpret_cast<t_pd*>(o));return nullptr;}
}
}
extern "C" __attribute__((visibility("default"))) void esc_midireverb_v002_tilde_setup(){static_assert(sizeof(t_float)==4,"Pd32 ABI");klass=class_new(gensym("esc_midireverb_v002~"),reinterpret_cast<t_newmethod>(create),reinterpret_cast<t_method>(release),sizeof(Object),CLASS_DEFAULT,A_GIMME,A_NULL);CLASS_MAINSIGNALIN(klass,Object,signal);class_addmethod(klass,reinterpret_cast<t_method>(parameter),gensym("p"),A_GIMME,A_NULL);class_addmethod(klass,reinterpret_cast<t_method>(status),gensym("status"),A_NULL);class_addmethod(klass,reinterpret_cast<t_method>(dsp),gensym("dsp"),A_CANT,A_NULL);}
