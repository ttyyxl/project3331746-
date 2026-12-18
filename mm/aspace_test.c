#include <kernel/uaccess.h>
#include <stddef.h>
#include <stdint.h>
#include <uapi/errno.h>
#include <kernel/panic.h>
#include <kernel/uart.h>
#include "aspace_internal.h"

static void require(int condition, const char *message)
{
    if (!condition)
        panic(message);
}

extern char trampoline_start[];

static void check_trapframe(struct aspace *as)
{
    require(as_trapframe(NULL) == NULL,
            "NULL aspace trapframe accessor failed");
    require(as_trapframe(as) == as->trapframe,
            "aspace trapframe accessor mismatch");

    uint64_t pa = 0;
    uint64_t permissions = 0;

    require(pt_lookup(as->root, AS_TRAPFRAME,
                      &pa, &permissions) == 0,
            "trapframe mapping missing");
    require(pa == (uintptr_t)as->trapframe,
            "trapframe physical address mismatch");
    require(permissions == (PT_R | PT_W),
            "trapframe must be supervisor read/write");

    const uint8_t *bytes = (const uint8_t *)as->trapframe;
    for (size_t i = 0; i < PAGE_SIZE; ++i)
        require(bytes[i] == 0, "trapframe page not zero");

    require(pt_lookup(as->root, AS_TRAMPOLINE,
                      &pa, &permissions) == 0 &&
            pa == (uintptr_t)trampoline_start &&
            permissions == (PT_R | PT_X),
            "shared trampoline mapping invalid");

    require((as_satp(as) >> 60) == 8,
            "satp mode is not Sv39");
    require((as_satp(as) & ((1UL << 44) - 1)) ==
            ((uintptr_t)as->root >> 12),
            "satp root PPN mismatch");
}


static void mapping_selftest(void)
{
    uint64_t before = page_free_count();
    struct aspace *as = NULL;
    require(as_create(&as) == 0, "mapping test create failed");

    uint64_t empty = page_free_count();
    uint64_t pa, flags;

    /* Cross a 2 MiB boundary, requiring two level-zero tables. */
    require(as_map_zero(as, 0x1ff000, 2 * PAGE_SIZE,
                        U_READ | U_WRITE) == 0,
            "cross-boundary mapping failed");

    uint64_t first_pa;
    require(pt_lookup(as->root, 0x1ff000, &first_pa, &flags) == 0,
            "first user mapping missing");
    require(flags == (PT_R | PT_W | PT_U),
            "user mapping permissions wrong");

    require(pt_lookup(as->root, 0x200000, &pa, &flags) == 0 &&
            pa != first_pa, "user pages must be distinct");

    const uint8_t *bytes = (const uint8_t *)(uintptr_t)first_pa;
    for (size_t i = 0; i < PAGE_SIZE; ++i)
        require(bytes[i] == 0, "user page not zero");

    uint64_t mapped = page_free_count();

    /*
     * First page is absent but second overlaps: the complete request
     * must fail before allocating or changing the first page.
     */
    require(as_map_zero(as, 0x1fe000, 2 * PAGE_SIZE,
                        U_READ) == -EEXIST,
            "overlapping range accepted");
    require(pt_lookup(as->root, 0x1fe000, &pa, &flags) == -ENOENT,
            "overlap failure partially mapped range");
    require(page_free_count() == mapped,
            "overlap failure leaked pages");

    /* Third page is absent: neither existing page may be removed. */
    require(as_unmap(as, 0x1ff000, 3 * PAGE_SIZE) == -ENOENT,
            "unmap range with hole accepted");
    require(pt_lookup(as->root, 0x1ff000, &pa, &flags) == 0 &&
            pa == first_pa, "failed unmap removed first page");
    require(pt_lookup(as->root, 0x200000, &pa, &flags) == 0,
            "failed unmap removed second page");
    require(page_free_count() == mapped,
            "failed unmap changed page count");

    require(as_map_zero(as, 0, PAGE_SIZE, U_READ) == -EINVAL,
            "address zero accepted");
    require(as_map_zero(as, 0x300001, PAGE_SIZE, U_READ) == -EINVAL,
            "unaligned range accepted");
    require(as_map_zero(as, AS_USER_END - PAGE_SIZE,
                        2 * PAGE_SIZE, U_READ) == -EINVAL,
            "user range overflow accepted");
    require(as_map_zero(as, 0x300000, PAGE_SIZE,
                        U_READ | U_WRITE | U_EXEC) == -EINVAL,
            "writable executable mapping accepted");
    require(page_free_count() == mapped,
            "invalid mapping changed page count");

    require(as_unmap(as, 0x1ff000, 2 * PAGE_SIZE) == 0,
            "valid user unmap failed");
    require(page_free_count() == empty,
            "unmap did not reclaim data and empty tables");

    /* Destroy must also reclaim user mappings left by the caller. */
    require(as_map_zero(as, 0x1000, PAGE_SIZE, U_READ) == 0,
            "read-only mapping failed");
    require(as_map_zero(as, 0x400000, PAGE_SIZE,
                        U_READ | U_EXEC) == 0,
            "executable mapping failed");
    as_destroy(as);

    require(page_free_count() == before,
            "destroy leaked user mappings");
    uart_puts("User mapping selftest: OK\n");
}


