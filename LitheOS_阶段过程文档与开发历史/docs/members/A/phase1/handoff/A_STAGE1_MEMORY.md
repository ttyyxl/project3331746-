# A 第1阶段：启动与内存基础交接

## 范围与状态

本阶段由成员A实现启动基础、UART、panic、中断状态控制、
物理页分配、Sv39页表基础、未激活地址空间管理、用户复制、
地址空间深复制、堆调整及内存统计。

复用的B01公共头文件来自成员B提交38c9fa1，
不计作A独立实现。未实现B的进程、调度或syscall。

本文件创建时，本轮代码尚未提交或推送；
最终交付提交号以成功上传过程记录为准。

## 公共接口

include/kernel/mm.h：
- page_init、page_alloc、page_free、page_free_count
- as_create、as_destroy、as_clone
- as_map_zero、as_unmap、as_satp
- as_heap_init、as_resize_heap
- mem_stats

include/kernel/uaccess.h：
- uaccess_check、copyin、copyout、copyinstr

早期平台接口位于：
- include/kernel/arch.h
- include/kernel/uart.h
- include/kernel/panic.h

## 使用前提与资源归属

- 单hart，启动期完成page_init后才能分配内存。
- 页分配返回清零页；耗尽返回NULL。
- page_free只接受调用者仍拥有的已分配页。
- aspace结构由A私有，消费者仅持有指针。
- 当前地址空间不能已在satp中激活，修改期间不得并发使用。
- as_create分配独立root和trapframe；失败清理资源，*out=NULL。
- 用户页由aspace拥有；unmap释放用户页及空中间表。
- destroy回收其私有用户页、trapframe和页表。
- clone深复制用户页并保留权限；复制用户寄存器，不复制kernel_*。
- 当前没有共享trampoline映射；加入后必须扩展clone/destroy。
- as_satp只编码值，不写CSR；不能将当前地址空间直接用于用户返回。

## 用户访问约定

- 用户范围[0x1000,0x40000000)，页面4096字节。
- as_map_zero/as_unmap要求页对齐及合法完整范围。
- U_READ/U_WRITE/U_EXEC为项目权限，不是PTE位。
- 写映射必须同时具备读权限；拒绝W+X。
- copyin/out预校验整个用户范围，校验失败不部分复制。
- 非零长度检查范围、溢出、映射及权限。
- 零长度copy/check不访问用户地址，但aspace等接口参数仍须有效。
- copyinstr逐页寻找NUL；cap包含NUL。
- 字符串失败时目标缓冲可能已改变，不可使用其内容。
- 内核源/目标缓冲必须由调用者保证有效。
- 当前通过物理地址访问页面；启用分页后须保证物理访问路径可用。

## 堆接口补充：须通知B

新增as_heap_init(as, elf_end)作为契约配套接口，
由B在ELF映射完成后调用；A负责对齐和范围检查。
不得由B直接修改A私有heap_start/brk。

堆上界为0x3fffb000，即4页用户栈和1页guard以下。
初始化检查堆区没有既有映射；后续不得用普通map/unmap
破坏已经建立的堆布局。

resize成功返回旧brk，失败保持brk和输出参数不变。
缩小仅释放完全离开有效堆的页；保留页内旧字节不保证重新清零。
B负责syscall接入，A不实现用户sbrk调用流程。

该新增初始化接口尚无B正式接受或消费者联调证据。

## 内存统计口径

meminfo_v1使用B01唯一公共定义，version=1、size=40。
total_pages为当前分配器管理页数，不是机器全部RAM页数。
allocated_pages=total_pages-free_pages。
alloc_failures统计page_alloc因耗尽返回NULL的次数，
包括测试触发的失败，达到UINT64_MAX后饱和。

mem_stats接收有效内核输出指针，不直接接受用户指针。
B通过内核临时结构和copyout接入syscall。

## 当前内存限制

固定QEMU 128 MiB假设，管理kernel_end对齐后至0x87000000。
顶部16 MiB临时保留以避开当前DTB。
尚未解析DTB内存、完整长度及保留表，未完成通用平台核验。

## 验证

本轮七种模式综合检查输出：
PASS normal
PASS page
PASS pt
PASS aspace
PASS double-free
PASS invalid-free
PASS panic
Stage 1 regression: ALL PASS

各模式可通过make MODE=<模式> run复现，normal为默认。
检查脚本逐次观察15秒后结束QEMU，核对成功或预期panic文本；
这是启动输出验证，不是完整机制形式证明。

aspace专项包含：
- 映射、取消、重叠与空洞预检查、销毁回收。
- 创建和映射低内存回滚。
- 跨页copy、权限拒绝、非法第二页不部分复制、字符串。
- clone内容/权限/资源独立和低内存回滚。
- 堆增长、缩小、guard边界及低内存回滚。
- 统计结构、页数变化和分配失败计数。

## 未完成与后续

未启用硬件分页，未执行真实U模式隔离测试。
trampoline、trap汇编、用户返回、时钟和设备中断尚未实现。
virtio-blk和独立fsck尚未实现。
B的锁/调度/进程消费者联调尚未验收。
此阶段不能标记为团队完整v0.1已通过。

本轮代码和测试步骤由AI辅助提供，成员A实际执行验证。
