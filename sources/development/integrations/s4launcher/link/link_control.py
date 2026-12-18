#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Launcher settings/control and supervisor; never imported by the audio callback."""
import fcntl
import json
import os
from pathlib import Path
import re
import signal
import subprocess
import sys
import threading
import tempfile
import time
sys.path.insert(0,str(Path(__file__).resolve().parent))
import link_usb_host

TRACK_KEYS = tuple('receive_track' + str(i) for i in range(1, 5))

DEFAULTS = dict(control_version='2',tempo_source='link',network_mode='prefer-usb',usb_role='unchanged', enabled='off', sync='off', follow='off', audio='off', send='off',
                receive_audio='bridge', receive='off', destination='ports', latency='100', quantum='4', offset='0')
DEFAULTS.update({key: 'bridge' for key in TRACK_KEYS})
DEFAULTS.update({key + '_label': '' for key in TRACK_KEYS})
CHOICES = dict(control_version=['2'],tempo_source=['link','s4'],network_mode=['prefer-usb','all'],usb_role=['unchanged','computer','host'], enabled=['off', 'on'], sync=['off', 'on'], follow=['off', 'on'],
               audio=['off', 'on'], send=['off', 'main', 'track1', 'track2', 'track3', 'track4', 'tracks', 'all'],
               receive_audio=['bridge', 'track1', 'track2', 'track3', 'track4'],
               destination=['ports', 'plugin', 'mix', 'track1', 'track2', 'track3', 'track4'],
               latency=['10', '15', '20', '50', '100', '150', '200', '250', '300', '400', '500'], quantum=['1', '2', '4', '8', '16'],
               offset=[str(i) for i in range(-100, 101)])


class MidiHookUnavailable(ValueError):
    pass


