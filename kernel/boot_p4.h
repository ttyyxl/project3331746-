#ifndef B_BOOT_P4_H
#define B_BOOT_P4_H
/* Boot-only, before interrupts or scheduler consumers. */
enum { B_BOOT_READY = 0, B_BOOT_RECOVERY_DONE = 1 };
int b_p4_boot(void);
int b_block_runtime_install(void);
int b_init_publish(void);
#endif
