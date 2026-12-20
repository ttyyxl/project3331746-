#ifndef LITHEOS_PT_H
#define LITHEOS_PT_H

#include <stdint.h>

/* A-internal interface. Only 4 KiB pages, low Sv39 addresses. */
typedef uint64_t *pagetable_t;

#define PT_R (1UL << 1)
#define PT_W (1UL << 2)
#define PT_X (1UL << 3)
#define PT_U (1UL << 4)

pagetable_t pt_create(void);

/* Returns 0, -EINVAL, -EEXIST or -ENOMEM. */
int pt_map(pagetable_t root, uint64_t va, uint64_t pa,
           uint64_t permissions);

/* Returns 0 or -ENOENT/-EINVAL; outputs change only on success. */
int pt_lookup(pagetable_t root, uint64_t va,
              uint64_t *pa, uint64_t *permissions);

/* Removes mapping only; caller retains ownership of mapped page. */
int pt_unmap(pagetable_t root, uint64_t va);

/* Frees page-table pages only; requires all leaf mappings removed. */
void pt_destroy(pagetable_t root);

#endif
