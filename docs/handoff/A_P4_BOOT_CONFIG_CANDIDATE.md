# Startup configuration candidate

A4 baseline cf309c6ab4f5bfb1660c2645d1c89db3cd97e828.
Interface: boot_config_read, include/kernel/boot_config.h.
Build: make -B MODE=config-probe. Probe does not link a block driver or FS.
Reads five QEMU opt/litheos files: run_id, boot_id, mode, scenario, journal.
Absent all means normal, configured=0 and other fields empty.
Any project entry requires all five; unknown project keys are rejected.
IDs 1..63 ASCII letters/digits/underscore/hyphen/dot, no NUL/newline.
Modes normal/workload/recovery-only. Journal log/no-log.
Scenarios create/overwrite/append/mkdir/unlink/reuse; block-probe is legacy V0.
Missing/duplicate/invalid fields return -EINVAL without changing caller output.
Unsupported fw_cfg signature returns -ENOTSUP, invalid IRQ context -EPERM.
No disk writes or trace events. B/C configuration distribution and recovery-only
startup gate remain pending; accepting config is not workload/recovery acceptance.
No production boot behavior changed in this candidate.
AI assistance: OpenAI Codex generated candidate; target tests pending member A.
