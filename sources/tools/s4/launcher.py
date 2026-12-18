#!/usr/bin/env python3
"""Verify the immutable Launcher excerpt and export a pinned upstream integration patch."""
import argparse
import difflib
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
APP = Path('development/integrations/s4launcher/link')


def verify(root):
    lock = json.loads((root / 'vendor/S4LAUNCHER-LOCK.json').read_text())
    base = root / 'vendor/s4launcher'
    expected = {f['path'] for f in lock['files']}
    actual = {p.relative_to(base).as_posix() for p in base.rglob('*') if p.is_file()}
    if expected != actual:
        raise ValueError('Launcher excerpt file set differs from lock')
    for f in lock['files']:
        p = base / f['path']
        if p.is_symlink():
            raise ValueError('Symlink in Launcher excerpt')
        data = p.read_bytes()
        if hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest() != f['git_blob']:
            raise ValueError('Launcher blob changed: ' + f['path'])
    return lock


def files(root, deps):
    verify(root)
    from link import dependencies
    dependencies(root, deps)
    own = root / APP
    names = ['app.sh', 'link-ctl', 'link-supervisor', 'link_control.py', 'CMakeLists.txt',
             'README.md', 'TRANSPORT.md', 'init.d/S33link', 'src/ui.cpp', 'link_usb_host.py', 'link-ipv4ll-action', 'link-dhcp-action', 'src/ipv4ll-run.cpp']
    result = {'apps/link/' + name: (own / name).read_bytes() for name in names}
    for p in sorted((root / 'development/services/link/src').glob('*.hpp')) + [root / 'development/services/link/src/main.cpp']:
        result['apps/link/daemon/' + p.name] = p.read_bytes()
    for p in sorted((deps / 'jack').glob('*.h')):
        result['apps/link/jack-headers/jack/' + p.name] = p.read_bytes()
    receiver = root / 'development/devices/link-receiver'
    for p in receiver.rglob('*'):
        if p.is_file():
            result['apps/link/receiver/' + p.relative_to(receiver).as_posix()] = p.read_bytes()
    result['apps/link/legal/LICENSE'] = (root / 'development/services/link/LICENSE').read_bytes()
    result['apps/link/legal/S4LAUNCHER-LICENSE'] = (root / 'vendor/s4launcher/LICENSE').read_bytes()
    result['apps/link/DEPENDENCIES.json'] = (root / 'development/services/link/DEPENDENCIES.json').read_bytes()
    return result


