#ifndef LITHEOS_KERNEL_ELF_H
#define LITHEOS_KERNEL_ELF_H

#include <stddef.h>

struct aspace;

/*
 * Load a static ELF64 little-endian RISC-V ET_EXEC image into a new user
 * address space. The loader rejects dynamic/interpreted images, W+X segments,
 * overlapping page mappings, malformed ranges and non-executable entry points.
 *
 * On success, ownership of the returned address space belongs to the caller.
 * On failure, *out remains NULL and all partial allocations are released.
 */
int as_load_elf(const void *image, size_t length, struct aspace **out);

#endif /* LITHEOS_KERNEL_ELF_H */
