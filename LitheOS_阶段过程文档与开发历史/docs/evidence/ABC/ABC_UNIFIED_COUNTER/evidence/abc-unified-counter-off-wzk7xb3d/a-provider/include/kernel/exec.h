#ifndef LITHEOS_KERNEL_EXEC_H
#define LITHEOS_KERNEL_EXEC_H

#include <stddef.h>
#include <stdint.h>

/*
 * Replace the current process image with an already-read immutable ELF image.
 * argv_user is a NULL-terminated user pointer vector in the old address space;
 * zero requests an empty vector.  The image buffer is trusted kernel memory
 * and must remain readable for the duration of the call.
 *
 * On failure, the current process and its old address space remain unchanged.
 * On success, the new image is committed, the old address space is destroyed,
 * and zero is returned.  The caller must not read or write the old TrapFrame
 * after success; the normal trap return path must fetch the current process's
 * new TrapFrame.
 *
 * This is the B-owned process-image core.  A filesystem adapter must resolve
 * and read the user-supplied path before calling it; the path must also be
 * copied out of the old address space before any replacement.  This function
 * deliberately does not depend on C's not-yet-integrated file APIs.
 *
 * Call only from the current process's S-mode syscall path after A's trampoline
 * has switched to the kernel page table.  Interrupts must remain disabled until
 * the normal trap return fetches the newly committed TrapFrame.
 */
int proc_exec_image(const void *image, size_t length, uint64_t argv_user);

void exec_disk_init(void);
int proc_exec_path(uint64_t path_user, uint64_t argv_user);

#endif /* LITHEOS_KERNEL_EXEC_H */