def upstream_changes(root):
    base = root / 'vendor/s4launcher'
    result = {}
    from clock_hook import splice
    result['apps/midi-routing/src/Splice.cpp'] = splice((base / 'apps/midi-routing/src/Splice.cpp').read_text())
    cmake = (base / 'CMakeLists.txt').read_text()
    result['CMakeLists.txt'] = cmake + '\n# Link Sync and Audio (ESC_CODE)\nadd_subdirectory(apps/link)\n'
    version = (base / 'VERSION').read_text()
    if version.strip() != '1.4.2':
        raise ValueError('Recheck Launcher version integration')
    result['VERSION'] = '1.4.2.92\n'
    script = (base / 'tools/make-app.sh').read_text()
    anchor = 'case "$ID" in\n'
    if script.count(anchor) != 1:
        raise ValueError('Launcher packer contract changed')
    result['tools/make-app.sh'] = script.replace(anchor, anchor + '  link) cp "$B/apps/link/link-ui" "$B/apps/link/s4-linkd" "$B/apps/link/link-ipv4ll-run" "$B/libs4midi.so" "$A/link-supervisor" "$A/link_control.py" "$A/link_usb_host.py" "$A/link-ipv4ll-action" "$A/link-dhcp-action" "$A/README.md" "$A/TRANSPORT.md" "$OUT/"; mkdir -p "$OUT/lib"; cp -L /lib/aarch64-linux-gnu/libatomic.so.1 "$OUT/lib/"; cp /usr/share/doc/libatomic1/copyright "$OUT/legal-libatomic.txt"; mkdir -p "$OUT/receiver/LINK AUDIO BRIDGE.torsoplugin/lib"; cp "$B/apps/link/esc_link_receive_v110~.pd_linux" "$A/receiver/pd/LINK AUDIO BRIDGE.pd" "$A/receiver/pd/metadata.json" "$OUT/receiver/LINK AUDIO BRIDGE.torsoplugin/"; cp "$A/receiver/pd/sdk/LICENSE" "$OUT/receiver/LINK AUDIO BRIDGE.torsoplugin/PD-LICENSE"; cp "$A/legal/LICENSE" "$OUT/receiver/LINK AUDIO BRIDGE.torsoplugin/LICENSE"; cp -L /lib/aarch64-linux-gnu/libatomic.so.1 "$OUT/receiver/LINK AUDIO BRIDGE.torsoplugin/lib/"; cp /usr/share/doc/libatomic1/copyright "$OUT/receiver/LINK AUDIO BRIDGE.torsoplugin/LIBATOMIC-LICENSE"; cp "$A/receiver/pd/check.py" "$OUT/receiver/pd-receiver-check.py"; cp -R "$A/legal" "$OUT/" ;;\n')
    usb_script = (base / 'tools/make-usb.sh').read_text()
    hashes = 'find . -type f ! -name SHA256SUMS | sort | xargs shasum -a 256'
    if usb_script.count(hashes) != 1:
        raise ValueError('Recheck Launcher checksum path handling')
    result['tools/make-usb.sh'] = usb_script.replace(hashes,
        'find . -type f ! -name SHA256SUMS -print0 | LC_ALL=C sort -z | xargs -0 shasum -a 256')
    bt = (base / 'apps/midi-routing/btmode.sh').read_text()
    anchor = '  else rm -f "$HOOKS/libs4midi.so"; fi'
    if bt.count(anchor) != 1:
        raise ValueError('Recheck shared MIDI hook ownership')
    bt = bt.replace(anchor, '''  elif [ -f "${LAUNCHER_ROOT:-/opt/launcher}/data/link/midi.enabled" ] &&
       [ -f "${LAUNCHER_ROOT:-/opt/launcher}/apps/link/libs4midi.so" ]; then
    mkdir -p "$HOOKS" && ln -sf "${LAUNCHER_ROOT:-/opt/launcher}/apps/link/libs4midi.so" "$HOOKS/libs4midi.so"
  else rm -f "$HOOKS/libs4midi.so"; fi''')
    anchor = 'set_bt off; rm -f "$HOOKS/libs4midi.so"; umount_slot'
    if anchor not in bt:
        raise ValueError('Recheck MIDI uninstall ownership')
    bt = bt.replace(anchor, 'set_bt off; hook; umount_slot')
    result['apps/midi-routing/btmode.sh'] = bt
    result['apps/midi-routing/app.sh'] = (base / 'apps/midi-routing/app.sh').read_text().replace('# version: 1.0.2', '# version: 1.0.2.92')
    return result


def patch(root, deps):
    result = []
    for name, value in upstream_changes(root).items():
        before = (root / 'vendor/s4launcher' / name).read_text()
        result.extend(difflib.unified_diff(before.splitlines(True), value.splitlines(True), fromfile='a/' + name, tofile='b/' + name))
    for name, data in files(root, deps).items():
        result.extend(difflib.unified_diff([], data.decode().splitlines(True), fromfile='/dev/null', tofile='b/' + name))
    return ''.join(result)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('action', choices=['verify', 'export'])
    ap.add_argument('--deps', type=Path)
    ap.add_argument('--out', type=Path)
    args = ap.parse_args()
    lock = verify(ROOT)
    if args.action == 'export':
        if not args.deps or not args.out or args.out.exists():
            raise ValueError('Choose --deps and a new --out patch path')
        content = patch(ROOT, args.deps)
        # Check actual applicability against the immutable upstream file excerpt.
        with tempfile.TemporaryDirectory(prefix='s4-launcher-patch-') as tmp:
            base = Path(tmp) / 'source'
            shutil.copytree(ROOT / 'vendor/s4launcher', base)
            p = Path(tmp) / 'integration.patch'; p.write_text(content)
            # Preserve upstream header/license whitespace exactly; byte checks
            # below still verify every added file, including third-party text.
            subprocess.run(['git', 'apply', '--check', '--whitespace=nowarn', str(p)], cwd=base, check=True)
            subprocess.run(['git', 'apply', '--whitespace=nowarn', str(p)], cwd=base, check=True)
            for name, data in files(ROOT, args.deps).items():
                if (base / name).read_bytes() != data:
                    raise ValueError('Patch byte verification failed: ' + name)
        args.out.parent.mkdir(parents=True, exist_ok=True)
        with args.out.open('x') as out:
            out.write(content)
    print(json.dumps({'launcher_commit': lock['commit'], 'verified_blobs': len(lock['files']), 'status': 'PASS'}))


if __name__ == '__main__':
    main()
