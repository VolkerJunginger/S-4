"""Recreate the checked rendered-name asset from a local S-4 font, without shipping the font."""
import argparse,hashlib,json,re,struct,subprocess,tempfile,zlib
from pathlib import Path
BASE=Path(__file__).parent
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--font',required=True,type=Path);p.add_argument('--out',required=True,type=Path);o=p.parse_args()
metadata=json.loads((BASE/'program-names.json').read_text())
if hashlib.sha256(o.font.read_bytes()).hexdigest()!=metadata['font_sha256']:raise SystemExit('Font differs from the measured S-4 system font')
names=[]
for bank,count in [('midiverb',63),('midiverb2',100),('midifex',64)]:names+=re.findall(r'"([^"\n]*)"',(BASE/'reference'/('names-'+bank+'.h')).read_text())[:count]
with tempfile.TemporaryDirectory(prefix='midireverb-font-') as tmp:
 t=Path(tmp);(t/'names.txt').write_text('\n'.join(names)+'\n')
 subprocess.run(['cc',str(BASE/'render_names.c'),'-framework','CoreText','-framework','CoreGraphics','-framework','CoreFoundation','-o',str(t/'render')],check=True)
 subprocess.run([str(t/'render'),str(o.font.resolve()),str(t/'names.txt'),str(t/'pixels')],check=True)
 raw=(t/'pixels').read_bytes();assert len(raw)==512*48*227
 data=struct.pack('<8sIIIII',b'MVTXT002',512,48,227,len(raw),zlib.crc32(raw))+zlib.compress(raw,9)
 if hashlib.sha256(data).hexdigest()!=metadata['asset_sha256']:raise SystemExit('Rendered asset differs; preserve the reference and investigate font renderer/compressor versions')
 if o.out.exists():raise SystemExit('Output exists; not overwritten')
 o.out.write_bytes(data);print('Verified rendered-name asset: '+str(o.out))
