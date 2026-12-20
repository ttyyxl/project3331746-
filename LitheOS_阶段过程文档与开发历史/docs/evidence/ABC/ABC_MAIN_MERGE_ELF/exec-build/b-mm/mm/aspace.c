#include <stddef.h>
#include <stdint.h>
#include <uapi/errno.h>
#include <kernel/panic.h>
#include "aspace_internal.h"

extern char trampoline_start[];

static int valid_range(uint64_t va, size_t len)
{
    return va >= AS_USER_MIN && va < AS_USER_END &&
           (va & (PAGE_SIZE - 1)) == 0 &&
           (len & (PAGE_SIZE - 1)) == 0 &&
           len <= AS_USER_END - va;
}

static int valid_permissions(uint32_t perm)
{
    return perm != 0 &&
           (perm & ~(U_READ | U_WRITE | U_EXEC)) == 0 &&
           !((perm & U_WRITE) && !(perm & U_READ)) &&
           !((perm & U_WRITE) && (perm & U_EXEC));
}

static uint64_t hardware_permissions(uint32_t perm)
{
    uint64_t flags = PT_U;
    if (perm & U_READ)
        flags |= PT_R;
    if (perm & U_WRITE)
        flags |= PT_W;
    if (perm & U_EXEC)
        flags |= PT_X;
    return flags;
}

int as_create(struct aspace **out)
{
    if (out == NULL)
        return -EINVAL;
    *out = NULL;

    struct aspace *as = page_alloc();
    if (as == NULL)
        return -ENOMEM;

    as->root = pt_create();
    if (as->root == NULL) {
        page_free(as);
        return -ENOMEM;
    }

    as->trapframe = page_alloc();
    if (as->trapframe == NULL) {
        pt_destroy(as->root);
        page_free(as);
        return -ENOMEM;
    }

    int result = pt_map(as->root, AS_TRAPFRAME,
                        (uintptr_t)as->trapframe, PT_R | PT_W);
    if (result != 0) {
        page_free(as->trapframe);
        pt_destroy(as->root);
        page_free(as);
        return result;
    }

    result = pt_map(as->root, AS_TRAMPOLINE,
                    (uintptr_t)trampoline_start, PT_R | PT_X);
    if (result != 0) {
        if (pt_unmap(as->root, AS_TRAPFRAME) != 0)
            panic("create cleanup missing trapframe");
        page_free(as->trapframe);
        pt_destroy(as->root);
        page_free(as);
        return result;
    }

    *out = as;
    return 0;
}

int as_map_zero(struct aspace *as, uint64_t va,
                size_t len, uint32_t perm)
{
    if (as == NULL || !valid_range(va, len) ||
        !valid_permissions(perm))
        return -EINVAL;

    uint64_t end = va + len;
    uint64_t pa, flags;

    /* Validate the entire range before changing anything. */
    for (uint64_t address = va; address < end;
         address += PAGE_SIZE) {
        int result = pt_lookup(as->root, address, &pa, &flags);
        if (result == 0)
            return -EEXIST;
        if (result != -ENOENT)
            return result;
    }

    uint64_t address = va;
    int error = -ENOMEM;

    for (; address < end; address += PAGE_SIZE) {
        void *page = page_alloc();
        if (page == NULL)
            break;

        int result = pt_map(as->root, address, (uintptr_t)page,
                            hardware_permissions(perm));
        if (result != 0) {
            page_free(page);
            error = result;
            break;
        }
    }

    if (address == end)
        return 0;

    /* Roll back only pages added by this operation. */
    for (uint64_t rollback = va; rollback < address;
         rollback += PAGE_SIZE) {
        if (pt_lookup(as->root, rollback, &pa, &flags) != 0)
            panic("mapping rollback missing page");
        if (pt_unmap(as->root, rollback) != 0)
            panic("mapping rollback unmap failed");
        page_free((void *)(uintptr_t)pa);
    }

    return error;
}

