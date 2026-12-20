# P3-02用户态启动集成交接

基线：beecb00d04bcd817e1bdbe3cd32865a189dbad4c。
B来源：f0f4896f639911b0ee279ef401c775b7d98fa94d。
选择性接入12个实现和测试文件，不合并整个B分支。
未导入生成的asm_offsets.h、个人上传记录及旧补丁操作说明。

phase3为现有normal启动源码组合的别名，沿用A的init_image.S嵌入、
分页、块设备初始化、Trap、定时器及调度路径，不恢复旧CONFIG_PHASE3方案。
用户init验证BSS、getpid、uptime、sleep、ps并退出7。
Loader增加入口对齐检查及段元数据快照，保持最终权限、栈和回滚契约。

Ubuntu隔离验收：Loader Host测试、phase3、normal、Exec专项、
INIT_VERIFY回滚和回收探针，以及原有11组回归均通过。
应用补丁后源码逐文件核对与固定受测版本一致。
证据及源码哈希：../evidence/P3_02_USER_BOOT/。

B原P3-02文档描述过独立CONFIG_PHASE3启动及旧嵌入方式，
与合并后的固定版本不一致，因此本次以此交接说明为准。
本轮不接入C文件系统，不启用正式磁盘SYS_EXEC，
不声明非空FD/cwd、常驻init、Shell或更广泛argv验收完成。
