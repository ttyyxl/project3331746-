#ifndef LITHEOS_BOOT_CONFIG_H
#define LITHEOS_BOOT_CONFIG_H
/* Fixed QEMU virt fw_cfg. Call once before device I/O, SIE=0 and sie=0,
 * bare mode or mapped supervisor-RW fw_cfg page. No FS or disk access.
 * No project files means normal; any project file requires all five.
 * Unknown files under opt/litheos/, duplicate keys or invalid values fail closed.
 * Output changes only on success. Kernel-owned strings, no heap allocation. */
struct boot_config {
    char run_id[64], boot_id[64], mode[64], scenario[64], journal[64];
    unsigned configured;
};
int boot_config_read(struct boot_config *out);
#endif
