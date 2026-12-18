// Test-only JACK ABI provider; no actual server, Factory, MIDI or hardware.
#include <jack/jack.h>
#include <atomic>
#include <thread>
#include <chrono>
#include <cmath>
#include <cstring>
struct Client {
  JackProcessCallback callback=nullptr;void* context=nullptr;
  std::atomic<bool> stop{false},connected{false};
  std::thread worker;float buffer[128]{};double phase=0;
};
static std::atomic<bool> available{true};
static std::atomic<float> tempo{137.5};
extern "C" {
void factory_test_available(int v){available.store(v!=0);}
void factory_test_tempo(float v){tempo.store(v);}
jack_client_t* jack_client_open(const char*,jack_options_t,jack_status_t*,...){return reinterpret_cast<jack_client_t*>(new Client);}
int jack_client_close(jack_client_t* c){auto* p=reinterpret_cast<Client*>(c);p->stop=true;if(p->worker.joinable())p->worker.join();delete p;return 0;}
int jack_activate(jack_client_t* c){auto* p=reinterpret_cast<Client*>(c);p->worker=std::thread([p]{while(!p->stop){for(auto& x:p->buffer){x=p->connected && available?float(p->phase):0;p->phase+=tempo.load()/(60.*48000);p->phase-=std::floor(p->phase);}p->callback(128,p->context);std::this_thread::sleep_for(std::chrono::milliseconds(1));}});return 0;}
int jack_deactivate(jack_client_t* c){auto* p=reinterpret_cast<Client*>(c);p->stop=true;if(p->worker.joinable())p->worker.join();return 0;}
jack_port_t* jack_port_register(jack_client_t* c,const char*,const char*,unsigned long,unsigned long){return reinterpret_cast<jack_port_t*>(c);}
void* jack_port_get_buffer(jack_port_t* p,jack_nframes_t){return reinterpret_cast<Client*>(p)->buffer;}
const char* jack_port_name(const jack_port_t*){return "factory-test:phase";}
int jack_set_process_callback(jack_client_t* c,JackProcessCallback f,void* context){auto* p=reinterpret_cast<Client*>(c);p->callback=f;p->context=context;return 0;}
jack_nframes_t jack_get_sample_rate(jack_client_t*){return 48000;}
jack_nframes_t jack_get_buffer_size(jack_client_t*){return 128;}
int jack_connect(jack_client_t* c,const char* from,const char* to){if(std::strcmp(from,"clock:out_1")||std::strcmp(to,"factory-test:phase"))return 1;reinterpret_cast<Client*>(c)->connected=true;return 0;}
jack_port_t* jack_port_by_name(jack_client_t* c,const char* name){return available && !std::strcmp(name,"clock:out_1")?reinterpret_cast<jack_port_t*>(c):nullptr;}
void jack_on_shutdown(jack_client_t*,JackShutdownCallback,void*){}
int jack_get_cycle_times(const jack_client_t*,jack_nframes_t*,jack_time_t*,jack_time_t*,float*){return 0;}
jack_time_t jack_get_time(){return 0;}
const char** jack_port_get_all_connections(const jack_client_t*,const jack_port_t*){return nullptr;}
void jack_free(void*){}
int jack_set_xrun_callback(jack_client_t*,JackXRunCallback,void*){return 0;}
void jack_port_get_latency_range(jack_port_t*,jack_latency_callback_mode_t,jack_latency_range_t* r){r->min=r->max=0;}
}
