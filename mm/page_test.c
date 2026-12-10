#include <stddef.h>
#include <stdint.h>
#include <kernel/mm.h>
#include <kernel/panic.h>
#include <kernel/uart.h>

#define TEST_MAX_PAGES 32768UL

static void *held[TEST_MAX_PAGES];

static void require(int condition, const char *message)
{
    if (!condition)
        panic(message);
}

static void check_zero(const void *page)
{
    const uint8_t *bytes = page;
    for (size_t i = 0; i < PAGE_SIZE; ++i)
        require(bytes[i] == 0, "allocated page not zero");
}

void page_selftest(void)
{
    uint64_t before = page_free_count();
    require(before >= 2 && before <= TEST_MAX_PAGES,
            "invalid initial free page count");

    void *a = page_alloc();
    void *b = page_alloc();
    require(a != NULL && b != NULL && a != b,
            "page allocation uniqueness failed");
    require(((uintptr_t)a & (PAGE_SIZE - 1)) == 0 &&
            ((uintptr_t)b & (PAGE_SIZE - 1)) == 0,
            "page alignment failed");

    check_zero(a);
    check_zero(b);
    require(page_free_count() == before - 2,
            "allocation count mismatch");

    for (size_t i = 0; i < PAGE_SIZE; ++i)
        ((uint8_t *)a)[i] = 0x5a;

    page_free(a);
    a = page_alloc();
    require(a != NULL && a != b, "page reuse failed");
    check_zero(a);

    page_free(a);
    page_free(b);
    require(page_free_count() == before,
            "basic page recovery failed");

    size_t count = 0;
    void *page;
    while ((page = page_alloc()) != NULL) {
        require(count < TEST_MAX_PAGES,
                "too many allocated pages");
        held[count++] = page;
    }

    require(count == before, "exhaustion count mismatch");
    require(page_free_count() == 0, "free count not zero");
    require(page_alloc() == NULL, "exhaustion must return NULL");

    for (size_t i = 0; i < count; ++i) {
        page_free(held[i]);
        held[i] = NULL;
    }

    require(page_free_count() == before,
            "full page recovery failed");

    uart_puts("Page allocator selftest: OK\n");
}
