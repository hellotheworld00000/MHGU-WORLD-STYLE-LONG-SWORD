from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED
import hashlib, subprocess, sys

# Exact v1.3.3 fixed package published by this repository's v1.3.3 release.
BASE_SHA256 = "457a36144e3cca10c0d621daef43e2b13fa00cc48cbeadbe8a89e4ad33c471f8"
PLUGIN = "MHGU_WORLD_STYLE/romfs/nativeNX/plugins/mhw_ls_rebuild.nro"

root = Path(__file__).resolve().parent
if len(sys.argv) != 4:
    raise SystemExit("Usage: python repack_diagnostic.py <v1.3.3_Fixed.zip> <rebuilt.nro> <new output.zip>")
base, nro, out = map(Path, sys.argv[1:])
assert out.resolve() not in (base.resolve(), nro.resolve()) and not out.exists(), "Use a new output filename"
assert hashlib.sha256(base.read_bytes()).hexdigest() == BASE_SHA256, "Wrong v1.3.3 package baseline"
subprocess.run([sys.executable, str(root / "tools/check_relocations.py"), str(nro.resolve())], check=True)
blob = nro.read_bytes()
assert blob[16:20] == b"NRO0", "Not an NRO"

with ZipFile(base) as z:
    assert z.testzip() is None, "Corrupt base ZIP"
    files = {name: z.read(name) for name in z.namelist()}
assert PLUGIN in files, "Base package has no expected plugin path"
files[PLUGIN] = blob

with ZipFile(out, "x", ZIP_DEFLATED, compresslevel=7) as z:
    z.comment = "Input diagnostic build; based on v1.3.3".encode("utf-8")
    for name, data in files.items():
        z.writestr(name, data)
with ZipFile(out) as z:
    assert z.testzip() is None, "Corrupt output ZIP"
    assert {name: z.read(name) for name in z.namelist()} == files, "Output verification failed"
print("Created", out, "SHA256", hashlib.sha256(out.read_bytes()).hexdigest())
