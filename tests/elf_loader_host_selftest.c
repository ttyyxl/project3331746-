#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <kernel/elf.h>
#include <kernel/mm.h>
#include <uapi/errno.h>

#include "../mm/aspace_internal.h"

struct fake_page {
    uint64_t va;
    uint8_t *bytes;
    uint32_t perm;
};

struct fake_root {
    struct fake_page pages[32];
    size_t count;
};

void *page_alloc(void)
{
    return calloc(1, PAGE_SIZE);
}

void page_free(void *page)
{
    free(page);
}

int as_create(struct aspace **out)
{
    if (out == NULL)
        return -EINVAL;
    *out = calloc(1, sizeof(**out));
    if (*out == NULL)
        return -ENOMEM;
    (*out)->root = (pagetable_t)calloc(1, sizeof(struct fake_root));
    (*out)->trapframe = calloc(1, sizeof(struct trapframe));
    if ((*out)->root == NULL || (*out)->trapframe == NULL) {
        free((*out)->root);
        free((*out)->trapframe);
        free(*out);
        *out = NULL;
        return -ENOMEM;
    }
    return 0;
}

int as_map_zero(struct aspace *as, uint64_t va, size_t len, uint32_t perm)
{
    if (as == NULL || len == 0 || (va & (PAGE_SIZE - 1)) != 0 ||
        (len & (PAGE_SIZE - 1)) != 0)
        return -EINVAL;

    struct fake_root *root = (struct fake_root *)as->root;
    for (uint64_t address = va; address < va + len; address += PAGE_SIZE) {
        for (size_t i = 0; i < root->count; ++i)
            if (root->pages[i].va == address)
                return -EEXIST;
        if (root->count == sizeof(root->pages) / sizeof(root->pages[0]))
            return -ENOMEM;
        uint8_t *page = calloc(1, PAGE_SIZE);
        if (page == NULL)
            return -ENOMEM;
        root->pages[root->count++] =
            (struct fake_page){address, page, perm};
    }
    return 0;
}

int pt_lookup(pagetable_t table, uint64_t va,
              uint64_t *pa, uint64_t *permissions)
{
    if (table == NULL || pa == NULL || permissions == NULL)
        return -EINVAL;
    struct fake_root *root = (struct fake_root *)table;
    uint64_t page_va = va & ~(PAGE_SIZE - 1);
    for (size_t i = 0; i < root->count; ++i) {
        if (root->pages[i].va != page_va)
            continue;
        uint64_t flags = PT_U;
        if (root->pages[i].perm & U_READ)
            flags |= PT_R;
        if (root->pages[i].perm & U_WRITE)
            flags |= PT_W;
        if (root->pages[i].perm & U_EXEC)
            flags |= PT_X;
        *pa = (uintptr_t)root->pages[i].bytes + (va & (PAGE_SIZE - 1));
        *permissions = flags;
        return 0;
    }
    return -ENOENT;
}

