#ifndef LITHEOS_TEST_HOST_MM_H
#define LITHEOS_TEST_HOST_MM_H

#include <stddef.h>
#include <stdint.h>
#include <uapi/abi.h>

#define PAGE_SIZE 4096UL

struct aspace;
int as_create(struct aspace **out);
struct trapframe;

void page_init(uint64_t dtb_addr);
void *page_alloc(void);
void page_free(void *page);
uint64_t page_free_count(void);
void mem_stats(struct meminfo_v1 *out);
struct trapframe *as_trapframe(struct aspace *as);
void as_destroy(struct aspace *as);
int as_clone(struct aspace *src, struct aspace **out);
int as_resize_heap(struct aspace *as, int64_t delta, uint64_t *old_brk);

#endif
