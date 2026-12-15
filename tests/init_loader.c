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
static uint64_t expected_pages, ticks;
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
    require(tracked->exit_status == 7 && page_free_count() == expected_pages);
    if (++ticks < 8) return;
    reported = 1;
    uart_puts("Init test: real U-mode BSS exit 7 and page recovery OK\n");
    uart_puts("Init test: eight post-exit idle ticks OK\n");
}
