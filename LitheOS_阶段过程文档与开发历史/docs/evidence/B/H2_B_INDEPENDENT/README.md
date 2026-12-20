# LitheOS B - H2 Independent Acceptance Evidence

## Fixed Baseline

H2:
73f459bbde7fd18a81a208a81cefb04ffbca4efc

B:
d6483b29081fafab98157c393a9b2aa31bc5166a

## Independent Retest Results

| Test | Result |
|---|---|
| H2 User Preemption | PASS |
| H2 Fork / Wait | PASS |
| H2 Fork Fault Exit | PASS |

## Environment

Ubuntu 22.04.5
RV64 QEMU virt
OpenSBI v0.9
128 MiB RAM
Single hart

## Scope

The three tests were independently rebuilt and executed.

The tested scope includes:
- Real U-mode timer preemption.
- Fork dual return.
- Wait blocking and wakeup.
- EFAULT retry and ECHILD.
- Normal process exit.
- User-mode illegal instruction exit.
- Process resource reclamation.

Non-empty FD/cwd inheritance and reclamation
remain pending C file/inode reference management APIs.

## Evidence Limitation

These files are acceptance records transcribed from actual
terminal outputs shared during independent review.

They are not original raw serial capture files.
No output has been fabricated or presented as a raw capture.
