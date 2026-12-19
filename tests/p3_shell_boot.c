#include <ulib.h>
int main(void)
{
    char *args[] = {"init", 0};
    int rc = exec("/bin/init", args);
    return rc < 0 ? 100 : 101;
}
