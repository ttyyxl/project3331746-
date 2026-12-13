#ifndef LITHEOS_TEST_HOST_UACCESS_H
#define LITHEOS_TEST_HOST_UACCESS_H
#include <kernel/mm.h>
int copyout(struct aspace *as, uint64_t dst, const void *src, size_t len);
#endif
