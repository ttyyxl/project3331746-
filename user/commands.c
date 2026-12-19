#include <ulib.h>

static int same(const char *a, const char *b)
{
    while (*a && *a == *b) ++a, ++b;
    return *a == *b;
}

static int emit(const char *p, size_t len)
{
    while (len) {
        ssize_t n = write(1, p, len);
        if (n <= 0) return 1;
        p += n;
        len -= n;
    }
    return 0;
}

static int text(const char *p)
{
    size_t len = 0;
    while (p[len]) ++len;
    return emit(p, len);
}

static int number(uint64_t n)
{
    char buf[21];
    size_t i = sizeof buf;
    do {
        buf[--i] = '0' + n % 10;
        n /= 10;
    } while (n);
    return emit(buf+i, sizeof buf-i);
}

static int field(const char *name, uint64_t value)
{
    return text(name) || text("=") || number(value) || text("\n");
}

static int stream(int fd, int count)
{
    char buf[512];
    uint64_t lines = 0, words = 0, bytes = 0;
    int in_word = 0;
    ssize_t n;
    while ((n = read(fd, buf, sizeof buf)) > 0) {
        if (!count) {
            if (emit(buf, n)) return 1;
            continue;
        }
        bytes += n;
        for (ssize_t i = 0; i < n; ++i) {
            char c = buf[i];
            int space = c == ' ' || (c >= '\t' && c <= '\r');
            lines += c == '\n';
            words += !space && !in_word;
            in_word = !space;
        }
    }
    if (n < 0) return 1;
    return count && (number(lines) || text(" ") || number(words) ||
                     text(" ") || number(bytes) || text("\n"));
}

static int list(int fd)
{
    struct dirent_v1 rows[8];
    ssize_t n;
    while ((n = getdents(fd, rows, 8)) > 0)
        for (ssize_t i = 0; i < n; ++i)
            if (text(rows[i].name) || text("\n")) return 1;
    return n < 0;
}

// Each /bin entry uses the same executable, selected by argv[0].
int main(int argc, char **argv)
{
    if (argc < 1) return 2;
    const char *cmd = argv[0];
    for (const char *p = cmd; *p; ++p)
        if (*p == '/') cmd = p+1;
    if (same(cmd, "echo")) {
        for (int i = 1; i < argc; ++i)
            if ((i > 1 && text(" ")) || text(argv[i])) return 1;
        return text("\n");
    }
    if (same(cmd, "meminfo")) {
        struct meminfo_v1 s;
        if (argc != 1) return 2;
        if (meminfo(&s) || s.version != UAPI_VERSION || s.size != sizeof s) return 1;
        return field("total_pages", s.total_pages) ||
               field("free_pages", s.free_pages) ||
               field("allocated_pages", s.allocated_pages) ||
               field("alloc_failures", s.alloc_failures);
    }
    if (same(cmd, "fsstat")) {
        struct fsstat_v1 s;
        if (argc != 1) return 2;
        if (fsstat(&s) || s.version != UAPI_VERSION || s.size != sizeof s) return 1;
        return field("total_data_blocks", s.total_data_blocks) ||
               field("free_data_blocks", s.free_data_blocks) ||
               field("total_inodes", s.total_inodes) ||
               field("free_inodes", s.free_inodes) ||
               field("committed_txns", s.committed_txns) ||
               field("aborted_txns", s.aborted_txns) ||
               field("replayed_blocks", s.replayed_blocks) ||
               field("raw_block_writes", s.raw_block_writes) ||
               field("logical_bytes_written", s.logical_bytes_written);
    }
    if (same(cmd, "ps")) {
        static struct procinfo_v1 rows[32];
        ssize_t n = ps(rows, 32);
        if (n < 0 || text("PID TICKS SWITCHES USER_BYTES NAME\n")) return 1;
        for (ssize_t i = 0; i < n; ++i)
            if (number(rows[i].pid) || text(" ") || number(rows[i].user_ticks) ||
                text(" ") || number(rows[i].context_switches) || text(" ") || number(rows[i].user_bytes) || text(" ") || text(rows[i].name) ||
                text("\n")) return 1;
        return 0;
    }
    if (same(cmd, "mkdir")) return argc != 2 || mkdir(argv[1]) < 0;
    if (same(cmd, "rm")) return argc != 2 || unlink(argv[1]) < 0;
    int ls = same(cmd, "ls"), wc = same(cmd, "wc");
    if (argc > 2 || !(ls || wc || same(cmd, "cat"))) return 2;
    if (!ls && argc == 1) return stream(0, wc);
    int fd = open(argc == 2 ? argv[1] : ".", O_RDONLY);
    if (fd < 0) return 1;
    int err = ls ? list(fd) : stream(fd, wc);
    return close(fd) < 0 || err;
}
