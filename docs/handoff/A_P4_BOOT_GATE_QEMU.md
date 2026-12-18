# A boot gate RV64/QEMU validation supplement

Tested A: 4e7013baca66a92c45745c49e830def8fbe7302a.
Pinned B: 920cc834648ff9974a33814f50551d8a770d53af.
Member A executed ten QEMU boots with one kernel: default; normal/workload/
recovery-only with storage success or failure; missing key; invalid mode;
unknown key. All produced expected guest PASS or parser rejection.
Real fw_cfg MMIO parsing, B configuration consumption, A gate and trace were
linked. Storage and INIT are explicit test stubs. NO disk, C mount or recovery.
Default trace IDs are probe-local, not an agreed production identity policy.
Accepted inputs emitted BOOT/TRACE_END with seq 1/2 and zero successful writes.
Rejected parser inputs emitted no structured events or boot callbacks.
Storage failure and recovery-only never invoked INIT stub. Duplicate boot was
rejected. QEMU terminated by harness after expected output, not guest shutdown.

Raw commands, environment, source snapshots and serial logs are archived with
SHA256 manifest. Windows review checked provider hashes and ten raw event
streams; no local RV64 rerun or omitted kernel binary validation is claimed.

Copy tools/verify_a_p4_boot_gate_qemu.py into an isolated checkout at tested A
revision, with pinned B object available in formal repo; then execute:

    python3 -B tools/verify_a_p4_boot_gate_qemu.py /absolute/candidate /absolute/formal-repo

Requires GNU RISC-V tools, QEMU, Python3. Exact HEAD constraint is intentional.
Production main wiring, C configuration/journal policy, true recovery-result
adapter, actual INIT publication and ABC acceptance remain pending. This is
an isolated integration probe, not completed production startup. AI assisted
preparation; member A executed actual VM checks. Older handoffs are historical.
