/* Bootstrap in the first user process so disk reads may sleep normally. */
#include <ulib.h>
int main(void)
{
    static char *args[] = {"init", NULL};
    exec("/bin/init", args);
    return 127;
}
