#ifndef B_BOOT_P4_H
#define B_BOOT_P4_H
/* Boot-only, before interrupts or scheduler consumers. */
int b_p4_boot(void);
int b_block_runtime_install(void);
int b_init_publish(void);
#endif
