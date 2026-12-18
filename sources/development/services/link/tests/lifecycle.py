#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Run only on disposable Linux CI: actual SDK daemon, isolated MIDI/JACK I/O."""
import json
import os
import queue
import threading
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import time
import uuid


def main():
    if not sys.platform.startswith('linux') or os.environ.get('S4_RUN_LIFECYCLE_TEST') != '1':
        raise SystemExit('Explicit disposable Linux CI opt-in required')
    binary = Path(sys.argv[1]).resolve()
    peer_binary = Path(sys.argv[2]).resolve()
    with tempfile.TemporaryDirectory(prefix='s4-lifecycle-') as tmp:
        tmp = Path(tmp); shim = tmp/'isolated.so'; status = tmp/'status.json'
        subprocess.run([shutil.which('cc') or 'cc', '-shared', '-fPIC',
                        str(Path(__file__).with_name('lifecycle_shim.c')), '-ldl', '-o', str(shim)], check=True)
        endpoint = '\0s4-link-test-' + uuid.uuid4().hex
        marker = tmp / 'simulated-usb-ready'
        env = dict(os.environ, LD_PRELOAD=str(shim), S4_TEST_SOCKET=endpoint[1:], S4_TEST_USB_MARKER=str(marker))
        with (tmp/'daemon.log').open('w+') as log:
            process = subprocess.Popen([str(binary), '--session', '--audio', '--send', 'main',
                         '--midi-inject', '--status-file', str(status)], env=env, stdout=log, stderr=log)
            server = None
            peer = subprocess.Popen([str(peer_binary)], stdout=log, stderr=log)
            def wait(predicate, seconds=8):
                end = time.monotonic() + seconds
                while time.monotonic() < end:
                    if process.poll() is not None:
                        log.seek(0); raise AssertionError('Daemon exited: '+log.read())
                    try:
                        value = json.loads(status.read_text())
                        if predicate(value): return value
                    except (FileNotFoundError, json.JSONDecodeError): pass
                    time.sleep(.04)
                log.seek(0); raise AssertionError('Timeout: '+log.read())
            class Receiver:
                def __init__(self):
                    self.socket = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
                    self.socket.bind(endpoint); self.socket.settimeout(.1)
                    self.stopped = threading.Event(); self.packets = queue.Queue()
                    self.thread = threading.Thread(target=self.read, daemon=True); self.thread.start()
                def read(self):
                    while not self.stopped.is_set():
                        try: self.packets.put(self.socket.recv(8))
                        except socket.timeout: pass
                        except OSError: return
                def close(self):
                    self.stopped.set(); self.socket.close(); self.thread.join(timeout=2)
            def bind(): return Receiver()
            try:
                before = wait(lambda s: s.get('midi_state') == 'waiting' and s.get('audio_state') == 'waiting'
                              and s.get('peers', 0) >= 1 and any(c.get('peer') == 'CI LinkAudio probe' and c.get('name') == 'CI channel' for c in s.get('channels', [])))
                assert before['state'] == 'link only' and before['audio'] is True
                probe = next(c['id'] for c in before['channels'] if c['peer'] == 'CI LinkAudio probe')
                assert before['audio_error'] == 'JACK library unavailable'
                server = bind()
                first = wait(lambda s: s.get('midi_state') == 'sending')
                assert server.packets.get(timeout=4) == b'\xf8'
                assert first['audio_state'] == 'waiting' and first['clock_sent'] > 0
                server.close(); server = None
                lost = wait(lambda s: s.get('midi_state') == 'waiting' and s.get('midi_attempts',0) > first['midi_attempts'])
                server = bind()
                recovered = wait(lambda s: s.get('midi_state') == 'sending' and s.get('midi_attempts',0) > lost['midi_attempts'])
                assert server.packets.get(timeout=4) == b'\xf8'
                assert recovered['clock_sent'] > first['clock_sent']
                assert any(c['id'] == probe for c in recovered['channels']) and recovered['peers'] >= 1
                assert process.poll() is None
                assert recovered['network_preference'] == 'available interfaces'
                marker.touch()
                usb = wait(lambda s: s.get('network_preference') == 'usb' and s.get('clock_sent', 0) > recovered['clock_sent'])
                marker.unlink()
                wait(lambda s: s.get('network_preference') == 'available interfaces' and s.get('clock_sent', 0) > usb['clock_sent'])
                assert process.poll() is None
                process.terminate(); assert process.wait(timeout=5) == 0
                assert json.loads(status.read_text())['state'] == 'stopped'
                print('PASS: actual SDK daemon survives absent JACK/MIDI, MIDI arrival/loss/rearrival, live USB-preference add/remove via simulated interface names, persistent LinkAudio peer/channel discovery, unchanged process and advancing clock, clean shutdown; isolated CI endpoints, no physical USB/Wi-Fi/JACK/S-4')
            finally:
                if server: server.close()
                if process.poll() is None: process.kill(); process.wait()
                peer.terminate()
                try: peer.wait(timeout=5)
                except subprocess.TimeoutExpired: peer.kill(); peer.wait()


if __name__ == '__main__': main()
