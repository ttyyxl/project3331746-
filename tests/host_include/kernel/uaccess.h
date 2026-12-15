#ifndef LITHEOS_TEST_HOST_UACCESS_H
#define LITHEOS_TEST_HOST_UACCESS_H
#include <kernel/mm.h>
int copyin(struct aspace *as, void *dst, uint64_t src, size_t len);
int copyout(struct aspace *as, uint64_t dst, const void *src, size_t len);
int copyinstr(struct aspace *as, char *dst, uint64_t src, size_t cap);
#endif
