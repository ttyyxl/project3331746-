/* Competing writes through inherited descriptors at the V1 capacity edge. */
#include <ulib.h>
#include <uapi/errno.h>
static unsigned char bytes[69632];
static int failure(unsigned n)
{
    char text[48]="B410_CAPACITY_FAIL ";
    unsigned len=19;
    char digits[12];
    unsigned k=0;
    do { digits[k++]='0'+n%10; n/=10; } while(n);
    while(k) text[len++]=digits[--k];
    text[len++]='\n';
    write(1,text,len);
    return 1;
}
#define CHECK(x) do { if (!(x)) return failure(__LINE__); } while(0)
int main(void)
{
    _Static_assert(sizeof(struct dirent_v1)==40, "dirent size");
    _Static_assert(_Alignof(struct dirent_v1)==4, "dirent alignment");
    int fd=open("/capacity",O_CREATE|O_RDWR);
    CHECK(fd>=0 && write(fd,bytes,65536)==65536);
    int both[2], children[2];
    CHECK(pipe(both)==0);
    for (unsigned i=0;i<2;++i) {
        children[i]=fork();
        CHECK(children[i]>=0);
        if (!children[i]) {
            close(both[1]);
            char start;
            if (read(both[0],&start,1)!=1) exit(4);
            close(both[0]);
            int copy=dup(fd);
            if (copy<0) exit(5);
            for (unsigned j=0;j<4096;++j) bytes[j]=(unsigned char)('A'+i);
            ssize_t n=write(copy,bytes,4096);
            close(copy);
            exit(n==4096 ? 1 : n==-EFBIG ? 2 : 3);
        }
    }
    CHECK(close(both[0])==0 && write(both[1],"go",2)==2 && close(both[1])==0);
    unsigned succeeded=0, rejected=0;
    for (unsigned i=0;i<2;++i) {
        int status=-1;
        int child=wait(&status);
        CHECK(child==children[0] || child==children[1]);
        succeeded+=status==1;
        rejected+=status==2;
    }
    CHECK(succeeded==1 && rejected==1);
    struct stat_v1 st;
    CHECK(fstat(fd,&st)==0 && st.size==69632);
    struct fsstat_v1 before, after;
    CHECK(fsstat(&before)==0);
    CHECK(write(fd,bytes,2049)==-EFBIG);
    CHECK(fsstat(&after)==0 && after.raw_block_writes==before.raw_block_writes &&
          after.logical_bytes_written==before.logical_bytes_written);
    CHECK(close(fd)==0);
    fd=open("/capacity",O_RDONLY);
    CHECK(fd>=0 && read(fd,bytes,sizeof(bytes))==(ssize_t)sizeof(bytes));
    for (unsigned i=0;i<65536;++i) CHECK(bytes[i]==0);
    CHECK(bytes[65536]=='A' || bytes[65536]=='B');
    for (unsigned i=65536;i<sizeof(bytes);++i) CHECK(bytes[i]==bytes[65536]);
    CHECK(close(fd)==0);
    fd=open("/",O_RDONLY);
    struct dirent_v1 entries[8];
    ssize_t n=getdents(fd,entries,8);
    CHECK(fd>=0 && n>=3);
    for (ssize_t i=0;i<n;++i) CHECK(entries[i].reserved==0);
    CHECK(close(fd)==0);
    CHECK(write(1,"B410_CAPACITY_PASS\n",19)==19);
    return 0;
}
