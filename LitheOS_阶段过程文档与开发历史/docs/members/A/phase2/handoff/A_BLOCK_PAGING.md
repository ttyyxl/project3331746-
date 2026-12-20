# A：分页下块设备轮询交接

本轮新增block-read-paging、block-write-paging独立模式。
内核页表映射QEMU virt的8个virtio MMIO槽位，权限为supervisor RW。
kernel_dma_address检查当前satp匹配已建立的内核页表、
缓冲区权限、连续物理地址及分配器RAM范围。
失败不修改物理地址输出参数。

驱动在TEST_BLOCK_PAGING配置下转换驱动私有DMA页地址，
请求描述符使用物理地址。原裸地址模式保留。
当前不是自动识别任意页表的通用驱动，仍要求单hart、
SIE及sie中断源关闭，页表及缓冲生命周期保持稳定。
调用方提供有效内核缓冲，设备不直接DMA访问调用方缓冲。

四项自动回归全部PASS：block-read、block-write、
block-read-paging、block-write-paging。
每项使用全新测试盘，QEMU退出后核对完整镜像。
只读盘保持不变；可写盘仅扇区2、17、32766按预期改变。
证据：docs/evidence/A_block_paging。
复现：python3 tools/check_block.py。

真实flush仍不支持；MODEL_FENCE不是硬件持久化保证。
设备中断、运行期并发、超时故障注入、结构化写轨迹及
C文件系统联调仍未完成。普通构建未统一接入块设备。
最终提交号以成功上传过程记录为准。
