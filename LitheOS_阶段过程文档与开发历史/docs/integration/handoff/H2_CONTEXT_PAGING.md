# H2：A/B第二阶段架构接入与上下文切换验收

## 一、版本基线

- 联合开发分支：H2。
- B开发基线：d6483b29081fafab98157c393a9b2aa31bc5166a。
- A架构参考：a02986fb366eff3d877cbc3e99fffbb69c1ebcbf。
- 已继承main第一阶段及HB1联合版本。

本次选择性接入A侧架构实现，保留B现有进程管理及调度代码。

## 二、本次交付内容

- arch/riscv/context_switch.S：RV64内核上下文切换。
- arch/riscv/trampoline.S：用户寄存器保存与恢复汇编基础。
- arch/riscv/kernel.ld：独立的页对齐trampoline代码区域。
- arch/riscv/trap.c及trap_entry.S：基础内核异常入口。
- arch/riscv/tlb.c：TLB刷新。
- mm/kvm.c：Sv39内核页表、权限及DMA地址检查。
- mm/aspace.c：共享trampoline创建、克隆和销毁处理。
- tools/gen_asm_offsets.py：汇编偏移生成及结构布局断言。
- tests/context_switch_test.c和context_switch_regs.S：真实上下文切换验证。

## 三、关键接口与内存约束

RV64 context包含14个64位字段，总大小112字节。
Trapframe包含36个64位字段，总大小288字节。
实际字段偏移由交叉编译器静态断言核对。

共享trampoline虚拟地址为0x3ffffff000，映射为Supervisor只读可执行。
不同地址空间共享trampoline代码物理页，Trapframe独立分配。
克隆时避免重复映射，销毁时解除映射但不释放共享代码物理页。

## 四、验证结果

| 构建模式 | 验收内容 | 结果 |
|---|---|---|
| context | 未分页33轮上下文往返切换 | PASS |
| context-paging | Sv39分页33轮上下文往返切换 | PASS |
| normal | 普通内核启动回归 | PASS |
| aspace | 地址空间生命周期及深克隆回归 | PASS |

合计4种构建模式通过，完成66轮上下文往返切换。
验证s0至s11、SP保存与恢复、内核栈恢复、TLB重映射、
内核页表布局、分页UART、DMA地址及内存分配器相关行为。
各模式ELF均通过未定义符号检查。

## 五、复现入口

    make -B MODE=context
    make -B MODE=context-paging
    make -B MODE=normal
    make -B MODE=aspace

运行示例：

    qemu-system-riscv64 -machine virt -bios default -m 128M -smp 1 -nographic -kernel build/context-paging/kernel.elf

其他模式替换对应ELF路径。测试结束后内核可能保持等待状态，
应根据串口成功标记、异常信息和ELF检查联合判定结果。

## 六、验收证据

- docs/evidence/H2_CONTEXT_PAGING/summary.json
- docs/evidence/H2_CONTEXT_PAGING/manifest.json
- docs/evidence/H2_CONTEXT_PAGING/regression/

最终测试目录：build/h2-02c-20261213T141633035834Z。
归档包含最终成功回归的构建日志、符号表、串口日志及哈希清单。
此前编译失败及重复测试不计入本次正式验收数量。

## 七、当前能力边界

context及context-paging采用独立内核测试入口，
未完成正式B调度器和真实用户态调度路径的联合运行验收。
本轮QEMU未挂载块设备，不作为块设备或文件系统验收。

## 八、下一阶段

- 接入正式内核中断向量、硬件定时器及Idle唤醒。
- 接入正式用户Trap及用户态返回路径。
- 用户态时钟事件由A重装定时器，B回调负责计时和抢占，禁止重复计时。
- 验证真实用户态时间片抢占及Fork父子双返回。
- 验证Wait、Exit、Sleep及资源回收。
