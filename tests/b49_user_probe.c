/* User-mode checks for B descriptor, IPC and filesystem failure paths. */
#include <ulib.h>
#include <uapi/errno.h>

static unsigned char data[69632];
static char small[8];

static int fail(unsigned line)
{
    char msg[32];
    const char *prefix = "B49_USER_FAIL ";
    unsigned n = 0;
    while (prefix[n]) { msg[n] = prefix[n]; ++n; }
    char digits[12];
    unsigned k = 0;
    do { digits[k++] = '0' + line % 10; line /= 10; } while (line);
    while (k) msg[n++] = digits[--k];
    msg[n++] = '\n';
    write(1, msg, n);
    return 1;
}
#define CHECK(x) do { if (!(x)) return fail(__LINE__); } while (0)

int main(int argc, char **argv)
{
    (void)argv;
    if (argc == 2) {
        int saved = open("/case/large", O_RDONLY);
        CHECK(saved >= 0 && read(saved, data, sizeof(data)) == (ssize_t)sizeof(data));
        for (unsigned i = 0; i < sizeof(data); ++i)
            CHECK(data[i] == (unsigned char)(i * 17 + 3));
        CHECK(read(saved, small, 1) == 0 && close(saved) == 0);
        CHECK(write(1, "B49_REBOOT_PASS\n", 16) == 16);
        return 0;
    }
    CHECK(mkdir("/case") == 0);
    CHECK(chdir("/case") == 0);
    int fd = open("file", O_CREATE | O_RDWR);
    CHECK(fd >= 0);
    CHECK(write(fd, "abcdef", 6) == 6);
    CHECK(close(fd) == 0);
    fd = open("file", O_RDWR);
    CHECK(fd >= 0);
    int64_t heap = sbrk(4096);
    CHECK(heap > 0);
    char *edge = (char *)(uintptr_t)(heap + 4095);
    *edge = 'z';
    CHECK(read(fd, edge, 2) == -EFAULT && *edge == 'z');
    CHECK(write(fd, edge, 2) == -EFAULT);
    CHECK(sbrk(-4096) == heap + 4096);
    int copy = dup(fd);
    CHECK(copy >= 0);
    CHECK(read(fd, small, 2) == 2 && small[0] == 'a' && small[1] == 'b');
    CHECK(read(copy, small, 2) == 2 && small[0] == 'c' && small[1] == 'd');
    int reader = fork();
    CHECK(reader >= 0);
    if (!reader) exit(read(copy, small, 1) == 1 && small[0] == 'e' ? 0 : 1);
    int rc = -1;
    CHECK(wait(&rc) == reader && rc == 0);
    CHECK(read(fd, small, 1) == 1 && small[0] == 'f');
    int independent = open("file", O_RDONLY);
    CHECK(independent >= 0 && read(independent, small, 1) == 1 && small[0] == 'a');
    CHECK(close(independent) == 0);
    CHECK(unlink("file") == -EBUSY);
    int fds[16], n = 0;
    while (n < 16) {
        int d = dup(fd);
        if (d < 0) { CHECK(d == -EMFILE); break; }
        fds[n++] = d;
    }
    CHECK(n > 0 && n < 16);
    CHECK(open("file", O_WRONLY | O_TRUNC) == -EMFILE);
    CHECK(open("absent", O_CREATE | O_WRONLY) == -EMFILE);
    while (n) CHECK(close(fds[--n]) == 0);
    CHECK(close(copy) == 0 && close(fd) == 0);
    CHECK(open("absent", O_RDONLY) == -ENOENT);
    fd = open("file", O_RDONLY);
    struct stat_v1 st;
    CHECK(fd >= 0 && fstat(fd, &st) == 0 && st.size == 6);
    CHECK(close(fd) == 0);

    int ends[2];
    CHECK(pipe(ends) == 0);
    int child = fork();
    CHECK(child >= 0);
    if (!child) {
        close(ends[1]);
        unsigned received = 0;
        ssize_t r;
        while ((r = read(ends[0], small, sizeof(small))) > 0) received += r;
        close(ends[0]);
        exit(r == 0 && received == 2048 ? 0 : 1);
    }
    CHECK(close(ends[0]) == 0);
    CHECK(write(ends[1], data, 2048) == 2048);
    CHECK(close(ends[1]) == 0);
    int status = -1;
    CHECK(wait(&status) == child && status == 0);
    CHECK(pipe(ends) == 0 && close(ends[0]) == 0);
    CHECK(write(ends[1], "x", 1) == -EPIPE && close(ends[1]) == 0);

    fd = open(".", O_RDONLY);
    struct dirent_v1 entries[2];
    CHECK(fd >= 0 && getdents(fd, entries, 2) == 2);
    copy = dup(fd);
    CHECK(copy >= 0 && getdents(copy, entries, 2) == 1);
    CHECK(getdents(fd, entries, 2) == 0);
    CHECK(close(copy) == 0 && close(fd) == 0);
    char *args[] = {"file", 0};
    CHECK(exec("file", args) == -ENOEXEC);
    struct meminfo_v1 initial, current;
    CHECK(meminfo(&initial) == 0);
    for (unsigned i = 0; i < 132; ++i) {
        int handle = open("file", O_RDONLY);
        CHECK(handle == fd);
        if (i % 11 == 0) {
            int pid = fork();
            CHECK(pid >= 0);
            if (!pid) {
                small[0] = 'z';
                exit(close(handle) == 0 ? 0 : 1);
            }
            CHECK(wait(&status) == pid && status == 0 && small[0] == 'a');
        }
        CHECK(read(handle, small, 1) == 1 && small[0] == 'a');
        CHECK(close(handle) == 0);
    }
    CHECK(meminfo(&current) == 0 && current.free_pages == initial.free_pages);
    CHECK(unlink("file") == 0 && open("file", O_RDONLY) == -ENOENT);
    CHECK(exec("/bin/echo", (char **)(uintptr_t)heap) == -EFAULT);
    for (unsigned i = 0; i < 2048; ++i) data[i] = 'x';
    args[0] = (char *)data;
    CHECK(exec("/bin/echo", args) == -EFBIG);
    for (unsigned i = 0; i < sizeof(data); ++i) data[i] = (unsigned char)(i * 17 + 3);
    fd = open("large", O_CREATE | O_RDWR);
    CHECK(fd >= 0);
    struct fsstat_v1 before, after;
    CHECK(fsstat(&before) == 0);
    CHECK(write(fd, data, 1) == 1);
    CHECK(write(fd, data + 1, 65535) == 65535);
    copy = dup(fd);
    CHECK(copy >= 0);
    CHECK(fsstat(&after) == 0);
    CHECK(write(copy, data, 4097) == -EFBIG);
    struct fsstat_v1 rejected;
    CHECK(fsstat(&rejected) == 0 && rejected.raw_block_writes == after.raw_block_writes &&
          rejected.logical_bytes_written == after.logical_bytes_written);
    CHECK(close(copy) == 0);
    CHECK(fstat(fd, &st) == 0 && st.size == 65536);
    CHECK(write(fd, data, 4096) == 4096);
    CHECK(write(fd, data, 1) == -EFBIG);
    CHECK(fsstat(&after) == 0 && after.raw_block_writes > before.raw_block_writes &&
          after.logical_bytes_written == before.logical_bytes_written + 69632);
    CHECK(close(fd) == 0);
    args[0] = "missing";
    CHECK(exec("/missing", args) == -ENOENT);
    CHECK(chdir("/") == 0);
    CHECK(write(1, "B49_USER_PASS\n", 14) == 14);
    return 0;
}