#define OOM_MAX_PAGES 32768UL
static void *oom_held[OOM_MAX_PAGES];

static void allocation_failure_selftest(void)
{
    uint64_t before = page_free_count();
    struct aspace *as = NULL;
    require(as_create(&as) == 0, "OOM test create failed");
    uint64_t baseline = page_free_count();

    size_t held_count = 0;
    void *page;
    while ((page = page_alloc()) != NULL) {
        require(held_count < OOM_MAX_PAGES,
                "OOM test storage exhausted");
        oom_held[held_count++] = page;
    }
    require(page_free_count() == 0, "OOM setup failed");

    /*
     * as_create requires five pages in the current implementation.
     * Mapping two pages across 2 MiB also requires five pages:
     * two data pages plus three intermediate table pages.
     * Exercise failure at each available budget from zero through four.
     */
    for (unsigned budget = 0; budget < 5; ++budget) {
        require(page_free_count() == budget,
                "OOM budget mismatch");

        struct aspace *failed = as;
        require(as_create(&failed) == -ENOMEM,
                "low-memory create unexpectedly succeeded");
        require(failed == NULL,
                "failed create did not clear output");
        require(page_free_count() == budget,
                "failed create leaked pages");

        require(as_map_zero(as, 0x1ff000, 2 * PAGE_SIZE,
                            U_READ | U_WRITE) == -ENOMEM,
                "low-memory mapping unexpectedly succeeded");

        uint64_t pa, flags;
        require(pt_lookup(as->root, 0x1ff000,
                          &pa, &flags) == -ENOENT,
                "failed mapping left first page");
        require(pt_lookup(as->root, 0x200000,
                          &pa, &flags) == -ENOENT,
                "failed mapping left second page");
        require(page_free_count() == budget,
                "failed mapping leaked pages");

        require(held_count > 0, "not enough held pages");
        --held_count;
        page_free(oom_held[held_count]);
        oom_held[held_count] = NULL;
    }

    /* The same operations must work again when enough memory is available. */
    struct aspace *second = NULL;
    require(as_create(&second) == 0,
            "create failed after memory restored");
    as_destroy(second);
    require(page_free_count() == 5,
            "recovered create changed page count");

    require(as_map_zero(as, 0x1ff000, 2 * PAGE_SIZE,
                        U_READ | U_WRITE) == 0,
            "mapping failed after memory restored");
    require(as_unmap(as, 0x1ff000, 2 * PAGE_SIZE) == 0,
            "recovered mapping unmap failed");
    require(page_free_count() == 5,
            "recovered mapping leaked pages");

    while (held_count > 0) {
        --held_count;
        page_free(oom_held[held_count]);
        oom_held[held_count] = NULL;
    }

    require(page_free_count() == baseline,
            "OOM test failed to restore held pages");
    as_destroy(as);
    require(page_free_count() == before,
            "OOM test final page count mismatch");

    uart_puts("Address space allocation rollback selftest: OK\n");
}


