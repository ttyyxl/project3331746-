# A boot orchestration candidate

boot_gate_run is a one-shot synchronous orchestrator. Caller first successfully
reads boot_config into permanent storage and provides adapters. Order: BOOT
identity, configuration distribution, device/policy/mount/recovery, INIT.
Recovery failure stops before INIT; recovery-only never starts INIT. Positive
callback results normalize to -EIO. finish reports failure or recovery-only end.
B b_accept_boot returns 1 on installed experiment configuration: its adapter
must map 0 and 1 to success, preserve negative errors, and separately distribute
C journal policy. Do not pass b_accept_boot directly as configure callback.
C fs_init already calls recovery: storage must call the agreed mount adapter
once, never replay twice. No fake RECOVERY events/counts are generated here.
Normal boot also requires successful storage in this candidate; explicit
no-disk fallback policy is not implemented. BOOT identity defaults for absent
fw_cfg IDs must be supplied by the begin adapter under agreed contract.

Host tests cover ordering/failure/recovery-only/one-shot semantics only. This
module is not yet linked into production boot. Actual fw_cfg distribution,
B adapter, C mount/recovery and INIT publication require integration tests.
No replacement of B/C production sources. No claim of full A04-A06 completion.
AI assisted development; actual VM host run pending.

## Validation supplement

Member A ran 31 Host policy cases and 6 Host cases using pinned real B
workload_a.c/workload.c at 920cc834648ff9974a33814f50551d8a770d53af.
All passed. Initial missing Host panic linkage failure is retained.
RV64 freestanding compilation succeeded; nm -u was empty, as reported
in the VM terminal; no raw compilation log was captured in this archive.
The B integration uses a configuration-read stub and storage callbacks,
not real fw_cfg-to-C recovery. B recovery-only b_finish(0) still rejects
unproven recovery with -ENOSYS. Production wiring and C recovery pending.
Original reviewed handoff is preserved under evidence/candidate.
Reproduce Host B test with tools/verify_a_p4_boot_gate_b.py on an isolated
checkout at 26e73838deeac46b1e4d89e6d6742fd1b239ac45 with candidate
boot_gate source/header copied in, and the fixed B object in formal repo.
The runner deliberately pins that baseline. No RV64 execution is claimed
for this gate module. AI assisted development; member A executed VM checks.
