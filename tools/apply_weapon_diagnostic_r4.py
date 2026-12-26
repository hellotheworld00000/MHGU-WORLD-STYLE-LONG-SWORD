from pathlib import Path
import hashlib

ROOT = Path(".")

def patch(path, old, new):
    p = ROOT / path
    content = p.read_text(encoding="utf-8")
    count = content.count(old)
    if count != 1:
        raise SystemExit(f"{path}: expected one patch anchor, found {count}")
    p.write_text(content.replace(old, new), encoding="utf-8", newline="\n")
    print("PATCHED", path)

# Verified against the original MHGU main NSO:
# the cWeapon07BaseData vtable address point is main+0x1739A4C.
# R3 compared against +0x1739A50, which is one word past the actual pointer.
patch(
    "01_plugins/mhw_ls_rebuild/c/world_adapter.inc",
    "main_base+0x1739a50",
    "main_base+0x1739a4c"
)

patch(
    "01_plugins/mhw_ls_rebuild/src/lib.rs",
    "weapon-diagnostic=readonly-v3 source=v1.4.11-r3",
    "weapon-diagnostic=readonly-v4 source=v1.4.11-r4"
)

digest = hashlib.sha256(
    (ROOT / "01_plugins/mhw_ls_rebuild/c/world_adapter.inc").read_bytes()
).hexdigest()
print("world_adapter.inc SHA256:", digest)
if digest != "f7ff0d0317b6b98b1c991d07be2ab8aa34cb11ee2b2edc07510b5d5c18dd3c41":
    raise SystemExit("Unexpected patched world_adapter.inc hash")