static void uaccess_selftest(void)
{
    uint64_t before = page_free_count();
    struct aspace *as = NULL;
    require(as_create(&as) == 0, "uaccess create failed");

    require(as_map_zero(as, 0x1000, 2 * PAGE_SIZE,
                        U_READ | U_WRITE) == 0,
            "uaccess mapping failed");
    require(as_map_zero(as, 0x5000, PAGE_SIZE, U_READ) == 0,
            "read-only mapping failed");

    const uint8_t input[] = {11, 22, 33, 44, 55, 66, 77, 88};
    uint8_t output[8];

    /* Four bytes on each side of a page boundary. */
    require(copyout(as, 0x1ffc, input, sizeof(input)) == 0,
            "cross-page copyout failed");
    require(copyin(as, output, 0x1ffc, sizeof(output)) == 0,
            "cross-page copyin failed");
    for (size_t i = 0; i < sizeof(input); ++i)
        require(output[i] == input[i], "cross-page data mismatch");

    require(uaccess_check(as, 0x5000, 1, U_READ) == 0,
            "read-only page not readable");
    require(copyout(as, 0x5000, input, 1) == -EFAULT,
            "copyout accepted read-only page");
    require(uaccess_check(as, 0x1000, 1, U_EXEC) == -EFAULT,
            "non-executable page accepted");
    require(uaccess_check(as, AS_TRAPFRAME, 1, U_READ) == -EFAULT,
            "trapframe accepted as user address");
    require(uaccess_check(as, 0, 1, U_READ) == -EFAULT,
            "null user address accepted");
    require(uaccess_check(as, UINT64_MAX - 1, 8, U_READ) == -EFAULT,
            "overflowing range accepted");

    /* Zero-length copies must not dereference either buffer. */
    require(copyin(as, NULL, UINT64_MAX, 0) == 0,
            "empty copyin failed");
    require(copyout(as, UINT64_MAX, NULL, 0) == 0,
            "empty copyout failed");

    /*
     * 0x3000 is unmapped: invalid second page must prevent any copy.
     */
    const uint8_t sentinel[] = {1, 2, 3, 4};
    require(copyout(as, 0x2ffc, sentinel, sizeof(sentinel)) == 0,
            "sentinel setup failed");

    require(copyout(as, 0x2ffc, input, sizeof(input)) == -EFAULT,
            "copyout accepted unmapped second page");
    require(copyin(as, output, 0x2ffc, sizeof(sentinel)) == 0,
            "sentinel readback failed");
    for (size_t i = 0; i < sizeof(sentinel); ++i)
        require(output[i] == sentinel[i],
                "failed copyout changed first page");

    for (size_t i = 0; i < sizeof(output); ++i)
        output[i] = 0xa5;
    require(copyin(as, output, 0x2ffc, sizeof(output)) == -EFAULT,
            "copyin accepted unmapped second page");
    for (size_t i = 0; i < sizeof(output); ++i)
        require(output[i] == 0xa5,
                "failed copyin partially modified destination");

    const char message[] = "hello";
    char string[8];
    require(copyout(as, 0x1ffe, message, sizeof(message)) == 0,
            "string setup failed");
    require(copyinstr(as, string, 0x1ffe, sizeof(message)) == 0,
            "cross-page string copy failed");
    for (size_t i = 0; i < sizeof(message); ++i)
        require(string[i] == message[i], "string content mismatch");

    require(copyinstr(as, string, 0x1ffe,
                       sizeof(message) - 1) == -ENAMETOOLONG,
            "missing string terminator accepted");
    require(copyinstr(as, string, 0x1ffe, 0) == -ENAMETOOLONG,
            "zero-cap string copy accepted");

    const char no_nul[] = {'a', 'b', 'c', 'd'};
    require(copyout(as, 0x2ffc, no_nul, sizeof(no_nul)) == 0,
            "unterminated string setup failed");
    require(copyinstr(as, string, 0x2ffc, sizeof(string)) == -EFAULT,
            "string accepted unmapped next page");

    as_destroy(as);
    require(page_free_count() == before,
            "uaccess test leaked pages");
    uart_puts("User access and copy selftest: OK\n");
}