int as_unmap(struct aspace *as, uint64_t va, size_t len)
{
    if (as == NULL || !valid_range(va, len))
        return -EINVAL;

    uint64_t end = va + len;
    uint64_t pa, flags;

    for (uint64_t address = va; address < end;
         address += PAGE_SIZE) {
        int result = pt_lookup(as->root, address, &pa, &flags);
        if (result != 0)
            return result;
        if (!(flags & PT_U))
            return -EINVAL;
    }

    for (uint64_t address = va; address < end;
         address += PAGE_SIZE) {
        if (pt_lookup(as->root, address, &pa, &flags) != 0 ||
            pt_unmap(as->root, address) != 0)
            panic("validated unmap failed");
        page_free((void *)(uintptr_t)pa);
    }

    return 0;
}

/* All remaining leaves must be privately owned user data pages. */
static void destroy_user_tree(pagetable_t table, unsigned level,
                              uint64_t base)
{
    for (unsigned i = 0; i < 512; ++i) {
        uint64_t entry = table[i];
        if (!(entry & 1UL))
            continue;

        uint64_t address = base |
            ((uint64_t)i << (12 + 9 * level));
        uint64_t pa = (entry >> 10) << 12;

        if (entry & (PT_R | PT_W | PT_X)) {
            if (level != 0 || !(entry & PT_U) ||
                address < AS_USER_MIN || address >= AS_USER_END)
                panic("unexpected leaf during as_destroy");
            page_free((void *)(uintptr_t)pa);
        } else {
            if (level == 0)
                panic("invalid page table depth");
            destroy_user_tree(
                (pagetable_t)(uintptr_t)pa, level - 1, address);
        }
    }
    page_free(table);
}

void as_destroy(struct aspace *as)
{
    if (as == NULL)
        return;

    /* Shared kernel code: remove mapping, never free its page. */
    if (pt_unmap(as->root, AS_TRAMPOLINE) != 0)
        panic("as_destroy missing trampoline");

    if (pt_unmap(as->root, AS_TRAPFRAME) != 0)
        panic("as_destroy missing trapframe");

    page_free(as->trapframe);
    destroy_user_tree(as->root, 2, 0);
    page_free(as);
}

uint64_t as_satp(const struct aspace *as)
{
    return (8UL << 60) | ((uintptr_t)as->root >> 12);
}

static int clone_user_tree(struct aspace *dst, pagetable_t source,
                           unsigned level, uint64_t base)
{
    for (unsigned i = 0; i < 512; ++i) {
        uint64_t entry = source[i];
        if (!(entry & 1UL))
            continue;

        uint64_t address = base |
            ((uint64_t)i << (12 + 9 * level));
        uint64_t pa = (entry >> 10) << 12;

        if (!(entry & (PT_R | PT_W | PT_X))) {
            if (level == 0)
                panic("invalid source page table depth");
            int result = clone_user_tree(
                dst, (pagetable_t)(uintptr_t)pa,
                level - 1, address);
            if (result != 0)
                return result;
            continue;
        }

        if (level == 0 && address == AS_TRAMPOLINE) {
            if (pa != (uintptr_t)trampoline_start ||
                (entry & (PT_R | PT_W | PT_X | PT_U)) !=
                    (PT_R | PT_X))
                panic("invalid shared trampoline mapping");
            continue;
        }

        /* as_create already provides a private supervisor trapframe. */
        if (level == 0 && address == AS_TRAPFRAME) {
            if ((entry & PT_U) ||
                pa == 0)
                panic("invalid source trapframe mapping");
            continue;
        }

        if (level != 0 || !(entry & PT_U) ||
            address < AS_USER_MIN || address >= AS_USER_END)
            panic("unexpected source mapping during clone");

        uint32_t perm = 0;
        if (entry & PT_R)
            perm |= U_READ;
        if (entry & PT_W)
            perm |= U_WRITE;
        if (entry & PT_X)
            perm |= U_EXEC;

        int result = as_map_zero(dst, address, PAGE_SIZE, perm);
        if (result != 0)
            return result;

        uint64_t target_pa, flags;
        if (pt_lookup(dst->root, address, &target_pa, &flags) != 0)
            panic("clone target mapping missing");

        /*
         * Kernel writes the private physical destination directly.
         * Read-only/executable user permissions remain unchanged.
         */
        uint8_t *target = (uint8_t *)(uintptr_t)target_pa;
        const uint8_t *original = (const uint8_t *)(uintptr_t)pa;
        for (size_t j = 0; j < PAGE_SIZE; ++j)
            target[j] = original[j];
    }

    return 0;
}

