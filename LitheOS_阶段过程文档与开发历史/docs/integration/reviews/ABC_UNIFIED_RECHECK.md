# Unified integration recheck

Actual tested integration: 0b567443d8b0653af6d014c8cc300304a6f3f817.
This documentation child does not change production sources. Build trace
identity uses the actual tested integration SHA, rather than old B start.
Member A rebuilt workload and Shell successfully after fetching fixed A memory
provider 6deeb29 into isolated repository. First missing-provider build failure
is retained. Clean worktree reported at export.

Real-disk gate: workload setup plus five recovery boots, two corrupt rejections,
expected final disk and no recovery-only INIT. Shell: two boots, B user probe,
relative path, redirection, pipes, disk Exec and reboot note byte verification.
Shell fsck is structural only (semantic_checked=false); independent script
checks note content. No claim that fsck performed supplied-expect semantics.
Kernel SHA256 and raw logs/commands archived under ABC_UNIFIED_RECHECK.
Windows checked archive hash, reports and actual build identity markers, without
rerunning RV64 or checking omitted binary bytes. Script verifies current ELF
hashes match the exported hashes before archiving.

A agrees dirent size40 align4, offsets0/4/8/36 and reserved zero; fsstat size80;
mount int status, one recovery inside mount, fs_root borrowed, explicit cwd ref;
policy before mount, failure stops INIT, recovery-only never publishes INIT.
This is written resolution of conflicting earlier interface wording, not an
on-disk format change. B/C previously agreed these conventions.

Still pending: independent per-case recovery matrix raw evidence audit,
latest integrated trace off/on/count/fault coverage or justified exact source
reuse, final content fsck and ABC signatures. Old 619bb016 device probes do not
automatically become new-version runs. B reports are not A independent results.
Main unchanged. No final acceptance claim. AI assisted preparation; member A
executed actual VM builds and runtime tests.