static void clone_selftest(void)
{
    uint64_t before = page_free_count();
    struct aspace *src = NULL;
    struct aspace *dst = NULL;

    require(as_create(&src) == 0, "clone source create failed");
    require(as_map_zero(src, 0x1000, PAGE_SIZE,
                        U_READ | U_WRITE) == 0,
            "clone source writable map failed");
    require(as_map_zero(src, 0x400000, PAGE_SIZE,
                        U_READ | U_EXEC) == 0,
            "clone source executable map failed");

    const uint8_t value = 0x5a;
    require(copyout(src, 0x1000, &value, 1) == 0,
            "clone source data setup failed");

    uint64_t source_code, flags;
    require(pt_lookup(src->root, 0x400000,
                      &source_code, &flags) == 0,
            "clone source code lookup failed");
    ((uint8_t *)(uintptr_t)source_code)[0] = 0x73;

    src->trapframe->epc = 0x400000;
    src->trapframe->a0 = 123;
    src->trapframe->kernel_sp = 0x12345678;

    require(as_clone(src, &dst) == 0 && dst != NULL,
            "address space clone failed");
    require(dst->root != src->root &&
            dst->trapframe != src->trapframe,
            "clone shared private resources");
    require(dst->trapframe->epc == 0x400000 &&
            dst->trapframe->a0 == 123,
            "clone lost user registers");
    require(dst->trapframe->kernel_sp == 0,
            "clone copied source kernel state");

    uint64_t source_data, target_data, target_code;
    require(pt_lookup(src->root, 0x1000,
                      &source_data, &flags) == 0,
            "source data lookup failed");
    require(pt_lookup(dst->root, 0x1000,
                      &target_data, &flags) == 0 &&
            source_data != target_data &&
            flags == (PT_R | PT_W | PT_U),
            "clone writable page ownership or permissions wrong");
    require(pt_lookup(dst->root, 0x400000,
                      &target_code, &flags) == 0 &&
            source_code != target_code &&
            flags == (PT_R | PT_X | PT_U),
            "clone executable permissions wrong");

    for (size_t i = 0; i < PAGE_SIZE; ++i) {
        require(((uint8_t *)(uintptr_t)source_data)[i] ==
                ((uint8_t *)(uintptr_t)target_data)[i],
                "clone data content mismatch");
        require(((uint8_t *)(uintptr_t)source_code)[i] ==
                ((uint8_t *)(uintptr_t)target_code)[i],
                "clone code content mismatch");
    }

    const uint8_t changed = 0xa5;
    uint8_t observed = 0;
    require(copyout(dst, 0x1000, &changed, 1) == 0,
            "clone destination write failed");
    require(copyin(src, &observed, 0x1000, 1) == 0 &&
            observed == value,
            "clone write changed source");
    require(copyout(dst, 0x400000, &changed, 1) == -EFAULT,
            "clone executable page became writable");

    as_destroy(src);
    require(copyin(dst, &observed, 0x1000, 1) == 0 &&
            observed == changed,
            "destroying source damaged clone");
    as_destroy(dst);

    require(page_free_count() == before,
            "clone lifecycle leaked pages");
    uart_puts("Address space deep clone selftest: OK\n");
}


static void clone_failure_selftest(void)
{
    uint64_t before = page_free_count();
    struct aspace *src = NULL;
    require(as_create(&src) == 0, "clone OOM source create failed");
    require(as_map_zero(src, 0x1000, PAGE_SIZE,
                        U_READ | U_WRITE) == 0,
            "clone OOM first mapping failed");
    require(as_map_zero(src, 0x400000, PAGE_SIZE, U_READ) == 0,
            "clone OOM second mapping failed");

    const uint8_t value = 0x69;
    require(copyout(src, 0x1000, &value, 1) == 0,
            "clone OOM data setup failed");

    /*
     * Measure this layout's actual clone cost instead of hardcoding it.
     */
    uint64_t baseline = page_free_count();
    struct aspace *probe = NULL;
    require(as_clone(src, &probe) == 0,
            "clone cost probe failed");
    uint64_t cost = baseline - page_free_count();
    require(cost > 0 && cost < OOM_MAX_PAGES,
            "invalid clone page cost");
    as_destroy(probe);
    require(page_free_count() == baseline,
            "clone cost probe leaked pages");

    size_t held_count = 0;
    void *page;
    while ((page = page_alloc()) != NULL) {
        require(held_count < OOM_MAX_PAGES,
                "clone OOM storage exhausted");
        oom_held[held_count++] = page;
    }

    for (uint64_t budget = 0; budget < cost; ++budget) {
        require(page_free_count() == budget,
                "clone OOM budget mismatch");

        struct aspace *failed = src;
        require(as_clone(src, &failed) == -ENOMEM,
                "low-memory clone unexpectedly succeeded");
        require(failed == NULL,
                "failed clone did not clear output");
        require(page_free_count() == budget,
                "failed clone leaked pages");

        uint8_t observed = 0;
        require(copyin(src, &observed, 0x1000, 1) == 0 &&
                observed == value,
                "failed clone damaged source data");

        uint64_t pa, permissions;
        require(pt_lookup(src->root, 0x400000,
                          &pa, &permissions) == 0 &&
                permissions == (PT_R | PT_U),
                "failed clone damaged source permissions");

        require(held_count > 0, "clone OOM held pages exhausted");
        --held_count;
        page_free(oom_held[held_count]);
        oom_held[held_count] = NULL;
    }

    struct aspace *dst = NULL;
    require(as_clone(src, &dst) == 0,
            "clone failed after memory restored");
    as_destroy(dst);
    require(page_free_count() == cost,
            "recovered clone leaked pages");

    while (held_count > 0) {
        --held_count;
        page_free(oom_held[held_count]);
        oom_held[held_count] = NULL;
    }

    require(page_free_count() == baseline,
            "clone OOM held-page recovery failed");
    as_destroy(src);
    require(page_free_count() == before,
            "clone OOM final recovery failed");

    uart_puts("Address space clone rollback selftest: OK\n");
}


