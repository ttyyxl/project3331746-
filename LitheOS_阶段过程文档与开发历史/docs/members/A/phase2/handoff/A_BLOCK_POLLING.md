# A：virtio-blk 启动期轮询接口交接

公共声明：include/kernel/block.h。
实现：drivers/virtio_blk.c。
复现：python3 tools/check_block.py。

已实现block_init、block_get_caps、block_read、block_write、
block_flush及storage_fence。

当前限定单hart、分页关闭、SIE及sie中断源关闭的启动期使用。
page_init必须先完成。固定扫描QEMU virt的8个MMIO槽位，
要求唯一现代MMIO v2块设备，协商VERSION_1及只读属性。
使用8项split队列、单请求同步轮询和驱动私有DMA缓冲。
调用方提供有效的512字节内核缓冲，不接受用户指针。

初始化成功保留4页驱动内存，重复初始化不重复分配。
范围外及NULL缓冲返回EINVAL，只读设备写入返回EPERM。
超时返回ETIMEDOUT并停用后续请求；其他异常按路径返回EIO。
可能仍被DMA访问的页不释放、不重用，不提供自动重置恢复。
超时阈值暂按主机已核对的10 MHz时钟设置，未解析启动DTB。

profile固定model-ordered-512，512字节原子性是实验模型，
不是设备硬件保证。flush_supported=false；真实block_flush
返回ENOTSUP。storage_fence核对同步请求完成并输出MODEL_FENCE，
不是介质flush；当前文本尚非契约中的结构化trace事件。
写请求完成不得解释为任意硬件掉电安全。

已验证只读拒绝写入、非法参数、12次读取及队列环回、
12次写后读回、源缓冲保持、请求后页数稳定。
自动脚本使用全新16 MiB测试盘，等待QEMU完全退出后
核对整个镜像：只读盘不变，可写盘仅2、17、32766扇区变化。
本次自动回归两项全部PASS，日志和哈希已归档。

尚未完成分页运行、设备中断、sleep/wakeup接入、超时故障注入、
真实设备I/O错误测试、结构化写轨迹及C文件系统消费者联调。
初始化分配失败清理代码存在，但尚未专项注入测试。
实现目前只纳入block-read/block-write测试模式，普通构建不链接它。
C可评估启动期接入，不应当作完整运行期驱动验收通过。

证据：docs/evidence/A_block_polling。
最终提交号见成功上传过程记录。
