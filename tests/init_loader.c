#include <kernel/elf.h>
#include <kernel/init.h>
#include <kernel/uaccess.h>
#include <kernel/panic.h>
#include <kernel/uart.h>
#include <uapi/errno.h>
#include "../kernel/proc_internal.h"
#include "../mm/aspace_internal.h"
extern const unsigned char init_elf_start[], init_elf_end[];
static int fail_after = -1;
void *__real_page_alloc(void);
void *__wrap_page_alloc(void)
{
    if (fail_after == 0) { fail_after = -1; return NULL; }
    if (fail_after > 0) --fail_after;
    return __real_page_alloc();
}
static void require(int condition) { if (!condition) panic("init loader selftest"); }
static void put64(uint8_t *p, uint64_t v)
{ for (unsigned i = 0; i < 8; ++i) p[i] = (uint8_t)(v >> (8 * i)); }
static uint64_t get64(const uint8_t *p)
{ uint64_t v = 0; for (unsigned i = 0; i < 8; ++i) v |= (uint64_t)p[i] << (8 * i); return v; }

static uint16_t get16(const uint8_t *p)
{
    return (uint16_t)p[0] | (uint16_t)p[1] << 8;
}

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)get16(p) |
           (uint32_t)get16(p + 2) << 16;
}

static void put32(uint8_t *p, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i)
        p[i] = (uint8_t)(value >> (8 * i));
}
static void empty(void)
{
    size_t ready;
    struct procinfo_v1 info[NPROC];
    require(!proc_ready_count(&ready) && !ready && !proc_current());
    require(proc_snapshot(info, NPROC) == 0);
}
void init_loader_selftest(void)
{
    size_t length = init_elf_end - init_elf_start;
    uint64_t baseline = page_free_count();
    size_t rounded = (length + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
    /* Static scratch avoids consuming allocator pages while checking leaks. */
    static uint8_t copy[65536];
    require(length <= sizeof copy && rounded <= sizeof copy);
    for (unsigned test = 0; test < 9; ++test) {
        for (size_t i = 0; i < length; ++i) copy[i] = init_elf_start[i];
        size_t size = length;
        uint64_t ph = get64(copy + 32);
        require(ph <= length - 56);
        switch (test) {
        case 0: size = 63; break;
        case 1: copy[0] = 0; break;
        case 2: copy[18] = 0; break;
        case 3: put64(copy + 32, UINT64_MAX - 8); break;
        case 4: copy[ph + 4] = 7; break;
        case 5: put64(copy + ph + 32, UINT64_MAX); break;
        case 6: put64(copy + 24, AS_USER_END - 16); break;
        case 7: put64(copy + ph + 16, AS_USER_END - PAGE_SIZE); break;
        case 8: copy[ph] = 3; break;
        }
        struct aspace *as = (struct aspace *)(uintptr_t)1;
        require(as_load_elf(copy, size, &as) == -ENOEXEC && !as);
        require(page_free_count() == baseline);
    }

    /* Segment fixture independent of the linked INIT layout. */
    size_t actual_length = length;
    static uint8_t fixture[0x1004];
    for (unsigned i = 0; i < sizeof fixture; ++i) fixture[i] = 0;
    for (unsigned i = 0; i < 64; ++i) fixture[i] = init_elf_start[i];
    put64(fixture + 24, 0x1000);
    put64(fixture + 32, 64);
    fixture[56] = 2; fixture[57] = 0;
    put32(fixture + 64, 1); put32(fixture + 68, 5);
    put64(fixture + 72, 0x1000); put64(fixture + 80, 0x1000);
    put64(fixture + 96, 4); put64(fixture + 104, 4);
    put64(fixture + 112, 0x1000);
    put32(fixture + 120, 1);
    fixture[0x1000] = 0x13;
    length = sizeof fixture;
    /*
     * Dedicated ELF PT_LOAD regression tests.
     * The actual init ELF contains an empty PT_LOAD at vaddr 0.
     */

    for (size_t i = 0; i < length; ++i)
        copy[i] = fixture[i];

    uint64_t phoff = get64(copy + 32);
    uint16_t phnum = get16(copy + 56);

    require(phoff <= length &&
            phnum <= (length - phoff) / 56);

    uint64_t empty_ph = 0;

    for (uint16_t i = 0; i < phnum; ++i) {
        uint64_t ph = phoff + (uint64_t)i * 56;

        if (get32(copy + ph) == 1 &&
            get64(copy + ph + 32) == 0 &&
            get64(copy + ph + 40) == 0) {
            empty_ph = ph;
            break;
        }
    }

    require(empty_ph != 0);

    uint64_t first_ph = phoff;
    require(get32(copy + first_ph) == 1);

    struct aspace *test_as = NULL;
    uint64_t pa, flags;

    /* Case 1: Real ELF with empty PT_LOAD at vaddr 0. */
    require(as_load_elf(copy, length, &test_as) == 0);
    require(test_as != NULL);

    require(pt_lookup(test_as->root, 0x1000, &pa, &flags) == 0);
    require((flags & (PT_U | PT_R | PT_W | PT_X)) ==
            (PT_U | PT_R | PT_X));

    require(pt_lookup(test_as->root, 0, &pa, &flags) == -ENOENT);

    /* Empty PT_LOAD must not change the original heap boundary. */
    require(test_as->heap_start == 0x2000 &&
            test_as->brk == 0x2000);

    as_destroy(test_as);
    test_as = NULL;

    require(page_free_count() == baseline);

    uart_puts("ELF test: empty PT_LOAD at vaddr 0 accepted PASS\n");

    /* Case 2: Empty segment ignores meaningless flags and alignment. */
    for (size_t i = 0; i < length; ++i)
        copy[i] = fixture[i];

    put32(copy + empty_ph + 4, UINT32_MAX);
    put64(copy + empty_ph + 48, 3);

    require(as_load_elf(copy, length, &test_as) == 0);
    require(test_as != NULL);

    as_destroy(test_as);
    test_as = NULL;

    require(page_free_count() == baseline);

    uart_puts("ELF test: empty PT_LOAD irrelevant fields ignored PASS\n");

    /* Case 3: Empty segment must still validate its file offset. */
    for (size_t i = 0; i < length; ++i)
        copy[i] = fixture[i];

    put64(copy + empty_ph + 8, UINT64_MAX);

    require(as_load_elf(copy, length, &test_as) == -ENOEXEC);
    require(test_as == NULL);
    require(page_free_count() == baseline);

    uart_puts("ELF test: empty PT_LOAD invalid offset rejected PASS\n");

    /* Case 4: filesz > 0 with memsz == 0 must be rejected. */
    for (size_t i = 0; i < length; ++i)
        copy[i] = fixture[i];

    put64(copy + empty_ph + 8, 0);
    put64(copy + empty_ph + 32, 1);
    put64(copy + empty_ph + 40, 0);

    require(as_load_elf(copy, length, &test_as) == -ENOEXEC);
    require(test_as == NULL);
    require(page_free_count() == baseline);

    uart_puts("ELF test: filesz greater than memsz rejected PASS\n");

    /* Case 5: A separate non-empty pure BSS segment must map and zero. */
    for (size_t i = 0; i < length; ++i)
        copy[i] = fixture[i];

    put64(copy + empty_ph + 8, 0);
    put64(copy + empty_ph + 16, 0x2000);
    put64(copy + empty_ph + 32, 0);
    put64(copy + empty_ph + 40, 32);
    put32(copy + empty_ph + 4, 6);
    put64(copy + empty_ph + 48, 0x1000);

    require(as_load_elf(copy, length, &test_as) == 0);
    require(test_as != NULL);

    require(pt_lookup(test_as->root, 0x2000, &pa, &flags) == 0);
    require((flags & (PT_U | PT_R | PT_W | PT_X)) ==
            (PT_U | PT_R | PT_W));

    uint8_t bss[32];

    for (unsigned i = 0; i < sizeof bss; ++i)
        bss[i] = 0xff;

    require(copyin(test_as, bss, 0x2000, sizeof bss) == 0);

    for (unsigned i = 0; i < sizeof bss; ++i)
        require(bss[i] == 0);

    require(test_as->heap_start == 0x3000 &&
            test_as->brk == 0x3000);

    as_destroy(test_as);
    test_as = NULL;

    require(page_free_count() == baseline);

    uart_puts("ELF test: pure BSS mapping and zero initialization PASS\n");

    /* Case 6: No non-empty executable PT_LOAD must be rejected. */
    for (size_t i = 0; i < length; ++i)
        copy[i] = fixture[i];

    put64(copy + first_ph + 32, 0);
    put64(copy + first_ph + 40, 0);

    require(as_load_elf(copy, length, &test_as) == -ENOEXEC);
    require(test_as == NULL);
    require(page_free_count() == baseline);

    uart_puts("ELF test: no executable PT_LOAD rejected PASS\n");

    length = actual_length;
    uart_puts("Init test: malformed ELF rejection OK\n");
    unsigned failures = 0;
    for (int allocation = 0; allocation < 128; ++allocation) {
        struct proc *p = (struct proc *)(uintptr_t)1;
        fail_after = allocation;
        int result = init_spawn_image(init_elf_start, length, &p);
        fail_after = -1;
        if (!result) {
            require(p && proc_trapframe(p)->epc == 0x1000);
            struct aspace *as = proc_aspace(p);
            uint64_t pa, flags;
            require(!pt_lookup(as->root, 0x1000, &pa, &flags));
            require((flags & (PT_U | PT_R | PT_W | PT_X)) == (PT_U | PT_R | PT_X));
            require(!pt_lookup(as->root, AS_USER_END - PAGE_SIZE, &pa, &flags));
            require((flags & (PT_U | PT_R | PT_W | PT_X)) == (PT_U | PT_R | PT_W));
            require(pt_lookup(as->root, AS_USER_END - 5 * PAGE_SIZE, &pa, &flags) == -ENOENT);
            uint64_t words[2] = {1, 1};
            require(!copyin(as, words, proc_trapframe(p)->sp, sizeof words));
            require(!words[0] && !words[1] && !(proc_trapframe(p)->sp & 15));
            require(!proc_unpublish_runnable(p));
#ifdef B_C_FS
            /* Release cwd and any FD references attached during INIT construction. */
            proc_drop_c_resources(p);
#endif
            require(!proc_unbind_aspace(p));
            proc_release_slot(p);
            require(page_free_count() == baseline);
            empty();
            break;
        }
        require(result == -ENOMEM && !p && page_free_count() == baseline);
        empty();
        ++failures;
    }
    require(failures > 8 && failures < 128);
    uart_puts("Init test: allocation rollback and W^X stack guard OK\n");
}
static struct proc *tracked;
static uint64_t expected_pages, ticks, recovery_wait_ticks;
static int reported;
void init_probe_track(struct proc *p)
{
    tracked = p;
    /* Successful load owns exactly the pages missing from the baseline.
     * Capture baseline before construction in init_boot_start instead. */
    extern uint64_t init_probe_baseline;
    expected_pages = init_probe_baseline;
}
uint64_t init_probe_baseline;
void init_probe_idle(void)
{
    if (reported || !tracked || proc_current() || tracked->state != ZOMBIE) return;
    if (tracked->aspace || tracked->kstack || tracked->trapframe) return;
    /* INIT must exit successfully before checking global page recovery. */
    if (tracked->exit_status != 7)
        panic("init loader: exit status mismatch");

    /*
     * BC-03 may still have an orphan child holding its own process pages.
     * Wait for its final reap before asserting the global allocator baseline.
     */
    uint64_t free_pages = page_free_count();
    if (free_pages < expected_pages) {
        if (++recovery_wait_ticks > 1024)
            panic("init loader: page recovery timeout");
        return;
    }

    if (free_pages != expected_pages)
        panic("init loader: page recovery count mismatch");

    if (++ticks < 8) return;
    reported = 1;
    uart_puts("Init test: real U-mode BSS exit 7 and page recovery OK\n");
    uart_puts("Init test: eight post-exit idle ticks OK\n");
}
