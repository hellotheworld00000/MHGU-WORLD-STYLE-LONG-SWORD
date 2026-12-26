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
    """void ml_pad_refresh(void){++sample_sequence;ml_pad_read();}""",
    """#if ML_WORLD_COMBAT
static void world_weapon_diag_poll(void);
#endif
void ml_pad_refresh(void)
{
    ++sample_sequence;
    ml_pad_read();
#if ML_WORLD_COMBAT
    /* Equipment can change in the village or item box without a combat actor
     * update. Poll the native local-player manager on the input refresh path. */
    world_weapon_diag_poll();
#endif
}"""
)
patch(
    "01_plugins/mhw_ls_rebuild/c/gu_adapter.c",
    """#if ML_WORLD_COMBAT
    /* Diagnostic sampling is independent of the selected combat style.
     * The sampler validates the local actor before reading any equipment. */
    world_weapon_diag_tick(a);
#endif
""",
    ""
)
patch(
    "01_plugins/mhw_ls_rebuild/c/world_adapter.inc",
    """        WD_NATIVE_LOOKUP_MISMATCH = 12,
        WD_SUCCESS = 13""",
    """        WD_NATIVE_LOOKUP_MISMATCH = 12,
        WD_SUCCESS = 13,
        WD_NO_LOCAL_ACTOR = 14"""
)
patch(
    "01_plugins/mhw_ls_rebuild/c/world_adapter.inc",
    """        void *local_actor=((WDiagLocalActor)(main_base+0x2772c4))(player_mgr);
        v[4]=(u32)(uptr)local_actor;
        if(!local_actor || local_actor!=a)return;""",
    """        void *local_actor=((WDiagLocalActor)(main_base+0x2772c4))(player_mgr);
        v[4]=(u32)(uptr)local_actor;
        if(!local_actor){v[0]=WD_NO_LOCAL_ACTOR;goto emit;}
        if(local_actor!=a)return;"""
)
patch(
    "01_plugins/mhw_ls_rebuild/c/world_adapter.inc",
    """    log_event("aug_wdiag_result",serial,v[0]==WD_SUCCESS?v[19]:0,v[10],v[11]);
}
static void world_pending_timer(void *a);""",
    """    log_event("aug_wdiag_result",serial,v[0]==WD_SUCCESS?v[19]:0,v[10],v[11]);
}
static void world_weapon_diag_poll(void)
{
    typedef void *(*WDiagLocalActor)(void *);
    void *player_mgr=*(void **)(main_base+0x1885b58);
    if(!player_mgr || ((uptr)player_mgr&3u)){
        world_weapon_diag_tick(0);
        return;
    }
    void *local_actor=((WDiagLocalActor)(main_base+0x2772c4))(player_mgr);
    world_weapon_diag_tick(local_actor);
}
static void world_pending_timer(void *a);"""
)
patch(
    "01_plugins/mhw_ls_rebuild/src/lib.rs",
    "weapon-diagnostic=readonly-v2 source=v1.4.11-r2",
    "weapon-diagnostic=readonly-v3 source=v1.4.11-r3"
)

digest = hashlib.sha256(
    (ROOT / "01_plugins/mhw_ls_rebuild/c/world_adapter.inc").read_bytes()
).hexdigest()
print("world_adapter.inc SHA256:", digest)
if digest != "97d6a8b4e65c7f998f10d48f0e48678f160cc358bfcc8545b1f30e70e5a64896":
    raise SystemExit("Unexpected patched world_adapter.inc hash")
