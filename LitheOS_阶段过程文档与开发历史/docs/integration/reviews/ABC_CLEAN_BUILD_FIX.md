# Clean trace configuration build fix

Base f67500a10b9f77099d30ab21739eed6922754fd8 plus one Makefile change:
INIT_ELF := $(BUILD)/init.elf becomes INIT_ELF = $(BUILD)/init.elf.
BUILD gains -traceoff later; deferred expansion keeps INIT output, prerequisite,
embedded path and mkdir aligned. C discovered this on fresh checkouts; prior
runtime tests using explicit BUILD or existing directories did not cover it.

Member A reproduced four fresh independent Git checkouts, each with no build
directory and exactly this patch: Shell/Workload, P4_TRACE=0/1. All default
output paths built successfully. No BUILD override was used. Both ELF artifacts
exist in the same mode-specific directory; trace0 outputs contain -traceoff.
Commands, full logs and SHA256 for init/kernel are archived. Fixed memory
provider came from external B_MM_REPO pointing at the integration repository;
this does not claim network-free build or removal of pinned Git dependency.
Build trace identity retains f67500a base, not this future commit SHA.

This is a build-path correction only; no C/driver/ABI/runtime code changed.
It does not rerun 982 QEMU matrix cases or replace earlier runtime evidence.
Windows review verified archive hash, exact single-line diff and four command/
output records. VM checks were executed by member A. AI assisted preparation.
B already closed global trace-off runtime reservation at f67500a; C's clean
build reservation awaits confirmation on this new fixed commit. No final
merge authorization is inferred. Main unchanged.
