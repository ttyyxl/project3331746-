#include <kernel/mm.h>

/*
 * Host-only backing page for the shared trampoline mapping.
 * The Linux lifecycle test validates mapping and cloning,
 * but does not execute RISC-V trampoline instructions.
 */
_Alignas(PAGE_SIZE) char trampoline_start[PAGE_SIZE];
