#ifndef LITHEOS_UACCESS_H
#define LITHEOS_UACCESS_H

#include <kernel/mm.h>

/* Declarations only until implementation and tests are delivered. */
int uaccess_check(struct aspace *as, uint64_t uva,
                  size_t len, uint32_t access);

int copyin(struct aspace *as, void *dst,
           uint64_t src, size_t len);

int copyout(struct aspace *as, uint64_t dst,
            const void *src, size_t len);

int copyinstr(struct aspace *as, char *dst,
              uint64_t src, size_t cap);

#endif
