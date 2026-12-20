P3-03-B09/B10 B-only process snapshot closure overlay

Base:
  dev-B-phase3
  502b335ee7f9e1e5ef3ecd888244e2d44a689d3b

Scope:
  Production INIT validates SYS_PS process identity/state/name/tick/switch fields.
  Host test exercises the real proc_snapshot() implementation.
  B09/B10 production acceptance markers are added.

Apply:
  See P3_03_B09_B10_APPLY_AND_ACCEPTANCE.md

Important:
  This is an incremental overlay, not a full repository archive.
  It does not overwrite B08's kernel/proc.c WAIT fix.
  It does not implement A-owned user_bytes accounting or C filesystem dependencies.

Source-audit note:
  The uploaded audit snapshot was captured at d8fc265 and omitted the two B-private headers.
  This overlay is pinned to 502b335 and leaves B08 files and private headers untouched.
