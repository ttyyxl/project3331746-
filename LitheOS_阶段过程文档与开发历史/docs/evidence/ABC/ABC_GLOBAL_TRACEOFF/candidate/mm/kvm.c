#include <uapi/errno.h>
#include <stdint.h>
#include <kernel/arch.h>
#include <kernel/mm.h>
#include <kernel/panic.h>
#include <kernel/uart.h>
#include "pt.h"

extern char kernel_start[], text_end[], rodata_end[];
extern char kernel_end[];
extern char trampoline_start[];

static pagetable_t kernel_root;

static void identity_map(uintptr_t start, uintptr_t end,
                         uint64_t permissions)
{
    for (uintptr_t address = start; address < end;
         address += PAGE_SIZE) {
        if (pt_map(kernel_root, address, address, permissions) != 0)
            panic("kernel identity mapping failed");
    }
}

static void check_mapping(uintptr_t address, uint64_t expected)
{
    uint64_t physical, permissions;
    if (pt_lookup(kernel_root, address, &physical, &permissions) != 0 ||
        physical != address || permissions != expected)
        panic("kernel mapping check failed");
}


static void tlb_remap_selftest(void)
{
    const uintptr_t alias = 0x40000000UL;
    uint64_t before = page_free_count();

    volatile uint64_t *first = page_alloc();
    volatile uint64_t *second = page_alloc();
    if (first == 0 || second == 0)
        panic("TLB test allocation failed");

    first[0] = 0x1111222233334444UL;
    second[0] = 0xaaaabbbbccccddddUL;

    if (pt_map(kernel_root, alias, (uintptr_t)first,
               PT_R | PT_W) != 0)
        panic("TLB first mapping failed");

    arch_tlb_flush();
    if (*(volatile uint64_t *)alias != first[0])
        panic("TLB first access mismatch");

    /*
     * Single hart, IRQs disabled; no alias access while changing mapping.
     * The underlying data pages remain allocated throughout.
     */
    if (pt_unmap(kernel_root, alias) != 0 ||
        pt_map(kernel_root, alias, (uintptr_t)second,
               PT_R | PT_W) != 0)
        panic("TLB remapping failed");

    arch_tlb_flush();
    if (*(volatile uint64_t *)alias != second[0])
        panic("TLB remapped access mismatch");

    *(volatile uint64_t *)alias = 0x12345678;
    if (second[0] != 0x12345678 ||
        first[0] != 0x1111222233334444UL)
        panic("TLB remapped write mismatch");

    if (pt_unmap(kernel_root, alias) != 0)
        panic("TLB cleanup failed");
    arch_tlb_flush();

    page_free((void *)first);
    page_free((void *)second);
    if (page_free_count() != before)
        panic("TLB test leaked pages");

    uart_puts("TLB remap selftest: OK\n");
}

