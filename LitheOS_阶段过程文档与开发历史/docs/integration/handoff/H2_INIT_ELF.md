# H2 embedded init ELF handoff

Base: 688e0aa6fdc6e48e95e3c65450406b7c989dae7a.
Normal boot builds the existing user/init.c, user/crt0.S and user/user.ld,
embeds the static ELF, validates load ranges and constructs a new address
space. It publishes the process using B construction helpers.
Text is never user-writable. A four-page RW/NX stack has an unmapped guard
page and a 16-byte-aligned SP with argc=0 and empty argv. Failed construction
releases owned pages and reserved process slots.

The existing init validates zeroed BSS and returns 7 through SYS_EXIT.
The probe checks allocation rollback, malformed ELF, permissions, page
recovery and eight post-exit idle ticks. The parentless init PCB remains a
ZOMBIE after its execution pages are reclaimed; no persistent init service
or shell is provided.

Validation: four isolated init boots, eleven previous regression modes,
and two applied normal boots. Tests use INIT_VERIFY=1 only in probe builds.
Evidence and source hashes: ../evidence/H2_INIT_ELF/.

C a36614cf2eb241ef6045ea9a4f98d1efe68e485c independently compiled in normal
and pt modes. No C filesystem sources were merged. C normal still creates
/test.txt, and namei parent-reference behavior requires separate review.
No exec syscall, disk-backed ELF loading, filesystem write semantics or
non-empty FD/cwd lifecycle acceptance is claimed.
