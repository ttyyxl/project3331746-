.section .text
.balign 4
.globl arch_user_trap_entry
.type arch_user_trap_entry, @function
arch_user_trap_entry:
    # Trampoline has already switched satp, sp and tp.
    # No user register may be relied on here.
    csrci sstatus, 2

    .option push
    .option norelax
    la gp, __global_pointer$
    .option pop

    # Kernel faults must not re-enter the user trampoline.
    la t0, arch_kernel_fault_entry
    csrw stvec, t0

    # Pass hardware observations to the later C user-trap handler.
    # Do not pass the high trapframe VA: it need not be mapped here.
    csrr a0, scause
    csrr a1, sepc
    csrr a2, stval
    csrr a3, sstatus
    tail arch_user_trap_handler
.size arch_user_trap_entry, .-arch_user_trap_entry
