#include <shell.h>
#include <ulib.h>

/* No synthetic descriptors. The launching environment supplies stdin/out. */
static int failed;
static int get(void)
{
    unsigned char byte;
    ssize_t n = sh_read(0, &byte, 1);
    if (n < 0 || n > 1) {
        failed = 1;
        return SH_INPUT_ERROR;
    }
    return n == 1 ? byte : -1;
}

static int put(const char *s)
{
    size_t n = 0;
    while (s[n])
        ++n;
    while (n) {
        ssize_t written = sh_write(1, s, n);
        if (written <= 0 || (size_t)written > n)
            return -1;
        n -= (size_t)written;
        s += written;
    }
    return 0;
}

int main(void)
{
    struct console io = {get, put, 1};
    int status = sh_loop(&io);
    return failed ? 126 : status;
}
