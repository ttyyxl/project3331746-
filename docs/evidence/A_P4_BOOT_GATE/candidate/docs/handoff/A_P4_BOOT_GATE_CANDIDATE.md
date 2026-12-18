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
