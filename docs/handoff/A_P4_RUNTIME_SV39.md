# A runtime block Sv39 validation supplement

A tested revision: b4e911c64bda23ad7882467df0dca826e8f0e965.
B provider: 920cc834648ff9974a33814f50551d8a770d53af.

Member A executed none, timeout and bad-id on actual RV64/QEMU; all guest PASS.
Sv39 kernel paging and checked kernel DMA translation were enabled. The real B
scheduler/mutex/sync supported two kernel workers with actual address spaces
and stacks. A test-only post-submit yield forced contention and sleep/wakeup.
Normal: 8 WRITE_OK, 8 MODEL_FENCE, 18 events. Runner verified full-disk trace
replay, CRC, sequence, readback and worker resource reclamation.
Faults: zero successful writes and one WRITE_ERROR each; service stopped and
DMA pages retained. Failed writes may modify disk; fault logs are not prefix
recovery proofs. QEMU was terminated by the harness after guest PASS.

Raw commands, tool versions, source snapshots and logs are in the evidence.
Windows review independently checked provider hashes, current source agreement,
Sv39 markers, event sequence and CRC; it did not rerun RV64 or reconstruct the
omitted disk artifact.

Reproduction requires Python3, GNU RISC-V tools, QEMU and fixed B Git object.
Copy tools/verify_a_p4_block_runtime_sv39.py into an isolated checkout at tested
A revision, then run:

    python3 -B tools/verify_a_p4_block_runtime_sv39.py /absolute/candidate /absolute/formal-repo

The exact HEAD constraint is deliberate. Temporary 16MiB disks and evidence are
created beside candidate. No formal disk is used.

This supplements the historical A_P4_RUNTIME_BLOCK_CANDIDATE.md limitation:
Sv39 identity-mapped kernel runtime contention is now tested. Arbitrary virtual
DMA mappings, production B/C boot wiring, user filesystem workloads, actual C
journal recovery, physical FLUSH, multi-hart and DMA reset remain unverified or
unimplemented. Older evidence and handoff remain unchanged historical records.
AI assisted preparation; member A executed VM tests. No claim of overall phase completion.
