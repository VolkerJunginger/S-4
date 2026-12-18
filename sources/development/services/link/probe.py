#!/usr/bin/env python3
"""Run explicitly on the S-4 to print a read-only inventory. No SSH or writes."""
import glob
import json
from pathlib import Path
import platform
import subprocess


def command(args):
    try:
        r = subprocess.run(args, capture_output=True, text=True, timeout=5)
        return {'returncode': r.returncode, 'stdout': r.stdout, 'stderr': r.stderr}
    except (OSError, subprocess.TimeoutExpired) as e:
        return {'unavailable': str(e)}


def read(path):
    try:
        return Path(path).read_text().strip()
    except OSError as e:
        return {'unavailable': str(e)}


if __name__ == '__main__':
    print(json.dumps({
        'mode': 'read-only; no installation or system configuration',
        'firmware': read('/version'), 'hardware': read('/persistent/hardware_version'),
        'kernel': platform.platform(), 'machine': platform.machine(),
        'libc': platform.libc_ver(),
        'interfaces': command(['ip', '-j', 'address', 'show']),
        'routes': command(['ip', 'route', 'show']),
        'jack': command(['jack_lsp', '-c', '-l']),
        'raw_midi': sorted(glob.glob('/dev/snd/midi*')),
        'alsa_midi': {p: read(p) for p in glob.glob('/proc/asound/card*/midi*')},
        'usb_controller': sorted(glob.glob('/sys/class/udc/*')),
        'usb_functions': sorted(glob.glob('/sys/kernel/config/usb_gadget/S4/functions/*')),
        'usb_state': {p: read(p) for p in glob.glob('/sys/class/udc/*/state')},
    }, indent=2))
