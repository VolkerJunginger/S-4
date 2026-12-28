"""Rebuild one S-4 effect inside its pinned ARM64 container."""
import argparse, json, os, platform, shutil, subprocess, sys
from pathlib import Path
sys.dont_write_bytecode=True
import clouds, beads
root=Path(__file__).resolve().parent
os.chdir(root)
manifest=json.loads(Path('native.json').read_text())
parser=argparse.ArgumentParser()
parser.add_argument('name',choices=manifest)
parser.add_argument('--host',action='store_true',help='Compile only for local testing, never for installation')
a=parser.parse_args()
if not a.host and (platform.system()!='Linux' or platform.machine()!='aarch64'):
 sys.exit('Use an ARM64 Linux build container.')
name=a.name
dest=Path('host-test' if a.host else 'out')/(name+'.torsoplugin')
shutil.copytree(Path('plugins')/dest.name,dest)
binary=dest/manifest[name][0]
if name in ['CLOUDS','BEADS']:
 (clouds if name=='CLOUDS' else beads).compile(root,binary,a.host)
else:
 base='development/devices/bubbler' if name=='BUBBLER' else 'midi/midiverb'
 sdk=base+'/sdk' if name=='BUBBLER' else 'midi/pd-sdk'
 args=['c++','-std=c++17','-O2','-fPIC','-shared','-fvisibility=hidden','-I'+sdk,base+'/native/plugin.cpp']
 if name=='MIDIREVERB':args+=['-lz']
 if a.host and platform.system()=='Darwin':args+=['-undefined','dynamic_lookup']
 subprocess.run(args+['-o',binary],check=True)
print(binary)
