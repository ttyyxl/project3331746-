#include <shell.h>
#include <ulib.h>
#include <uapi/errno.h>

/* One foreground shell per address space. Keep large buffers off user stack. */
static struct script program;
static struct procinfo_v1 rows[32];

static int special(char c)
{
    return c == '<' || c == '>' || c == ';' || c == '|';
}

static int blank(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

int sh_parse(const char *s, struct script *p)
{
    if (!s || !p)
        return -EINVAL;
    for (size_t i = 0; i < sizeof(*p); ++i)
        ((unsigned char *)p)[i] = 0;
    for (int i = 0; s[i]; i++)
        if (i >= SH_LINE - 1)
            return -EINVAL;
    char *d = p->text;
    struct command *c = p->cmd;
    char redirect = 0;
    while (*s) {
        if (blank(*s)) {
            s++;
            continue;
        }
        if (special(*s)) {
            if (redirect)
                return -EINVAL;
            if (*s == '<' || *s == '>') {
                redirect = *s++;
                continue;
            }
            if (!c->argc || ++p->count >= SH_CMDS)
                return -EINVAL;
            if (*s == '|' && p->count > 1 && p->cmd[p->count-2].pipe_next)
                return -EINVAL;
            c->pipe_next = *s++ == '|';
            c++;
            continue;
        }
        char *word = d, quote = 0;
        while (*s && (quote || (!blank(*s) && !special(*s)))) {
            char ch = *s++;
            if (quote && ch == quote)
                quote = 0;
            else if (!quote && (ch == '\'' || ch == '"'))
                quote = ch;
            else if (ch == '\\' && quote != '\'') {
                if (!*s)
                    return -EINVAL;
                *d++ = *s++;
            } else
                *d++ = ch;
        }
        if (quote)
            return -EINVAL;
        *d++ = 0;
        if (redirect) {
            char **target = redirect == '<' ? &c->input : &c->output;
            if (*target || !*word)
                return -EINVAL;
            *target = word;
            redirect = 0;
        } else {
            if (c->argc == SH_ARGS || (!c->argc && !*word))
                return -EINVAL;
            c->argv[c->argc++] = word;
        }
    }
    if (redirect || (!c->argc && (p->count || c->input || c->output)))
        return -EINVAL;
    return p->count += !!c->argc;
}

static int same(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

static int number(const struct console *io, uint64_t v)
{
    char digits[24], *p = digits + sizeof(digits);
    *--p = 0;
    do {
        *--p = '0' + v % 10;
        v /= 10;
    } while (v);
    return io->put(p);
}

#define OUT(x) do { if ((x) < 0) return 1; } while (0)
static int builtin(struct command *c, const struct console *io)
{
    const char *name = c->argv[0];
    if (same(name, "echo")) {
        for (int i = 1; i < c->argc; i++) {
            if (i > 1)
                OUT(io->put(" "));
            OUT(io->put(c->argv[i]));
        }
    } else if (same(name, "help")) {
        OUT(io->put("help echo ps meminfo uptime"));
    } else if (same(name, "uptime")) {
        OUT(number(io, uptime()));
    } else if (same(name, "ps")) {
        ssize_t n = ps(rows, 32);
        if (n < 0)
            return 1;
        OUT(io->put("PID NAME USER_BYTES"));
        for (ssize_t i = 0; i < n; ++i) {
            OUT(io->put("\n"));
            OUT(number(io, rows[i].pid));
            OUT(io->put(" "));
            OUT(io->put(rows[i].name));
            OUT(io->put(" "));
            OUT(number(io, rows[i].user_bytes));
        }
    } else if (same(name, "meminfo")) {
        struct meminfo_v1 m;
        if (meminfo(&m))
            return 1;
        OUT(io->put("free/total pages "));
        OUT(number(io, m.free_pages));
        OUT(io->put("/"));
        OUT(number(io, m.total_pages));
    } else {
        OUT(io->put("unknown command\n"));
        return 127;
    }
    OUT(io->put("\n"));
    return 0;
}

int sh_run(const char *line, const struct console *io)
{
    if (!io || !io->put)
        return -EINVAL;
    int n = sh_parse(line, &program);
    if (n < 0) {
        OUT(io->put("syntax error\n"));
        return n;
    }
#ifdef SH_FILES
    if (io->spawn && n) {
        struct command *first = &program.cmd[0];
        if (n != 1 || first->input || first->output ||
            !(same(first->argv[0], "help") || same(first->argv[0], "uptime") ||
              same(first->argv[0], "meminfo")))
            return sh_foreground(&program);
    }
#endif
    for (int i = 0; i < n; i++) {
        struct command *c = &program.cmd[i];
        if (c->pipe_next || c->input || c->output) {
            OUT(io->put("FD adapter unavailable\n"));
            return -ENOSYS;
        }
    }
    int status = 0;
    for (int i = 0; i < n; i++) {
        struct command *c = &program.cmd[i];
        if (!io->spawn) {
            status = builtin(c, io);
            continue;
        }
        /* Foreground only. No other children belong to this shell. */
        pid_t child = fork();
        if (child < 0)
            return child;
        if (!child)
            exit(builtin(c, io));
        pid_t reaped = wait(&status);
        if (reaped != child)
            return reaped < 0 ? reaped : -ECHILD;
    }
    return status;
}

int sh_loop(const struct console *io)
{
    if (!io || !io->get || !io->put)
        return -EINVAL;
    char line[SH_LINE];
    int status = 0, after_cr = 0;
    for (;;) {
        int n = 0, ch, overflow = 0;
        for (;;) {
            ch = io->get();
            /* Never execute a truncated command after a device error. */
            if (ch < -1)
                return -EIO;
            if (after_cr) {
                after_cr = 0;
                if (ch == '\n')
                    continue;
            }
            if (ch == '\r' || ch == '\n' || ch == -1) {
                after_cr = ch == '\r';
                break;
            }
            if (ch == '\b' || ch == 127) {
                if (n && !overflow)
                    --n;
                continue;
            }
            if (ch == 0 || n == SH_LINE-1)
                overflow = 1;
            else
                line[n++] = (char)ch;
        }
        if (ch < 0 && !n && !overflow)
            return status;
        line[n] = 0;
        if (overflow) {
            OUT(io->put("invalid line\n"));
            status = -EINVAL;
        } else
            status = sh_run(line, io);
        if (ch < 0)
            return status;
    }
}
