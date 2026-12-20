#ifndef LITHEOS_MM_H
#define LITHEOS_MM_H

#include <stddef.h>
#include <stdint.h>

#define PAGE_SIZE 4096UL

/*
 * Early allocator for the fixed QEMU 128 MiB configuration.
 * Call once before allocating pages, with supervisor interrupts disabled.
 */
void page_init(uint64_t dtb_addr);

/* Returns one zero-filled page, or NULL when exhausted. */
void *page_alloc(void);

/* Only accepts an allocated page still owned by the caller. */
void page_free(void *page);

/* Internal diagnostics; not the meminfo user ABI. */
uint64_t page_free_count(void);


/* Project permissions; these are not hardware PTE bits. */
#define U_READ  1U
#define U_WRITE 2U
#define U_EXEC  4U

struct aspace;
struct trapframe;

/* Borrowed pointer for a live address space, valid until as_destroy().
 * NULL input returns NULL. Other inputs must be valid live objects.
 */
struct trapframe *as_trapframe(struct aspace *as);
struct meminfo_v1;

/* Contract declarations; implementation delivered incrementally. */
int as_create(struct aspace **out);
int as_clone(struct aspace *src, struct aspace **out);
void as_destroy(struct aspace *as);
int as_map_zero(struct aspace *as, uint64_t va,
                size_t len, uint32_t perm);
int as_unmap(struct aspace *as, uint64_t va, size_t len);
/* Call once after ELF mappings, before heap use. */
int as_heap_init(struct aspace *as, uint64_t elf_end);
int as_resize_heap(struct aspace *as, int64_t delta,
                   uint64_t *old_brk);
uint64_t as_satp(const struct aspace *as);
/* Bytes mapped by 4 KiB user leaves: image, heap, user stack.
 * Excludes page tables, supervisor trapframe/trampoline and kernel stack.
 * NULL returns 0. Caller keeps as alive and mappings stable throughout:
 * single hart, IRQs disabled without sleeping, or exclusively owned inactive
 * space. No allocation, I/O, scheduling, lifetime pinning or locking inside.
 * Count is page-rounded mapped bytes, not brk, global allocation or PSS. */
uint64_t as_user_bytes(const struct aspace *as);

void mem_stats(struct meminfo_v1 *out);

/* Translate a contiguous supervisor RAM buffer for DMA. */
int kernel_dma_address(const void *buffer, uint64_t length,
                       uint64_t *physical);

#endif
