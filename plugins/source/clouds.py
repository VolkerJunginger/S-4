#!/usr/bin/env python3
"""Pinned original Clouds DSP, portable Pd external and reproducible S-4 build."""
import argparse,hashlib,importlib.util,json,os,platform,shutil,subprocess,tempfile
from pathlib import Path
BASE=Path('development/devices/clouds')
SOURCES=['clouds/dsp/granular_processor.cc','clouds/dsp/correlator.cc','clouds/dsp/mu_law.cc','clouds/dsp/pvoc/frame_transformation.cc','clouds/dsp/pvoc/phase_vocoder.cc','clouds/dsp/pvoc/stft.cc','clouds/resources.cc','stmlib/dsp/units.cc','stmlib/dsp/atan.cc','stmlib/utils/random.cc']
def run(args):
 p=subprocess.run(list(map(str,args)),capture_output=True,text=True)
 if p.returncode:raise RuntimeError('Command failed: '+str(args)+'\n'+p.stdout[-5000:]+p.stderr[-5000:])
 return p.stdout+p.stderr

def verify_sources(root):
 base=root/BASE;lock=json.loads((base/'SOURCES.json').read_text())
 for name,expected in lock['files'].items():
  if name.startswith('artwork/'):continue
  p=base/name
  if p.is_symlink():raise ValueError('Symlink in Clouds source')
  data=p.read_bytes();blob=hashlib.sha1(b'blob '+str(len(data)).encode()+b'\0'+data).hexdigest()
  if hashlib.sha256(data).hexdigest()!=expected['sha256'] or blob!=expected['git_blob']:raise ValueError('Clouds source pin mismatch: '+name)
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
 src=(upstream/'stmlib/fft/shy_fft.h').read_text();assert src.count('[-j]')==6
 path=out/'stmlib/fft/shy_fft.h';path.parent.mkdir(parents=True,exist_ok=True);path.write_text(src.replace('[-j]','[-static_cast<ptrdiff_t>(j)]'))
 src=(upstream/'clouds/dsp/correlator.cc').read_text()
 before='destination_bits |= destination[i + 1] >> (32 - offset_bits);'
 assert src.count(before)==1
 path=out/'clouds/dsp/correlator.cc';path.parent.mkdir(parents=True,exist_ok=True)
 path.write_text(src.replace(before,'if (offset_bits) '+before))
 # Pinned import adapter uses the original buffer's quantization and wrap tail.
 name='clouds/dsp/granular_processor.h'
 src=(upstream/name).read_text()
 before='  void PreparePersistentData();'
 assert src.count(before)==1
 method="""  unsigned SampleRate() const { return unsigned(sample_rate()); }
  void BeginSampleWindow() {
    if (low_fidelity_) {
      for (int i = 0; i < num_channels_; ++i) buffer_8_[i].Resync(0);
    } else {
      for (int i = 0; i < num_channels_; ++i) buffer_16_[i].Resync(0);
    }
    const int grains = ((num_channels_ == 1 ? 40 : 32) *
                        (low_fidelity_ ? 23 : 16)) >> 4;
    player_.Init(num_channels_, grains);
  }
  template<class Visitor>
  void VisitActiveGrains(Visitor&& visit) const {
    if (playback_mode_ == PLAYBACK_MODE_GRANULAR) player_.VisitActiveGrains(visit);
  }
  template<class Visitor>
  void VisitRecording(Visitor&& visit) const {
    if (playback_mode_ == PLAYBACK_MODE_SPECTRAL) return;
    if (low_fidelity_) visit(buffer_8_);
    else visit(buffer_16_);
  }
  void SetSampleInputGain(float left, float right) {
    if (num_channels_ == 1) left = (left + right) * 0.5f;
    if (low_fidelity_) {
      buffer_8_[0].SetReadGain(left);
      if (num_channels_ == 2) buffer_8_[1].SetReadGain(right);
    } else {
      buffer_16_[0].SetReadGain(left);
      if (num_channels_ == 2) buffer_16_[1].SetReadGain(right);
    }
  }
  void WriteSampleFrame(float left, float right) {
    if (num_channels_ == 1) left = (left + right) * 0.5f;
    if (low_fidelity_) {
      buffer_8_[0].Write(left);
      if (num_channels_ == 2) buffer_8_[1].Write(right);
    } else {
      buffer_16_[0].Write(left);
      if (num_channels_ == 2) buffer_16_[1].Write(right);
    }
  }
"""
 (out/name).write_text(src.replace(before,method+before))
 # Read-only granular voice snapshots. The grain and parameter layouts
 # and original scheduling algorithm remain byte-exact.
 for name,before,after in [
  ('clouds/dsp/grain.h','  inline bool active() { return active_; }',"""  inline bool active() { return active_; }
  bool DisplayActive() const { return active_; }
  float DisplayStart() const { return float(first_sample_); }
  float DisplayHead() const { return first_sample_ + phase_ / 65536.f; }
  float DisplayEnd() const { return first_sample_ + width_ * (phase_increment_ / 65536.f); }"""),
  ('clouds/dsp/granular_sample_player.h','  void Init(int32_t num_channels, int32_t max_num_grains) {',"""  template<class Visitor>
  void VisitActiveGrains(Visitor&& visit) const {
    for (int32_t i = 0; i < max_num_grains_; ++i) {
      const auto& grain = grains_[i];
      if (grain.DisplayActive()) visit(grain.DisplayStart(), grain.DisplayHead(), grain.DisplayEnd());
    }
  }

  void Init(int32_t num_channels, int32_t max_num_grains) {"""),
 ]:
  path=out/name
  src=(path if path.exists() else upstream/name).read_text()
  assert src.count(before)==1
  path.write_text(src.replace(before,after))
 # Apply sample Input gain after decoding the immutable recording, so a knob
 # change doesn't require rewriting the buffer or interrupting existing grains.
 name='clouds/dsp/audio_buffer.h'
 src=(upstream/name).read_text()
 for before,after in [
  ('    write_head_ = 0;\n    quantization_error_', '    write_head_ = 0;\n    read_gain_ = 1.0f;\n    quantization_error_'),
  ('  inline void Resync(', '  void SetReadGain(float gain) { read_gain_ = gain; }\n\n  inline void Resync('),
  ('  float quantization_error_;', '  float quantization_error_;\n  float read_gain_;'),
 ]:
  assert src.count(before)==1
  src=src.replace(before,after)
 assert src.count(' * scale;')==3
 (out/name).write_text(src.replace(' * scale;', ' * (scale * read_gain_);'))
 # WSOLA starts with both windows marked done. Re-arm them on scheduling
 # so that Stretch can read from the recorded or imported buffer.
 name='clouds/dsp/window.h'
 src=(upstream/name).read_text()
 before='    first_sample_ = (start + buffer_size) % buffer_size;'
 assert src.count(before)==1
 (out/name).write_text(src.replace(before,'    done_ = false;\n    half_ = false;\n'+before))
 # Spectral synthesis wraps phase in 16 bits. Convert the bounded pitch
 # product through a wider integer so pitches above unity wrap explicitly.
 name='clouds/dsp/pvoc/frame_transformation.cc'
 src=(upstream/name).read_text()
 before='static_cast<float>(phases_delta_[i]) * pitch_ratio);'
 assert src.count(before)==1
 (out/name).parent.mkdir(parents=True,exist_ok=True)
 (out/name).write_text(src.replace(before,'static_cast<uint32_t>(static_cast<float>(phases_delta_[i]) * pitch_ratio));'))
 return [str(out/n) if n in ('stmlib/utils/random.cc','clouds/dsp/correlator.cc','clouds/dsp/pvoc/frame_transformation.cc') else str(upstream/n) for n in SOURCES]

def compile(root,out,host=True,test=None,sanitize=False):
 verify_sources(root);base=root/BASE
 with tempfile.TemporaryDirectory(prefix='clouds-compile-') as tmp:
  overlay=Path(tmp);sources=portable(root,overlay)
  args=['c++','-std=c++17','-pthread','-DTEST','-O2','-fPIC','-fvisibility=hidden','-fno-strict-aliasing','-fwrapv','-I'+str(overlay),'-I'+str(base/'upstream'),'-I'+str(base/'sdk'),'-I'+str(base/'native')]
  if test:
   args+=['-pthread']
   if sanitize:args+=['-O1','-g','-fsanitize=address,undefined','-fno-sanitize-recover=all']
   args+=[test]
  else:
   args+=['-shared',base/'native/plugin.cpp']
   if host and platform.system()=='Darwin':args+=['-undefined','dynamic_lookup','-Wl,-install_name,@rpath/'+out.name]
  return run(args+sources+['-o',out])

