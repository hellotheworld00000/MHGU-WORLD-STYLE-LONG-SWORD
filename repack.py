from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED
import base64, hashlib, json, subprocess, sys
root=Path(__file__).resolve().parent
manifest=json.loads((root/'RELEASE.json').read_text(encoding='utf8'))
if len(sys.argv)!=4: raise SystemExit('Usage: python repack.py <matching PC release.zip> <rebuilt.nro> <new output.zip>')
base,nro,out=map(Path,sys.argv[1:])
assert out.resolve() not in (base.resolve(),nro.resolve()) and not out.exists(), 'Use a new output filename'
assert hashlib.sha256(base.read_bytes()).hexdigest()==manifest['pc_sha256'], 'Wrong release baseline'
subprocess.run([sys.executable,str(root/'tools/check_relocations.py'),str(nro.resolve())],check=True)
blob=nro.read_bytes();assert blob[16:20]==b'NRO0', 'Not an NRO'
with ZipFile(base) as z:
 assert z.testzip() is None
 files={n:z.read(n) for n in z.namelist()}
for name,digest in manifest['payload_sha256'].items(): assert hashlib.sha256(files[name]).hexdigest()==digest
files['MHGU_WORLD_STYLE/romfs/nativeNX/plugins/mhw_ls_rebuild.nro']=blob
font=root/'cjk.ttf'
font_b64=root/'cjk.ttf.b64'
if font.exists(): files['MHGU_WORLD_STYLE/romfs/nativeNX/forge/fonts/cjk.ttf']=font.read_bytes()
elif font_b64.exists(): files['MHGU_WORLD_STYLE/romfs/nativeNX/forge/fonts/cjk.ttf']=base64.b64decode(font_b64.read_text(encoding='utf8'))
with ZipFile(out,'x',ZIP_DEFLATED,compresslevel=7) as z:
 z.comment = "by_幼刀CDD&阿彦少爷 2026/12/25".encode("utf-8")
 for name,data in files.items(): z.writestr(name,data)
with ZipFile(out) as z: assert z.testzip() is None and {n:z.read(n) for n in z.namelist()}==files
print('Created',out,'SHA256',hashlib.sha256(out.read_bytes()).hexdigest())
