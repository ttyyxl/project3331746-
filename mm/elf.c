#include <kernel/elf.h>
#include <kernel/proc.h>
#include <uapi/errno.h>
#include "aspace_internal.h"
#define STACK_BASE (AS_USER_END - 4UL * PAGE_SIZE)
#define IMAGE_LIMIT (AS_USER_END - 5UL * PAGE_SIZE)
static uint16_t u16(const uint8_t *p)
{ return (uint16_t)p[0] | (uint16_t)p[1] << 8; }
static uint32_t u32(const uint8_t *p)
{ return (uint32_t)u16(p) | (uint32_t)u16(p + 2) << 16; }
static uint64_t u64(const uint8_t *p)
{ return (uint64_t)u32(p) | (uint64_t)u32(p + 4) << 32; }
static int region(uint64_t offset, uint64_t count, size_t length)
{ return offset <= length && count <= length - offset; }
static uint64_t down(uint64_t v) { return v & ~(PAGE_SIZE - 1UL); }
static uint64_t up(uint64_t v) { return (v + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1UL); }
int as_load_elf(const void *image, size_t length, struct aspace **out)
{
    if (!out) return -EINVAL;
    *out = NULL;
    if (!image || length < 64) return -ENOEXEC;
    const uint8_t *b = image;
    if (b[0] != 0x7f || b[1] != 'E' || b[2] != 'L' || b[3] != 'F' ||
        b[4] != 2 || b[5] != 1 || b[6] != 1 || u16(b + 16) != 2 ||
        u16(b + 18) != 243 || u32(b + 20) != 1 || u32(b + 48) != 0 ||
        u16(b + 52) != 64 || u16(b + 54) != 56) return -ENOEXEC;
    uint64_t entry = u64(b + 24), phoff = u64(b + 32);
    unsigned count = u16(b + 56);
    if (!count || count > 64 || !region(phoff, count * 56UL, length))
        return -ENOEXEC;
    uint64_t last = 0;
    int executable_entry = 0;
    for (unsigned i = 0; i < count; ++i) {
        const uint8_t *p = b + phoff + i * 56UL;
        uint32_t kind = u32(p), flags = u32(p + 4);
        if (kind == 2 || kind == 3) return -ENOEXEC;
        if (kind != 1) continue;
        uint64_t offset = u64(p + 8), va = u64(p + 16);
        uint64_t size = u64(p + 32), mem = u64(p + 40), align = u64(p + 48);
        if (size > mem || !region(offset, size, length))
            return -ENOEXEC;
        /*
         * ELF linkers may emit an empty PT_LOAD (p_filesz == p_memsz == 0).
         * It carries no image bytes and maps no memory. Ignore it before
         * validating its virtual address: some linkers use p_vaddr == 0
         * for this empty placeholder segment.
         */
        if (mem == 0) continue;
        if (va < AS_USER_MIN ||
            va > IMAGE_LIMIT || mem > IMAGE_LIMIT - va ||
            !flags || (flags & ~7U) || (flags & 3U) == 3U ||
            ((flags & 2U) && !(flags & 4U)) ||
            (align > 1 && ((align & (align - 1)) || va % align != offset % align)))
            return -ENOEXEC;
        for (unsigned j = 0; j < i; ++j) {
            const uint8_t *q = b + phoff + j * 56UL;
            if (u32(q) != 1 || !u64(q + 40)) continue;
            uint64_t old = u64(q + 16), end = old + u64(q + 40);
            if (down(va) < up(end) && down(old) < up(va + mem)) return -ENOEXEC;
        }
        if ((flags & 1U) && entry >= va && entry - va < mem) executable_entry = 1;
        if (va + mem > last) last = va + mem;
    }
    if (!executable_entry) return -ENOEXEC;
    struct aspace *as = NULL;
    int error = as_create(&as);
    if (error) return error;
    for (unsigned i = 0; i < count; ++i) {
        const uint8_t *p = b + phoff + i * 56UL;
        if (u32(p) != 1 || !u64(p + 40)) continue;
        uint32_t f = u32(p + 4), perm = 0;
        if (f & 4) perm |= U_READ;
        if (f & 2) perm |= U_WRITE;
        if (f & 1) perm |= U_EXEC;
        uint64_t va = u64(p + 16), mem = u64(p + 40), size = u64(p + 32);
        error = as_map_zero(as, down(va), up(va + mem) - down(va), perm);
        if (error) goto fail;
        /* Fill via trusted supervisor aliases, never writable user text. */
        for (uint64_t copied = 0; copied < size;) {
            uint64_t pa, flags, address = va + copied;
            error = pt_lookup(as->root, down(address), &pa, &flags);
            if (error) goto fail;
            uint64_t part = PAGE_SIZE - (address & (PAGE_SIZE - 1));
            if (part > size - copied) part = size - copied;
            uint8_t *dst = (uint8_t *)(uintptr_t)(pa + (address & (PAGE_SIZE - 1)));
            const uint8_t *src = b + u64(p + 8) + copied;
            for (uint64_t j = 0; j < part; ++j) dst[j] = src[j];
            copied += part;
        }
    }
    error = as_heap_init(as, last);
    if (error) goto fail;
    error = as_map_zero(as, STACK_BASE, 4 * PAGE_SIZE, U_READ | U_WRITE);
    if (error) goto fail;
    struct trapframe *tf = as_trapframe(as);
    tf->epc = entry;
    tf->sp = AS_USER_END - 16;
    tf->a0 = 0;
    tf->a1 = tf->sp + 8;
    __asm__ volatile("fence.i" ::: "memory");
    *out = as;
    return 0;
fail:
    as_destroy(as);
    return error;
}