static void heap_selftest(void)
{
    uint64_t before = page_free_count();
    struct aspace *as = NULL;
    require(as_create(&as) == 0, "heap create failed");

    uint64_t old = 0xdead;
    require(as_resize_heap(as, 1, &old) == -EINVAL &&
            old == 0xdead, "uninitialized heap accepted");

    /* Simulate an ELF segment ending at an unaligned address. */
    require(as_map_zero(as, 0x1000, PAGE_SIZE,
                        U_READ | U_EXEC) == 0,
            "heap ELF setup failed");
    require(as_heap_init(as, 0x1801) == 0,
            "heap initialization failed");
    require(as->heap_start == 0x2000 && as->brk == 0x2000,
            "heap start rounding failed");
    require(as_heap_init(as, 0x1801) == -EINVAL,
            "heap initialized twice");

    uint64_t empty = page_free_count();
    require(as_resize_heap(as, 0, &old) == 0 && old == 0x2000,
            "zero heap adjustment failed");
    require(page_free_count() == empty,
            "zero heap adjustment allocated memory");

    require(as_resize_heap(as, 1, &old) == 0 &&
            old == 0x2000 && as->brk == 0x2001,
            "one-byte heap growth failed");
    uint64_t one_page = page_free_count();

    uint8_t byte = 0xff;
    require(copyin(as, &byte, 0x2000, 1) == 0 && byte == 0,
            "new heap page not zero");

    byte = 0x5a;
    require(copyout(as, 0x2000, &byte, 1) == 0,
            "heap write failed");

    require(as_resize_heap(as, PAGE_SIZE - 1, &old) == 0 &&
            old == 0x2001 && as->brk == 0x3000,
            "within-page growth failed");
    require(page_free_count() == one_page,
            "within-page growth allocated another page");

    require(as_resize_heap(as, 1, &old) == 0 &&
            old == 0x3000 && as->brk == 0x3001,
            "cross-page heap growth failed");
    require(page_free_count() == one_page - 1,
            "cross-page growth count mismatch");

    struct aspace *child = NULL;
    require(as_clone(as, &child) == 0,
            "heap clone failed");
    require(child->heap_start == as->heap_start &&
            child->brk == as->brk,
            "clone lost heap metadata");
    as_destroy(child);

    require(as_resize_heap(as, -1, &old) == 0 &&
            old == 0x3001 && as->brk == 0x3000,
            "heap page shrink failed");
    require(page_free_count() == one_page,
            "heap shrink did not release page");

    require(as_resize_heap(as, -(int64_t)(PAGE_SIZE - 1), &old) == 0 &&
            as->brk == 0x2001,
            "partial-page shrink failed");
    require(page_free_count() == one_page,
            "partial-page shrink freed retained page");

    old = 0xdead;
    require(as_resize_heap(as, INT64_MIN, &old) == -EINVAL &&
            old == 0xdead && as->brk == 0x2001,
            "invalid negative delta changed heap");
    require(as_resize_heap(as, INT64_MAX, &old) == -ENOMEM &&
            old == 0xdead && as->brk == 0x2001,
            "oversized growth changed heap");

    /*
     * Leave one free page. Growth needs two additional data pages,
     * so it must fail after making partial progress, then roll back.
     */
    uint64_t stable = page_free_count();
    size_t held_count = 0;
    while (page_free_count() > 1) {
        require(held_count < OOM_MAX_PAGES,
                "heap OOM storage exhausted");
        void *page = page_alloc();
        require(page != NULL, "heap OOM setup failed");
        oom_held[held_count++] = page;
    }

    old = 0xdead;
    require(as_resize_heap(as, 2 * PAGE_SIZE, &old) == -ENOMEM,
            "heap OOM growth unexpectedly succeeded");
    require(old == 0xdead && as->brk == 0x2001,
            "failed heap growth changed metadata");
    require(page_free_count() == 1,
            "failed heap growth leaked pages");

    uint64_t pa, flags;
    require(pt_lookup(as->root, 0x3000, &pa, &flags) == -ENOENT &&
            pt_lookup(as->root, 0x4000, &pa, &flags) == -ENOENT,
            "failed heap growth left mappings");
    byte = 0;
    require(copyin(as, &byte, 0x2000, 1) == 0 && byte == 0x5a,
            "failed heap growth damaged retained data");

    while (held_count > 0) {
        --held_count;
        page_free(oom_held[held_count]);
        oom_held[held_count] = NULL;
    }
    require(page_free_count() == stable,
            "heap OOM recovery count mismatch");

    require(as_resize_heap(as, -1, &old) == 0 &&
            as->brk == 0x2000,
            "heap return to start failed");
    require(page_free_count() == empty,
            "empty heap did not restore resources");

    as_destroy(as);
    require(page_free_count() == before,
            "heap test leaked pages");

    /* Test the stack guard boundary without allocating a huge heap. */
    require(as_create(&as) == 0, "heap limit create failed");
    uint64_t limit = AS_USER_END - 5UL * PAGE_SIZE;
    require(as_heap_init(as, limit - PAGE_SIZE) == 0,
            "heap limit setup failed");
    require(as_resize_heap(as, PAGE_SIZE, &old) == 0 &&
            as->brk == limit,
            "heap limit growth failed");
    old = 0xdead;
    require(as_resize_heap(as, 1, &old) == -ENOMEM &&
            old == 0xdead && as->brk == limit,
            "heap entered stack guard");
    as_destroy(as);

    require(page_free_count() == before,
            "heap boundary test leaked pages");
    uart_puts("Heap resize selftest: OK\n");
}


