#!/usr/bin/env python3
"""Pinned original Beads DSP, portable Pd external and reproducible S-4 build."""
import argparse,hashlib,importlib.util,json,os,platform,shutil,subprocess,tempfile
from pathlib import Path
BASE=Path('development/devices/beads')
SOURCES=['beads/dsp/processor.cc','beads/dsp/delay_clock.cc','beads/dsp/delay_controller.cc','beads/dsp/trigger_generator.cc','beads/dsp/mu_law.cc','beads/resources.cc','stmlib/dsp/units.cc','stmlib/utils/random.cc']
def run(args):
 p=subprocess.run(list(map(str,args)),capture_output=True,text=True)
 if p.returncode:raise RuntimeError('Command failed: '+str(args)+'\n'+p.stdout[-5000:]+p.stderr[-5000:])
 return p.stdout+p.stderr

def verify_sources(root):
 base=root/BASE;lock=json.loads((base/'SOURCES.json').read_text())
 for name,expected in lock['files'].items():
  if name.startswith('artwork/'):continue
  p=base/name
  if p.is_symlink():raise ValueError('Symlink in Beads source')
  data=p.read_bytes();blob=hashlib.sha1(b'blob '+str(len(data)).encode()+b'\0'+data).hexdigest()
  if hashlib.sha256(data).hexdigest()!=expected['sha256'] or blob!=expected['git_blob']:raise ValueError('Beads source pin mismatch: '+name)
 clock=json.loads((base/'clock/SOURCE.json').read_text())
 for item in clock['files']:
  raw=(base/'sdk'/item['path']).read_bytes();assert hashlib.sha1(b'blob '+str(len(raw)).encode()+b'\0'+raw).hexdigest()==item['git_blob'],'JACK header changed'
 assert hashlib.sha256((base/'clock/estimator.hpp').read_bytes()).hexdigest()==clock['estimator_sha256']
 reference=json.loads((base/'tests/reference/SOURCE.json').read_text())
 for filename,digest in reference['files'].items():
  assert hashlib.sha256((base/'tests/reference'/filename).read_bytes()).hexdigest()==digest,'Frozen adapter changed'
 return len(lock['files'])

