#include <kernel/asm_offsets.h>

.section .text.trampoline, "ax"
.option push
.option norelax
.option norvc
.balign 4
.globl trampoline_start
.globl trampoline_user_entry
.globl trampoline_user_return
.globl trampoline_end

trampoline_start:
trampoline_user_entry:
    # sscratch holds the supervisor-only trapframe virtual address.
    # Swap it with user a0; preserve every other user register first.
    csrrw a0, sscratch, a0
    sd ra, TF_RA(a0)
    sd sp, TF_SP(a0)
    sd gp, TF_GP(a0)
    sd tp, TF_TP(a0)
    sd t0, TF_T0(a0)
    sd t1, TF_T1(a0)
    sd t2, TF_T2(a0)
    sd s0, TF_S0(a0)
    sd s1, TF_S1(a0)
    sd a1, TF_A1(a0)
    sd a2, TF_A2(a0)
    sd a3, TF_A3(a0)
    sd a4, TF_A4(a0)
    sd a5, TF_A5(a0)
    sd a6, TF_A6(a0)
    sd a7, TF_A7(a0)
    sd s2, TF_S2(a0)
    sd s3, TF_S3(a0)
    sd s4, TF_S4(a0)
    sd s5, TF_S5(a0)
    sd s6, TF_S6(a0)
    sd s7, TF_S7(a0)
    sd s8, TF_S8(a0)
    sd s9, TF_S9(a0)
    sd s10, TF_S10(a0)
    sd s11, TF_S11(a0)
    sd t3, TF_T3(a0)
    sd t4, TF_T4(a0)
    sd t5, TF_T5(a0)
    sd t6, TF_T6(a0)
    csrr t0, sscratch
    sd t0, TF_A0(a0)
    csrr t0, sepc
    sd t0, TF_EPC(a0)

    # These fields must be initialized by the trusted return path.
    ld sp, TF_KERNEL_SP(a0)
    ld tp, TF_KERNEL_HARTID(a0)
    ld t0, TF_KERNEL_TRAP(a0)
    ld t1, TF_KERNEL_SATP(a0)

    sfence.vma zero, zero
    csrw satp, t1
    sfence.vma zero, zero

    # kernel_trap must be an assembly shim which initializes kernel gp
    # before calling C. a0 still contains the trapframe virtual address.
    jr t0

trampoline_user_return:
    # a0=trapframe virtual address, a1=user satp.
    # Caller sets sepc, sstatus and stvec with IRQs disabled.
    sfence.vma zero, zero
    csrw satp, a1
    sfence.vma zero, zero
    csrw sscratch, a0
    ld ra, TF_RA(a0)
    ld sp, TF_SP(a0)
    ld gp, TF_GP(a0)
    ld tp, TF_TP(a0)
    ld t0, TF_T0(a0)
    ld t1, TF_T1(a0)
    ld t2, TF_T2(a0)
    ld s0, TF_S0(a0)
    ld s1, TF_S1(a0)
    ld a1, TF_A1(a0)
    ld a2, TF_A2(a0)
    ld a3, TF_A3(a0)
    ld a4, TF_A4(a0)
    ld a5, TF_A5(a0)
    ld a6, TF_A6(a0)
    ld a7, TF_A7(a0)
    ld s2, TF_S2(a0)
    ld s3, TF_S3(a0)
    ld s4, TF_S4(a0)
    ld s5, TF_S5(a0)
    ld s6, TF_S6(a0)
    ld s7, TF_S7(a0)
    ld s8, TF_S8(a0)
    ld s9, TF_S9(a0)
    ld s10, TF_S10(a0)
    ld s11, TF_S11(a0)
    ld t3, TF_T3(a0)
    ld t4, TF_T4(a0)
    ld t5, TF_T5(a0)
    ld t6, TF_T6(a0)
    ld a0, TF_A0(a0)
    sret

trampoline_end:
.option pop

.if (trampoline_end - trampoline_start) > 4096
.error "trampoline exceeds one page"
.endif
