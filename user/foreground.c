#include <shell.h>
#include <ulib.h>
#include <uapi/errno.h>

// The interactive shell owns 0/1/2 and runs one foreground job at a time.
static int redirect(int target, const char *path, int source)
{
    if (!path && source < 0)
        return 0;

    /* A closed standard descriptor is already in the desired state. */
    int close_result = close(target);
    if (close_result < 0 && close_result != -EBADF)
        return -1;

    int fd = path ? open(path, target ? O_WRONLY | O_CREATE | O_TRUNC : O_RDONLY)
                  : dup(source);
    if (fd < 0)
        return -1;
    if (fd != target) {
        /* Do not leak an unexpectedly allocated descriptor on adapter failure. */
        (void)close(fd);
        return -1;
    }
    return 0;
}

static void drop_pipe(int ends[2])
{
    if (ends[0] >= 0) {
        close(ends[0]);
        close(ends[1]);
    }
}

static _Noreturn void launch(struct command *c, int ends[2], int right)
{
    if (redirect(0, c->input, right ? ends[0] : -1) ||
        redirect(1, c->output, right ? -1 : ends[1])) {
        drop_pipe(ends);
        exit(126);
    }
    drop_pipe(ends);
    char path[128];
    for (int j = 0; j < 5; ++j) path[j] = "/bin/"[j];
    char *name = c->argv[0];
    size_t i = 0;
    while (name[i] && name[i] != '/') ++i;
    if (name[i]) {
        exec(name, c->argv);
    } else if (i < sizeof path - 5) {
        for (size_t j = 0; j <= i; ++j) path[5+j] = name[j];
        exec(path, c->argv);
    }
    exit(127);
}

static int is_cd(struct command *c)
{
    const char *s = c->argv[0];
    return s[0] == 'c' && s[1] == 'd' && !s[2];
}

int sh_foreground(struct script *script)
{
    int result = 0;
    for (int i = 0; i < script->count; ++i) {
        struct command *c = &script->cmd[i];
        int ends[2] = {-1, -1};
        if (is_cd(c)) {
            if (c->argc != 2 || c->pipe_next || c->input || c->output)
                return -EINVAL;
            result = chdir(c->argv[1]);
            continue;
        }
        if (c->pipe_next) {
            if (i+1 >= script->count || c[1].pipe_next || is_cd(c+1))
                return -EINVAL;
            int err = pipe(ends);
            if (err) return err;
            ++i;
        }
        int left = fork();
        if (!left) launch(c, ends, 0);
        int right = -1;
        if (left > 0 && c->pipe_next) {
            right = fork();
            if (!right) launch(c+1, ends, 1);
        }
        drop_pipe(ends);
        if (left < 0) return left;
        // Closing the parent ends before wait allows EOF/EPIPE on either path.
        int last = right > 0 ? right : left;
        for (int remaining = 1 + (right > 0); remaining; --remaining) {
            int status;
            int pid = wait(&status);
            if (pid < 0) return pid;
            if (pid == last) result = status;
        }
        if (c->pipe_next && right < 0) return right;
    }
    return result;
}
