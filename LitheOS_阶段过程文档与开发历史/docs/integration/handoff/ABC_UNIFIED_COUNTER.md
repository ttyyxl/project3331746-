# A independent unified device review

Tested fixed source: integration/abc-final-review at
3ac4ee37349030caa4ef59053af996f6cae04419 (functional parent 0b567443).
Member A ran six actual RV64/QEMU cases using snapshots of that integration's
block driver, Sv39 mapping and real B scheduler/mutex/sync: trace on/off,
each normal/timeout/bad completion ID. All guest assertions passed.

Trace ON normal: 8 successful writes, 8 MODEL_FENCE, 18 events, driver count
matches session cursor. Faults: 0 successful writes, one WRITE_ERROR each.
Driver trace OFF normal: driver count 8, trace write cursor 0, no WRITE_OK or
MODEL_FENCE. BOOT/TRACE_END remain intentionally linked test instrumentation.
This is NOT an entirely trace-library-free production build. Fault cases
have zero successful writes and no driver write events. Both configurations
preserve device count across trace_end and reject invalid phase without count.
Runner's shared final printed sentence is generic; off-case assertions above
are authoritative, not equality of nonzero device count to a zero trace cursor.

The two kernel workers use real B lock contention and test-only post-submit
yield, not real FS workloads. Timeout/bad-ID stop service and retain DMA pages;
failed/uncertain writes may already modify disk and are not prefix proofs.
Reads/fences do not count. Single hart, model-ordered-512, no physical FLUSH.
QEMU terminated by harness after guest PASS, not an autonomous guest shutdown.
Commands, source snapshots, tools, logs and SHA256 manifests are archived.
Windows review checked snapshot hashes and raw PASS/seq/count markers; no local
RV64 rerun. VM runners checked expected disks/trace replay. ELF and disk bytes
are excluded from review archive; their stored hashes do not substitute for
independent reproduction. Overflow remains static-review-only coverage.

This closes A's source-level device counter/trace/fault probe item on the new
unified composition; full user FS event association, recovery trajectory and
independent content fsck audit remain separate. B reported 982 matrix outcomes;
per-case raw archive still needed before A independent final matrix sign-off.
No overall ABC acceptance, no main merge. This child commit changes docs only.
Reproduce by copying archived tools into isolated checkout at tested SHA and
passing that checkout as BOTH source and Git-provider arguments.
Requires Python3, GNU RISC-V toolchain, QEMU and fixed provider Git objects.
AI assisted preparation; member A executed actual VM tests.
