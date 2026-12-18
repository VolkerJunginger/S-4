// SPDX-License-Identifier: GPL-2.0-or-later
#include "m_pd.h"
#include "core.hpp"
#include "plugin_control.hpp"
#include "receiver_latency.hpp"
#include "receiver_status.hpp"
#include <atomic>
#include <thread>
#include <random>
#include <cstdio>

namespace {
using namespace s4link;
struct Names { uint32_t count = 0; char labels[control::maxSources][96]{}; char ids[control::maxSources][19]{}; };
struct Choice { char id[19]{}; };
struct Active { char label[96]{}; };
struct State {
  std::atomic<bool> stop{false};
  unsigned offered=0; // Pd control thread only; browsing never subscribes
  Names displayed;
  Queue<Choice,8> selections;
  Queue<Active,8> active;
  std::atomic<unsigned> track{0};
  std::atomic<const bus::Shared*> shared{nullptr};
  Queue<Names, 8> names;
  Queue<display::View, 8> views;
  std::atomic<uint64_t> dspTime{0}, underruns{0};
  bus::Reader reader;
  std::thread worker;
  uint32_t rate = 48000;
};
struct Object { t_object object; State* state; t_clock* clock; t_outlet* messages; };
t_class* receiverClass = nullptr;

void work(State& state) {
  const char* configured = std::getenv("S4_LINK_PD_CONTROL_DIR");
  const std::string root = configured ? configured : control::directory;
  std::string instance;
  std::vector<std::unique_ptr<bus::Mapping>> mappings; // retain until perform has stopped
  try {
    control::privateDirectory(root);
    std::random_device random;
    char token[33]; std::snprintf(token, sizeof(token), "%08x%08x%08x%08x", random(), random(), random(), random());
    instance = root + "/" + token; control::privateDirectory(instance);

    std::string previous, requested, selectedId, selectedLabel, previousActive;
    unsigned counter = 0;
    uint64_t revision = 0;
    unsigned requestedLatency = 100, globalLatency = 100;
    display::Monitor monitor;
    display::View previousView{99, 99, 99};
    const auto publishView = [&](display::View view) {
      if (!(view == previousView)) if (auto* message = state.views.reserve()) {
        *message = view; state.views.commit(); previousView = view;
      }
    };
    while (!state.stop.load()) {
      try {
        control::write(instance + "/alive", std::to_string(getpid()) + " " + std::to_string(bus::now()) + " " + std::to_string(state.track.load()));
        const auto delay = control::read(root + "/latency", 8);
        if (!delay.empty() && delay.size() <= 3 && std::all_of(delay.begin(), delay.end(), [](unsigned char c) { return std::isdigit(c); })) {
          const auto parsed = unsigned(std::stoul(delay));
          if (parsed >= 10 && parsed <= 500) globalLatency = parsed;
        }
        while(auto* choice=state.selections.front()) {
          selectedId=choice->id;selectedLabel.clear();state.selections.pop();
        }
        const auto text = control::read(root + "/catalog-live");
        auto sources = control::decode(text);
        sources.erase(std::remove_if(sources.begin(),sources.end(),[](const control::Source& source){return !source.online;}),sources.end());
        if (text != previous) {
          if (auto* message = state.names.reserve()) {
            *message = {}; message->count = uint32_t(sources.size());
            for (size_t i = 0; i < sources.size(); ++i) {
              std::snprintf(message->labels[i],sizeof(message->labels[i]),"%s",sources[i].label.c_str());
              std::snprintf(message->ids[i],sizeof(message->ids[i]),"%s",sources[i].id.c_str());
            }
            state.names.commit(); previous = text;
          }
        }
        const auto found=std::find_if(sources.begin(),sources.end(),[&](const control::Source& source){return source.id==selectedId;});
        const bool online=found!=sources.end();
        if(online)selectedLabel=found->label;
        const auto active=selectedId.empty()?std::string("Off"):online?selectedLabel:"Missing:"+selectedLabel;
        if(active!=previousActive)if(auto* message=state.active.reserve()) {
          std::snprintf(message->label,sizeof(message->label),"%s",active.c_str());
          state.active.commit();previousActive=active;
        }
        const unsigned index=selectedId.empty()?0:1;
        const std::string id=selectedId;
        const auto latency = globalLatency;
        const bool changed = requested != id || requestedLatency != latency;
        if (changed) { state.shared.store(nullptr); ++revision; }
        if (changed || counter % 10 == 0) {
          if (id.empty()) { unlink((instance + "/request").c_str()); state.shared.store(nullptr); }
          else control::write(instance + "/request", id + " " + std::to_string(bus::now()) + " " + std::to_string(revision) + " " + std::to_string(latency) + "\n");
          requested = id;
          requestedLatency = latency;
        }
        // The daemon keeps this inode for the lifetime of the instance, including
        // source switches and daemon restarts. Never unmap under perform().
        if (!requested.empty() && mappings.empty()) {
          try { mappings.push_back(std::make_unique<bus::Mapping>(instance + "/audio", false)); }
          catch (const std::exception&) {}
        }
        const bool acknowledged = !requested.empty() && !mappings.empty() &&
          control::read(instance + "/applied", 64) == requested + " " + std::to_string(revision);
        if (acknowledged) state.shared.store(mappings.front()->get());
        const auto view = monitor.update(bus::now(), index,
          online, acknowledged, revision, latency,
          display::network(control::read(root + "/network", 128)),
          display::sample(control::read(instance + "/status", 192)), state.dspTime.load(), state.underruns.load());
        publishView(view);
      } catch (const std::exception&) {
        state.shared.store(nullptr); publishView({0, selectedId.empty() ? 0u : 1u, 5});
      }
      ++counter; std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
  } catch (const std::exception&) {}
  state.shared.store(nullptr);
  if (!instance.empty()) {
    unlink((instance + "/request").c_str());
    unlink((instance + "/alive").c_str());
    // Audio is daemon-owned. Leave the inactive bounded ring for reload safety;
    // daemon cleanup can remove it only after the lease has expired.
  }
}
void sourceValue(Object* object, t_floatarg value) {
  if (!std::isfinite(value) || value < 0 || value > control::maxSources) return;
  object->state->offered=unsigned(std::floor(value+.5));
}
void applyValue(Object* object,t_floatarg value) {
  if(!std::isfinite(value) || value<=0)return;
  auto& state=*object->state;
  const auto index=state.offered;
  if(index>state.displayed.count)return; // outdated/out-of-range selector never retunes
  if(auto* choice=state.selections.reserve()) {
    *choice={};
    if(index)std::snprintf(choice->id,sizeof(choice->id),"%s",state.displayed.ids[index-1]);
    state.selections.commit();
  }
}
void applyMessage(Object* object,t_symbol*,int count,t_atom* atoms) {
  if(!count)applyValue(object,1); // momentary actions may be a Pd bang
  else if(count==1 && atoms[0].a_type==A_FLOAT)applyValue(object,atoms[0].a_w.w_float);
}
void trackValue(Object* object, t_symbol*, int count, t_atom* atoms) {
  if (count != 1 || atoms[0].a_type != A_SYMBOL) return;
  const std::string name = atoms[0].a_w.w_symbol->s_name;
  const auto number = name.rfind("track", 0) == 0 ? name.substr(5) : name;
  if (number.size() == 1 && number[0] >= '1' && number[0] <= '4') object->state->track.store(unsigned(number[0] - '0'));
}
void tick(Object* object) {
  auto& state = *object->state;
  while (auto* message = state.names.front()) {
    t_atom atoms[control::maxSources + 3];
    SETSYMBOL(atoms, gensym("Source")); SETSYMBOL(atoms + 1, gensym("states")); SETSYMBOL(atoms + 2, gensym("Off"));
    for (size_t i = 0; i < message->count; ++i) SETSYMBOL(atoms + 3 + i, gensym(message->labels[i]));
    state.displayed=*message;
    outlet_list(object->messages, gensym("list"), int(message->count + 3), atoms);
    state.names.pop();
  }
  while(auto* active=state.active.front()) {
    t_atom atoms[4];SETSYMBOL(atoms,gensym("Active"));SETSYMBOL(atoms+1,gensym("states"));
    SETSYMBOL(atoms+2,gensym(active->label));SETSYMBOL(atoms+3,gensym(active->label));
    outlet_list(object->messages,gensym("list"),4,atoms);state.active.pop();
  }
  while (auto* view = state.views.front()) {
    const char* labels[] = {"Network", "Receive", "Buffer"};
    const char* values[] = {display::networks[view->network], display::receives[view->receive], display::buffers[view->buffer]};
    for (size_t i = 0; i < 3; ++i) {
      t_atom atoms[4]; SETSYMBOL(atoms, gensym(labels[i])); SETSYMBOL(atoms + 1, gensym("states"));
      // Two identical enum states keep the host's range nonzero. Turning or
      // modulating these indicators has no handler and cannot alter reception.
      SETSYMBOL(atoms + 2, gensym(values[i])); SETSYMBOL(atoms + 3, gensym(values[i]));
      outlet_list(object->messages, gensym("list"), 4, atoms);
    }
    state.views.pop();
  }
  clock_delay(object->clock, 100);
}
t_int* perform(t_int* w) {
  auto& state = *reinterpret_cast<Object*>(w[1])->state;
  const auto now = bus::now();
  state.reader.render(state.shared.load(), reinterpret_cast<t_sample*>(w[2]), reinterpret_cast<t_sample*>(w[3]), size_t(w[4]), state.rate, now);
  state.underruns.store(state.reader.underruns); state.dspTime.store(now);
  return w + 5;
}
void dsp(Object* object, t_signal** signals) {
  auto& state = *object->state;
  state.rate = uint32_t(signals[0]->s_sr); state.reader = bus::Reader{};
  dsp_add(perform, 4, object, signals[0]->s_vec, signals[1]->s_vec, signals[0]->s_length);
}
void release(Object* object) {
  if (object->clock) clock_free(object->clock);
  if (object->state) {
    object->state->stop.store(true);
    if (object->state->worker.joinable()) object->state->worker.join();
    delete object->state;
  }
}
void* create() {
  auto* object = reinterpret_cast<Object*>(pd_new(receiverClass));
  object->state = nullptr; object->clock = nullptr;
  try {
    object->state = new State;
    outlet_new(&object->object, gensym("signal")); outlet_new(&object->object, gensym("signal"));
    object->messages = outlet_new(&object->object, gensym("list"));
    object->clock = clock_new(object, reinterpret_cast<t_method>(tick));
    object->state->worker = std::thread([object] { work(*object->state); });
    clock_delay(object->clock, 100);
    return object;
  } catch (...) {
    pd_free(reinterpret_cast<t_pd*>(object)); return nullptr;
  }
}
}
extern "C" __attribute__((visibility("default"))) void esc_link_receive_v110_tilde_setup() {
  receiverClass = class_new(gensym("esc_link_receive_v110~"), reinterpret_cast<t_newmethod>(create),
    reinterpret_cast<t_method>(release), sizeof(Object), CLASS_DEFAULT, A_NULL);
  // class_addfloat is a header macro, not an exported function in libpd.
  class_addfloat(receiverClass, sourceValue);
  class_addmethod(receiverClass,reinterpret_cast<t_method>(applyMessage),gensym("apply"),A_GIMME,A_NULL);
  class_addmethod(receiverClass, reinterpret_cast<t_method>(trackValue), gensym("track"), A_GIMME, A_NULL);
  class_addmethod(receiverClass, reinterpret_cast<t_method>(dsp), gensym("dsp"), A_CANT, A_NULL);
}
