# A3：启动期块写轨迹交接

## 实现
include/kernel/trace.h声明事件接口，drivers/trace.c输出事件。
drivers/trace_codec.c实现512字节Base64及CRC-32/IEEE。
CONFIG_BLOCK_TRACE默认关闭；启用时在块写完成检查通过后输出WRITE_OK。
数据来自提交前复制的驱动bounce buffer，在完成后、复用前编码。
提交后的写错误输出WRITE_ERROR；参数错误等未提交请求不计成功写。
当前单核同步路径在关中断、无并发和不持有设备/fs/file锁条件下输出。
不得直接推广到并发或生产调度环境。

## 事件格式
@@LITHE1 前缀的单行JSON。
BOOT、WRITE_OK、WRITE_ERROR、MODEL_FENCE、TRACE_END。
schema和trace_version为1，seq从1连续，成功write_index从1连续。
WRITE_OK包含512字节的684字符Base64、CRC32、扇区号及长度。
TRACE_END的event_count包含结束事件自身。
错误码字段使用负errno的正数幅值。
目前phase=NONE、txn_id=0；尚未提供C事务上下文接口。

## 配置边界
当前轨迹测试通过QEMU fw_cfg接收主机提供的run_id和boot_id。
读取实现为drivers/trace_host.c，入口为trace_begin_host()。
主机提供两个原始字节文件：

- opt/litheos/run_id
- opt/litheos/boot_id

每个标识长度为1至63字节，仅允许ASCII字母、数字、下划线、点和短横线。
文件不包含结尾NUL或换行。标识缺失或非法时在块设备初始化前失败停止。
当前使用固定QEMU virt平台，fw_cfg MMIO基址为0x10100000。
分页模式在轨迹测试配置下提供对应的内核读写映射。
check_block.py使用结果目录名称作为run_id，测试模式作为boot_id。
BOOT记录构建时Git HEAD；未提交源码由回归manifest的哈希补充。
disk_version=0表示未格式化测试盘，不能当作FS格式V1镜像。
已实现轨迹标识的fw_cfg读取；尚未实现完整通用启动配置、
运行时DTB设备发现或全系统通用事件生产器。
普通MODEL_FENCE日志仍保留；JSON事件与普通日志可区分。
模型屏障不代表真实硬件flush或任意掉电保证。
TRACE_END只标记输出结束，不把含WRITE_ERROR的轨迹变成有效成功轨迹。

## 验收
- A3收尾阶段增加20项fw_cfg配置边界测试，裸地址和分页模式各10项。
- 覆盖标识缺失、空文件、超长、非法字符、内嵌NUL及合法长度边界。
- 合法标识核对轨迹及磁盘镜像；非法标识核对预期失败及磁盘未改变。
- Base64和CRC32与Python标准库比对，32组样本通过。
- 块设备12项回归及完整磁盘镜像核对通过。
- 裸地址与分页轨迹各15事件、12成功写、1模型屏障。
- 每次写入快照均与独立生成的当次内容比对，包含被后续覆盖的数据。
- 12种损坏轨迹样本被拒绝；4项校验器单元测试通过。
- 裸地址与分页的提交后写超时均输出WRITE_ERROR，驱动失败后拒绝继续操作。
  超时注入抑制软件完成观察，设备可能已经写盘，不宣称未发生写入。
  校验器将该轨迹判为TRACE_INVALID，不纳入纯前缀正确性证明。

## 复现入口
python3 -B tools/check_block.py
python3 -B tools/check_trace_host.py
python3 -B -m unittest discover -s tests -p test_write_trace.py -v
python3 tools/check_write_trace.py <serial.log>

check_block已对两项正常轨迹进行协议和逐次payload验证。
codec、损坏样本批测及写超时的本次辅助命令不全是独立持久脚本；
已有命令和结果按实际生成情况归档，不宣称全部一键复现。
写超时构建模式为block-write-trace-timeout及其-paging版本。
上述写超时证据来自早期轨迹版本；当前版本复现时还需提供两个fw_cfg标识文件。
本轮64项收尾回归不包含另外两项轨迹写超时注入。

## 消费方与限制
tools/check_write_trace.py只支持A当前五种事件和NONE上下文。
未来加入OP/TX/RECOVERY或其他profile时须扩展并测试，不能直接用于完整事务轨迹。
B负责主机采集、切点镜像重建和恢复驱动；C负责磁盘格式及事务语义。
本轮不包含这些模块，不宣称已完成崩溃恢复实验。

## 证据
docs/evidence/A3_WRITE_TRACE/。
block中manifest记录实际回归源码哈希及运行基线。
写超时用例早于最终正常回归；后续主要增加主机校验测试。
归档仅包含日志和JSON，不包含磁盘镜像、ELF或缓存。

## A3收尾补充证据

- docs/evidence/A3_CLOSE/block/
- docs/evidence/A3_CLOSE/trace-host/
- docs/evidence/A3_CLOSE/trace-validator/

原始A3_WRITE_TRACE证据保留，收尾证据单独归档。
