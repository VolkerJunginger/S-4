#!/usr/bin/env python3
"""Pinned native Link service build support; no installation or device access."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tempfile
import urllib.request

ROOT = Path(__file__).resolve().parents[2]
SERVICE = Path('development/services/link')


def blob(data):
    return hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()


def dependencies(root, path, fetch=False):
    lock = json.loads((root / SERVICE / 'DEPENDENCIES.json').read_text())
    for f in lock['files']:
        dest = path / f['path']
        if not dest.resolve().is_relative_to(path.resolve()) or dest.is_symlink():
            raise ValueError('Unsafe dependency path')
        if not dest.exists() and fetch:
            url = 'https://raw.githubusercontent.com/{}/{}/{}'.format(f['repository'], f['commit'], f['source_path'])
            with urllib.request.urlopen(url, timeout=30) as response:
                data = response.read()
            if blob(data) != f['git_blob']:
                raise ValueError('Downloaded blob mismatch: ' + f['path'])
            dest.parent.mkdir(parents=True, exist_ok=True)
            with dest.open('xb') as output:
                output.write(data)
        if not dest.is_file() or blob(dest.read_bytes()) != f['git_blob']:
            raise ValueError('Missing/modified pinned dependency: ' + str(dest))
    return lock


def compile_service(root, deps, binary, target, cfg, source=None):
    lock = dependencies(root, deps)
    compiler = cfg.get('link_cxx') if target == 's4' else (shutil.which('clang++') or shutil.which('g++'))
    flags = cfg.get('link_cxx_flags', []) if target == 's4' else []
    if not isinstance(flags, list) or not all(isinstance(x, str) for x in flags):
        raise ValueError('link_cxx_flags must be a list of arguments')
    if not compiler or not Path(compiler).is_file():
        raise ValueError('S-4 cross-build blocked: configure pinned link_cxx, link_cxx_sha256, link_cxx_flags and link_sysroot_sha256 in local.json')
    compiler_hash = hashlib.sha256(Path(compiler).read_bytes()).hexdigest()
    if target == 's4':
        if compiler_hash != cfg.get('link_cxx_sha256') or not cfg.get('link_sysroot_sha256'):
            raise ValueError('S-4 compiler/sysroot pin missing or compiler hash mismatch')
        # A manifest covering the sysroot avoids accepting a label as an ABI pin.
        sysroot = Path(cfg.get('link_sysroot', ''))
        manifest_path = Path(cfg.get('link_sysroot_manifest', ''))
        if not sysroot.is_dir() or not manifest_path.is_file():
            raise ValueError('Configure link_sysroot and link_sysroot_manifest')
        data = manifest_path.read_bytes()
        if hashlib.sha256(data).hexdigest() != cfg['link_sysroot_sha256']:
            raise ValueError('Sysroot manifest hash mismatch')
        manifest = json.loads(data)
        actual = {p.relative_to(sysroot).as_posix() for p in sysroot.rglob('*') if p.is_file()}
        if not isinstance(manifest, dict) or not manifest or set(manifest) != actual:
            raise ValueError('Sysroot manifest must cover every file')
        for name, digest in manifest.items():
            p = sysroot / name
            if not p.resolve().is_relative_to(sysroot.resolve()) or not p.is_file() or hashlib.sha256(p.read_bytes()).hexdigest() != digest:
                raise ValueError('Sysroot content mismatch: ' + name)
        flags = ['--sysroot=' + str(sysroot), *flags]
    asio_version = (deps / 'link/modules/asio-standalone/include/asio/version.hpp').read_text()
    import re
    version = int(re.search(r'#define ASIO_VERSION (\d+)', asio_version).group(1))
    namespace = 'link_asio_{}_{}_{}'.format(version // 100000, version // 100 % 1000, version % 100)
    system = 'LINUX' if target == 's4' or sys.platform.startswith('linux') else 'MACOSX'
    command = [compiler, '-std=c++17', '-O2', '-pthread', '-Wall', '-Wextra', *flags,
        '-DLINK_PLATFORM_UNIX=1', '-DLINK_PLATFORM_' + system + '=1',
        '-DASIO_STANDALONE=1', '-DASIO_NO_TYPEID=1', '-DASIO_VERSION_NAMESPACE=' + namespace,
        '-I', str(deps), '-isystem', str(deps / 'link/include'), '-isystem', str(deps / 'link/modules/asio-standalone/include'),
        str(source if source is not None else root / SERVICE / 'src/main.cpp'), '-o', str(binary)]
    if system == 'LINUX':
        command.extend(['-ldl', '-latomic'])
    result = subprocess.run(command, capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError('Native Link build failed:\n' + result.stdout + result.stderr)
    data = binary.read_bytes()
    if target == 's4' and (data[:6] != b'\x7fELF\x02\x01' or int.from_bytes(data[18:20], 'little') != 183):
        raise ValueError('S-4 binary must be aarch64 little-endian ELF64')
    compiler_version = subprocess.run([compiler, '--version'], capture_output=True, text=True, check=True).stdout
    return {'compiler_sha256': compiler_hash, 'compiler_version': compiler_version,
            'command': command, 'target': target, 'host': platform.platform(),
            'dependency_commits': {k: lock[k]['commit'] for k in ('link', 'asio', 'jack')},
            'log': result.stdout + result.stderr}


def build(root, deps, out, entry, cfg, commit, tree, preflight, hashes):
    # Dependencies are external cache, checked against the selected commit's lock.
    with tempfile.TemporaryDirectory(prefix='s4-link-native-') as tmp:
        binary = Path(tmp) / 'run1/s4-linkd'
        binary.parent.mkdir()
        toolchain = compile_service(root, deps, binary, entry['target'], cfg)
        repeated = Path(tmp) / 'run2/s4-linkd'
        repeated.parent.mkdir()
        compile_service(root, deps, repeated, entry['target'], cfg)
        if binary.read_bytes() != repeated.read_bytes():
            raise ValueError('Native repeated build differs')
        sdk_check = 'NOT RUN (cross target)'
        lifecycle_check = 'NOT RUN (requires disposable Linux CI opt-in)'
        receive_check = 'NOT RUN (cross target)'
        probe_binary = None
        if entry['target'] == 'host':
            probe_binary = Path(tmp) / 'probe1/s4-link-probe'; probe_binary.parent.mkdir()
            probe_repeat = Path(tmp) / 'probe2/s4-link-probe'; probe_repeat.parent.mkdir()
            for path in (probe_binary, probe_repeat): compile_service(root, deps, path, 'host', cfg, root / SERVICE / 'src/probe.cpp')
            if probe_binary.read_bytes() != probe_repeat.read_bytes(): raise ValueError('Repeated probe build differs')
            subprocess.run([str(probe_binary), '--help'], capture_output=True, check=True, timeout=5)
            sdk_check = subprocess.run([str(binary), '--sdk-check'], capture_output=True, text=True, check=True, timeout=20).stdout.strip()
            multicast_test = Path(tmp) / 'numeric-multicast-test'
            compile_service(root, deps, multicast_test, 'host', cfg, root / SERVICE / 'tests/numeric_multicast.cpp')
            multicast_check = subprocess.run([str(multicast_test)], capture_output=True, text=True, check=True, timeout=10).stdout.strip()
            receive_test = Path(tmp) / 'sdk-receive-test'
            compile_service(root, deps, receive_test, 'host', cfg, root / SERVICE / 'tests/sdk_receive.cpp')
            receive_check = multicast_check + '\n' + subprocess.run([str(receive_test)], capture_output=True, text=True, check=True, timeout=15).stdout.strip()
            # CLI failure cases must return before opening MIDI or JACK/network.
            for args in (['--send', 'invalid'], ['--usb-interface', '../invalid'], ['--quantum', 'nan'], ['--follow-start-stop'],
                         ['--send', 'main', '--receive-peer', 'x', '--receive-channel', 'y']):
                r = subprocess.run([str(binary), *args], capture_output=True, timeout=10)
                if r.returncode != 1:
                    raise ValueError('CLI did not reject invalid/unsafe options: ' + str(args))
            if sys.platform.startswith('linux') and os.environ.get('S4_RUN_LIFECYCLE_TEST') == '1':
                peer = Path(tmp) / 'peer-test'
                compile_service(root, deps, peer, 'host', cfg, root / SERVICE / 'tests/peer.cpp')
                lifecycle = subprocess.run([sys.executable, str(root / SERVICE / 'tests/lifecycle.py'), str(binary), str(peer)],
                    capture_output=True, text=True, timeout=55)
                if lifecycle.returncode:
                    raise ValueError('SDK lifecycle test failed: ' + lifecycle.stdout + lifecycle.stderr)
                lifecycle_check = lifecycle.stdout.strip()
                receive_network = subprocess.run([str(receive_test), '--network'], capture_output=True, text=True, timeout=35)
                if receive_network.returncode:
                    raise ValueError('SDK receive/duplex network test failed: ' + receive_network.stdout + receive_network.stderr)
                receive_check += '\n' + receive_network.stdout.strip()
        out.mkdir(parents=True)
        try:
            (out / 'bin').mkdir()
            shutil.copyfile(binary, out / 'bin/s4-linkd')
            (out / 'bin/s4-linkd').chmod(0o755)
            if probe_binary:
                shutil.copyfile(probe_binary, out / 'bin/s4-link-probe'); (out / 'bin/s4-link-probe').chmod(0o755)
            shutil.copyfile(root / SERVICE / 'README.md', out / 'README.md')
            shutil.copyfile(root / SERVICE / 'LICENSE', out / 'LICENSE')
            shutil.copyfile(root / SERVICE / 'DEPENDENCIES.json', out / 'DEPENDENCIES.json')
            manifest = {'format': 1, 'profile': 'esc.link.' + entry['target'], 'version': entry['version'],
                'source_commit': commit, 'source_tree': tree, 'preflight': preflight,
                'build_kind': 'native-link', 'target': entry['target'], 'toolchain': toolchain,
                'repeat_byte_equal': True,
                'sdk_check': sdk_check, 'lifecycle_check': lifecycle_check, 'sdk_receive_check':receive_check, 'hardware': 'NOT RUN', 'jack_runtime': 'NOT RUN',
                'release_status': 'development validation binary; not a qualified S-4 release',
                'files': hashes(out)}
            (out / 'BUILD-MANIFEST.json').write_text(json.dumps(manifest, indent=2) + '\n')
        except Exception:
            shutil.rmtree(out)
            raise
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('action', choices=['fetch-deps', 'verify-deps'])
    ap.add_argument('--deps', type=Path, required=True)
    options = ap.parse_args()
    lock = dependencies(ROOT, options.deps.resolve(), options.action == 'fetch-deps')
    print(json.dumps({'verified_blobs': len(lock['files']), 'link_commit': lock['link']['commit']}))


if __name__ == '__main__':
    main()
