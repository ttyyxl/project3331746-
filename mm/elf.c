#include <stddef.h>
#include <stdint.h>

#include <kernel/elf.h>
#include <kernel/mm.h>
#include <kernel/proc.h>
#include <uapi/errno.h>

#include "aspace_internal.h"

/* ELF64 little-endian RISC-V constants. */
#define ELF_HEADER_SIZE 64U
#define ELF_PROGRAM_HEADER_SIZE 56U
#define ELF_ET_EXEC 2U
#define ELF_EM_RISCV 243U
#define ELF_PT_LOAD 1U
#define ELF_PT_DYNAMIC 2U
#define ELF_PT_INTERP 3U
#define ELF_PF_X 1U
#define ELF_PF_W 2U
#define ELF_PF_R 4U

#define USER_STACK_PAGES 4UL
#define USER_STACK_BASE (AS_USER_END - USER_STACK_PAGES * PAGE_SIZE)
#define USER_IMAGE_LIMIT (AS_USER_END - 5UL * PAGE_SIZE)

struct load_segment {
    uint64_t offset;
    uint64_t vaddr;
    uint64_t filesz;
    uint64_t memsz;
    uint64_t page_start;
    uint64_t page_end;
    uint32_t flags;
};

static uint16_t read_u16(const uint8_t *p)
{
    return (uint16_t)p[0] | (uint16_t)p[1] << 8;
}

static uint32_t read_u32(const uint8_t *p)
{
    return (uint32_t)read_u16(p) |
           (uint32_t)read_u16(p + 2) << 16;
}

static uint64_t read_u64(const uint8_t *p)
{
    return (uint64_t)read_u32(p) |
           (uint64_t)read_u32(p + 4) << 32;
}

static int file_region_valid(uint64_t offset, uint64_t size, size_t length)
{
    return offset <= (uint64_t)length &&
           size <= (uint64_t)length - offset;
}

static uint64_t page_down(uint64_t value)
{
    return value & ~(PAGE_SIZE - 1UL);
}

static uint64_t page_up(uint64_t value)
{
    return (value + PAGE_SIZE - 1UL) & ~(PAGE_SIZE - 1UL);
}

static int parse_load_segments(const uint8_t *image, size_t length,
                               struct load_segment *segments,
                               unsigned *segment_count,
                               uint64_t *entry_out, uint64_t *image_end_out)
{
    if (length < ELF_HEADER_SIZE)
        return -ENOEXEC;

    if (image[0] != 0x7f || image[1] != 'E' ||
        image[2] != 'L' || image[3] != 'F' ||
        image[4] != 2 || image[5] != 1 || image[6] != 1)
        return -ENOEXEC;

    if (read_u16(image + 16) != ELF_ET_EXEC ||
        read_u16(image + 18) != ELF_EM_RISCV ||
        read_u32(image + 20) != 1 ||
        read_u32(image + 48) != 0 ||
        read_u16(image + 52) != ELF_HEADER_SIZE ||
        read_u16(image + 54) != ELF_PROGRAM_HEADER_SIZE)
        return -ENOEXEC;

    uint64_t entry = read_u64(image + 24);
    uint64_t phoff = read_u64(image + 32);
    unsigned phnum = read_u16(image + 56);
    if ((entry & 3U) != 0 || phnum == 0 || phnum > 64 ||
        !file_region_valid(phoff,
                           (uint64_t)phnum * ELF_PROGRAM_HEADER_SIZE,
                           length))
        return -ENOEXEC;

    unsigned count = 0;
    uint64_t image_end = 0;
    int executable_entry = 0;

    for (unsigned i = 0; i < phnum; ++i) {
        const uint8_t *ph = image + phoff +
                            (uint64_t)i * ELF_PROGRAM_HEADER_SIZE;
        uint32_t type = read_u32(ph);
        uint32_t flags = read_u32(ph + 4);

        if (type == ELF_PT_DYNAMIC || type == ELF_PT_INTERP)
            return -ENOEXEC;
        if (type != ELF_PT_LOAD)
            continue;

        uint64_t offset = read_u64(ph + 8);
        uint64_t vaddr = read_u64(ph + 16);
        uint64_t filesz = read_u64(ph + 32);
        uint64_t memsz = read_u64(ph + 40);
        uint64_t align = read_u64(ph + 48);

        if (filesz > memsz ||
            !file_region_valid(offset, filesz, length))
            return -ENOEXEC;

        /* Preserve main's empty PT_LOAD fix: file bounds still matter. */
        if (memsz == 0)
            continue;

        if (vaddr < AS_USER_MIN || vaddr > USER_IMAGE_LIMIT ||
            memsz > USER_IMAGE_LIMIT - vaddr ||
            flags == 0 || (flags & ~(ELF_PF_R | ELF_PF_W | ELF_PF_X)) != 0 ||
            ((flags & ELF_PF_W) && !(flags & ELF_PF_R)) ||
            ((flags & (ELF_PF_W | ELF_PF_X)) ==
             (ELF_PF_W | ELF_PF_X)))
            return -ENOEXEC;

        if (align > 1 &&
            ((align & (align - 1)) != 0 ||
             vaddr % align != offset % align))
            return -ENOEXEC;

        uint64_t end = vaddr + memsz;
        uint64_t page_start = page_down(vaddr);
        uint64_t page_end = page_up(end);

        /* A single page cannot carry two different ELF segment permissions. */
        for (unsigned j = 0; j < count; ++j) {
            if (page_start < segments[j].page_end &&
                segments[j].page_start < page_end)
                return -ENOEXEC;
        }

        if ((flags & ELF_PF_X) && entry >= vaddr && entry < end)
            executable_entry = 1;

        segments[count++] = (struct load_segment) {
            .offset = offset,
            .vaddr = vaddr,
            .filesz = filesz,
            .memsz = memsz,
            .page_start = page_start,
            .page_end = page_end,
            .flags = flags,
        };

        if (end > image_end)
            image_end = end;
    }

    if (count == 0 || !executable_entry)
        return -ENOEXEC;

    *segment_count = count;
    *entry_out = entry;
    *image_end_out = image_end;
    return 0;
}

