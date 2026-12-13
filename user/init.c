#include <stdint.h>

_Static_assert(sizeof(void *) == 8, "init requires RV64 pointers");
_Static_assert(sizeof(long) == 8, "init requires LP64");

/* A tiny first ELF: exercise zeroed BSS and return a known status (7).
 * Compilation does not establish U-mode execution; the loader/trap path
 * and real kernel exit implementation are still prerequisites. */
static volatile uint64_t marker;

int main(void)
{
    if (marker != 0)
        return 1;

    marker = UINT64_C(0x4c495448);
    return marker == UINT64_C(0x4c495448) ? 7 : 2;
}
