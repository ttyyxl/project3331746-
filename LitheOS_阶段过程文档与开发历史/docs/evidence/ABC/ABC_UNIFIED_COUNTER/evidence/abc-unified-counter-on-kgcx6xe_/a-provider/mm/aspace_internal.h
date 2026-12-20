#ifndef LITHEOS_ASPACE_INTERNAL_H
#define LITHEOS_ASPACE_INTERNAL_H

#include <kernel/mm.h>
#include <kernel/proc.h>
#include "pt.h"

#define AS_USER_MIN  0x1000UL
#define AS_USER_END  0x40000000UL
#define AS_TRAPFRAME 0x3fffffe000UL
#define AS_TRAMPOLINE 0x3ffffff000UL

/* A-private ownership; B holds an opaque struct aspace pointer. */
struct aspace {
    pagetable_t root;
    struct trapframe *trapframe;
    uint64_t heap_start;
    uint64_t brk;
};

_Static_assert(sizeof(struct aspace) <= PAGE_SIZE,
               "aspace must fit in one allocated page");
_Static_assert(sizeof(struct trapframe) <= PAGE_SIZE,
               "trapframe must fit in one allocated page");

#endif