def portable(root,out):
 # Original archives remain byte-exact. Documented overlays are materialized
 # only in temporary compiler input. Thread-local RNG plus per-engine state
 # removes the firmware-global RNG race between independent Pd audio threads.
 upstream=root/BASE/'upstream'
 for name,before,after in [('stmlib/utils/random.h','static uint32_t rng_state_;','static thread_local uint32_t rng_state_;'),('stmlib/utils/random.cc','uint32_t Random::rng_state_','thread_local uint32_t Random::rng_state_')]:
  src=(upstream/name).read_text();assert src.count(before)==1
  p=out/name;p.parent.mkdir(parents=True,exist_ok=True);p.write_text(src.replace(before,after))
 src=(upstream/'stmlib/dsp/dsp.h').read_text()
 # Original lookup reads table[size+1] at index1 even with zero fractional
 # weight. Exact endpoint return preserves its defined mathematical result.
 before='inline float Interpolate(const float* table, float index, float size) {'
 assert src.count(before)==1
 path=out/'stmlib/dsp/dsp.h';path.parent.mkdir(parents=True,exist_ok=True)
 path.write_text(src.replace(before,before+'\n  if (index == 1.0f) return table[static_cast<int>(size)];'))
 # Use the pinned delay writer so byte packing and wrap interpolation match
 # every original quality, including the 12-bit packed mono format.
 for name,before,method in [
  ('beads/dsp/granular_processor.h','  inline int* mutable_delay_write_ptr(bool mono)',"""  int SampleCapacity(bool mono) const { return mono ? max_delay * 2 : max_delay; }
  void BeginSampleWindow(bool mono) {
    if (mono) mono_delay_line_.Reset(false);
    else stereo_delay_line_.Reset(false);
    granular_player_.Reset();
    multitap_delay_.Reset();
  }
  void WriteSampleFrame(bool mono, FloatFrame frame) {
    if (mono) mono_delay_line_.Write(frame);
    else stereo_delay_line_.Write(frame);
  }
"""),
  ('beads/dsp/processor.h','  inline int* mutable_delay_write_ptr()',"""  int SampleCapacity() const {
    switch (media_) {
      case MEDIA_DIRTY_TAPE: return processor_dirty_tape_.SampleCapacity(mono_);
      case MEDIA_CLEAN_TAPE: return processor_clean_tape_.SampleCapacity(mono_);
      case MEDIA_VINTAGE_DIGITAL: return processor_vintage_digital_.SampleCapacity(mono_);
      default: return processor_digital_.SampleCapacity(mono_);
    }
  }
  void BeginSampleWindow() {
    switch (media_) {
      case MEDIA_DIRTY_TAPE: processor_dirty_tape_.BeginSampleWindow(mono_); break;
      case MEDIA_CLEAN_TAPE: processor_clean_tape_.BeginSampleWindow(mono_); break;
      case MEDIA_VINTAGE_DIGITAL: processor_vintage_digital_.BeginSampleWindow(mono_); break;
      default: processor_digital_.BeginSampleWindow(mono_); break;
    }
  }
  bool IsSampleDelayMode() const { return delay_mode_transition_ > 0; }
  void WriteSampleFrame(FloatFrame frame) {
    switch (media_) {
      case MEDIA_DIRTY_TAPE: processor_dirty_tape_.WriteSampleFrame(mono_, frame); break;
      case MEDIA_CLEAN_TAPE: processor_clean_tape_.WriteSampleFrame(mono_, frame); break;
      case MEDIA_VINTAGE_DIGITAL: processor_vintage_digital_.WriteSampleFrame(mono_, frame); break;
      default: processor_digital_.WriteSampleFrame(mono_, frame); break;
    }
  }
""")]:
  src=(upstream/name).read_text()
  assert src.count(before)==1
  path=out/name;path.parent.mkdir(parents=True,exist_ok=True)
  path.write_text(src.replace(before,method+before))
 # Read-only tap of the original voice state for the sample display.
 for name,before,method in [
  ('beads/dsp/delay_grain.h',' private:',"""  float DisplayStart() const { return initial_delay_ / 1024.0f; }
  float DisplayHead() const { return delay_ / 1024.0f; }
  float DisplayEnd() const {
    return DisplayHead() - (speed_ / 1024.0f) * remaining_samples();
  }

"""),
  ('beads/dsp/delay_granular_player.h',' private:',"""  template<class Visitor>
  void VisitActiveGrains(Visitor&& visit) const {
    for (const auto& grain : grain_) {
      if (!grain.done()) visit(grain.DisplayStart(), grain.DisplayHead(), grain.DisplayEnd());
    }
  }

"""),
  ('beads/dsp/granular_processor.h','  inline int* mutable_delay_write_ptr(bool mono)',"""  template<class Visitor>
  void VisitRecording(bool mono, Visitor&& visit) const {
    if (mono) visit(mono_delay_line_, ratio);
    else visit(stereo_delay_line_, ratio);
  }
  template<class Visitor>
  void VisitActiveGrains(Visitor&& visit) const {
    granular_player_.VisitActiveGrains(visit);
  }

"""),
  ('beads/dsp/processor.h','  inline int* mutable_delay_write_ptr()',"""  template<class Visitor>
  void VisitRecording(Visitor&& visit) const {
    switch (media_) {
      case MEDIA_DIRTY_TAPE: processor_dirty_tape_.VisitRecording(mono_, visit); break;
      case MEDIA_CLEAN_TAPE: processor_clean_tape_.VisitRecording(mono_, visit); break;
      case MEDIA_VINTAGE_DIGITAL: processor_vintage_digital_.VisitRecording(mono_, visit); break;
      default: processor_digital_.VisitRecording(mono_, visit); break;
    }
  }
  template<class Visitor>
  void VisitActiveGrains(Visitor&& visit) const {
    if (delay_mode_transition_ > 0) return;
    switch (media_) {
      case MEDIA_DIRTY_TAPE: processor_dirty_tape_.VisitActiveGrains(visit); break;
      case MEDIA_CLEAN_TAPE: processor_clean_tape_.VisitActiveGrains(visit); break;
      case MEDIA_VINTAGE_DIGITAL: processor_vintage_digital_.VisitActiveGrains(visit); break;
      default: processor_digital_.VisitActiveGrains(visit); break;
    }
  }

""")]:
  path=out/name
  src=(path if path.exists() else upstream/name).read_text()
  assert src.count(before)==1
  path.parent.mkdir(parents=True,exist_ok=True)
  path.write_text(src.replace(before,method+before))
 # Clamp randomized TIME to the chosen physical tile in the frozen sample.
 # Live instances keep the exact original distance-from-head expression.
 for name,before,after in [
  ('beads/dsp/granular_player.h','  bool monophonic_mode;',
   '  bool monophonic_mode;\n  float sample_delay_start = 0.f;\n  float sample_delay_end = 0.f;'),
  ('beads/dsp/delay_granular_player.h',
   '          p.time.value() * float(max_delay) + float(safety),',
   '          p.sample_delay_start > p.sample_delay_end\n'
   '              ? p.sample_delay_start + (p.sample_delay_end - p.sample_delay_start) * p.time.value()\n'
   '              : p.time.value() * float(max_delay) + float(safety),'),
 ]:
  path=out/name
  src=(path if path.exists() else upstream/name).read_text()
  assert src.count(before)==1
  path.parent.mkdir(parents=True,exist_ok=True)
  path.write_text(src.replace(before,after))
 return [str(out/n) if n=='stmlib/utils/random.cc' else str(upstream/n) for n in SOURCES]

def compile(root,out,host=True,test=None,sanitize=False):
 verify_sources(root);base=root/BASE
 with tempfile.TemporaryDirectory(prefix='beads-compile-') as tmp:
  overlay=Path(tmp);sources=portable(root,overlay)
  args=['c++','-std=c++17','-pthread','-DTEST','-O2','-fPIC','-fvisibility=hidden','-fno-strict-aliasing','-fwrapv','-I'+str(overlay),'-I'+str(base/'upstream'),'-I'+str(base/'sdk'),'-I'+str(base/'native')]
  if platform.system()=='Linux':args+=['-ftls-model=initial-exec']  # 4-byte RNG TLS: no first-audio-call TLS allocation.
  if test:
   args+=['-pthread']
   if sanitize:args+=['-O1','-g','-fsanitize=address,undefined','-fno-sanitize-recover=all']
   args+=[test]
  else:
   args+=['-shared',base/'native/plugin.cpp']
   if host and platform.system()=='Darwin':args+=['-undefined','dynamic_lookup','-Wl,-install_name,@rpath/'+out.name]
  return run(args+sources+(['-ldl'] if platform.system()=='Linux' else [])+['-o',out])

