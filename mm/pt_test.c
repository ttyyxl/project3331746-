#include <uapi/errno.h>
#include <stddef.h>
#include <stdint.h>
#include <kernel/mm.h>
#include <kernel/panic.h>
#include <kernel/uart.h>
#include "pt.h"

static void require(int condition, const char *message)
{
    if (!condition)
        panic(message);
}

void pt_selftest(void)
{
    uint64_t before = page_free_count();
    pagetable_t root = pt_create();
    void *data = page_alloc();

    require(root != NULL && data != NULL, "pt test allocation failed");

    /*
     * Exercise different level-0, level-1 and level-2 table entries,
     * including the contract's high trampoline virtual address.
     * Aliases here test page-table mechanics, not user aspace policy.
     */
    const uint64_t addresses[] = {
        0x1000UL,
        0x1ff000UL,
        0x200000UL,
        0x40000000UL,
        0x3ffffff000UL
    };
    const size_t count = sizeof(addresses) / sizeof(addresses[0]);

    uint64_t pa = 0;
    uint64_t perms = 0;
    require(pt_lookup(root, 0x1000, &pa, &perms) == -ENOENT,
            "empty page table lookup failed");

    for (size_t i = 0; i < count; ++i) {
        require(pt_map(root, addresses[i], (uintptr_t)data,
                       PT_R | PT_W | PT_U) == 0,
                "pt mapping failed");

        require(pt_lookup(root, addresses[i] + 37, &pa, &perms) == 0,
                "pt lookup failed");
        require(pa == (uintptr_t)data + 37,
                "pt physical address mismatch");
        require(perms == (PT_R | PT_W | PT_U),
                "pt permissions mismatch");
    }

    require(pt_map(root, addresses[0], (uintptr_t)data, PT_R) == -EEXIST,
            "duplicate mapping not rejected");
    require(pt_lookup(root, addresses[0], &pa, &perms) == 0 &&
            perms == (PT_R | PT_W | PT_U),
            "duplicate mapping changed original");

    uint64_t stable = page_free_count();
    require(pt_map(root, 0x80000000UL, (uintptr_t)data,
                   PT_R | PT_W | PT_X) == -EINVAL,
            "writable executable mapping accepted");
    require(pt_map(root, 0x80000000UL, (uintptr_t)data,
                   PT_W) == -EINVAL,
            "write without read accepted");
    require(pt_map(root, 0x80000001UL, (uintptr_t)data,
                   PT_R) == -EINVAL,
            "unaligned virtual address accepted");
    require(pt_map(root, 0x80000000UL, (uintptr_t)data + 1,
                   PT_R) == -EINVAL,
            "unaligned physical address accepted");
    require(pt_map(root, 1UL << 38, (uintptr_t)data,
                   PT_R) == -EINVAL,
            "out of range virtual address accepted");
    require(page_free_count() == stable,
            "invalid mapping leaked pages");

    for (size_t i = 0; i < count; ++i) {
        require(pt_unmap(root, addresses[i]) == 0,
                "pt unmap failed");
        pa = 0x1234;
        perms = 0x5678;
        require(pt_lookup(root, addresses[i], &pa, &perms) == -ENOENT,
                "unmapped address still found");
        require(pa == 0x1234 && perms == 0x5678,
                "failed lookup modified outputs");
    }

    require(pt_unmap(root, addresses[0]) == -ENOENT,
            "repeated unmap not rejected");

    pt_destroy(root);

    /*
     * Destroy must free table pages, while retaining caller's data page.
     */
    require(page_free_count() == before - 1,
            "page table teardown ownership mismatch");
    ((volatile uint8_t *)data)[0] = 0x5a;
    require(((volatile uint8_t *)data)[0] == 0x5a,
            "data page access failed");

    page_free(data);
    require(page_free_count() == before,
            "page table test leaked pages");

    uart_puts("Sv39 page table selftest: OK\n");
}
