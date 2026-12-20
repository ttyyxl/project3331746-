#include <stddef.h>
#include <stdint.h>
#include <uapi/errno.h>
#include <kernel/uaccess.h>
#include <kernel/panic.h>
#include "aspace_internal.h"

int uaccess_check(struct aspace *as, uint64_t uva,
                  size_t len, uint32_t access)
{
    if (as == NULL || access == 0 ||
        (access & ~(U_READ | U_WRITE | U_EXEC)) != 0)
        return -EINVAL;

    /* Empty operations never dereference or validate the address. */
    if (len == 0)
        return 0;

    /* Subtraction avoids overflow in uva + len. */
    if (uva < AS_USER_MIN || uva >= AS_USER_END ||
        len > AS_USER_END - uva)
        return -EFAULT;

    uint64_t required = PT_U;
    if (access & U_READ)
        required |= PT_R;
    if (access & U_WRITE)
        required |= PT_W;
    if (access & U_EXEC)
        required |= PT_X;

    uint64_t end = uva + len;
    uint64_t address = uva & ~(PAGE_SIZE - 1);

    for (; address < end; address += PAGE_SIZE) {
        uint64_t pa, permissions;
        if (pt_lookup(as->root, address, &pa, &permissions) != 0 ||
            (permissions & required) != required)
            return -EFAULT;
    }

    return 0;
}

/*
 * Precondition: the complete user range was checked, and mappings remain
 * stable throughout the copy. No user-address pointer is dereferenced.
 */
static void copy_checked(struct aspace *as, uint8_t *kernel,
                         uint64_t user, size_t len, int to_user)
{
    while (len != 0) {
        uint64_t pa, permissions;
        int result = pt_lookup(as->root, user, &pa, &permissions);
        if (result != 0)
            panic("validated user mapping disappeared");

        size_t chunk = PAGE_SIZE - (user & (PAGE_SIZE - 1));
        if (chunk > len)
            chunk = len;

        uint8_t *physical = (uint8_t *)(uintptr_t)pa;
        for (size_t i = 0; i < chunk; ++i) {
            if (to_user)
                physical[i] = kernel[i];
            else
                kernel[i] = physical[i];
        }

        kernel += chunk;
        user += chunk;
        len -= chunk;
    }
}

int copyin(struct aspace *as, void *dst,
           uint64_t src, size_t len)
{
    int result = uaccess_check(as, src, len, U_READ);
    if (result != 0 || len == 0)
        return result;

    if (dst == NULL)
        return -EINVAL;

    copy_checked(as, dst, src, len, 0);
    return 0;
}

int copyout(struct aspace *as, uint64_t dst,
            const void *src, size_t len)
{
    int result = uaccess_check(as, dst, len, U_WRITE);
    if (result != 0 || len == 0)
        return result;

    if (src == NULL)
        return -EINVAL;

    /*
     * Source is read only. The helper writes kernel[] only when
     * to_user is zero, which is not used in this call.
     */
    copy_checked(as, (uint8_t *)src, dst, len, 1);
    return 0;
}

int copyinstr(struct aspace *as, char *dst,
              uint64_t src, size_t cap)
{
    if (as == NULL)
        return -EINVAL;
    if (cap == 0)
        return -ENAMETOOLONG;
    if (dst == NULL)
        return -EINVAL;

    size_t copied = 0;
    uint64_t address = src;

    while (copied < cap) {
        if (address < AS_USER_MIN || address >= AS_USER_END)
            return -EFAULT;

        size_t chunk = PAGE_SIZE - (address & (PAGE_SIZE - 1));
        if (chunk > cap - copied)
            chunk = cap - copied;

        int result = uaccess_check(as, address, chunk, U_READ);
        if (result != 0)
            return result;

        uint64_t pa, permissions;
        if (pt_lookup(as->root, address, &pa, &permissions) != 0)
            panic("validated string mapping disappeared");

        const uint8_t *physical = (const uint8_t *)(uintptr_t)pa;
        for (size_t i = 0; i < chunk; ++i) {
            char value = (char)physical[i];
            dst[copied++] = value;
            if (value == '\0')
                return 0;
        }

        address += chunk;
    }

    return -ENAMETOOLONG;
}
