from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED
import hashlib, json, subprocess, sys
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
note_path='MHGU_WORLD_STYLE/说明.txt'
note=files[note_path].decode('utf-8')
old_title='MHGU 世界风格太刀 | v1.3 | Windows Recomp'
assert old_title in note, 'Unexpected package information file'
note=note.replace(old_title,'MHGU 世界风格太刀 | v1.3.2 | Windows Recomp',1)
note += ("\n版本记录：\n"
         "v1.3.2（2026/12/21）：拔刀会心适配已验证，小居合与大居合两段伤害均获得原版 100% 会心率加成；回避性能适配仍待实机验证。\n"
         "v1.3.1（2026/12/17）：拔刀相关修正（drawfix）。\n")
files[note_path]=note.encode('utf-8')
with ZipFile(out,'x',ZIP_DEFLATED,compresslevel=7) as z:
 z.comment = "by_幼刀CDD&GPT 2026/12/21 · v1.3.2".encode("utf-8")
 for name,data in files.items(): z.writestr(name,data)
with ZipFile(out) as z: assert z.testzip() is None and {n:z.read(n) for n in z.namelist()}==files
print('Created',out,'SHA256',hashlib.sha256(out.read_bytes()).hexdigest())
