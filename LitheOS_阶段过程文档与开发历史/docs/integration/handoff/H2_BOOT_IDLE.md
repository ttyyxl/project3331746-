# H2 normal boot and joint acceptance handoff

Base commit: 60e2435a763f98f1e863c6f6040e2740ea3d047e

Normal boot now initializes the kernel trap vector, Sv39 mappings,
process table, block device and buffer cache, then arms the timer
and enters B's scheduler with an empty ready queue.
VirtIO MMIO mappings and checked DMA translation are enabled.
Single-hart polling transfers preserve SIE and permit STIE to remain armed.
A rearms the timer before proc_tick(false) on the kernel interrupt path.

Validation: four isolated boot cases, eleven existing regression modes,
and two applied normal boot cases passed. Probe disk reads checked sector
CRC and interrupt state. Applied normal builds do not enable probe macros.
Disk tests used QEMU Modern mode and snapshot-backed baseline images.
Evidence: ../evidence/H2_BOOT_IDLE/

B independently reviewed commit 73f459bbde7fd18a81a208a81cefb04ffbca4efc.
B evidence consists of transcribed acceptance records, not raw serial captures.
Evidence: ../evidence/H2_B_INDEPENDENT/

C mkfs commit 37c7c800cc7dca6a82ac027bca1b002af1e82b73 and A4 fsck
commit cf309c6ab4f5bfb1660c2645d1c89db3cd97e828 produced STRUCTURAL_OK.
The empty baseline image was unchanged by inspection.
Evidence: ../evidence/H2_AC_MKFS_FSCK/

Limits: single hart, fixed QEMU virt platform, no initial user process in
normal boot, and paging setup still uses kernel_paging_selftest().
No filesystem write, storage_fence, non-empty FD/cwd lifecycle or F12
semantic acceptance is claimed. C filesystem integration remains separate.