def atomic(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, name = tempfile.mkstemp(prefix=path.name + '.tmp.', dir=path.parent)
    temporary = Path(name)
    try:
        with os.fdopen(fd, 'w') as output:
            output.write(value)
            output.flush()
            os.fsync(output.fileno())
        temporary.replace(path)
    finally:
        temporary.unlink(missing_ok=True)


class Control:
    def __init__(self):
        self.app = Path(os.environ.get('APP_DIR', Path(__file__).resolve().parent))
        self.root = Path(os.environ.get('LAUNCHER_ROOT', '/opt/launcher'))
        self.data = Path(os.environ.get('APP_DATA', self.root / 'data/link'))
        self.run = Path(os.environ.get('S4_LINK_RUN', '/tmp'))
        self.conf = self.data / 'link.json'
        self.engine = self.run / 's4-link.engine.json'
        self.state = self.run / 's4-link.status'
        self.hook = self.root / 'hooks/libs4midi.so'
        self.marker = self.data / 'midi.enabled'
        self.provider = self.root / 'hooks/midi-provider'

    def config(self):
        result = dict(DEFAULTS)
        if self.conf.exists():
            raw = json.loads(self.conf.read_text())
            if not isinstance(raw, dict) or set(raw) - set(DEFAULTS):
                raise ValueError('Unknown Link configuration fields')
            for key, value in raw.items():
                self.validate(key, value)
                result[key] = value
            # The old master switch disabled both functions. Preserve that intent
            # when migrating to independent Tempo Sync and Audio switches.
            if raw.get('control_version') != '2' and raw.get('enabled', 'off') == 'off':
                result['sync'] = result['audio'] = 'off'
            # Preserve a previously configured direct track route on upgrade.
            if 'receive_audio' not in raw and raw.get('destination') in CHOICES['receive_audio']:
                result['receive_audio'] = raw['destination']
            for track in range(1, 5):
                key = 'receive_track' + str(track)
                legacy = raw.get('receive_audio', raw.get('destination'))
                if key not in raw and legacy == 'track' + str(track) and raw.get('receive', 'off') != 'off':
                    result[key] = raw['receive']
        return result

    @staticmethod
    def validate(key, value):
        if key not in DEFAULTS or not isinstance(value, str):
            raise ValueError('Invalid Link setting')
        if key.endswith('_label') and key[:-6] in TRACK_KEYS:
            if len(value) > 160 or any(ord(c) < 32 for c in value):
                raise ValueError('Invalid source label')
        elif key in TRACK_KEYS:
            if value != 'bridge' and not re.fullmatch(r'0x[0-9a-f]{16}', value):
                raise ValueError('Invalid track source ID')
        elif key == 'receive':
            if value != 'off' and not re.fullmatch(r'0x[0-9a-f]{16}', value):
                raise ValueError('Invalid receive channel ID')
        elif value not in CHOICES[key]:
            raise ValueError('Invalid value for ' + key)

    def snapshot(self):
        try:
            # Engine snapshots expire even if a process crashes before cleanup.
            if time.time() - self.engine.stat().st_mtime > 3:
                return {}
            return json.loads(self.engine.read_text())
        except (OSError, ValueError):
            return {}

    def midi_preload_path(self):
        manifest = self.root / 'apps/factory/app.sh'
        if manifest.is_file() and '# midi-provider: hooks/midi-provider' in manifest.read_text().splitlines():
            return self.provider
        return self.hook

    def owns_midi_hook(self, path):
        return path.is_symlink() and path.resolve() == (self.app / 'libs4midi.so').resolve()

    def midi_hook(self, enabled):
        if not (self.app / 'APP-ONLY').is_file():
            self.bundled_midi_hook(enabled)
            return
        if not enabled:
            if self.owns_midi_hook(self.provider):
                self.provider.unlink()
            self.bundled_midi_hook(False)
            return

        own = self.app / 'libs4midi.so'
        if not own.is_file():
            raise MidiHookUnavailable('The LINK package is missing its MIDI library')
        path = self.midi_preload_path()
        if not self.owns_midi_hook(path):
            path.parent.mkdir(parents=True, exist_ok=True)
            try:
                path.symlink_to(own.resolve())
            except FileExistsError as error:
                if path == self.provider:
                    message = 'Another app has registered the shared MIDI provider'
                else:
                    message = 'Turn off Bluetooth MIDI or use a Launcher with shared MIDI provider support'
                raise MidiHookUnavailable(message) from error
        atomic(self.marker, 'on\n')

    def runtime_config(self):
        cfg = self.config()
        if cfg['enabled'] != 'on' or cfg['sync'] != 'on':
            return cfg, ''
        path = self.midi_preload_path() if (self.app / 'APP-ONLY').is_file() else self.hook
        if not self.marker.is_file() or not self.owns_midi_hook(path):
            try:
                self.midi_hook(True)
            except MidiHookUnavailable as error:
                return dict(cfg, sync='off', enabled=cfg['audio']), str(error)
        return cfg, ''

    def bundled_midi_hook(self, enabled):
        own = self.app / 'libs4midi.so'
        shared = self.root / 'apps/midi-routing/libs4midi.so'
        previous=self.data/'midi.previous-shared'
        if enabled:
            if not own.is_file():
                raise ValueError('MIDI bridge binary missing; install a complete Launcher build')
            if self.hook.exists() or self.hook.is_symlink():
                if not self.hook.is_symlink() or self.hook.resolve() not in (own.resolve(), shared.resolve()):
                    raise ValueError('Another MIDI hook owns this path; unchanged')
                if self.hook.resolve()==shared.resolve():
                    atomic(previous,'shared\n')
                    temporary=self.hook.with_name('libs4midi.so.link-new')
                    temporary.unlink(missing_ok=True);temporary.symlink_to(own);temporary.replace(self.hook)
            else:
                self.hook.parent.mkdir(parents=True, exist_ok=True)
                self.hook.symlink_to(own)
            # btmode.sh in the assembled Launcher preserves/reuses this owner.
            atomic(self.marker, 'on\n')
        else:
            self.marker.unlink(missing_ok=True)
            if self.hook.is_symlink() and self.hook.resolve() == own.resolve():
                self.hook.unlink()
                if previous.is_file() and shared.is_file():self.hook.symlink_to(shared)
            previous.unlink(missing_ok=True)

    def usb_action(self,key,value):
        if key=='usb_restart':
            if value!='now':raise ValueError('Invalid restart action')
            prompt='Save your project before restarting. The USB role changes at boot. Restart S-4 now?'
        else:
            if value not in CHOICES['usb_role']:raise ValueError('Invalid USB role')
            if value=='unchanged':return True
            prompt=('Host connects USB devices such as OP-1; the Mac USB audio/MIDI/network connection is unavailable in Host mode. '
                    'Computer restores the USB connection to a Mac. This changes the shared Audio Routing USB setting. '
                    'A full restart is required; save your project first. Apply '+value+' mode?')
        overlay=self.root/'bin/s4-overlay'
        if not overlay.is_file():raise ValueError('Use the Link Launcher screen to change USB role')
        reply=subprocess.run([str(overlay),'prompt','USB port', '-m',prompt,'-o',',,Apply,Cancel','-t','30','-d','Cancel'],capture_output=True,text=True,timeout=35)
        if reply.returncode or reply.stdout.strip()!='Apply':return False
        if key=='usb_restart':
            subprocess.run(['/sbin/reboot'],check=True,timeout=5)
        else:return link_usb_host.Roles(self.app).apply(value)
        return True

    def set(self, key, value):
        if key=='usb_restart':return 'Restart requested' if self.usb_action(key,value) else 'Cancelled'
        self.validate(key, value)
        self.data.mkdir(parents=True, exist_ok=True)
        with (self.data / 'control.lock').open('a') as lock:
            fcntl.flock(lock, fcntl.LOCK_EX)
            cfg = self.config()
            previous = dict(cfg)
            cfg[key] = value
            if key in ('sync', 'audio'):
                cfg['enabled'] = 'on' if cfg['sync'] == 'on' or cfg['audio'] == 'on' else 'off'
            if key in TRACK_KEYS:
                channel = next((c for c in self.snapshot().get('channels', []) if c.get('id') == value), None)
                if channel:
                    label = str(channel.get('peer', '')) + ': ' + str(channel.get('name', ''))
                    cfg[key + '_label'] = ''.join(c if ord(c) >= 32 else ' ' for c in label)[:160]
                elif value != previous[key]:
                    cfg[key + '_label'] = ''
            old_role=self.usb_action(key,value) if key=='usb_role' else None
            if key=='usb_role' and old_role is False:return 'Cancelled; USB role unchanged'
            if key!='usb_role' and previous['enabled'] == 'on' and cfg['enabled'] == 'on' and cfg != previous:
                overlay = self.root / 'bin/s4-overlay'
                if not overlay.is_file():
                    raise ValueError('Open Link in the Launcher to confirm restarting the streams')
                message = 'This briefly interrupts Link audio and sync while settings are applied. Playback is not explicitly stopped.'
                if cfg['send'] != 'off' and any(cfg[k] != 'bridge' for k in TRACK_KEYS):
                    message += ' Sending and receiving together: use a separate Live source track, without routing the S-4 return back into it.'
                reply = subprocess.run([str(overlay), 'prompt', 'Apply Link settings?',
                    '-m', message,
                    '-o', ',,Apply,Cancel', '-t', '30', '-d', 'Cancel'],
                    capture_output=True, text=True, timeout=35)
                if reply.returncode != 0 or reply.stdout.strip() != 'Apply':
                    return 'Cancelled; Link settings unchanged'
            was_enabled = self.marker.exists()
            wants_midi = cfg['enabled'] == 'on' and cfg['sync'] == 'on'
            try:
                self.midi_hook(wants_midi)
                atomic(self.conf, json.dumps(cfg, indent=2) + '\n')
            except Exception:
                if key=='usb_role' and old_role in ('host','computer'):link_usb_host.Roles(self.app).apply(old_role)
                self.midi_hook(was_enabled)
                raise
        self.toast('Link ' + ('off' if cfg['enabled'] == 'off' else 'settings saved'))
        return 'Saved; MIDI hook takes effect at the next start of the S-4 app' if wants_midi else 'Saved'

    def toast(self, text):
        overlay = self.root / 'bin/s4-overlay'
        if overlay.is_file():
            try:
                subprocess.run([str(overlay), 'toast', text, '-s', '2.5'], stdout=subprocess.DEVNULL,
                               stderr=subprocess.DEVNULL, timeout=3, check=False)
            except (OSError, subprocess.TimeoutExpired):
                pass  # Settings remain saved even if no screen can show a toast.

    def args(self, cfg, usb_interface=None):
        args = [str(self.app / 's4-linkd'), '--session', '--status-file', str(self.engine)]
        if cfg['network_mode']=='all':args += ['--network-all']
        if usb_interface:args += ['--usb-interface',usb_interface]
        if cfg['sync'] == 'on':
            args += ['--midi-inject', '--quantum', cfg['quantum'], '--offset-ms', cfg['offset']]
            if cfg['tempo_source']=='s4':args += ['--tempo-from-s4']
            if cfg['follow'] == 'on':
                args += ['--follow-start-stop']
        if cfg['audio'] == 'on':
            args += ['--audio', '--plugin-catalog', str(self.data / 'plugin-sources-v1'), '--latency-ms', cfg['latency']]
            direct = any(cfg[k] != 'bridge' for k in TRACK_KEYS)
            if cfg['send'] != 'off' and direct:
                args += ['--duplex']
            routes = ['track1', 'track2', 'track3', 'track4'] if cfg['send'] in ('tracks', 'all') else []
            if cfg['send'] == 'all':
                routes.insert(0, 'main')
            elif cfg['send'] not in ('off', 'tracks'):
                routes = [cfg['send']]
            for route in routes:
                args += ['--send', route]
            for track, key in enumerate(TRACK_KEYS, 1):
                if cfg[key] != 'bridge':
                    args += ['--receive-track', 'track' + str(track), cfg[key]]
        return args

    def view(self):
        cfg = self.config()
        engine = self.snapshot()
        channels = engine.get('channels', [])
        try:
            supervisor = json.loads(self.state.read_text())
        except (OSError, ValueError):
            supervisor = {'state': 'not running'}
        # A live process can be connected to Link while factory attachments
        # are unavailable. Keep its peer count and show that distinct state.
        if supervisor.get('state') == 'running' and engine.get('state') in ('running', 'link only'):
            supervisor = dict(state=engine['state'], message=engine.get('message', ''))
        def clean(value):
            return str(value).replace('\t', ' ').replace('\n', ' ').replace('\r', ' ')
        fields = [('status', 'state', supervisor.get('state', 'off'), supervisor.get('message', '')),
                  ('status', 'peers', engine.get('peers', 0), engine.get('bpm', '—')),
                  ('status', 'network', engine.get('network_preference', 'available interfaces'), ''),
                  ('status', 'xruns', engine.get('xruns', 0), engine.get('missed_ticks', 0))]
        try:usb=json.loads((self.run/'s4-link.usb-host.json').read_text())
        except (OSError,ValueError):usb={'status':'Not running'}
        usb_message=usb.get('status','Unknown')
        if 'host_running' in usb:
            if cfg['usb_role']=='computer' and usb['host_running']:usb_message='Restart required for Computer'
            elif cfg['usb_role']=='host' and not usb['host_running']:usb_message='Restart required for Host'
        fields += [('field','usb_restart_needed','on' if usb_message.startswith('Restart required') else 'off','')]
        fields += [('field','usb_interface','',usb.get('interface','—')),('field','usb_status','',usb_message),('field','usb_restart','now','Restart S-4'),('choice','usb_restart','now','Restart now')]
        for key, value in cfg.items():
            if key in TRACK_KEYS or key.endswith('_label'): continue
            label = value
            if key=='receive_audio':label='Bridge' if value=='bridge' else 'Track '+value[-1]
            elif key=='tempo_source':label={'s4':'S-4','link':'Link'}[value]
            elif key=='network_mode':label={'all':'USB + Wi-Fi','prefer-usb':'Prefer USB'}[value]
            if key == 'receive' and value != 'off':
                label = next((str(c['peer']) + ': ' + str(c['name']) for c in channels if c.get('id') == value), 'unavailable')
            fields.append(('field', key, value, label))
        for key, values in CHOICES.items():
            for value in values:
                label={'s4':'S-4','link':'Link'}.get(value,value) if key=='tempo_source' else {'all':'USB + Wi-Fi','prefer-usb':'Prefer USB'}.get(value,value) if key=='network_mode' else value
                if key=='receive_audio':label='Bridge' if value=='bridge' else 'Track '+value[-1]
                fields.append(('choice', key, value, label))
        fields.append(('choice', 'receive', 'off', 'off'))
        for channel in channels:
            if re.fullmatch(r'0x[0-9a-f]{16}', str(channel.get('id', ''))):
                fields.append(('choice', 'receive', channel['id'], str(channel.get('peer', '')) + ': ' + str(channel.get('name', ''))))
        live = {c['id']: str(c.get('peer', '')) + ': ' + str(c.get('name', ''))
                for c in channels if re.fullmatch(r'0x[0-9a-f]{16}', str(c.get('id', '')))}
        for key in TRACK_KEYS:
            value = cfg[key]
            label = 'Bridge' if value == 'bridge' else live.get(value, (cfg[key + '_label'] or value) + ' (missing)')
            fields += [('field', key, value, label), ('choice', key, 'bridge', 'Bridge')]
            for id, name in sorted(live.items(), key=lambda item: (item[1], item[0])):
                fields.append(('choice', key, id, name))
            if value != 'bridge' and value not in live:
                fields.append(('choice', key, value, label))
        return '\n'.join('\t'.join(clean(x) for x in line) for line in fields)


def stop(child):
    if child is None:
        return
    if child.poll() is None:
        child.terminate()
        try:
            child.wait(timeout=3)
        except subprocess.TimeoutExpired:
            child.kill()
            child.wait(timeout=3)


def supervise():
    c = Control()
    c.run.mkdir(parents=True, exist_ok=True)
    with (c.run / 's4-link.supervisor.lock').open('a') as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            raise ValueError('Link supervisor already running')
        exit_requested, reload_requested = threading.Event(), threading.Event()
        signal.signal(signal.SIGTERM, lambda *_: exit_requested.set())
        signal.signal(signal.SIGINT, lambda *_: exit_requested.set())
        signal.signal(signal.SIGHUP, lambda *_: reload_requested.set())
        child, previous, retry_at, backoff = None, None, 0., 1.
        usb=link_usb_host.Manager(c.app,c.run,data=c.data)
        previous_interface=None
        log_path = c.run / 's4-link.log'
        def status(state, message=''):
            atomic(c.state, json.dumps(dict(state=state, message=message)) + '\n')
        try:
            while not exit_requested.is_set():
                try:
                    with (c.data/'control.lock').open('a') as config_lock:
                        fcntl.flock(config_lock,fcntl.LOCK_EX)
                        cfg, midi_message = c.runtime_config()
                    try:usb_interface=usb.tick(cfg['enabled']=='on' and cfg['usb_role']=='host')
                    except (OSError,ValueError,subprocess.SubprocessError) as error:
                        usb.close();usb.status='USB host: '+str(error);usb.publish();usb_interface=''
                    if cfg['network_mode']=='all':usb_interface=''
                    if cfg != previous or usb_interface!=previous_interface or reload_requested.is_set():
                        stop(child); child = None
                        c.engine.unlink(missing_ok=True)
                        previous, retry_at, backoff = cfg, 0., 1.
                        previous_interface=usb_interface
                        reload_requested.clear()
                    if child and child.poll() is not None:
                        child = None
                        c.engine.unlink(missing_ok=True)
                    if cfg['enabled'] == 'off':
                        status('sync blocked' if midi_message else 'off', midi_message)
                    elif child and child.poll() is None:
                        status('audio only' if midi_message else 'running', midi_message)
                    elif time.monotonic() >= retry_at:
                        if log_path.exists() and log_path.stat().st_size > 256000:
                            log_path.replace(c.run / 's4-link.log.previous')
                        with log_path.open('ab') as log:
                            child = subprocess.Popen(c.args(cfg,usb_interface), stdout=log, stderr=log)
                        retry_at = time.monotonic() + backoff
                        backoff = min(backoff * 2, 30.)
                        status('starting')
                    else:
                        status('waiting', 'Check the S-4 app, MIDI hook and audio routing')
                except (OSError, ValueError, json.JSONDecodeError) as e:
                    stop(child); child = None
                    status('error', str(e))
                exit_requested.wait(1.)
        finally:
            usb.close()
            stop(child)
            c.engine.unlink(missing_ok=True)
            status('stopped')


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    c = Control()
    if argv == ['supervise']:
        return supervise()
    if argv == ['install']:
        if not c.conf.exists():
            atomic(c.conf, json.dumps(DEFAULTS, indent=2) + '\n')
    elif argv == ['uninstall']:
        c.midi_hook(False)
    elif argv == ['view']:
        print(c.view())
    elif len(argv) == 3 and argv[0] == 'set':
        print(c.set(argv[1], argv[2]))
    elif argv == ['status']:
        state = c.snapshot()
        c.toast('Link: ' + str(state.get('peers', 0)) + ' peers, ' + str(state.get('bpm', 'off')))
    else:
        raise ValueError('Usage: link-ctl install|uninstall|view|status|set KEY VALUE')


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError) as e:
        print(str(e), file=sys.stderr)
        sys.exit(1)
