# Main history reconciliation

Merge parents: approved 76c643174673c53c3eb30d3e07cde107393091df and existing main 6ae83a369811970640fade14b48fafa5afdaa098.
Retain main history and additive documents/evidence. Existing production and
active tests retain reviewed approved implementations, except mm/elf.c:
restore main fix for empty PT_LOAD (check file bounds before skipping memsz0).
This is a real behavioral delta and requires loader/Exec regression before commit.
Legacy BC2 test sources that only exist in old main moved byte-for-byte to
historical evidence, not falsely claimed runnable against current V1 APIs.
New V1 shell/FS/lifecycle tests are the current acceptance replacements;
this move does not claim every legacy assertion has a one-to-one equivalent.
No automatic main updates or final merge commit made by resolution script.
Old main config-mode hooks are superseded, not mixed with modern FD/Journal.

Legacy test source hashes:
{
  "source": "6ae83a369811970640fade14b48fafa5afdaa098",
  "sha256": {
    "tests/bc03_rv64.c": "dda8dd2083918d9829de5a04f69a71f90356e7a441aee1ab2bc4e1d90d0f8fd1",
    "tests/bc03_rv64_init.c": "0a05335a688b53d871520eab5771780995ec68312faf6ec06a8280d540565ca6",
    "tests/bc_fs_regression.c": "1007cfc4cdd3d720b647a36d41ebbc8596f38f499e07c366f23e16dc1e7dd2d8",
    "tests/proc_fs_host_support.c": "3043f158f86d72978f534c276a5a344cacc2160061d50f231748741410a4eece",
    "tests/proc_fs_lifecycle_host_selftest.c": "1cfc969c7af2c652d82a9cdc5706abb0790c1eab354c2a290fd08381ca499e48",
    "tests/test_bc03_rv64_config.py": "8f5c274653600a5329560be74820b487bf78d5031cafacf04e5f33ef9c31ea78",
    "tests/test_bc_fs_lifecycle_config.py": "ff035ce877cfb25a63c67ebb51de2d64f5526cdbf4069462abe0e47823c93627",
    "tests/test_bc_fs_probe_config.py": "f20e739a75c0b8ceec2a7e063a870e654b5d679fe7cca3fbc849bae60fcefd73",
    "tests/test_proc_fs_lifecycle_host.py": "c25b26994b1a1595e8a1a514f727370bb2a025fc86e2d029de379c82ea0dc152"
  }
}
