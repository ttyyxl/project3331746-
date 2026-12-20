#include <uapi/abi.h>
#include <stddef.h>
#include <stdint.h>
#include <kernel/arch.h>
#include <kernel/mm.h>
#include <kernel/panic.h>

#define RAM_START       0x80000000UL
#define RAM_END         0x88000000UL
#define EARLY_ALLOC_END 0x87000000UL
#define MAX_PAGES       ((RAM_END - RAM_START) / PAGE_SIZE)

extern char kernel_end[];

struct free_page {
    struct free_page *next;
};

static struct free_page *free_list;
static uint8_t allocated[MAX_PAGES];
static uintptr_t managed_start;
static uint64_t free_pages;
static uint64_t total_pages;
static uint64_t alloc_failures;
static int initialized;

static uintptr_t align_up(uintptr_t value)
{
    return (value + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
}

static void fill_page(void *page, uint8_t value)
{
    uint8_t *bytes = page;
    for (size_t i = 0; i < PAGE_SIZE; ++i)
        bytes[i] = value;
}

void page_init(uint64_t dtb_addr)
{
    uint64_t flags = arch_irq_save();

    if (flags & ARCH_SSTATUS_SIE)
        panic("page_init requires interrupts disabled");
    if (initialized)
        panic("page_init called twice");

    /*
     * Temporary conservative reservation:
     * exclude the entire top 16 MiB, including the observed DTB.
     * Full DTB memory/reservation parsing is not implemented yet.
     */
    if (dtb_addr < EARLY_ALLOC_END || dtb_addr >= RAM_END)
        panic("DTB outside early reserved region");

    managed_start = align_up((uintptr_t)kernel_end);
    if (managed_start < RAM_START ||
        managed_start >= EARLY_ALLOC_END)
        panic("invalid allocator range");

    free_list = NULL;
    free_pages = 0;

    for (uintptr_t address = managed_start;
         address < EARLY_ALLOC_END;
         address += PAGE_SIZE) {
        struct free_page *page = (struct free_page *)address;
        page->next = free_list;
        free_list = page;
        ++free_pages;
    }

    total_pages = free_pages;
    alloc_failures = 0;
    initialized = 1;
    arch_irq_restore(flags);
}

void *page_alloc(void)
{
    uint64_t flags = arch_irq_save();

    if (!initialized)
        panic("page_alloc before page_init");

    struct free_page *page = free_list;
    if (page == NULL) {
        if (alloc_failures != UINT64_MAX)
            ++alloc_failures;
        arch_irq_restore(flags);
        return NULL;
    }

    uintptr_t address = (uintptr_t)page;
    size_t index = (address - RAM_START) / PAGE_SIZE;

    if (allocated[index])
        panic("corrupt free list");

    free_list = page->next;
    allocated[index] = 1;
    --free_pages;

    arch_irq_restore(flags);

    /* The caller owns this page; no longer on the free list. */
    fill_page(page, 0);
    return page;
}

void page_free(void *page)
{
    uint64_t flags = arch_irq_save();
    uintptr_t address = (uintptr_t)page;

    if (!initialized)
        panic("page_free before page_init");

    if (address < managed_start ||
        address >= EARLY_ALLOC_END ||
        (address & (PAGE_SIZE - 1)) != 0)
        panic("invalid page_free address");

    size_t index = (address - RAM_START) / PAGE_SIZE;
    if (!allocated[index])
        panic("double free or unallocated page");

    fill_page(page, 0xa5);
    allocated[index] = 0;

    struct free_page *entry = page;
    entry->next = free_list;
    free_list = entry;
    ++free_pages;

    arch_irq_restore(flags);
}

uint64_t page_free_count(void)
{
    uint64_t flags = arch_irq_save();

    if (!initialized)
        panic("page_free_count before page_init");

    uint64_t count = free_pages;
    arch_irq_restore(flags);
    return count;
}

void mem_stats(struct meminfo_v1 *out)
{
    uint64_t flags = arch_irq_save();

    if (!initialized || out == NULL)
        panic("invalid mem_stats call");

    out->version = UAPI_VERSION;
    out->size = sizeof(*out);
    out->total_pages = total_pages;
    out->free_pages = free_pages;
    out->allocated_pages = total_pages - free_pages;
    out->alloc_failures = alloc_failures;

    arch_irq_restore(flags);
}
