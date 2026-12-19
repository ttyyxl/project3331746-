/* B/C contract 12.3: an oversized logical write must fail before any data
 * is written, even when the syscall uses multiple 2048-byte transfers. */
#include <ulib.h>
#include <uapi/errno.h>
#define LIMIT 69632
static unsigned char data[LIMIT + 1];
static int fail(const char *s)
{
    write(1, s, 1);
    write(1, " P3_WRITE_LIMIT FAIL\n", 21);
    return 1;
}
static void number(long value)
{
    char buf[24];
    unsigned count = 0;
    unsigned long n;
    if (value < 0) {
        write(1, "-", 1);
        n = 0ul - (unsigned long)value;
    } else n = (unsigned long)value;
    do { buf[count++] = '0' + n % 10; n /= 10; } while (n);
    while (count) write(1, &buf[--count], 1);
}
int main(void)
{
    for (unsigned i = 0; i < sizeof(data); ++i) data[i] = i % 127;
    int fd = open("/work/limit", O_WRONLY | O_CREATE | O_TRUNC);
    if (fd < 0) return fail("1");
    if (write(fd, data, sizeof(data)) != -EFBIG) return fail("2");
    if (write(fd, data, LIMIT - 3000) != LIMIT - 3000) return fail("3");
    /* This must be rejected in full. A 2048-byte first chunk must not
     * advance the shared offset or change the file. */
    ssize_t n = write(fd, data, 3001);
    if (n != -EFBIG) {
        static const char message[] = "offset-dependent EFBIG: expected -EFBIG, got a partial write\n";
        write(1, message, sizeof(message) - 1);
        write(1, "write return=", 13);
        number(n);
        struct stat_v1 st;
        if (!fstat(fd, &st)) {
            write(1, " file size=", 11);
            number((long)st.size);
        }
        write(1, "\n", 1);
        close(fd);
        return fail("4");
    }
    struct stat_v1 st;
    if (fstat(fd, &st) || st.size != LIMIT - 3000) return fail("S");
    /* Exactly one of the two callers can fill the remaining space. */
    int shared = dup(fd);
    if (shared < 0) return fail("D");
    pid_t child = fork();
    if (child < 0) return fail("F");
    n = write(child ? fd : shared, data + LIMIT - 3000, 3000);
    if (!child) exit(n == 3000 ? 0 : n == -EFBIG ? 1 : 2);
    int status = -1;
    if (wait(&status) != child ||
        !((n == 3000 && status == 1) || (n == -EFBIG && status == 0)) ||
        write(shared, data, 1) != -EFBIG || close(shared) || close(fd))
        return fail("5");
    fd = open("/work/limit", O_RDONLY);
    if (fd < 0) return fail("6");
    unsigned pos = 0;
    unsigned char buf[512];
    while (pos < LIMIT) {
        n = read(fd, buf, sizeof(buf));
        if (n <= 0) return fail("7");
        for (int i = 0; i < n; ++i)
            if (buf[i] != (pos + i) % 127) return fail("8");
        pos += n;
    }
    if (read(fd, buf, 1) || close(fd) || unlink("/work/limit")) return fail("9");
    write(1, "P3_WRITE_LIMIT PASS\n", 20);
    return 0;
}