static uint32_t user_permissions(uint32_t elf_flags)
{
    uint32_t permissions = 0;
    if (elf_flags & ELF_PF_R)
        permissions |= U_READ;
    if (elf_flags & ELF_PF_W)
        permissions |= U_WRITE;
    if (elf_flags & ELF_PF_X)
        permissions |= U_EXEC;
    return permissions;
}

/*
 * Kernel-side loader copy. It writes through the physical page returned by
 * the page-table walker, so read-only RX text never needs temporary U_WRITE
 * permission and W^X is preserved throughout the load.
 */
static int copy_segment(struct aspace *as, const uint8_t *image,
                        const struct load_segment *segment)
{
    uint64_t copied = 0;

    while (copied < segment->filesz) {
        uint64_t address = segment->vaddr + copied;
        uint64_t page_va = page_down(address);
        uint64_t physical, flags;
        int result = pt_lookup(as->root, page_va, &physical, &flags);
        if (result != 0 || !(flags & PT_U))
            return -ENOEXEC;

        uint64_t page_offset = address - page_va;
        uint64_t chunk = PAGE_SIZE - page_offset;
        if (chunk > segment->filesz - copied)
            chunk = segment->filesz - copied;

        uint8_t *destination =
            (uint8_t *)(uintptr_t)(physical + page_offset);
        const uint8_t *source = image + segment->offset + copied;
        for (uint64_t i = 0; i < chunk; ++i)
            destination[i] = source[i];

        copied += chunk;
    }

    return 0;
}

static int write_initial_argv(struct aspace *as, uint64_t address)
{
    uint64_t physical, flags;
    uint64_t page_va = page_down(address);
    int result = pt_lookup(as->root, page_va, &physical, &flags);
    if (result != 0 || !(flags & PT_U) || !(flags & PT_W))
        return -ENOEXEC;

    uint64_t zero = 0;
    uint64_t offset = address - page_va;
    uint8_t *destination = (uint8_t *)(uintptr_t)(physical + offset);
    const uint8_t *source = (const uint8_t *)&zero;
    for (size_t i = 0; i < sizeof(zero); ++i)
        destination[i] = source[i];
    return 0;
}

int as_load_elf(const void *image, size_t length, struct aspace **out)
{
    if (out == NULL)
        return -EINVAL;
    *out = NULL;
    if (image == NULL)
        return -ENOEXEC;

    /*
     * Keep the bounded program-header snapshot off the 4 KiB process kernel
     * stack; this loader will also be reusable by a future SYS_EXEC path.
     */
    struct load_segment *segments = page_alloc();
    if (segments == NULL)
        return -ENOMEM;

    unsigned segment_count = 0;
    uint64_t entry = 0;
    uint64_t image_end = 0;

    int result = parse_load_segments((const uint8_t *)image, length,
                                     segments, &segment_count,
                                     &entry, &image_end);
    if (result != 0) {
        page_free(segments);
        return result;
    }

    struct aspace *as = NULL;
    result = as_create(&as);
    if (result != 0) {
        page_free(segments);
        return result;
    }

    for (unsigned i = 0; i < segment_count; ++i) {
        result = as_map_zero(as, segments[i].page_start,
                             (size_t)(segments[i].page_end -
                                      segments[i].page_start),
                             user_permissions(segments[i].flags));
        if (result != 0)
            goto fail;

        result = copy_segment(as, (const uint8_t *)image, &segments[i]);
        if (result != 0)
            goto fail;
    }

    result = as_heap_init(as, image_end);
    if (result != 0)
        goto fail;

    result = as_map_zero(as, USER_STACK_BASE,
                         USER_STACK_PAGES * PAGE_SIZE,
                         U_READ | U_WRITE);
    if (result != 0)
        goto fail;

    struct trapframe *tf = as_trapframe(as);
    if (tf == NULL) {
        result = -ENOEXEC;
        goto fail;
    }

    /* argc=0, argv points at a single NULL pointer on the initial stack. */
    tf->epc = entry;
    tf->sp = AS_USER_END - 16;
    tf->a0 = 0;
    tf->a1 = tf->sp + sizeof(uint64_t);
    result = write_initial_argv(as, tf->a1);
    if (result != 0)
        goto fail;

#if defined(__riscv)
    __asm__ volatile("fence.i" ::: "memory");
#else
    __asm__ volatile("" ::: "memory");
#endif

    page_free(segments);
    *out = as;
    return 0;

fail:
    as_destroy(as);
    page_free(segments);
    return result;
}
