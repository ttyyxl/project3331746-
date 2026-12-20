# P3-02 merge-resolution overlay

This overlay resolves the seven conflicting production files using the supplied
B_P3_CURRENT and A_MAIN snapshots.

## Integration decisions

- A's H2_BOOT startup, disk/buffer initialization, timer setup, and scheduler
  handoff remain authoritative in kernel/main.c.
- `MODE=phase3` is retained as an alias to the same H2_BOOT production source
  graph used by `MODE=normal`; it does NOT restore B's old standalone
  CONFIG_PHASE3 boot path or binary-object init embedding.
- A's `init_elf_start` / `init_elf_end` embedding via kernel/init_image.S and
  `INIT_ELF_PATH` remains authoritative.
- A's generic `init_spawn_image`, boot-init tracking, and `init_boot_ecall`
  are preserved. B's init process naming and P3-02 exit marker are added.
- A's `H2_EXEC_PROBE` path remains isolated and unchanged in behavior.
  P3-02 exit tracing is disabled in `exec-probe` so exit status 42 is not
  misreported as a P3-02 init failure.
- B's fuller mm/elf.c implementation is retained. It uses a bounded page-sized
  segment snapshot, checks page-level segment overlap and user permissions,
  maps/zeros BSS and stack, and initializes the initial argv NULL slot.
- Existing A P3-01 runtime wrappers and crt0 are not replaced.

## Apply

Extract this ZIP into the repository root, overwriting the seven paths.
Then stage the resolved paths with `git add` to mark the conflicts resolved.

## Required validation (not performed by this overlay generator)

1. `git diff --check`
2. `python3 -B -m unittest discover -s tests -p 'test_*.py' -v`
3. `make clean MODE=phase3 && make MODE=phase3`
4. Run the resulting `build/phase3/kernel.elf` in QEMU 6.2.0 and retain the
   raw serial log.
5. Separately run `make clean MODE=exec-probe && make MODE=exec-probe`, then
   verify the existing Exec probe evidence remains unchanged.

Do not commit until the complete regression and RV64/QEMU checks pass.