void kernel_paging_selftest(void)
{
    (void)arch_irq_save();

    uint64_t old_satp, sources;
    __asm__ volatile("csrr %0, satp" : "=r"(old_satp));
    __asm__ volatile("csrr %0, sie" : "=r"(sources));
    if (old_satp != 0 || sources != 0)
        panic("paging test requires bare mode and disabled IRQ sources");

    kernel_root = pt_create();
    if (kernel_root == 0)
        panic("kernel root allocation failed");

    uintptr_t start = (uintptr_t)kernel_start;
    uintptr_t text_limit = (uintptr_t)text_end;
    uintptr_t readonly_limit = (uintptr_t)rodata_end;

    identity_map(start, text_limit, PT_R | PT_X);
    identity_map(text_limit, readonly_limit, PT_R);

    /*
     * Includes BSS, current stack, allocator pages, page tables
     * and the temporarily reserved DTB region.
     * Firmware below kernel_start is not mapped.
     */
    identity_map(readonly_limit, 0x88000000UL, PT_R | PT_W);
    identity_map(0x10000000UL, 0x10001000UL, PT_R | PT_W);
#if defined(TEST_BLOCK_MMIO) || defined(H2_BOOT)
    /* Fixed QEMU virt transport slots; supervisor RW, never executable. */
    identity_map(0x10001000UL, 0x10009000UL, PT_R | PT_W);
    for (uintptr_t address = 0x10001000UL;
         address < 0x10009000UL; address += PAGE_SIZE)
        check_mapping(address, PT_R | PT_W);
#endif


#ifdef TEST_PLIC
    /* Priority, supervisor enable, supervisor threshold/claim pages. */
    identity_map(0x0c000000UL, 0x0c001000UL, PT_R | PT_W);
    identity_map(0x0c002000UL, 0x0c003000UL, PT_R | PT_W);
    identity_map(0x0c201000UL, 0x0c202000UL, PT_R | PT_W);
    check_mapping(0x0c000000UL, PT_R | PT_W);
    check_mapping(0x0c002000UL, PT_R | PT_W);
    check_mapping(0x0c201000UL, PT_R | PT_W);
#endif

/* fw_cfg is also required by the boot gate when block trace is off. */
#if defined(CONFIG_BLOCK_TRACE) || defined(B_A_P4)
    identity_map(0x10100000UL, 0x10101000UL, PT_R | PT_W);
    check_mapping(0x10100000UL, PT_R | PT_W);
#endif

    check_mapping(start, PT_R | PT_X);
    check_mapping(text_limit, PT_R);
    check_mapping((uintptr_t)kernel_end, PT_R | PT_W);
    check_mapping(0x10000000UL, PT_R | PT_W);

    if (pt_map(kernel_root, 0x3ffffff000UL,
               (uintptr_t)trampoline_start, PT_R | PT_X) != 0)
        panic("kernel trampoline mapping failed");

    uint64_t trampoline_pa, trampoline_permissions;
    if (pt_lookup(kernel_root, 0x3ffffff000UL,
                  &trampoline_pa, &trampoline_permissions) != 0 ||
        trampoline_pa != (uintptr_t)trampoline_start ||
        trampoline_permissions != (PT_R | PT_X))
        panic("kernel trampoline mapping invalid");

    uart_puts("Kernel page table layout: OK\n");

    uint64_t satp = (8UL << 60) | ((uintptr_t)kernel_root >> 12);
    __asm__ volatile(
        "sfence.vma zero, zero\n"
        "csrw satp, %0\n"
        "sfence.vma zero, zero"
        : : "r"(satp) : "memory"
    );

    uint64_t actual;
    __asm__ volatile("csrr %0, satp" : "=r"(actual));
    if (actual != satp)
        panic("satp activation failed");

    uart_puts("Sv39 kernel paging enabled: OK\n");
#ifdef TEST_BLOCK_MMIO
    unsigned found = 0;
    for (unsigned slot = 1; slot <= 8; ++slot) {
        uintptr_t base = 0x10000000UL + slot * PAGE_SIZE;
        volatile uint32_t *registers = (volatile uint32_t *)base;
        __asm__ volatile("fence iorw, iorw" : : : "memory");
        uint32_t magic = registers[0];
        uint32_t version = registers[1];
        uint32_t device = registers[2];
        __asm__ volatile("fence iorw, iorw" : : : "memory");
        if (magic != 0x74726976U || version != 2)
            panic("paged virtio transport mismatch");
        if (device == 2)
            ++found;
    }
    if (found != 1)
        panic("paged probe requires exactly one block device");
    uart_puts("Paged virtio MMIO access and permissions: OK\n");
#endif


    uint64_t before = page_free_count();
    volatile uint64_t *page = page_alloc();
    if (page == 0 || page[0] != 0)
        panic("allocation after paging failed");
    uint64_t dma_pa = 0;
    if (kernel_dma_address((const void *)page, PAGE_SIZE, &dma_pa) != 0 ||
        dma_pa != (uintptr_t)page)
        panic("DMA RAM translation failed");
    dma_pa = 0xdead;
    if (kernel_dma_address(kernel_start, 16, &dma_pa) == 0 ||
        dma_pa != 0xdead ||
        kernel_dma_address((const void *)0x10008000UL, 16, &dma_pa) == 0 ||
        dma_pa != 0xdead)
        panic("DMA invalid range accepted");
    uart_puts("Kernel DMA address checks: OK\n");
    page[0] = 0x123456789abcdef0UL;
    if (page[0] != 0x123456789abcdef0UL)
        panic("memory access after paging failed");
    page_free((void *)page);
    if (page_free_count() != before)
        panic("page recovery after paging failed");

    uart_puts("Paged UART and allocator selftest: OK\n");
    tlb_remap_selftest();

#ifdef TEST_TEXT_WRITE
    uart_puts("TEST: writing read-only kernel text\n");
    *(volatile uint32_t *)(uintptr_t)kernel_start = 0;
    panic("TEST FAILED: kernel text write succeeded");
#endif

#ifdef TEST_DATA_EXEC
    /*
     * Store a valid RV64 'ret' instruction in a writable data page.
     * fence.i makes instruction visibility explicit before testing NX.
     */
    volatile uint32_t *code = page_alloc();
    if (code == 0)
        panic("NX test allocation failed");
    code[0] = 0x00008067U;
    __asm__ volatile("fence.i" : : : "memory");

    uart_puts("TEST: executing non-executable data page\n");
    ((void (*)(void))(uintptr_t)code)();
    panic("TEST FAILED: data page execution succeeded");
#endif

}

/* Current kernel table only; caller keeps the mapping stable. */
int kernel_dma_address(const void *buffer, uint64_t length,
                       uint64_t *physical)
{
    if (!buffer || !physical || length == 0 || !kernel_root)
        return -EINVAL;

    uint64_t active;
    __asm__ volatile("csrr %0, satp" : "=r"(active));
    uint64_t expected = (8UL << 60) | ((uintptr_t)kernel_root >> 12);
    if (active != expected)
        return -ENOTSUP;

    uint64_t start = (uintptr_t)buffer;
    if (length - 1 > UINT64_MAX - start)
        return -EINVAL;
    uint64_t last = start + length - 1;
    uint64_t first_pa = 0;
    uint64_t cursor = start;

    for (;;) {
        uint64_t pa, permissions;
        if (pt_lookup(kernel_root, cursor, &pa, &permissions) != 0 ||
            (permissions & (PT_R | PT_W)) != (PT_R | PT_W) ||
            (permissions & PT_U))
            return -EFAULT;

        if (cursor == start)
            first_pa = pa;
        else if (pa != first_pa + (cursor - start))
            return -EINVAL;

        uint64_t chunk = PAGE_SIZE - (cursor & (PAGE_SIZE - 1));
        if (chunk > last - cursor + 1)
            chunk = last - cursor + 1;
        if (pa < (uintptr_t)kernel_end || pa >= 0x87000000UL ||
            chunk > 0x87000000UL - pa)
            return -EINVAL;

        if (chunk == last - cursor + 1)
            break;
        cursor += chunk;
    }

    *physical = first_pa;
    return 0;
}
