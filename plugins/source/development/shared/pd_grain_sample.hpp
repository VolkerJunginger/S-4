// SPDX-License-Identifier: MIT
#pragma once
#include "grain_sample_audio.hpp"
#include "sample_browser/native/browser_api.hpp"
#include "sample_browser/native/state_path.hpp"
#include <atomic>
#include <chrono>
#include <dlfcn.h>
#include <filesystem>
#include <memory>
#include <thread>

namespace esc_dsp {
namespace browser = cornflakes::browser;

// Pd clock and signal methods use the same libpd scheduler. The worker only
// touches the request mailbox and engines that are awaiting adoption/retirement.
template<class Engine,unsigned WaveformBins=0,unsigned MaxFrames=384000,unsigned ControlCount=16>
class PdGrainSample {
    static_assert(ControlCount<=32);
    static constexpr unsigned fadeFrames = 240;
    static constexpr unsigned stateCount = cornflakes::state::count+2*WaveformBins;
    struct Loaded {
        GrainSample sample;
        Engine engine;
        std::array<float,2*WaveformBins> peaks{};
        std::array<char,4096> path{};
        explicit Loaded(const char* file) : sample{cornflakes::loadSample(file,false,MaxFrames)} {
            std::strcpy(path.data(),file);
            cornflakes::normalizeSamplePeak(sample.pcm);
            engine.useSample(sample);
            if constexpr(WaveformBins>0){
                const auto frames=sample.pcm.left.size();
                for(size_t i=0;i<frames;++i){
                    const size_t bin=i*WaveformBins/frames*2;
                    peaks[bin]=std::min({peaks[bin],sample.pcm.left[i],sample.pcm.right[i]});
                    peaks[bin+1]=std::max({peaks[bin+1],sample.pcm.left[i],sample.pcm.right[i]});
                }
            }
        }
    };
    static_assert(std::atomic<Loaded*>::is_always_lock_free);
    t_symbol* arrayName;
    t_symbol* materialMessage = gensym("sample_material");
    t_symbol* loadedMessage = gensym("sample_loaded");
    t_symbol* arrayMessage = gensym("sample_array");
    t_symbol* errorMessage = gensym("sample_error");
    t_symbol* list = gensym("list");
    Engine live;
    Loaded* active = nullptr;
    std::array<std::array<float,2>,ControlCount> controls{};
    unsigned received = 0;
    uint32_t pathHash = 0;
    bool announced = false;
    bool clearRequested = false;
    bool playing = false;
    float lastL = 0, lastR = 0, fadeL = 0, fadeR = 0;
    unsigned fadeLeft = 0;
    std::atomic<bool> stop{false}, material{false}, unavailable{false}, busy{false}, error{false};
    std::atomic<int> request{0}; // 1 browser, 2 restored path
    std::array<char,4096> requestedPath{};
    std::atomic<Loaded*> pending{nullptr}, retired{nullptr};
    std::thread worker;
    using StartVisibility = void(*)(void*,void*,int);
    StartVisibility startVisibility = nullptr;
    void* nativePdData = nullptr;
    std::atomic<int> startState{0};

    void publishStartVisibility(){
        // Pd clocks may execute on the audio thread. The Factory hook takes
        // a GUI mutex and may allocate; only publish a lock-free state here.
        startState.store(sampleLoaded() ? 1 : 0);
    }

