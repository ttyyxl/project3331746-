/* Host parser and text formatting only. No guest syscall claims. */
#include <shell.h>
#include <ulib.h>
#include <string.h>
#include <stdio.h>
#define CHECK(x) do { if (!(x)) return __LINE__; } while (0)
static char text[512];
static int put(const char *s)
{
    if (strlen(text)+strlen(s) >= sizeof(text))
        return -1;
    memcpy(text+strlen(text),s,strlen(s)+1);
    return 0;
}
static const char *line;
static int get(void) { return *line ? *line++ : -1; }
/* Fail if the parser test attempts a guest-only operation. */
pid_t fork(void) { return -1; }
pid_t wait(int *status) { (void)status; return -1; }
uint64_t uptime(void) { return 0; }
ssize_t ps(struct procinfo_v1 *dst, size_t n) { (void)dst; (void)n; return -1; }
int meminfo(struct meminfo_v1 *out) { (void)out; return -1; }

static int broken(void) { return *line ? *line++ : SH_INPUT_ERROR; }

int main(void)
{
    struct script p;
    struct console io = {get,put,0};
    CHECK(sh_parse("  ",&p)==0);
    CHECK(sh_parse("cat<a|wc >'my file'; echo \"a|b\" ''",&p)==3);
    CHECK(p.cmd[0].pipe_next && !strcmp(p.cmd[0].input,"a"));
    CHECK(!strcmp(p.cmd[1].output,"my file") && p.cmd[2].argc==3);
    CHECK(!strcmp(p.cmd[2].argv[1],"a|b") && !*p.cmd[2].argv[2]);
    CHECK(sh_parse("a|b|c",&p)==3);
    CHECK(p.cmd[0].pipe_next && p.cmd[1].pipe_next && !p.cmd[2].pipe_next);
    const char *bad[]={"a|b|c|","|","a||b","a >","echo '","a;","a >b >c","x\\","a|","<x","a;b;c;d;e;f;g;h;i"};
    for (size_t i=0;i<sizeof(bad)/sizeof(*bad);i++)
        CHECK(sh_parse(bad[i],&p)<0);
    char huge[300];
    memset(huge,'z',sizeof(huge)); huge[299]=0;
    CHECK(sh_parse(huge,&p)<0);
    CHECK(sh_parse("echo a b c d e f g h i j k l",&p)<0);
    CHECK(sh_parse("echo a b c d e f g h i j k",&p)==1);
    line=" echo a\\ b;echo 'c d'\nhelp";
    CHECK(sh_loop(&io)==0 && !strcmp(text,"a b\nc d\nhelp echo ps meminfo uptime\n"));
    text[0] = 0;
    line="echo one\recho twx\bo\r\n\177echo threeX\177\n";
    CHECK(sh_loop(&io)==0 && !strcmp(text,"one\ntwo\nthree\n"));
    line="missing\r\n";
    CHECK(sh_loop(&io)==127);
    text[0] = 0;
    memset(huge,'z',260);
    strcpy(huge+260,"\recho recovered\n");
    line=huge;
    CHECK(sh_loop(&io)==0 && !strcmp(text,"invalid line\nrecovered\n"));
    text[0] = 0;
    line="echo incomplete";
    io.get=broken;
    CHECK(sh_loop(&io)<0 && !text[0]);
    io.get=get;
    CHECK(sh_run("missing",&io)==127);
    CHECK(sh_run("echo bad >f",&io)==-38 && !strstr(text,"bad"));
    text[0]=0;
    line="echo ox\bk\recho xy\177z\r\necho done\r";
    CHECK(sh_loop(&io)==0 && !strcmp(text,"ok\nxz\ndone\n"));
    puts("Shell host PASS");
    return 0;
}
