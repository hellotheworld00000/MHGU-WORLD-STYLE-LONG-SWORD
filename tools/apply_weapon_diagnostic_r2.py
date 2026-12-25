from pathlib import Path
import hashlib

ROOT = Path(".")
def patch(path, old, new):
    p = ROOT / path
    text = p.read_text(encoding="utf-8")
    count = text.count(old)
    if count != 1:
        raise SystemExit(f"{path}: expected one patch anchor, found {count}")
    p.write_text(text.replace(old, new), encoding="utf-8", newline="\n")
    print("PATCHED", path)

patch(
    "01_plugins/mhw_ls_rebuild/c/gu_adapter.c",
    """    if(update_depth)return original(a,b,c,d);
    if(!local_guild(a)){""",
    """    if(update_depth)return original(a,b,c,d);
#if ML_WORLD_COMBAT
    /* Diagnostic sampling is independent of the selected combat style.
     * The sampler validates the local actor before reading any equipment. */
    world_weapon_diag_tick(a);
#endif
    if(!local_guild(a)){"""
)
patch(
    "01_plugins/mhw_ls_rebuild/c/gu_adapter.c",
    """    MLObservation o=observe(a,1);
#if ML_WORLD_COMBAT
    world_weapon_diag_tick(a);
#endif
""",
    """    MLObservation o=observe(a,1);
"""
)
patch(
    "01_plugins/mhw_ls_rebuild/c/world_adapter.inc",
    """    static u32 previous[20];
    static unsigned previous_valid, serial;
    static u32 last_sample_sequence=0xffffffffu;
    if(last_sample_sequence==sample_sequence)return;
    last_sample_sequence=sample_sequence;
    u32 v[20]={0};""",
    """    static u32 previous[20];
    static unsigned previous_valid, serial;
    /* The actor update hook is the sampling clock. Do not gate this on the
     * controller's pad sequence: that sequence is not advanced on every
     * equipment update. Snapshot de-duplication below suppresses repeats. */
    u32 v[20]={0};"""
)
patch(
    "01_plugins/mhw_ls_rebuild/src/lib.rs",
    "weapon-diagnostic=readonly-v1 source=v1.4.11",
    "weapon-diagnostic=readonly-v2 source=v1.4.11-r2"
)
digest = hashlib.sha256((ROOT / "01_plugins/mhw_ls_rebuild/c/world_adapter.inc").read_bytes()).hexdigest()
print("world_adapter.inc SHA256:", digest)
if digest != "d93ed57ef9f2f5576015fd3f60329e3dad9b84e21d59bdb2d792d5b27cec3e25":
    raise SystemExit("Unexpected patched world_adapter.inc hash")