static void check_stats(const struct meminfo_v1 *stats)
{
    require(stats->version == UAPI_VERSION &&
            stats->size == sizeof(*stats),
            "meminfo version or size mismatch");
    require(stats->free_pages <= stats->total_pages &&
            stats->allocated_pages ==
                stats->total_pages - stats->free_pages,
            "meminfo accounting mismatch");
}

static void memory_stats_selftest(void)
{
    struct meminfo_v1 before, during, after;
    mem_stats(&before);
    check_stats(&before);

    void *page = page_alloc();
    require(page != NULL, "stats allocation failed");

    mem_stats(&during);
    check_stats(&during);
    require(during.total_pages == before.total_pages &&
            during.free_pages + 1 == before.free_pages &&
            during.allocated_pages == before.allocated_pages + 1 &&
            during.alloc_failures == before.alloc_failures,
            "allocation statistics mismatch");

    page_free(page);
    mem_stats(&after);
    check_stats(&after);
    require(after.free_pages == before.free_pages &&
            after.allocated_pages == before.allocated_pages,
            "free statistics mismatch");

    size_t held_count = 0;
    while (page_free_count() != 0) {
        require(held_count < OOM_MAX_PAGES,
                "stats test storage exhausted");
        page = page_alloc();
        require(page != NULL, "stats exhaustion setup failed");
        oom_held[held_count++] = page;
    }

    mem_stats(&during);
    check_stats(&during);
    require(during.free_pages == 0 &&
            during.allocated_pages == during.total_pages,
            "exhausted statistics mismatch");

    require(page_alloc() == NULL,
            "stats exhausted allocation succeeded");
    mem_stats(&after);
    require(after.alloc_failures ==
            (during.alloc_failures == UINT64_MAX ?
             UINT64_MAX : during.alloc_failures + 1),
            "allocation failure counter mismatch");

    while (held_count > 0) {
        --held_count;
        page_free(oom_held[held_count]);
        oom_held[held_count] = NULL;
    }

    mem_stats(&after);
    check_stats(&after);
    require(after.total_pages == before.total_pages &&
            after.free_pages == before.free_pages &&
            after.allocated_pages == before.allocated_pages,
            "stats final recovery mismatch");

    uart_puts("Memory statistics selftest: OK\n");
}