int as_heap_init(struct aspace *as, uint64_t elf_end)
{
    if (as == NULL || elf_end == 0)
        return -EINVAL;
    as->heap_start = (elf_end + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
    as->brk = as->heap_start;
    return 0;
}

struct trapframe *as_trapframe(struct aspace *as)
{
    return as != NULL ? as->trapframe : NULL;
}

void as_destroy(struct aspace *as)
{
    if (as == NULL)
        return;
    struct fake_root *root = (struct fake_root *)as->root;
    if (root != NULL) {
        for (size_t i = 0; i < root->count; ++i)
            free(root->pages[i].bytes);
        free(root);
    }
    free(as->trapframe);
    free(as);
}

static void put16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static void put32(uint8_t *p, uint32_t value)
{
    put16(p, (uint16_t)value);
    put16(p + 2, (uint16_t)(value >> 16));
}

static void put64(uint8_t *p, uint64_t value)
{
    put32(p, (uint32_t)value);
    put32(p + 4, (uint32_t)(value >> 32));
}

static uint8_t *make_elf(size_t *length)
{
    *length = 0x2004;
    uint8_t *image = calloc(1, *length);
    assert(image != NULL);

    image[0] = 0x7f;
    image[1] = 'E';
    image[2] = 'L';
    image[3] = 'F';
    image[4] = 2;
    image[5] = 1;
    image[6] = 1;
    put16(image + 16, 2);
    put16(image + 18, 243);
    put32(image + 20, 1);
    put64(image + 24, 0x1000);
    put64(image + 32, 64);
    put32(image + 48, 0);
    put16(image + 52, 64);
    put16(image + 54, 56);
    put16(image + 56, 2);

    /* RX text segment: one page, with four initialized bytes. */
    uint8_t *text = image + 64;
    put32(text, 1);
    put32(text + 4, 5);
    put64(text + 8, 0x1000);
    put64(text + 16, 0x1000);
    put64(text + 32, 4);
    put64(text + 40, 0x1000);
    put64(text + 48, 0x1000);

    /* RW data/BSS segment on a separate page. */
    uint8_t *data = image + 120;
    put32(data, 1);
    put32(data + 4, 6);
    put64(data + 8, 0x2000);
    put64(data + 16, 0x3000);
    put64(data + 32, 4);
    put64(data + 40, 0x1000);
    put64(data + 48, 0x1000);

    image[0x1000] = 0x13;
    image[0x1001] = 0x00;
    image[0x1002] = 0x00;
    image[0x1003] = 0x00;
    image[0x2000] = 0x11;
    image[0x2001] = 0x22;
    image[0x2002] = 0x33;
    image[0x2003] = 0x44;
    return image;
}

static struct fake_page *find_page(struct aspace *as, uint64_t va)
{
    struct fake_root *root = (struct fake_root *)as->root;
    uint64_t page_va = va & ~(PAGE_SIZE - 1);
    for (size_t i = 0; i < root->count; ++i)
        if (root->pages[i].va == page_va)
            return &root->pages[i];
    return NULL;
}

static void test_valid_image(void)
{
    size_t length;
    uint8_t *image = make_elf(&length);
    struct aspace *as = NULL;
    assert(as_load_elf(image, length, &as) == 0);
    assert(as != NULL);

    struct trapframe *tf = as_trapframe(as);
    assert(tf != NULL);
    assert(tf->epc == 0x1000);
    assert(tf->sp == 0x40000000UL - 16);
    assert((tf->sp & 15U) == 0);
    assert(tf->a0 == 0);
    assert(tf->a1 == tf->sp + sizeof(uint64_t));

    struct fake_page *text = find_page(as, 0x1000);
    struct fake_page *data = find_page(as, 0x3000);
    struct fake_page *stack = find_page(as, tf->a1);
    assert(text != NULL && data != NULL && stack != NULL);
    assert(text->perm == (U_READ | U_EXEC));
    assert(data->perm == (U_READ | U_WRITE));
    assert(stack->perm == (U_READ | U_WRITE));
    assert(memcmp(text->bytes, image + 0x1000, 4) == 0);
    assert(text->bytes[4] == 0);
    assert(memcmp(data->bytes, image + 0x2000, 4) == 0);
    assert(data->bytes[4] == 0);

    size_t stack_offset = (size_t)(tf->a1 & (PAGE_SIZE - 1));
    uint64_t argv_null = 1;
    memcpy(&argv_null, stack->bytes + stack_offset, sizeof(argv_null));
    assert(argv_null == 0);
    assert(as->heap_start == 0x4000);
    assert(as->brk == 0x4000);

    as_destroy(as);
    free(image);
}

static void test_reject_wx(void)
{
    size_t length;
    uint8_t *image = make_elf(&length);
    put32(image + 64 + 4, 7);
    struct aspace *as = (struct aspace *)(uintptr_t)1;
    assert(as_load_elf(image, length, &as) == -ENOEXEC);
    assert(as == NULL);
    free(image);
}

static void test_reject_page_overlap(void)
{
    size_t length;
    uint8_t *image = make_elf(&length);
    put64(image + 120 + 16, 0x1800);
    put64(image + 120 + 48, 1);
    struct aspace *as = (struct aspace *)(uintptr_t)1;
    assert(as_load_elf(image, length, &as) == -ENOEXEC);
    assert(as == NULL);
    free(image);
}

static void test_reject_misaligned_entry(void)
{
    size_t length;
    uint8_t *image = make_elf(&length);
    put64(image + 24, 0x1002);
    struct aspace *as = (struct aspace *)(uintptr_t)1;
    assert(as_load_elf(image, length, &as) == -ENOEXEC);
    assert(as == NULL);
    free(image);
}

static void test_reject_truncated_program_headers(void)
{
    size_t length;
    uint8_t *image = make_elf(&length);
    struct aspace *as = (struct aspace *)(uintptr_t)1;
    assert(as_load_elf(image, 100, &as) == -ENOEXEC);
    assert(as == NULL);
    free(image);
}


static void test_empty_load_segment(void)
{
    size_t length;
    uint8_t *image = make_elf(&length);
    uint8_t *empty = image + 64 + 2 * 56;
    put16(image + 56, 3);
    put32(empty, 1);                 /* PT_LOAD */
    put32(empty + 4, 0);             /* no permissions needed */
    put64(empty + 8, length);        /* valid empty file region */
    put64(empty + 16, UINT64_MAX);   /* no mapped virtual bytes */
    put64(empty + 32, 0);
    put64(empty + 40, 0);
    put64(empty + 48, 0);

    struct aspace *as = NULL;
    assert(as_load_elf(image, length, &as) == 0);
    assert(as != NULL);
    as_destroy(as);

    put64(empty + 8, length + 1);
    as = (struct aspace *)(uintptr_t)1;
    assert(as_load_elf(image, length, &as) == -ENOEXEC);
    assert(as == NULL);
    free(image);
}

int main(void)
{
    test_empty_load_segment();
    test_valid_image();
    test_reject_wx();
    test_reject_page_overlap();
    test_reject_misaligned_entry();
    test_reject_truncated_program_headers();
    puts("ELF loader host selftest: PASS");
    return 0;
}
