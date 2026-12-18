#!/usr/bin/env python3
"""Isolated actual-libpd loader/control/stereo test; no Factory/JACK changes."""
import ctypes as C
import hashlib
import json
import mmap
import os
from pathlib import Path
import struct
import sys
import tempfile
import time


def main(folder, host_library=None, bus_clock=None):
    bus_clock = bus_clock or (lambda: time.monotonic_ns() // 1000)
    with tempfile.TemporaryDirectory(prefix='s4-pd-receiver-check-') as temporary:
        root = Path(temporary); os.chmod(root, 0o700)
        os.environ['S4_LINK_PD_CONTROL_DIR'] = str(root)
        sources = ['0x0000000000000001', '0x0000000000000002']
        catalog = root / 'catalog-live'
        catalog.write_text('S4LINK1\n' + ''.join(s + ' 1 Test/Source' + str(i + 1) + '\n' for i, s in enumerate(sources)))
        catalog.chmod(0o600)
        library = Path(host_library or '/usr/lib/libpd-multi.so').resolve(strict=True)
        if host_library is None and hashlib.sha256(library.read_bytes()).hexdigest() != '980ec5e13ea2624aa23e9f9aa491caeb9f527eb7981858dc9aa5292eac1edf4a':
            raise RuntimeError('Unqualified libpd library; keep existing receiver installed')
        pd = C.CDLL(str(library), mode=C.RTLD_GLOBAL)
        PRINT = C.CFUNCTYPE(None, C.c_char_p)
        LIST = C.CFUNCTYPE(None, C.c_char_p, C.c_int, C.c_void_p)
        declared, errors, indicators = [], [], set()
        metadata = {}
        def printed(value):
            value = value.decode(errors='replace')
            if 'error' in value.lower() or "couldn't create" in value: errors.append(value)
        def listed(receiver, count, atoms):
            if receiver in (b'_torso_param',b'_torso_action'):
                declared.append(count)
                words = []
                atom = atoms
                for _ in range(count):
                    value = pd.libpd_get_symbol(atom) if pd.libpd_is_symbol(atom) else None
                    words.append(value.decode() if value else float(pd.libpd_get_float(atom)))
                    atom = pd.libpd_next_atom(atom)
                if len(words)==3 and words[1]=='index':
                    bucket='action_indices' if receiver==b'_torso_action' else 'parameter_indices'
                    metadata.setdefault(bucket,{})[words[0]]=int(words[2])
                if receiver==b'_torso_action' and len(words)>=3 and words[1]=='states':
                    metadata.setdefault('action_states',{})[words[0]]=words[2:]
                if receiver==b'_torso_param' and len(words)==3 and words[1] in ('default','value'):
                    metadata.setdefault('parameter_'+words[1],{})[words[0]]=words[2]
                if len(words)>=3 and words[1]=='states': metadata[words[0]]=words[2:]
                if len(words) == 4 and words[0] in ('Network', 'Receive', 'Buffer') and words[1] == 'states':
                    if words[2] != words[3]: errors.append('Indicator states differ')
                    indicators.add((words[0], words[2]))
        hooks = [PRINT(printed), LIST(listed)]
        specifications = [
            ('libpd_get_float', C.c_float, [C.c_void_p]), ('libpd_is_symbol', C.c_int, [C.c_void_p]), ('libpd_get_symbol', C.c_char_p, [C.c_void_p]), ('libpd_next_atom', C.c_void_p, [C.c_void_p]),
            ('libpd_init', C.c_int, []), ('libpd_bang', C.c_int, [C.c_char_p]), ('libpd_set_printhook', None, [PRINT]),
            ('libpd_set_listhook', None, [LIST]), ('libpd_bind', C.c_void_p, [C.c_char_p]),
            ('libpd_init_audio', C.c_int, [C.c_int, C.c_int, C.c_int]),
            ('libpd_openfile', C.c_void_p, [C.c_char_p, C.c_char_p]),
            ('libpd_closefile', None, [C.c_void_p]), ('libpd_float', C.c_int, [C.c_char_p, C.c_float]),
            ('libpd_start_message', C.c_int, [C.c_int]), ('libpd_add_float', None, [C.c_float]), ('libpd_add_symbol', None, [C.c_char_p]),
            ('libpd_finish_message', C.c_int, [C.c_char_p, C.c_char_p]),
            ('libpd_process_float', C.c_int, [C.c_int, C.POINTER(C.c_float), C.POINTER(C.c_float)]),
        ]
        for name, result, arguments in specifications:
            fn = getattr(pd, name); fn.restype = result; fn.argtypes = arguments
        pd.libpd_init(); pd.libpd_set_printhook(hooks[0]); pd.libpd_set_listhook(hooks[1]); binding = pd.libpd_bind(b'_torso_param'); action_binding=pd.libpd_bind(b'_torso_action')
        if pd.libpd_init_audio(2, 2, 48000): raise RuntimeError('libpd audio init failed')
        patch = pd.libpd_openfile(b'LINK AUDIO BRIDGE.pd', os.fsencode(folder))
        if not patch: raise RuntimeError('Pd receiver patch did not load')
        pd.libpd_start_message(1); pd.libpd_add_float(1); pd.libpd_finish_message(b'pd', b'dsp')
        output = (C.c_float * 256)(); unused = (C.c_float * 256)()
        memory, stream, generation, published, revision = None, None, 0, 0, None
        phase_peaks = []; phase_latencies = []
        try:
            for selection, choice, expected_latency in ((0, 0, 100), (1, None, 100), (1, 1, 15), (1, 10, 500), (1, 0, 10), (2, 7, 250), (0, 4, 100)):
                if pd.libpd_float(b'Source', selection): raise RuntimeError('Source receiver is unbound')
                if selection==1 and choice is None and len(phase_peaks)==1:
                    until=time.monotonic()+.25
                    while time.monotonic()<until:
                        pd.libpd_process_float(2,unused,output);time.sleep(.005)
                    if list(root.glob('*/request')):raise RuntimeError('Browsing Source subscribed without SELECT')
                if pd.libpd_float(b'SELECT', len(phase_peaks)%2): raise RuntimeError('Apply action is unbound')
                if choice is not None:
                    (root/'latency').write_text(str(expected_latency));(root/'latency').chmod(0o600)
                observed_latency = None
                simulated_rendered = 0
                end = time.monotonic() + 1.2; final_peak = 0
                while time.monotonic() < end:
                    network = root / 'network'
                    network.write_text('S4RX1 ' + str(bus_clock()) + ' 1 1'); network.chmod(0o600)
                    for request in root.glob('*/request'):
                        try: fields = request.read_text().split()
                        except FileNotFoundError: continue
                        if len(fields) != 4: raise RuntimeError('Expected per-instance latency protocol')
                        source, heartbeat, current_revision, latency = fields
                        if selection and source == sources[selection - 1] and int(latency) == expected_latency:
                            observed_latency = int(latency)
                        if memory is None:
                            audio = request.parent / 'audio'; stream = audio.open('w+b'); os.chmod(audio, 0o600)
                            stream.truncate(128 + 65536 * 8); memory = mmap.mmap(stream.fileno(), 0)
                        if current_revision != revision:
                            generation += 1; revision = current_revision
                            value = .25 if source == sources[0] else .125
                            memory[128:] = struct.pack('=ff', value, -value) * 65536
                            struct.pack_into('=9Q', memory, 0, 0x4553434c4e4b5258, 1, generation, published, 48000, 0, 0, published, published)
                            applied = request.parent / 'applied'; applied.write_text(source + ' ' + current_revision); applied.chmod(0o600)
                        simulated_rendered += 128
                        status = request.parent / 'status'
                        status.write_text('S4RX1 ' + str(bus_clock()) + ' ' + current_revision + ' ' + str(simulated_rendered) + ' 0'); status.chmod(0o600)
                        published += 128
                        struct.pack_into('=Q', memory, 64, published)  # reservation
                        struct.pack_into('=Q', memory, 56, published)
                        struct.pack_into('=Q', memory, 48, bus_clock())
                        struct.pack_into('=Q', memory, 40, 1)
                    if pd.libpd_process_float(2, unused, output): raise RuntimeError('Pd processing failed')
                    final_peak = max(abs(v) for v in output)
                    if any(abs(output[i] + output[i + 1]) > .001 for i in range(0, 256, 2)): raise RuntimeError('Stereo identity failed')
                    time.sleep(128 / 48000)
                phase_peaks.append(final_peak); phase_latencies.append(observed_latency)
                if selection and observed_latency != expected_latency: raise RuntimeError('Latency choice did not reach control protocol: selection='+str(selection)+' choice='+str(choice)+' Pd='+repr(errors))
            # Metadata follows missing sources and stale backend even while Pd
            # clocks/DSP continue. Indicators do not depend on musical amplitude.
            catalog.write_text('S4LINK1\n' + sources[0] + ' 0 Test/Source1\n' + sources[1] + ' 1 Test/Source2\n')
            pd.libpd_float(b'Source', 1)
            pd.libpd_float(b'SELECT', 1)
            until = time.monotonic() + .5
            while time.monotonic() < until:
                pd.libpd_process_float(2, unused, output); time.sleep(.005)
            (root / 'network').write_text('S4RX1 1 0 0')
            until = time.monotonic() + .5
            while time.monotonic() < until:
                pd.libpd_process_float(2, unused, output); time.sleep(.005)
            expected = {('Network', 'USB'), ('Network', 'Backend-off'), ('Receive', 'Receiving'),
                        ('Receive', 'Off'), ('Receive', 'Source-missing'), ('Receive', 'Backend-off'), ('Buffer', 'OK')}
            if not expected <= indicators: raise RuntimeError('Missing status transitions: ' + repr(expected - indicators) + ' observed=' + repr(indicators) + ' Pd=' + repr(errors))
            if errors: raise RuntimeError('Pd errors: ' + ''.join(errors))
            if not any(count == 5 for count in declared): raise RuntimeError('Dynamic Source states were not emitted')
            if not (phase_peaks[0] < .001 and all(.24 < value < .26 for value in phase_peaks[1:5]) and .12 < phase_peaks[5] < .13 and phase_peaks[6] < .001):
                raise RuntimeError('Source selection/audio mismatch: ' + repr(phase_peaks))
            def pump():
                until=time.monotonic()+.4
                while time.monotonic()<until:
                    pd.libpd_process_float(2,unused,output);time.sleep(.005)
            if metadata.get('Source')!=['Off','Test/Source2']:
                raise RuntimeError('Missing source was not removed from live list: '+repr(metadata.get('Source')))
            pd.libpd_float(b'Source',1);pd.libpd_bang(b'SELECT');pump()
            def requested_id():
                return [p.read_text().split()[0] for p in root.glob('*/request')]
            if requested_id()!=[sources[1]]:raise RuntimeError('SELECT did not bind displayed channel ID')
            third='0x0000000000000003'
            catalog.write_text('S4LINK1\n'+third+' 1 Test/Source3\n'+sources[1]+' 1 Test/Source2\n');pump()
            if requested_id()!=[sources[1]]:raise RuntimeError('List reordering retuned active audio')
            if metadata.get('Source')!=['Off','Test/Source3','Test/Source2'] or metadata.get('Active')!=['Test/Source2']*2:
                raise RuntimeError('Live source list/active identity disagree: '+repr(metadata))
            catalog.write_text('S4LINK1\n'+third+' 1 Test/Source3\n');pump()
            if requested_id()!=[sources[1]] or metadata.get('Source')!=['Off','Test/Source3'] or metadata.get('Active')!=['Missing:Test/Source2']*2:
                raise RuntimeError('Missing active source switched identity: '+repr(metadata))
            pd.libpd_float(b'Source',0);pd.libpd_float(b'SELECT',1);pump()
            if requested_id():raise RuntimeError('SELECT Off did not unsubscribe')
            expected_indices={'Active':0,'Network':2,'Receive':3,'Source':4,'Send':5,'Buffer':7}
            if metadata.get('parameter_indices')!=expected_indices:
                raise RuntimeError('Receiver control positions mismatch: '+repr(metadata))
            if metadata.get('action_indices')!={'SELECT':0} or metadata.get('action_states',{}).get('SELECT')!=['SELECT','SELECT']:
                raise RuntimeError('Triangle action text/index mismatch: '+repr(metadata))
            if set(metadata.get('action_states',{}))!={'SELECT'}:
                raise RuntimeError('Unexpected additional action: '+repr(metadata))
            if pd.libpd_float(b'_UnusedSquare',1)==0:raise RuntimeError('Square unexpectedly has a handler')
            if 'Latency' in metadata.get('parameter_indices',{}) or pd.libpd_float(b'Latency',0)==0:
                raise RuntimeError('Bridge still exposes a local latency control')
            pd.libpd_start_message(1);pd.libpd_add_symbol(b'track2');pd.libpd_finish_message(b'_torso_track',b'symbol');pump()
            leases=[p.read_text().split() for p in root.glob('*/alive')]
            if not leases or any(len(v)!=3 or v[2]!='2' for v in leases):
                raise RuntimeError('Track ownership must remain active with Source Off: '+repr(leases))
            # Native sends use the normal track output. Verify the Bridge's
            # opt-in stereo input path with real DSP, including fractional enums.
            for i in range(0,256,2): unused[i]=.125;unused[i+1]=-.0625
            for value,on in ((0,False),(1,True),(.6,True),(.49,False)):
                if pd.libpd_float(b'Send',value):raise RuntimeError('Send is unbound')
                pump()
                for i in range(0,256,2):
                    if abs(output[i]-(.125 if on else 0))>.0001 or abs(output[i+1]-(-.0625 if on else 0))>.0001:
                        raise RuntimeError('Native-send input passthrough/Off/stereo mismatch')
            if metadata.get('Send')!=['Off','On'] or metadata.get('parameter_default',{}).get('Send')!=0:
                raise RuntimeError('Send metadata mismatch')
            print(json.dumps(dict(status='PASS', scope=('Actual host libpd' if host_library else 'Actual device libpd') + ' external loading, Source/Latency and status metadata, synthetic stereo bus, Off silence; no Factory/panel or Link network qualification', triangle_label='SELECT',triangle_states=metadata['action_states']['SELECT'],square_registered=False,square_unhandled=True,global_latency=True,bridge_track_lease=True,initial_100ms_without_explicit_choice=True,action_indices=metadata['action_indices'],parameter_indices=metadata['parameter_indices'],native_send_input_passthrough=True,send_off_silence=True,send_fractional_enum=True,both_toggle_values=True,live_source_pruning=True,explicit_select=True,reorder_preserves_active_id=True,phase_peaks=phase_peaks, latency_requests_ms=phase_latencies, indicators=sorted(indicators))))
        finally:
            pd.libpd_closefile(patch)
            if memory: memory.close()
            if stream: stream.close()


if __name__ == '__main__':
    main(Path(sys.argv[1]).resolve())
