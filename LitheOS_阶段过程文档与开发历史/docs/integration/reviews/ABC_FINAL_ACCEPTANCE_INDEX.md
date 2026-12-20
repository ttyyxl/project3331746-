# ABC fixed integration and acceptance index

Branch: integration/abc-final-review. Start: B
387bded94a681ddaf5fb3ecb75c7fe6d95341391.
A provider: 01bb436c7055b61eebea79532c29932b9ab7a5df.
C provider: 89c56483d1db38b0357ae68229cceaaa51e1287e.
Actual integration SHA is the commit containing this index. Sources are
selected overlays on B, not a claim that all A/C branch history was merged.
Module ownership, exact provider revisions and SHA256 are in evidence/sources.json.
Only one block driver: exact A implementation, independent successful counter.
C H2 driver differences are retained for review, not silently applied. Both
verified integrated builds enable TEST_BLOCK_PAGING. Other old H2 modes are
not validated by this acceptance.

## Confirmed V1 integration agreements

User dirent_v1: size 40, alignment 4, ino/type/name/reserved offsets 0/4/8/36;
reserved output zero. Disk directory entry remains 32 bytes, 64 slots/2048B.
Mount: fs_set_policy before single fs_mount; int status 0 or negative error;
mount owns recovery exactly once. fs_root returns borrowed reference; long-lived
cwd takes/releases another reference. Failure stops boot; recovery-only never
publishes INIT. This records agreed revision of conflicting earlier text,
without changing UAPI or disk bytes. B serializes whole user write requests
and prechecks EFBIG; C validates/commits individual pieces. Requires final
runtime acceptance, including shared offsets and failure atomicity.
Model: single hart, model-ordered-512, ordered successful block-write prefixes;
recovery interrupted again is in scope. Failed/uncertain writes are separate
error cases, not successful-prefix proofs. No physical FLUSH claim.

## Completed on this exact source composition

Member A executed workload and shell integrated builds; both PASS.
B49_GATE passed real disks: workload transaction setup plus five recovery boots,
including two corrupt-payload rejections, expected disk bytes and no recovery INIT.
B49_SHELL passed two real serial boots with user probe, relative paths,
redirection, pipe and disk Exec; reboot content checked by B script.
Shell fsck structural_ok=true, semantic_checked=false. Separate script byte
comparison verifies /tmp/note; do not describe fsck as semantic acceptance.
Original commands, build logs, serial/QMP logs, source manifest and kernel hashes
are under docs/evidence/ABC_FINAL_SMOKE. Windows review examined raw reports and
driver delta, not a local RV64 rerun. Images/ELFs omitted from review archive;
upstream smoke scripts delete some temporary images. Full evidence retention
for final matrices must preserve base/final artifacts or a verified complete
reconstruction chain with hashes.

## Pending final acceptance

- Full six workloads log/no-log with all business write cuts and all second
  recovery prefixes on this committed integration version.
- Integrated trace-off/on fsstat device counts, invalid snapshot EIO, 64-bit
  transfer, concurrent writes, actual OP/TX relationships and lock failure cases.
- Dedicated large ELF and capacity/shared-offset EFBIG edge coverage as agreed.
- Independent structure AND supplied expected-content fsck for final artifacts.
- B/C cross-review, accessible raw evidence archives and final joint sign-off.
Main unchanged; this is a review baseline, not final acceptance or release.
B owns workload/Shell/gates/experiment tools; C owns FS/journal fixes; A owns
integration index, block/trace/fsck independent review. New source changes
require a new fixed SHA and affected validation. AI assisted preparation;
member A ran VM checks. Historical results are not accumulated as new tests.
