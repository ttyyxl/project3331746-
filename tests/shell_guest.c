#include <shell.h>
#include <ulib.h>
#include <uapi/errno.h>
static const char input[] = "echo 'ok now'\recho abX\177c\r\necho dx\be\n";
static unsigned pos, used;
static char text[1024];
static int get(void)
{
    return input[pos] ? input[pos++] : -1;
}
static int put(const char *s)
{
    while (*s) {
        if (used >= sizeof(text)-1)
            return -1;
        text[used++] = *s++;
    }
    text[used] = 0;
    return 0;
}
static int contains(const char *s)
{
    for (unsigned i = 0; i < used; i++) {
        unsigned j = 0;
        while (s[j] && i+j < used && text[i+j] == s[j])
            ++j;
        if (!s[j])
            return 1;
    }
    return 0;
}
#ifdef B_UART_TEST
static int raw(void)
{
    register long nr __asm__("a7") = 0x7000;
    register long result __asm__("a0");
    __asm__ volatile("ecall" : "=r"(result) : "r"(nr) : "memory");
    return (int)result;
}
#endif

int shell_guest(void)
{
    /* Isolated INIT, after the original heap was restored. Check both
     * cross-page copyout rollback and physical-page conservation. */
    struct meminfo_v1 before, grown, after;
    int64_t base = sbrk(0);
    if (base <= 0 || meminfo(&before) || sbrk(4096) != base)
        return 5;
    volatile unsigned char *edge = (volatile unsigned char *)(uintptr_t)(base+4095);
    if (*edge || meminfo(&grown) || grown.free_pages >= before.free_pages)
        return 6;
    *edge = 0x5a;
    if (meminfo((struct meminfo_v1 *)(uintptr_t)(base+4088)) != -EFAULT ||
        *edge != 0x5a || sbrk(-4096) != base+4096 ||
        meminfo(&after) || after.free_pages != before.free_pages ||
        after.allocated_pages != before.allocated_pages)
        return 7;
#ifdef B_UART_TEST
    struct console tty = {raw, put, 0};
    if (sh_loop(&tty) || used != 18 || !contains("ok\nok\nok\nok\nok\nok\n"))
        return 8;
    used = 0;
#endif
    struct console io = {get, put, 0};
    if (sh_loop(&io) || used != 14)
        return 1;
    for (unsigned i = 0; i < used; ++i)
        if (text[i] != "ok now\nabc\nde\n"[i])
            return 2;
    if (sh_run("help; ps; meminfo; uptime", &io) || !contains("help echo ps meminfo uptime") ||
        !contains("PID NAME USER_BYTES") || !contains("1 init") || !contains("free/total pages ") ||
        sh_run("echo x | wc", &io) != -ENOSYS ||
        sh_run("echo '", &io) != -EINVAL)
        return 3;
    io.spawn = 1;
    if (sh_run("bad", &io) != 127 || sh_run("echo child", &io))
        return 4;
    return 0;
}
