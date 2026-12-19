/* Real disk program. Faults are confined to a separately linked test kernel. */
#include <ulib.h>
#include <uapi/errno.h>
static int failed(unsigned line)
{
    char text[32] = "B410_STATS_USER_FAIL ";
    unsigned n=20;
    char digits[12];
    unsigned k=0;
    do { digits[k++]='0'+line%10; line/=10; } while(line);
    while(k) text[n++]=digits[--k];
    text[n++]='\n';
    write(1,text,n);
    return 1;
}
#define CHECK(x) do { if (!(x)) return failed(__LINE__); } while(0)
int main(void)
{
    struct fsstat_v1 before, after, sentinel;
    CHECK(fsstat(&before)==0 && before.version==UAPI_VERSION && before.size==sizeof(before));
    int fd=open("/stats-file",O_CREATE|O_RDWR);
    CHECK(fd>=0 && write(fd,"device-counter",14)==14 && close(fd)==0);
    CHECK(fsstat(&after)==0 && after.raw_block_writes>before.raw_block_writes &&
          after.logical_bytes_written==before.logical_bytes_written+14);
    for (unsigned i=0;i<sizeof(sentinel);++i) ((unsigned char *)&sentinel)[i]=0xa5;
    for (unsigned attempt=0;attempt<3;++attempt) {
        CHECK(fsstat(&sentinel)==-EIO);
        for (unsigned i=0;i<sizeof(sentinel);++i)
            CHECK(((unsigned char *)&sentinel)[i]==0xa5);
    }
    CHECK(fsstat(&sentinel)==0 && sentinel.raw_block_writes==((1ULL<<40)+3));
    CHECK(fsstat((struct fsstat_v1 *)0)==-EFAULT);
    CHECK(fsstat(&sentinel)==0 && sentinel.raw_block_writes==after.raw_block_writes);
    CHECK(write(1,"B410_STATS_USER_PASS\n",21)==21);
    return 0;
}
