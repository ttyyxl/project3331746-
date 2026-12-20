#include <uapi/errno.h>
#include <stddef.h>
#include <stdint.h>
#include <kernel/mm.h>
#include <kernel/panic.h>
#include "pt.h"

#define PT_V (1UL << 0)
#define PT_A (1UL << 6)
#define PT_D (1UL << 7)
#define PT_LEAF (PT_R | PT_W | PT_X)
#define PT_PERMS (PT_LEAF | PT_U)
#define PT_LIMIT (1UL << 38)
#define PA_LIMIT (1UL << 56)


static unsigned index_at(uint64_t va, unsigned level)
{
    return (unsigned)((va >> (12 + level * 9)) & 511);
}

static uint64_t encode_pa(uint64_t pa)
{
    return (pa >> 12) << 10;
}

static uint64_t decode_pa(uint64_t pte)
{
    return (pte >> 10) << 12;
}

pagetable_t pt_create(void)
{
    return page_alloc();
}

static uint64_t *find_leaf(pagetable_t root, uint64_t va)
{
    if (root == NULL || va >= PT_LIMIT)
        return NULL;

    pagetable_t table = root;

    for (unsigned level = 2; level > 0; --level) {
        uint64_t entry = table[index_at(va, level)];
        if (!(entry & PT_V))
            return NULL;
        if (entry & PT_LEAF)
            panic("unexpected huge page in pt");
        table = (pagetable_t)(uintptr_t)decode_pa(entry);
    }

    return &table[index_at(va, 0)];
}

int pt_map(pagetable_t root, uint64_t va, uint64_t pa,
           uint64_t permissions)
{
    if (root == NULL || va >= PT_LIMIT || pa >= PA_LIMIT ||
        ((va | pa) & (PAGE_SIZE - 1)) != 0 ||
        (permissions & ~PT_PERMS) != 0 ||
        !(permissions & PT_LEAF) ||
        ((permissions & PT_W) && !(permissions & PT_R)) ||
        ((permissions & PT_W) && (permissions & PT_X)))
        return (-EINVAL);

    /*
     * Track newly allocated intermediate tables so allocation failure
     * leaves the original tree unchanged.
     */
    uint64_t *created_slots[2];
    pagetable_t created_pages[2];
    unsigned created = 0;
    pagetable_t table = root;

    for (unsigned level = 2; level > 0; --level) {
        uint64_t *slot = &table[index_at(va, level)];

        if (*slot & PT_V) {
            if (*slot & PT_LEAF)
                panic("unexpected huge page in pt");
            table = (pagetable_t)(uintptr_t)decode_pa(*slot);
            continue;
        }

        pagetable_t next = pt_create();
        if (next == NULL) {
            while (created > 0) {
                --created;
                *created_slots[created] = 0;
                page_free(created_pages[created]);
            }
            return (-ENOMEM);
        }

        created_slots[created] = slot;
        created_pages[created] = next;
        ++created;

        *slot = encode_pa((uintptr_t)next) | PT_V;
        table = next;
    }

    uint64_t *leaf = &table[index_at(va, 0)];
    if (*leaf & PT_V)
        return (-EEXIST);

    uint64_t flags = permissions | PT_V | PT_A;
    if (permissions & PT_W)
        flags |= PT_D;
    *leaf = encode_pa(pa) | flags;
    return 0;
}

int pt_lookup(pagetable_t root, uint64_t va,
              uint64_t *pa, uint64_t *permissions)
{
    if (root == NULL || va >= PT_LIMIT ||
        pa == NULL || permissions == NULL)
        return (-EINVAL);

    uint64_t *leaf = find_leaf(root, va);
    if (leaf == NULL || !(*leaf & PT_V) || !(*leaf & PT_LEAF))
        return (-ENOENT);

    *pa = decode_pa(*leaf) | (va & (PAGE_SIZE - 1));
    *permissions = *leaf & PT_PERMS;
    return 0;
}

static int table_empty(pagetable_t table)
{
    for (unsigned i = 0; i < 512; ++i) {
        if (table[i] & PT_V)
            return 0;
    }
    return 1;
}

int pt_unmap(pagetable_t root, uint64_t va)
{
    if (root == NULL || va >= PT_LIMIT ||
        (va & (PAGE_SIZE - 1)) != 0)
        return -EINVAL;

    pagetable_t tables[3];
    uint64_t *parents[2];
    tables[0] = root;

    for (unsigned depth = 0; depth < 2; ++depth) {
        uint64_t *slot =
            &tables[depth][index_at(va, 2 - depth)];
        if (!(*slot & PT_V))
            return -ENOENT;
        if (*slot & PT_LEAF)
            panic("unexpected huge page in pt");

        parents[depth] = slot;
        tables[depth + 1] =
            (pagetable_t)(uintptr_t)decode_pa(*slot);
    }

    uint64_t *leaf = &tables[2][index_at(va, 0)];
    if (!(*leaf & PT_V))
        return -ENOENT;
    if (!(*leaf & PT_LEAF))
        panic("invalid level zero page table entry");

    *leaf = 0;

    for (unsigned depth = 2; depth > 0; --depth) {
        if (!table_empty(tables[depth]))
            break;
        *parents[depth - 1] = 0;
        page_free(tables[depth]);
    }

    return 0;
}

static void destroy_table(pagetable_t table, unsigned level)
{
    for (unsigned i = 0; i < 512; ++i) {
        uint64_t entry = table[i];
        if (!(entry & PT_V))
            continue;

        if ((entry & PT_LEAF) || level == 0)
            panic("pt_destroy requires unmapped leaves");

        destroy_table(
            (pagetable_t)(uintptr_t)decode_pa(entry),
            level - 1
        );
    }
    page_free(table);
}

void pt_destroy(pagetable_t root)
{
    if (root != NULL)
        destroy_table(root, 2);
}
