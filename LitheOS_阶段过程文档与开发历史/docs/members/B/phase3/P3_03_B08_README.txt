P3-03-B08 B-only closure overlay

This is an incremental overlay for the LitheOS-B-phase3 repository at base
commit d8fc2654d0a3c8e6a40d4f51a39eb9bbf603b4d6.

It fixes a WAIT mixed-child edge case and adds regression coverage for WAIT,
PS, and MEMINFO. It also documents the existing isolated Exec probe acceptance.

Read P3_03_B08_APPLY_AND_ACCEPTANCE.md before applying.
Do not apply over a dirty worktree without backing up other work.

Host validation during packaging: 51 Python tests passed.
RV64/GCC/QEMU validation is still required in Ubuntu 22.04.5.
No Git commit or push is included.
