#ifndef LITHEOS_SH_H
#define LITHEOS_SH_H
#define SH_LINE 256
#define SH_ARGS 12
#define SH_CMDS 8
struct command {
    int argc, pipe_next;
    char *argv[SH_ARGS+1], *input, *output;
};
struct script {
    char text[SH_LINE];
    struct command cmd[SH_CMDS];
    int count;
};
#define SH_INPUT_ERROR (-2)
/* get returns a byte, -1 for EOF or SH_INPUT_ERROR for a failed read. put returns zero or negative error.
 * spawn is for a process-independent output backend. */
struct console {
    int (*get)(void);
    int (*put)(const char *);
    int spawn;
};
int sh_foreground(struct script *);
int sh_parse(const char *, struct script *);
int sh_run(const char *, const struct console *);
int sh_loop(const struct console *);
#endif
