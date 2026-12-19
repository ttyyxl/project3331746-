# LitheOS

ABC 文档导航见 [docs/README.md](docs/README.md)。

## Phase 3 production user-mode boot

P3-02 adds a separate production build mode while retaining the existing
H2 regression modes.

On the team's Ubuntu 22.04.5 VM with RISC-V GCC 10.2.0 and QEMU 6.2.0:

```bash
make clean MODE=phase3
make MODE=phase3
make MODE=phase3 run
```

The expected user-mode acceptance line is:

```text
P3-02: init exit status=7; user syscall probe PASS
```

See `docs/members/B/phase3/development/P3_02_PRODUCTION_USER_BOOT.md` and
`docs/members/B/phase3/development/P3_02_PATCH_MANIFEST.txt` for implementation scope, validation boundaries,
and the remaining Ubuntu/QEMU runtime acceptance step.

Existing build modes and historical evidence are retained. The P3-02
production mode does not yet depend on C's disk filesystem adapter.
