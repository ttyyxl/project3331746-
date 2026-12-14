#ifndef LITHEOS_KERNEL_ELF_H
#define LITHEOS_KERNEL_ELF_H
#include <kernel/mm.h>
/* Static ELF64 RV64IMA ET_EXEC, at most 64 program headers.
 * Page-sharing load segments, dynamic ELF and W+X are rejected.
 * Success transfers a new aspace through out; failure leaves *out NULL.
 * The caller owns the immutable kernel image buffer throughout this call. */
int as_load_elf(const void *image, size_t length, struct aspace **out);
#endif
