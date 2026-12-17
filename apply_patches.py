#!/usr/bin/env python3
"""Apply exact targeted patches to moveset.h, gu_adapter.c, and world_core.c.

This script fails loudly if any expected snippet is missing (or not unique),
so it can never silently corrupt source files.
"""
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parent / "01_plugins" / "mhw_ls_rebuild" / "c"


def replace_once(rel_path: str, old: str, new: str) -> None:
    p = ROOT / rel_path
    text = p.read_text(encoding="utf-8")
    if new in text:
        print(f"[skip] {rel_path}: already patched")
        return
    count = text.count(old)
    if count != 1:
        print(f"[FAIL] {rel_path}: expected 1 match for target snippet, found {count}", file=sys.stderr)
        sys.exit(1)
    p.write_text(text.replace(old, new, 1), encoding="utf-8")
    print(f"[ok]   {rel_path}: patched")


def main() -> None:
    # 1. moveset.h: add ML_UI bit (64) to track ZL/L/UI modifier separately from X/A/R/B/Y/ZR
    replace_once(
        "moveset.h",
        "enum { ML_X=1,ML_A=2,ML_R=4,ML_B=8,ML_Y=16,ML_ZR=32 };",
        "enum { ML_X=1,ML_A=2,ML_R=4,ML_B=8,ML_Y=16,ML_ZR=32,ML_UI=64 };",
    )

    # 2. gu_adapter.c: pack PAD_UI (0x509, includes ZL and L) into ML_UI
    replace_once(
        "gu_adapter.c",
        "    held=((raw&0x1000)?ML_X:0)|((raw&0x2000)?ML_A:0)|((raw&0x200)?ML_R:0)|\n"
        "         ((raw&0x4000)?ML_B:0)|((raw&0x8000)?ML_Y:0)|((raw&0x800)?ML_ZR:0);",
        "    held=((raw&0x1000)?ML_X:0)|((raw&0x2000)?ML_A:0)|((raw&0x200)?ML_R:0)|\n"
        "         ((raw&0x4000)?ML_B:0)|((raw&0x8000)?ML_Y:0)|((raw&0x800)?ML_ZR:0)|\n"
        "         ((raw&0x509)?ML_UI:0);",
    )

    # 3. world_core.c: clear legacy WKeys waiting/ready state on exit/get-up/sheathed states
    replace_once(
        "world_core.c",
        "    if(!o->alive||(!o->drawn&&!round_evade&&s->move!=W_SHEATHE_END)||!o->resources_ready){if(!s->move){s->controls=(WControls){0};return d;}d=combine(d,w_leave(s));d.kind=W_ABORT;return d;}",
        "    if(!o->alive||(!o->drawn&&!round_evade&&s->move!=W_SHEATHE_END)||!o->resources_ready){\n"
        "        s->keys.waiting=s->keys.ready=0;\n"
        "        s->keys.held=b->held&~ML_UI;\n"
        "        for(unsigned i=0;i<3;++i)s->keys.remaining[i]=0;\n"
        "        if(!s->move){s->controls=(WControls){0};return d;}\n"
        "        d=combine(d,w_leave(s));d.kind=W_ABORT;return d;\n"
        "    }",
    )

    # 4. world_core.c: also skip w_keys_tick while ML_UI (ZL/L) is held
    replace_once(
        "world_core.c",
        "    w_keys_tick(&s->keys,b);",
        "    if(b->held&ML_UI){\n"
        "        s->keys.waiting=s->keys.ready=0;\n"
        "        s->keys.held=b->held&~ML_UI;\n"
        "        for(unsigned i=0;i<3;++i)s->keys.remaining[i]=0;\n"
        "    }else{\n"
        "        MLObservation clean_b=*b;clean_b.held&=~ML_UI;\n"
        "        w_keys_tick(&s->keys,&clean_b);\n"
        "    }",
    )


if __name__ == "__main__":
    main()
