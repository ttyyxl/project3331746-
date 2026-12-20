.section .text
.balign 4
.globl arch_kernel_fault_entry
.type arch_kernel_fault_entry, @function
arch_kernel_fault_entry:
    # Fatal diagnostic only: registers are not restored.
    csrci sstatus, 2
    csrw sie, zero

    csrr a0, scause
    csrr a1, sepc
    csrr a2, stval
    csrr a3, sstatus

    # Use the existing kernel stack with ABI alignment.
    andi sp, sp, -16
    tail arch_kernel_fault
.size arch_kernel_fault_entry, .-arch_kernel_fault_entry