    void run(void* data,browser::Create create,browser::Open open,browser::Poll poll,browser::Release release) {
        uint64_t lease = 0;
        int sentState = -1;
        auto updateVisibility = [&] {
            const int desired = startState.load();
            if(startVisibility && desired != sentState){
                startVisibility(this,data,desired);
                sentState=desired;
            }
        };
        // Allow the MATERIAL owner to finish construction before probing again.
        for(unsigned attempt=0;attempt<20&&!stop.load();++attempt) {
            updateVisibility();
            if(!create||!open||!poll||!release)break;
            lease=create(data);
            if(lease) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        if(!lease)unavailable.store(true);
        else material.store(true);
        bool browsing = false;
        while(!stop.load()){
            updateVisibility();
            if(!lease){
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
                continue;
            }
            delete retired.exchange(nullptr);
            std::array<char,4096> path{};
            if(!browsing){
                int command=request.exchange(0);
                if(command==1){
                    browsing=open(lease)==browser::Opening;
                    if(!browsing){error.store(true);busy.store(false);}
                }else if(command==2) path=requestedPath;
            }
            if(browsing){
                int state=poll(lease,path.data(),path.size());
                if(state==browser::Selected) browsing=false;
                else if(state!=browser::Opening&&state!=browser::Idle){
                    browsing=false;
                    if(state!=browser::Cancelled) error.store(true);
                    busy.store(false);
                }
            }
            if(path[0]){
                try{
                    if(!std::filesystem::is_regular_file(path.data()))throw std::runtime_error("Sample is not a regular file");
                    auto replacement=std::make_unique<Loaded>(path.data());
                    pending.store(replacement.release());
                }catch(...){error.store(true);busy.store(false);}
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        if(lease)release(lease);
        if(startVisibility&&sentState>=0)startVisibility(this,nullptr,0);
    }

    void beginFade(){
        fadeL=lastL;fadeR=lastR;fadeLeft=fadeFrames;
    }

public:
    explicit PdGrainSample(const char* name) : arrayName(gensym(name)) {
        auto instance=reinterpret_cast<void*(*)()>(dlsym(RTLD_DEFAULT,"libpd_get_instancedata"));
        auto create=reinterpret_cast<browser::Create>(dlsym(RTLD_DEFAULT,"esc_cf_browser_create"));
        auto open=reinterpret_cast<browser::Open>(dlsym(RTLD_DEFAULT,"esc_cf_browser_open"));
        auto poll=reinterpret_cast<browser::Poll>(dlsym(RTLD_DEFAULT,"esc_cf_browser_poll"));
        auto release=reinterpret_cast<browser::Release>(dlsym(RTLD_DEFAULT,"esc_cf_browser_release"));
        nativePdData=instance?instance():nullptr;
        startVisibility=reinterpret_cast<StartVisibility>(dlsym(RTLD_DEFAULT,"esc_cf_start_visibility"));
        if(nativePdData&&(startVisibility||(create&&open&&poll&&release))){
            worker=std::thread([=]{run(nativePdData,create,open,poll,release);});
        }
    }

    ~PdGrainSample(){
        stop.store(true);
        if(worker.joinable())worker.join();
        delete pending.exchange(nullptr);
        delete retired.exchange(nullptr);
        delete active;
    }

    bool hasBrowser() const { return worker.joinable()&&!unavailable.load(); }

    void load(){
        if(material.load()&&!busy.exchange(true))request.store(1);
    }

    void clear(){
        if(material.load()&&active&&!busy.exchange(true))clearRequested=true;
    }

    void transport(bool play){
        if(play==playing)return;
        playing=play;
        if(active)beginFade();
    }

    void set(unsigned index,float left,float right){
        if(index>=controls.size()||!std::isfinite(left)||!std::isfinite(right))return;
        controls[index]={left,right};
        received|=1u<<index;
        live.set(index,left,right);
        if(active)active->engine.set(index,left,right);
    }

    bool sampleLoaded() const { return active!=nullptr; }
    bool samplePlaying() const { return active&&playing; }

    Engine& engine(){ return active?active->engine:live; }

    void process(const float* l,const float* r,float* a,float* b,unsigned n){
        if(active&&!playing){
            std::fill_n(a,n,0.f);
            std::fill_n(b,n,0.f);
        }else engine().process(l,r,a,b,n);
        for(unsigned i=0;i<n&&fadeLeft;++i,--fadeLeft){
            float amount=float(fadeLeft)/fadeFrames;
            a[i]+=(fadeL-a[i])*amount;
            b[i]+=(fadeR-b[i])*amount;
        }
        if(n){lastL=a[n-1];lastR=b[n-1];}
    }

    bool publishLiveWaveform(t_outlet* outlet,const std::array<float,2*WaveformBins>& peaks){
        auto* array=reinterpret_cast<t_garray*>(pd_findbyclass(arrayName,garray_class));
        int count=0;
        t_word* data=nullptr;
        if(!array||!garray_getfloatwords(array,&count,&data)||count<int(stateCount))return false;
        // The leading words hold saved sample state. Only update the
        // display tail and skip the host copy if the image is unchanged.
        bool changed=false;
        for(size_t i=0;i<peaks.size();++i){
            auto& word=data[cornflakes::state::count+i].w_float;
            changed|=word!=peaks[i];
            word=peaks[i];
        }
        if(changed){
            t_atom args[2];
            SETSYMBOL(args,arrayMessage);SETSYMBOL(args+1,arrayName);
            outlet_list(outlet,list,2,args);
        }
        return true;
    }

    void tick(t_outlet* outlet){
        publishStartVisibility();
        if(!material.load())return;
        auto number=[&](t_symbol* key,float value){
            t_atom args[2];
            SETSYMBOL(args,key);SETFLOAT(args+1,value);
            outlet_list(outlet,list,2,args);
        };
        auto publish=[&]{
            t_atom args[2];
            SETSYMBOL(args,arrayMessage);SETSYMBOL(args+1,arrayName);
            outlet_list(outlet,list,2,args);
        };
        if(!announced){announced=true;number(materialMessage,1);}
        if(error.exchange(false))number(errorMessage,1);
        auto* array=reinterpret_cast<t_garray*>(pd_findbyclass(arrayName,garray_class));
        int count=0;
        t_word* data=nullptr;
        if(!array||!garray_getfloatwords(array,&count,&data)||count<int(cornflakes::state::count))return;
        if(!retired.load()){
            if(clearRequested){
                retired.store(active);active=nullptr;clearRequested=false;
                publishStartVisibility();
                for(size_t i=0;i<std::min<size_t>(stateCount,count);++i)data[i].w_float=0;
                pathHash=0;
                busy.store(false);beginFade();number(loadedMessage,0);publish();
                return;
            }
            if(auto* next=pending.exchange(nullptr)){
                retired.store(active);active=next;
                publishStartVisibility();
                for(unsigned i=0;i<controls.size();++i)
                    if(received&(1u<<i))active->engine.set(i,controls[i][0],controls[i][1]);
                pathHash=cornflakes::state::encode(active->path.data(),[&](size_t i,float v){data[i].w_float=v;});
                if(count>=int(stateCount)){
                    for(size_t i=0;i<active->peaks.size();++i)
                        data[cornflakes::state::count+i].w_float=active->peaks[i];
                }
                busy.store(false);beginFade();publish();number(loadedMessage,1);
                return;
            }
        }
        // Native array recall can arrive after patch startup.
        if(!busy.load()&&data[0].w_float==67){
            auto low=data[6].w_float, high=data[7].w_float;
            if(pathHash&&low==float(pathHash&65535)&&high==float(pathHash>>16))return;
            std::array<char,4096> path{};
            uint32_t hash=cornflakes::state::decode([&](size_t i){return data[i].w_float;},path);
            if(hash&&hash!=pathHash&&!busy.exchange(true)){
                requestedPath=path;pathHash=hash;request.store(2);
            }
        }
    }
};

} // namespace esc_dsp
