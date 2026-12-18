#include <kernel/boot_config.h>
#include <kernel/arch.h>
#include <uapi/errno.h>
#include <stdint.h>
#ifdef BOOT_CONFIG_HOST_TEST
extern void config_test_select(uint16_t);
extern uint8_t config_test_byte(void);
#define select_item config_test_select
#define read_byte config_test_byte
static int irq_valid(void) { return 1; }
#else
static int irq_valid(void)
{
    uint64_t s, i;
    __asm__ volatile("csrr %0, sstatus" : "=r"(s));
    __asm__ volatile("csrr %0, sie" : "=r"(i));
    return !(s & ARCH_SSTATUS_SIE) && i == 0;
}
static void select_item(uint16_t item)
{
    uint16_t be = (uint16_t)((item << 8) | (item >> 8));
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    *(volatile uint16_t *)0x10100008UL = be;
    __asm__ volatile("fence iorw, iorw" ::: "memory");
}
static uint8_t read_byte(void)
{
    uint8_t value = *(volatile uint8_t *)0x10100000UL;
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    return value;
}
#endif
static uint32_t be32(void)
{
    uint32_t v=0;
    for (unsigned i=0;i<4;++i) v=(v<<8)|read_byte();
    return v;
}
static int equal(const char *a,const char *b)
{
    while (*a && *a==*b) { ++a; ++b; }
    return *a==*b;
}
static int identifier(unsigned char c)
{
    return (c>='a'&&c<='z') || (c>='A'&&c<='Z') ||
           (c>='0'&&c<='9') || c=='_' || c=='-' || c=='.';
}
static void config_copy(struct boot_config *dst,
                        const struct boot_config *src)
{
    volatile unsigned char *d = (volatile unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    for (unsigned i = 0; i < sizeof(*dst); ++i)
        d[i] = s[i];
}
int boot_config_read(struct boot_config *out)
{
    if (!out) return -EINVAL;
    if (!irq_valid()) return -EPERM;
    select_item(0);
    const char *sig="QEMU";
    for (unsigned i=0;i<4;++i) if (read_byte()!=(uint8_t)sig[i]) return -ENOTSUP;
    select_item(0x19);
    uint32_t entries=be32();
    if (entries>256) return -EINVAL;
    const char *keys[5]={"run_id","boot_id","mode","scenario","journal"};
    uint16_t selectors[5]={0};
    uint32_t sizes[5]={0};
    unsigned seen=0;
    for (uint32_t i=0;i<entries;++i) {
        uint32_t size=be32();
        uint16_t item=(uint16_t)read_byte()<<8;
        item|=read_byte();
        (void)read_byte(); (void)read_byte();
        char name[56]; unsigned nul=0;
        for (unsigned j=0;j<56;++j) { name[j]=(char)read_byte(); if (!name[j]) nul=1; }
        if (!nul) return -EINVAL;
        const char *prefix="opt/litheos/";
        unsigned j=0;
        while (prefix[j] && name[j]==prefix[j]) ++j;
        if (prefix[j]) continue;
        unsigned k;
        for (k=0;k<5;++k) if (equal(name+j,keys[k])) break;
        if (k==5 || (seen&(1U<<k)) || !size || size>63 || item<0x20) return -EINVAL;
        for (unsigned a=0;a<5;++a)
            if ((seen&(1U<<a)) && selectors[a]==item) return -EINVAL;
        seen|=1U<<k; selectors[k]=item; sizes[k]=size;
    }
    struct boot_config c;
    volatile unsigned char *zero = (volatile unsigned char *)&c;
    for (unsigned i = 0; i < sizeof(c); ++i)
        zero[i] = 0;
    if (!seen) {
        const char *normal="normal";
        for (unsigned i=0;normal[i];++i) c.mode[i]=normal[i];
        config_copy(out, &c); return 0;
    }
    if (seen!=31) return -EINVAL;
    char *values[5]={c.run_id,c.boot_id,c.mode,c.scenario,c.journal};
    for (unsigned k=0;k<5;++k) {
        select_item(selectors[k]);
        for (unsigned j=0;j<sizes[k];++j) {
            unsigned char v=read_byte();
            if (!identifier(v)) return -EINVAL;
            values[k][j]=(char)v;
        }
    }
    if (!equal(c.mode,"normal") && !equal(c.mode,"workload") &&
        !equal(c.mode,"recovery-only")) return -EINVAL;
    if (!equal(c.journal,"log") && !equal(c.journal,"no-log")) return -EINVAL;
    const char *scenarios[7]={"create","overwrite","append","mkdir","unlink","reuse","block-probe"};
    unsigned k;
    for (k=0;k<7;++k) if (equal(c.scenario,scenarios[k])) break;
    if (k==7) return -EINVAL;
    c.configured=1; config_copy(out, &c); return 0;
}
