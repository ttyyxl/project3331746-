#ifndef LITHEOS_MM_H
#define LITHEOS_MM_H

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

#endif
