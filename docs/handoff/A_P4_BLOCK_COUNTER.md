# Independent successful block write counter

uint64_t block_successful_write_count(void), declared in kernel/block.h.
Available with trace enabled or disabled; zero before first success. Per-boot,
single-device lifetime total; no reset API. Counts each 512-byte write after
validated completion (status, queue ID/index and used length). Includes legacy
block_write and contextual writes, hence journal payload/descriptor/commit,
home install, recovery and other direct writes all count when successful.
Reads, fences, rejected and failed/uncertain writes do not count. A failed write
may already have changed disk. This is NOT physical media writes or durability.
Snapshot saves/restores IRQ state, never sleeps/allocates/emits; no device lock
required. At UINT64_MAX future writes return -EOVERFLOW before DMA publication.
Overflow is statically reviewed, not dynamically exercised in these tests.
Use start/end deltas with a fixed denominator for write amplification; identify
reboots with run_id/boot_id. Do not add journal_counts writes to this total.
C should source fsstat.raw_block_writes from this API. B should reject invalid
fsstat version/size after C's void fs_stats reports failure by zeroing output.
No B/C production changes are included in this provider commit.

Member A executed six actual RV64/QEMU cases: trace-disabled single caller and
trace-enabled Sv39 real B scheduler/mutex, each none/timeout/bad-id. All PASS.
Normal nontrace: legacy + contextual writes count 2; reads/fences do not count.
Normal Sv39: two workers, 8 writes, count equals trace cursor; trace_end retains
counter; invalid context does not change it. Fault cases remain zero. Full-disk
comparison and trace replay checks were performed by VM runners. QEMU was
terminated by harness after PASS, not guest shutdown. Provider B is pinned to
920cc834648ff9974a33814f50551d8a770d53af, not latest B integration. This is a
counter regression check, not a new C filesystem/recovery acceptance run.
Original runner's final pending-B message is historical wording, not a failed
test or revocation of earlier B mutex validation.

Raw source snapshots/logs/commands/results under docs/evidence/A_P4_BLOCK_COUNTER.
Windows review checked source manifest, submitted driver delta and raw trace
sequence/CRC; did not rerun RV64. Kernel/disk binaries are omitted from archive.
Reproduce on isolated A a3f66f97a93354801b7282c83d8814b3a21e649d checkout with
archived candidate.patch applied, then run the two tools/verify_a_p4_block_counter
scripts with candidate and (for _b) formal repo as positional arguments.
The scripts pin test baseline where applicable. Requires Python3, make, GNU
RISC-V tools, QEMU and pinned B Git object. No formal disk is used.
AI assisted preparation; member A executed VM tests. No overall ABC acceptance.
