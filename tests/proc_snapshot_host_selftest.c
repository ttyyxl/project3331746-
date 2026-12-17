/*
 * Host test for the actual B-owned proc_snapshot() serializer.
 * This validates field mapping, zero-fill, parent identity and capacity
 * semantics. It does not emulate scheduling or A-owned user_bytes accounting.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <kernel/mm.h>
#include <kernel/proc.h>
#include <uapi/errno.h>

#include "../kernel/proc_internal.h"

static void require(bool condition, const char *message)
{
    if (!condition) {
        fprintf(stderr, "FAIL: %s\n", message);
        abort();
    }
}

static bool name_is_init(const char name[16])
{
    static const char expected[] = "init";

    for (size_t i = 0; i < sizeof(expected); ++i) {
        if (name[i] != expected[i])
            return false;
    }
    for (size_t i = sizeof(expected); i < 16; ++i) {
        if (name[i] != '\0')
            return false;
    }
    return true;
}

int main(void)
{
    struct proc *parent = NULL;
    struct proc *child = NULL;
    struct procinfo_v1 records[NPROC];

    page_init(0);
    proc_init();

    uint64_t free_before = page_free_count();
    require(proc_reserve_slot(&parent) == 0 && parent != NULL,
            "reserve parent PCB");
    require(proc_reserve_slot(&child) == 0 && child != NULL,
            "reserve child PCB");

    parent->name[0] = 'i';
    parent->name[1] = 'n';
    parent->name[2] = 'i';
    parent->name[3] = 't';
    parent->name[4] = '\0';
    parent->user_ticks = UINT64_C(12345);
    parent->context_switches = UINT64_C(678);
    parent->user_bytes = UINT64_C(0x0123456789abcdef);

    child->parent = parent;
    child->name[0] = 'i';
    child->name[1] = 'n';
    child->name[2] = 'i';
    child->name[3] = 't';
    child->name[4] = '\0';
    child->user_ticks = UINT64_C(17);
    child->context_switches = UINT64_C(3);

    memset(records, 0xa5, sizeof(records));
    size_t count = proc_snapshot(records, NPROC);
    require(count == 2, "snapshot includes both non-UNUSED PCBs");

    require(records[0].version == UAPI_VERSION &&
            records[0].pid == parent->pid &&
            records[0].ppid == 0 &&
            records[0].state == (uint32_t)EMBRYO,
            "parent identity and state are serialized");
    require(records[0].user_ticks == UINT64_C(12345) &&
            records[0].context_switches == UINT64_C(678) &&
            records[0].user_bytes == UINT64_C(0x0123456789abcdef),
            "parent accounting fields are copied without reinterpretation");
    require(name_is_init(records[0].name),
            "parent name is copied and fully NUL terminated");

    require(records[1].version == UAPI_VERSION &&
            records[1].pid == child->pid &&
            records[1].ppid == parent->pid &&
            records[1].state == (uint32_t)EMBRYO,
            "child PID, PPID and state are serialized");
    require(records[1].user_ticks == UINT64_C(17) &&
            records[1].context_switches == UINT64_C(3),
            "child accounting fields are serialized");
    require(name_is_init(records[1].name),
            "child name is copied and fully NUL terminated");

    require(proc_snapshot(NULL, 0) == 0,
            "zero-capacity snapshot accepts a NULL destination");

    memset(records, 0xa5, sizeof(records));
    require(proc_snapshot(records, 1) == 1 &&
            records[0].pid == parent->pid,
            "snapshot respects caller capacity and stable table order");

    memset(records, 0xa5, sizeof(records));
    require(proc_snapshot(records, SIZE_MAX) == 2,
            "oversized capacity remains bounded by NPROC");

    proc_release_slot(child);
    require(proc_snapshot(records, NPROC) == 1 &&
            records[0].pid == parent->pid,
            "released child disappears from later snapshots");

    proc_release_slot(parent);
    require(proc_snapshot(records, NPROC) == 0,
            "released parent disappears from later snapshots");
    require(page_free_count() == free_before,
            "snapshot test releases both kernel stacks");

    puts("PROC_SNAPSHOT_HOST_SELFTEST: PASS");
    puts("NOTE: tests B-owned snapshot serialization only; no scheduler or A accounting emulation");
    return 0;
}
