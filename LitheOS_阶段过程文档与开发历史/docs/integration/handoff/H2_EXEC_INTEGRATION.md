# H2 Exec core integration

H2 baseline: 099c8604baf6e01babff9aed95c3f9670ab61e48.
B reviewed commit: 258e26995cc3a98d3ec2f97d45dd3efa3e2b8ccb.
Nineteen implementation, test and handoff files were imported;
B personal upload records were excluded. This is patch integration,
not a merge of the B branch.

A independently verified four Host tests, two user ELF checks, the real
RV64/QEMU Exec probe and normal boot. Eleven existing regression modes
passed. After applying the patch, normal and exec-probe were rebuilt
and executed successfully in the H2 workspace.

The probe uses embedded images. Failed Exec preserves the old image;
four successful replacements preserve PID and kernel stack, validate
argv and fresh BSS, reclaim image pages and exercise post-Exec timer/sleep.
The successful dispatcher path returns without touching the old TrapFrame.

Production normal keeps SYS_EXEC=-ENOSYS. Disk-backed Exec, filesystem
ownership and non-empty FD/cwd lifecycle require separate B/C integration.
Evidence: ../evidence/H2_EXEC_INDEPENDENT/ and
../evidence/H2_EXEC_INTEGRATION/. B handoff documents are retained as
upstream records; their early QEMU status is superseded by A raw logs.
