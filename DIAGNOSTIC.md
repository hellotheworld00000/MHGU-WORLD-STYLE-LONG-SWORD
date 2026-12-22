# v1.3.3 input diagnostic build

This isolated branch is based on the v1.3.3 source tag. The diagnostic change only observes input and state transitions; it does not alter the attack graph, input permissions, motion data, or combat decisions.

## Build

The automated GitHub Actions workflow downloads two packages for different purposes:

- The v1.3 base package is used only to regenerate the build-time attachment table, as required by the existing source preparation script.
- The v1.3.3 fixed package is the target archive into which the diagnostic NRO is repacked, so the resulting mod retains the current v1.3.3 assets.

The workflow runs `build-diagnostic.ps1` on this branch and publishes an artifact named `MHGU_WORLD_STYLE_v1.3.3_INPUT_DIAGNOSTIC`. It does not publish a release or change the main branch.

For a manual build, follow the preparation steps in `BUILD.txt`, using the matching v1.3 base archive for `prepare.py`, then repack the generated NRO into the v1.3.3 fixed package. Do not enable the diagnostic package together with the normal v1.3.3 package.

## Logging limits

The trace is transition-based, not per-frame text logging. It records button/command-state transitions, grounded/action/motion changes, and meaningful left-stick direction/magnitude bucket changes. It uses fixed static counters only; it does not allocate a log buffer or retain a session history in RAM.

Diagnostic trace output is capped at 1,024 records per game process. The existing plugin logger also has its own 12,000-event process cap. The plugin sends records to the Recomp host logging service; it does not own the host's log file. The Android Recomp logger already rotates logs on each app start (current log plus the two previous sessions) and caps an individual log at 32 MB by retaining the first 4 MB and the newest lines. No extra daily cleanup task is needed. The diagnostic trace's own 1,024-record cap is much lower than the host limit.
