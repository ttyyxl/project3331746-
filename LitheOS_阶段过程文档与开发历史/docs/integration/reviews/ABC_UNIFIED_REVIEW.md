# Updated unified ABC review baseline

Parents: integration 619bb016 and B 17ddf578. Explicit composition merge:
ours strategy followed by exact reviewed source overlay, not automatic merge.
Provider driver A 663e14d; FS/Journal C 89c5648; memory provider A 6deeb29
via tools/b_mm.py fixed Git object. Exact hashes in archived sources.json.
B history is retained as merge ancestry; not all B documentation is copied.

Member A reproduced unified build, UART/multi-stage shell/user-memory report,
and normal/phase3/verify/exec lifecycle on archived composition, all PASS.
Actual Git integration builds are checked immediately after this commit with
B_TRACE_REV set to the new integration SHA. Kernel hashes should accompany
future runs. No old result is automatically relabeled as new-version result.
Old index and older build B_TRACE_REV values remain historical evidence.
Trace on/off fault probes passed on OLD 619bb016; new-version reuse requires
explicit source hash comparison and integrated testing where affected.

ABI: dirent size40 align4 offsets0/4/8/36, reserved zero; fsstat size80.
No disk ABI change. Main unchanged, no final ABC sign-off. Full recovery
per-case raw archive is required for independent audit; summary counts alone
are not sufficient. Full matrix/FS/trace sign-off remains pending.
