P3-03-B07 incremental overlay
Base: 5454ce8f403b9dc9f05de50cd007b6833998a8a5 (dev-B-phase3)

Apply by extracting this ZIP into ~/LitheOS-B-phase3 with overwrite enabled.
This package implements the B-owned SYS_MEMINFO dispatcher and user wrapper,
adds production INIT checks for valid statistics and invalid-pointer EFAULT,
and updates host test fixtures for the new allocator-statistics dependency.

No A production source, C source, UAPI number, or ABI layout is modified.
Host-side focused tests passed in the package-generation environment. The full
Python suite passed 51 tests. RV64 GCC/QEMU acceptance remains for the user's
Ubuntu environment and is not claimed by this package.
