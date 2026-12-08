/* HOST TEST STUBS ONLY. Never link these into a RISC-V kernel. */
#include <stdio.h>
#include <stdlib.h>
#include <kernel/mm.h>
#include <kernel/panic.h>
#include <kernel/proc.h>
#include <kernel/uart.h>

#ifdef _MSC_VER
__declspec(align(4096))
#else
_Alignas(4096)
#endif
static unsigned char pool[NPROC + 2][4096];
static bool used[NPROC + 2];
static unsigned locks_held;

_Noreturn void panic(const char *msg)
{
    fprintf(stderr, "PANIC: %s\n", msg);
    exit(90);
}

void uart_puts(const char *msg) { fputs(msg, stdout); }

void spin_init(struct spinlock *lk, const char *name)
{
    lk->locked = 0;
    lk->name = name;
}
void spin_lock(struct spinlock *lk)
{
    if (lk->locked) panic("HOST recursive lock");
    lk->locked = 1;
    locks_held++;
}
void spin_unlock(struct spinlock *lk)
{
    if (!lk->locked || !locks_held) panic("HOST invalid unlock");
    lk->locked = 0;
    locks_held--;
}

void page_init(uint64_t dtb) { (void)dtb; }
void *page_alloc(void)
{
    if (locks_held) panic("HOST allocator called under table lock");
    for (size_t i = 0; i < NPROC + 2; i++) {
        if (used[i]) continue;
        used[i] = true;
        for (size_t b = 0; b < 4096; b++) pool[i][b] = 0;
        return pool[i];
    }
    return NULL;
}
void page_free(void *p)
{
    if (locks_held) panic("HOST free called under table lock");
    for (size_t i = 0; i < NPROC + 2; i++) {
        if (p != pool[i]) continue;
        if (!used[i]) panic("HOST double free");
        used[i] = false;
        return;
    }
    panic("HOST foreign free");
}
uint64_t page_free_count(void)
{
    uint64_t n = 0;
    for (size_t i = 0; i < NPROC + 2; i++) if (!used[i]) n++;
    return n;
}