static void user_bytes_selftest(void)
{
    uint64_t before = page_free_count(), old;
    struct aspace *a = NULL, *b = NULL;
    require(as_user_bytes(NULL) == 0, "NULL user bytes mismatch");
    require(as_create(&a) == 0, "user bytes create failed");
    require(as_user_bytes(a) == 0, "supervisor pages counted");
    require(as_map_zero(a, 0x1000, PAGE_SIZE, U_READ | U_EXEC) == 0,
            "user bytes text map failed");
    require(as_map_zero(a, AS_USER_END - PAGE_SIZE, PAGE_SIZE,
                        U_READ | U_WRITE) == 0, "user bytes stack map failed");
    require(as_user_bytes(a) == 2 * PAGE_SIZE, "image/stack count wrong");
    require(as_map_zero(a, 0x1000, PAGE_SIZE, U_READ) == -EEXIST &&
            as_user_bytes(a) == 2 * PAGE_SIZE, "failed map changed count");
    require(as_heap_init(a, 0x2000) == 0, "user bytes heap init failed");
    require(as_resize_heap(a, 1, &old) == 0 &&
            as_user_bytes(a) == 3 * PAGE_SIZE, "one byte heap count wrong");
    require(as_resize_heap(a, PAGE_SIZE, &old) == 0 &&
            as_user_bytes(a) == 4 * PAGE_SIZE, "heap boundary count wrong");
    require(as_clone(a, &b) == 0 && as_user_bytes(b) == 4 * PAGE_SIZE,
            "clone count wrong");
    require(as_resize_heap(a, -(int64_t)(PAGE_SIZE + 1), &old) == 0 &&
            as_user_bytes(a) == 2 * PAGE_SIZE &&
            as_user_bytes(b) == 4 * PAGE_SIZE, "shrink/clone isolation wrong");
    require(as_unmap(a, 0x1000, PAGE_SIZE) == 0 &&
            as_user_bytes(a) == PAGE_SIZE, "unmap count wrong");
    uint64_t stable = page_free_count();
    require(as_user_bytes(a) == PAGE_SIZE && page_free_count() == stable,
            "query allocated memory");
    as_destroy(a);
    /* A fresh replacement space must not inherit the old mapping count.
     * Actual proc_exec_commit integration remains B's validation task. */
    require(as_create(&a) == 0 && as_user_bytes(a) == 0,
            "fresh replacement count wrong");
    as_destroy(a);
    as_destroy(b);
    require(page_free_count() == before, "user bytes test leaked pages");
    uart_puts("Per-address-space user bytes selftest: OK\n");
}

void aspace_selftest(void)
{
    uint64_t before = page_free_count();

    require(as_create(NULL) == -EINVAL,
            "as_create NULL output accepted");
    require(page_free_count() == before,
            "invalid create leaked pages");

    struct aspace *a = NULL;
    struct aspace *b = NULL;

    require(as_create(&a) == 0 && a != NULL,
            "first aspace creation failed");
    require(as_create(&b) == 0 && b != NULL,
            "second aspace creation failed");

    require(a != b && a->root != b->root &&
            a->trapframe != b->trapframe,
            "address spaces share private resources");

    check_trapframe(a);
    check_trapframe(b);

    a->trapframe->a0 = 0x1234;
    require(b->trapframe->a0 == 0,
            "trapframe isolation failed");

    as_destroy(a);
    as_destroy(b);
    as_destroy(NULL);

    require(page_free_count() == before,
            "aspace teardown leaked pages");

    for (unsigned i = 0; i < 32; ++i) {
        struct aspace *as = NULL;
        require(as_create(&as) == 0,
                "repeated aspace creation failed");
        as_destroy(as);
    }

    require(page_free_count() == before,
            "repeated aspace teardown leaked pages");

    mapping_selftest();
    allocation_failure_selftest();
    uaccess_selftest();
    clone_selftest();
    clone_failure_selftest();
    heap_selftest();
    memory_stats_selftest();
    user_bytes_selftest();
    uart_puts("Address space lifecycle selftest: OK\n");
}
