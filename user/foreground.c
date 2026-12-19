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

static _Noreturn void launch(struct command *c, int input, int output,
                              int next_read)
{
    if (redirect(0, c->input, input) || redirect(1, c->output, output))
        exit(126);
    if (input >= 0) close(input);
    if (output >= 0) close(output);
    if (next_read >= 0) close(next_read);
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
        if (is_cd(c)) {
            if (c->argc != 2 || c->pipe_next || c->input || c->output)
                return -EINVAL;
            result = chdir(c->argv[1]);
            continue;
        }
        int end = i;
        while (script->cmd[end].pipe_next) {
            if (end + 1 >= script->count || is_cd(&script->cmd[end+1]))
                return -EINVAL;
            ++end;
        }
        int children[SH_CMDS], count = 0, input = -1, error = 0;
        for (int j = i; j <= end; ++j) {
            int ends[2] = {-1, -1};
            if (j < end && (error = pipe(ends)) < 0) break;
            int pid = fork();
            if (!pid) launch(&script->cmd[j], input, ends[1], ends[0]);
            if (input >= 0) close(input);
            if (ends[1] >= 0) close(ends[1]);
            input = ends[0];
            if (pid < 0) { error = pid; break; }
            children[count++] = pid;
        }
        if (input >= 0) close(input);
        int last = count ? children[count-1] : -1;
        for (int remaining = count; remaining; --remaining) {
            int status;
            int pid = wait(&status);
            if (pid < 0) return pid;
            if (pid == last) result = status;
        }
        if (error < 0) return error;
        i = end;
    }
    return result;
}
