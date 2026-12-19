#include <ulib.h>
#include <uapi/errno.h>

static int fail(int n) {
    char msg[] = "P3_FILES_GUEST FAIL 00\n";
    msg[20] = '0' + n / 10; msg[21] = '0' + n % 10;
    write(1, msg, sizeof(msg)-1); return n;
}
static int same_name(const char *a, const char *b) {
    while (*a && *a == *b) ++a, ++b;
    return *a == *b;
}
int main(void)
{
    struct fsstat_v1 stats;
    if (fsstat(&stats) || stats.version != UAPI_VERSION ||
        stats.size != sizeof(stats) || !stats.total_data_blocks)
        return fail(17);
    int dir = open("/bin", O_RDONLY);
    if (dir < 0) return fail(14);
    int twin = dup(dir);
    struct dirent_v1 first, second;
    if (twin < 0 || getdents(dir, &first, 1) != 1 ||
        getdents(twin, &second, 1) != 1 ||
        same_name(first.name, second.name) || close(dir) || close(twin)) return fail(15);
    char *bad[] = {"missing", 0};
    if (exec("/does-not-exist", bad) >= 0) return fail(16);
    int fd = open("/work/guard", O_WRONLY | O_CREATE | O_TRUNC);
    if (fd < 0 || write(fd, "keep", 4) != 4 || close(fd)) return fail(1);
    int held[64], n = 0;
    while (n < 64) {
        int x = open("/work/guard", O_RDONLY);
        if (x < 0) break;
        held[n++] = x;
    }
    if (n == 64 || open("/work/guard", O_WRONLY | O_TRUNC) != -EMFILE)
        return fail(2);
    while (n) close(held[--n]);
    fd = open("/work/guard", O_RDONLY);
    char small[8];
    if (fd < 0 || read(fd, small, 8) != 4 ||
        small[0] != 'k' || small[3] != 'p' || close(fd)) return fail(3);
    int ends[2];
    if (pipe(ends)) return fail(4);
    int child = fork();
    if (child < 0) return fail(5);
    if (!child) {
        close(ends[0]);
        char block[1024];
        for (int i = 0; i < 1024; ++i) block[i] = (char)(i % 127);
        int sent = 0;
        while (sent < 1024) {
            ssize_t r = write(ends[1], block + sent, 1024 - sent);
            if (r <= 0) exit(6);
            sent += r;
        }
        close(ends[1]); exit(0);
    }
    close(ends[1]);
    int got = 0;
    while (got < 1024) {
        char block[128];
        ssize_t r = read(ends[0], block, sizeof block);
        if (r <= 0) return fail(7);
        for (int i = 0; i < r; ++i)
            if (block[i] != (char)((got + i) % 127)) return fail(8);
        got += r;
    }
    char c;
    if (read(ends[0], &c, 1) != 0 || close(ends[0])) return fail(9);
    int status = -1;
    if (wait(&status) != child || status) return fail(10);
    if (pipe(ends) || close(ends[0])) return fail(11);
    if (write(ends[1], "x", 1) != -EPIPE || close(ends[1])) return fail(12);
    if (unlink("/work/guard")) return fail(13);
    write(1, "P3_FILES_GUEST PASS\n", 20);
    return 0;
}
