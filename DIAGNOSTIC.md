# v1.3.3 input diagnostic build

This branch is based on the v1.3.3 source tag. It is a diagnostic-only build; it does not change the attack graph, input permissions, motion data, or combat decisions.

## Build

Use the exact v1.3.3 Recomp package and follow the preparation steps in BUILD.txt:

```powershell
python prepare.py MHGU_WORLD_STYLE_v1.3_Recomp.zip
.\build-diagnostic.ps1
python repack.py MHGU_WORLD_STYLE_v1.3_Recomp.zip 01_plugins/mhw_ls_rebuild/mhw_ls_rebuild.nro MHGU_WORLD_STYLE_v1.3.3_INPUT_DIAGNOSTIC.zip
```

Do not enable the diagnostic package together with the normal v1.3.3 package.

## Logging limits

The trace is transition-based, not per-frame text logging. It records button/command-state transitions, grounded/action/motion changes, and meaningful left-stick direction/magnitude bucket changes. It uses fixed static counters only; it does not allocate a log buffer or retain a session history in RAM.

Diagnostic trace output is capped at 1,024 records per game process. The existing plugin logger also has its own 12,000-event process cap. The plugin sends records to the Recomp host logging service; it does not own the host's log file and cannot safely delete or rotate that file itself. Host-side log retention/rotation must be configured separately if available.
