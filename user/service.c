#include <ulib.h>

// Disk /bin/init. The boot probe remains a separate, terminating program.
int main(void)
{
    for (;;) {
        int shell = fork();
        if (!shell) {
            char *args[] = {"sh", NULL};
            exec("/bin/sh", args);
            exit(127);
        }
        if (shell < 0) {
            sleep(1);
            continue;
        }
        int child;
        do {
            child = wait(NULL);
        } while (child > 0 && child != shell);
        sleep(1);
    }
}
