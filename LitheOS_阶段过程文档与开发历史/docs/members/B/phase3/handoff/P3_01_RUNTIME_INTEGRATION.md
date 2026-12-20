# P3-01用户态运行库集成交接

内核基线：d54100ce3adb6725002fb0f985df601712332641。
B来源提交：5a5371f80358bb6276c468a13fb69e0e8b321dd6。
独立集成分支：integration/p3-01-runtime。

接入getpid、sleep、uptime、ps和exit五个wrapper，以及经exit返回的crt0。
根Makefile为init及Exec目标ELF补齐运行库链接、头文件路径与构建依赖。
不修改Loader、Trap、进程管理或正式SYS_EXEC分发。

Ubuntu RV64/QEMU隔离验证通过：原init退出7，syscall_probe退出0，
Exec专项四次替换及回收验证通过并退出42。
运行库契约测试、用户ELF构建与静态检查通过。
证据及源码哈希见../evidence/P3_01_RUNTIME/。

B原始P3-01说明保留为来源记录，其中静态验收边界属于原交付状态；
本次A侧原始串口记录补充了五个wrapper的实际执行验证。
不据此声明P3-02全部完成、磁盘Exec、文件系统或非空FD/cwd验收通过。
本次未新增argc/argv专项运行测试，既有Exec专项仍按原范围验收。
H2已收尾，本轮使用独立P3集成记录，不继续递增H2上传编号。
