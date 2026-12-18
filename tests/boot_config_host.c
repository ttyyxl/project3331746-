#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <kernel/boot_config.h>
#include <uapi/errno.h>
static unsigned char dir[4+6*64], values[6][64];
static uint32_t lengths[6];
static unsigned char *stream;
static unsigned pos,limit;
static int bad_signature;
static void put32(unsigned char *p,uint32_t v)
{ for(unsigned i=0;i<4;++i)p[i]=(unsigned char)(v>>(24-8*i)); }
void config_test_select(uint16_t item)
{
 static unsigned char signature[]="QEMU";
 static unsigned char bad[]="FAIL";
 pos=0;
 if(item==0){stream=bad_signature?bad:signature;limit=4;}
 else if(item==0x19){stream=dir;limit=sizeof dir;}
 else {assert(item>=0x20 && item<0x26);stream=values[item-0x20];limit=lengths[item-0x20];}
}
uint8_t config_test_byte(void) {assert(pos<limit);return stream[pos++];}
static void fixture(void)
{
 const char *keys[]={"run_id","boot_id","mode","scenario","journal"};
 const char *v[]={"host-run","host-boot","workload","create","log"};
 memset(dir,0,sizeof dir);memset(values,0,sizeof values);
 memset(lengths,0,sizeof lengths);bad_signature=0;put32(dir,5);
 for(unsigned i=0;i<5;++i){
  unsigned char *e=dir+4+64*i;lengths[i]=(uint32_t)strlen(v[i]);
  put32(e,lengths[i]);e[5]=(unsigned char)(0x20+i);
  snprintf((char *)e+8,56,"opt/litheos/%s",keys[i]);
  memcpy(values[i],v[i],lengths[i]);
 }
}
static void rejected(int expected)
{
 struct boot_config out,before;
 memset(&out,0xa5,sizeof out);memcpy(&before,&out,sizeof out);
 assert(boot_config_read(&out)==expected);
 assert(memcmp(&out,&before,sizeof out)==0);
}
int main(void)
{
 struct boot_config out;
 fixture();assert(boot_config_read(&out)==0 && out.configured==1);
 assert(strcmp(out.mode,"workload")==0 && strcmp(out.run_id,"host-run")==0);
 fixture();put32(dir,0);assert(boot_config_read(&out)==0 && !out.configured);
 assert(strcmp(out.mode,"normal")==0 && out.run_id[0]==0);
 fixture();bad_signature=1;rejected(-ENOTSUP);
 fixture();put32(dir,257);rejected(-EINVAL);
 fixture();put32(dir,4);rejected(-EINVAL);
 fixture();put32(dir,6);memcpy(dir+4+5*64,dir+4,64);rejected(-EINVAL);
 fixture();memset(dir+4+8,'x',56);rejected(-EINVAL);
 fixture();dir[4+5]=0x1f;rejected(-EINVAL);
 fixture();dir[4+64+5]=0x20;rejected(-EINVAL);
 fixture();put32(dir+4,64);rejected(-EINVAL);
 fixture();put32(dir+4,0);rejected(-EINVAL);
 fixture();values[0][0]=0;rejected(-EINVAL);
 fixture();memset(dir+4+8,0,56);strcpy((char *)dir+4+8,"opt/litheos/unknown");rejected(-EINVAL);
 fixture();assert(boot_config_read(0)==-EINVAL);
 puts("BOOT_CONFIG_HOST: 14 cases PASS (failure output unchanged)");
 return 0;
}