int as_clone(struct aspace *src, struct aspace **out)
{
    if (out == NULL)
        return -EINVAL;
    *out = NULL;
    if (src == NULL)
        return -EINVAL;

    struct aspace *dst = NULL;
    int result = as_create(&dst);
    if (result != 0)
        return result;

    result = clone_user_tree(dst, src->root, 2, 0);
    if (result != 0) {
        as_destroy(dst);
        return result;
    }

    dst->heap_start = src->heap_start;
    dst->brk = src->brk;

    /* Copy only epc and user integer registers; kernel_* remain zero. */
    dst->trapframe->epc = src->trapframe->epc;
    size_t offset = offsetof(struct trapframe, ra);
    uint8_t *target = (uint8_t *)dst->trapframe;
    const uint8_t *original = (const uint8_t *)src->trapframe;
    for (size_t i = offset; i < sizeof(struct trapframe); ++i)
        target[i] = original[i];

    *out = dst;
    return 0;
}

#define AS_HEAP_LIMIT (AS_USER_END - 5UL * PAGE_SIZE)

static uint64_t page_round_up(uint64_t value)
{
    return (value + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
}

int as_heap_init(struct aspace *as, uint64_t elf_end)
{
    if (as == NULL || as->heap_start != 0 ||
        elf_end < AS_USER_MIN || elf_end > AS_HEAP_LIMIT)
        return -EINVAL;

    uint64_t start = page_round_up(elf_end);
    if (start > AS_HEAP_LIMIT)
        return -EINVAL;

    /*
     * Heap area must not already contain user mappings.
     * ELF and optional stack mappings must be outside this interval.
     */
    uint64_t pa, flags;
    for (uint64_t va = start; va < AS_HEAP_LIMIT;
         va += PAGE_SIZE) {
        int result = pt_lookup(as->root, va, &pa, &flags);
        if (result == 0)
            return -EEXIST;
        if (result != -ENOENT)
            return result;
    }

    as->heap_start = start;
    as->brk = start;
    return 0;
}

int as_resize_heap(struct aspace *as, int64_t delta,
                   uint64_t *old_brk)
{
    if (as == NULL || old_brk == NULL || as->heap_start == 0)
        return -EINVAL;

    uint64_t old = as->brk;
    uint64_t next;

    if (delta >= 0) {
        uint64_t growth = (uint64_t)delta;
        if (growth > AS_HEAP_LIMIT - old)
            return -ENOMEM;
        next = old + growth;
    } else {
        /* Safe even when delta is INT64_MIN. */
        uint64_t shrink = (uint64_t)(-(delta + 1)) + 1;
        if (shrink > old - as->heap_start)
            return -EINVAL;
        next = old - shrink;
    }

    uint64_t old_end = page_round_up(old);
    uint64_t next_end = page_round_up(next);
    int result = 0;

    if (next_end > old_end) {
        result = as_map_zero(as, old_end, next_end - old_end,
                             U_READ | U_WRITE);
    } else if (next_end < old_end) {
        result = as_unmap(as, next_end, old_end - next_end);
    }

    if (result != 0)
        return result;

    as->brk = next;
    *old_brk = old;
    return 0;
}

struct trapframe *as_trapframe(struct aspace *as)
{
    return as != NULL ? as->trapframe : NULL;
}

/* Walk allocated page-table pages instead of scanning the whole VA range. */
static uint64_t count_user_bytes(pagetable_t table, unsigned level,
                                 uint64_t base)
{
    uint64_t bytes = 0;
    for (unsigned i = 0; i < 512; ++i) {
        uint64_t entry = table[i];
        if (!(entry & 1UL)) continue;
        uint64_t va = base | ((uint64_t)i << (12 + 9 * level));
        if (entry & (PT_R | PT_W | PT_X)) {
            if ((entry & PT_U) && level == 0 &&
                va >= AS_USER_MIN && va < AS_USER_END)
                bytes += PAGE_SIZE;
        } else {
            if (level == 0)
                panic("invalid page table depth during user statistics");
            pagetable_t next =
                (pagetable_t)(uintptr_t)((entry >> 10) << 12);
            bytes += count_user_bytes(next, level - 1, va);
        }
    }
    return bytes;
}

uint64_t as_user_bytes(const struct aspace *as)
{
    return as != NULL ? count_user_bytes(as->root, 2, 0) : 0;
}
