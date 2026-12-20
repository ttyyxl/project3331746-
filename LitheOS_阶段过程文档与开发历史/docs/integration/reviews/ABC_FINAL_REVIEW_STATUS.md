# ABC final review status and trace-off fix

Functional unified base: 0b567443; reviewed documentation base 3cb9ceb.
This commit changes Makefile and mm/kvm.c only in production build inputs:
fw_cfg page must be mapped for B_A_P4 even when CONFIG_BLOCK_TRACE is undefined.
The old failure stval=0x10100008 agrees with the config selector access.
P4_TRACE=0 appends -UCONFIG_BLOCK_TRACE and separates default build output.
Boot identity/session code stays linked: this is not a silent UART build or
removal of the trace library. No matrix/trace-based experiment proof is claimed
for trace-disabled operation. Default P4_TRACE=1 preserves earlier build flags;
its fw_cfg mapping condition was already true. No FS/journal/driver changes.

Member A ran full trace-off Shell two boots, user probe and structural fsck,
with independent reboot note byte verification by B script. PASS. Kernel hash
03cf1c1b63f153062b6f546d4b16269494ab20e8ec7231798b17bcf92d951d47.
Test base is 3cb9ceb plus archived exact patch, not this future commit SHA.
The final commit identity should be recorded in subsequent builds. B's previous
full-global-trace-off concern is fixed and tested locally; B confirmation on
this new commit is pending. Raw earlier failure supplied separately by B.

A independent audits: old 619bb01 archive and b411 unified archive each contain
982 matrix cases (not cumulative unique tests). For EACH archive A checked
trace/context/fence rules, all prefix/replay disk bytes and hashes, and reran
A fsck 982 times. b411 result: log262 PASS, second recovery637 PASS, no-log61 PASS
and22 STRUCT_FAIL. No QEMU rerun during local audits. Protocol parsing reuses
B parser; independent A fsck and explicit byte/hash checks complement it.
Old and b411 evidence are distinct. b411 trace identity is still559d64e;
107 production source files and Makefile equal reviewed unified export. Only
b411_build.py helper's diff-start differs. Keep this provenance limitation:
not a claim all982 QEMU boots ran with latest integration SHA in trace.
Audit scripts assume locally extracted archives and Windows workspace paths;
reports/case JSON preserve actual review outputs, not generic portable runners.

Written agreements: dirent40/align4/offsets0,4,8,36/reserved0; fsstat80;
mount int status, one replay owned by mount, borrowed root and owned cwd ref;
policy before single mount, failure/recovery-only no INIT. Single-hart
model-ordered-512 only, no real FLUSH. B/C confirmations were relayed by user:
C accepted provider/ABI/provenance with no functional reservation; B accepted
scope/provenance but reserved full trace-off support. This fix must be shown
to B/C before final sign-off. These paragraphs summarize messages, not signed
original correspondence. C stage3 records1-9 and handoff/experiment material
still need a completeness check in final submission packaging.

No authorization to merge main. Next: publish this review commit, get B closure
of trace-off reservation and C review of mapping/build delta, then explicit
ABC final acceptance/merge decision. Existing matrix need not be rerun solely
for this mapping fix; any broader changed source requires scoped reassessment.
AI assisted preparation; member A executed VM runtime; local Python audited
archives. This is review status, not an overall release certificate.
