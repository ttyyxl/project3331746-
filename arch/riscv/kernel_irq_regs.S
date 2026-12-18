.section .text
.option push
.option norvc
.balign 4
.globl kernel_irq_register_probe
.type kernel_irq_register_probe, @function
kernel_irq_register_probe:
    addi sp, sp, -160
    sd x1, 0(sp)
    sd x3, 8(sp)
    sd x4, 16(sp)
    sd x8, 24(sp)
    sd x9, 32(sp)
    sd x18, 40(sp)
    sd x19, 48(sp)
    sd x20, 56(sp)
    sd x21, 64(sp)
    sd x22, 72(sp)
    sd x23, 80(sp)
    sd x24, 88(sp)
    sd x25, 96(sp)
    sd x26, 104(sp)
    sd x27, 112(sp)
    sd a0, 120(sp)
    sd sp, 128(sp)
    li x1, 1281
    li x3, 1283
    li x4, 1284
    li x6, 1286
    li x7, 1287
    li x8, 1288
    li x9, 1289
    li x10, 1290
    li x11, 1291
    li x12, 1292
    li x13, 1293
    li x14, 1294
    li x15, 1295
    li x16, 1296
    li x17, 1297
    li x18, 1298
    li x19, 1299
    li x20, 1300
    li x21, 1301
    li x22, 1302
    li x23, 1303
    li x24, 1304
    li x25, 1305
    li x26, 1306
    li x27, 1307
    li x28, 1308
    li x29, 1309
    li x30, 1310
    li x31, 1311
    csrsi sstatus, 2
1:
    ld t0, 120(sp)
    ld t0, 0(t0)
    beqz t0, 1b
    csrci sstatus, 2
    ld t0, 128(sp)
    bne sp, t0, 2f
    li t0, 1281
    bne x1, t0, 2f
    li t0, 1283
    bne x3, t0, 2f
    li t0, 1284
    bne x4, t0, 2f
    li t0, 1286
    bne x6, t0, 2f
    li t0, 1287
    bne x7, t0, 2f
    li t0, 1288
    bne x8, t0, 2f
    li t0, 1289
    bne x9, t0, 2f
    li t0, 1290
    bne x10, t0, 2f
    li t0, 1291
    bne x11, t0, 2f
    li t0, 1292
    bne x12, t0, 2f
    li t0, 1293
    bne x13, t0, 2f
    li t0, 1294
    bne x14, t0, 2f
    li t0, 1295
    bne x15, t0, 2f
    li t0, 1296
    bne x16, t0, 2f
    li t0, 1297
    bne x17, t0, 2f
    li t0, 1298
    bne x18, t0, 2f
    li t0, 1299
    bne x19, t0, 2f
    li t0, 1300
    bne x20, t0, 2f
    li t0, 1301
    bne x21, t0, 2f
    li t0, 1302
    bne x22, t0, 2f
    li t0, 1303
    bne x23, t0, 2f
    li t0, 1304
    bne x24, t0, 2f
    li t0, 1305
    bne x25, t0, 2f
    li t0, 1306
    bne x26, t0, 2f
    li t0, 1307
    bne x27, t0, 2f
    li t0, 1308
    bne x28, t0, 2f
    li t0, 1309
    bne x29, t0, 2f
    li t0, 1310
    bne x30, t0, 2f
    li t0, 1311
    bne x31, t0, 2f
    li a0, 0
    j 3f
2:
    li a0, 1
3:
    ld x1, 0(sp)
    ld x3, 8(sp)
    ld x4, 16(sp)
    ld x8, 24(sp)
    ld x9, 32(sp)
    ld x18, 40(sp)
    ld x19, 48(sp)
    ld x20, 56(sp)
    ld x21, 64(sp)
    ld x22, 72(sp)
    ld x23, 80(sp)
    ld x24, 88(sp)
    ld x25, 96(sp)
    ld x26, 104(sp)
    ld x27, 112(sp)
    addi sp, sp, 160
    ret
.size kernel_irq_register_probe, .-kernel_irq_register_probe
.option pop
