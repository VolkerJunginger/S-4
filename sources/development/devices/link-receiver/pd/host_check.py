#!/usr/bin/env python3
"""Run the real Pd checker locally with an explicitly provided host libpd."""
import argparse
import ctypes as C
import importlib.util
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--libpd', type=Path, required=True)
    args = parser.parse_args()
    source = Path(__file__).resolve().parent
    development = source.parents[2]
    compiler = shutil.which('clang++') or shutil.which('g++')
    if not compiler: raise RuntimeError('A C++17 host compiler is required')
    with tempfile.TemporaryDirectory(prefix='s4-pd-status-host-') as temporary:
        folder = Path(temporary) / "LINK AUDIO BRIDGE.torsoplugin"
        folder.mkdir()
        shutil.copyfile(source / 'LINK AUDIO BRIDGE.pd', folder / 'LINK AUDIO BRIDGE.pd')
        flags = [compiler, '-std=c++17', '-O2', '-pthread', '-Wall', '-Wextra', '-Werror',
                 '-shared', '-fPIC', '-DPDINSTANCE=1', '-fvisibility=hidden',
                 '-I' + str(development / 'services/link/src'), '-I' + str(source / 'sdk')]
        suffix = 'pd_darwin' if sys.platform == 'darwin' else 'pd_linux'
        if sys.platform == 'darwin': flags += ['-undefined', 'dynamic_lookup']
        subprocess.run(flags + [str(source / 'receiver.cpp'), '-o', str(folder / ('esc_link_receive_v110~.' + suffix))], check=True)
        # Same clock domain as the native IPC even in hosts that virtualize
        # Python's monotonic clock. Production device checker uses Linux's
        # ordinary Python monotonic clock and the pinned device libpd hash.
        helper = folder / 'clock.cpp'
        helper.write_text('#include "plugin_bus.hpp"\nextern "C" uint64_t test_clock() { return s4link::bus::now(); }\n')
        clock_library = folder / ('clock.dylib' if sys.platform == 'darwin' else 'clock.so')
        subprocess.run([compiler, '-std=c++17', '-shared', '-fPIC', '-I' + str(development / 'services/link/src'), str(helper), '-o', str(clock_library)], check=True)
        clock = C.CDLL(str(clock_library)); clock.test_clock.restype = C.c_uint64
        spec = importlib.util.spec_from_file_location('receiver_check', source / 'check.py')
        module = importlib.util.module_from_spec(spec); spec.loader.exec_module(module)
        module.main(folder, host_library=args.libpd.resolve(strict=True), bus_clock=clock.test_clock)


if __name__ == '__main__':
    main()
