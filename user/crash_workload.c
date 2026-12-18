/* Test entry for a fresh V1 volume. argv[1] selects the scenario.
 * The test launcher observes syscall boundaries, never disk contents. */
#ifdef HOST_WORKLOAD
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#define O_CREATE O_CREAT
#define PATH_NAME "probe"
#define create_file() open(PATH_NAME, O_CREATE | O_WRONLY, 0600)
#define make_dir() mkdir(PATH_NAME, 0700)
#else
#include <ulib.h>
#define PATH_NAME "/probe"
#define create_file() open(PATH_NAME, O_CREATE | O_WRONLY)
#define make_dir() mkdir(PATH_NAME)
#endif

static int same(const char *s, const char *t)
{
    while (*s && *s == *t) {
        ++s;
        ++t;
    }
    return *s == *t;
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    const char *name = argv[1];
    if (same(name, "mkdir"))
        return make_dir() != 0;
    int append = same(name, "append");
    int replace = same(name, "overwrite");
    int remove_file = same(name, "unlink");
    int reuse = same(name, "reuse");
    if (!append && !replace && !remove_file && !reuse && !same(name, "create"))
        return 2;
    int fd = create_file();
    if (fd < 0)
        return 1;
    static char bytes[511];
    for (unsigned i = 0; i < sizeof(bytes); ++i)
        bytes[i] = 'a';
    int length = append ? 511 : 3;
    int failed = write(fd, bytes, length) != length;
    if (!failed && append)
        failed = write(fd, "bc", 2) != 2;
    for (int i = 0; !failed && reuse && i < 20; ++i)
        failed = write(fd, "x", 1) != 1;
    if (close(fd) || failed)
        return 1;
    if (remove_file)
        return unlink(PATH_NAME) != 0;
    if (replace) {
        fd = open(PATH_NAME, O_WRONLY);
        if (fd < 0)
            return 1;
        failed = write(fd, "new", 3) != 3;
        return close(fd) || failed;
    }
    return 0;
}
