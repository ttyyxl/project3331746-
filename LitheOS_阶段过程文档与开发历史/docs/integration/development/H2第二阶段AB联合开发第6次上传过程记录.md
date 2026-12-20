# H2第二阶段AB联合开发第6次上传过程记录

## 固定版本与上传结果

- 分支：H2；远程：GitHub origin。
- 上一固定版本：688e0aa6fdc6e48e95e3c65450406b7c989dae7a（H2X5）。
- 本次功能提交：a1047f9c104744a2e68368e3b6ee2dd0854c44df。
- 提交说明：feat: load embedded RV64 init ELF and validate user process lifecycle。
- 功能提交统计：69 files changed, 2207 insertions(+)。
- Ubuntu终端确认普通推送成功，HEAD与origin/H2完全一致。

## 首进程集成

复用已有user/init.c、user/crt0.S和user/user.ld，构建静态RV64 ELF并嵌入内核。
新增ELF加载器，检查格式、程序头、加载范围、入口及权限，拒绝动态ELF、W+X及共享映射页的加载段。
加载器建立独立地址空间及四页RW/NX用户栈，保留一页未映射保护页；SP保持16字节对齐，argc为0，argv为空。
通过B的构造接口保留进程槽、绑定地址空间、准备首次运行上下文并发布进程；构造失败释放资源。
normal启动不再只有空队列Idle，而是加载并运行已有首个用户程序。该程序检查BSS清零后返回7，由crt0调用SYS_EXIT。
正常构建不启用INIT_VERIFY；损坏ELF和分配失败注入仅用于探针构建。

## Ubuntu RV64/QEMU验收

1. 首进程隔离启动四组全部通过：normal-diskless、normal-disk、probe-diskless、probe-disk。
2. 探针检查损坏ELF拒绝、逐次分配失败回滚、W^X权限、栈保护页和栈对齐。
3. 真实U-mode执行后退出状态为7；执行页面回收，并观察到退出后八次Idle时钟处理。
4. 原有十一组专项回归全部通过：context、context-paging、h2-irq、h2-irq-paging、h2-irq-fault、h2-idle、h2-idle-paging、h2-user、h2-fork、h2-fork-fault、aspace。
5. h2-irq-fault的非法指令内核异常与PANIC为预期结果；h2-fork-fault验证用户异常退出状态258和页面回收。
6. 补丁应用至正式工作区后，重新编译normal并完成有盘和无盘两组启动确认，均打印Init: user exit status 7。
7. 磁盘测试使用Modern模式及-snapshot，基础镜像哈希保持不变；验收以串口标记为依据，不以超时退出码单独判定。

## C侧复核及工具修复

固定C提交a36614cf2eb241ef6045ea9a4f98d1efe68e485c，独立编译normal、pt均返回0。
本次未合并C文件系统源码。其normal仍有创建/test.txt的启动测试，namei父目录引用约定仍需另行复核。
初版隔离脚本因本地克隆未带入源仓库远程跟踪引用而无法检出C提交；修正版显式获取本地引用后通过验证。
该次失败发生在编译前，未修改正式H2源码；后续首进程与回归测试均由修正后的流程完成。

## 证据与提交前检查

- 验收证据：docs/evidence/H2_INIT_ELF/，共57个文件，含编译、ELF检查、原始串口、补丁、摘要和哈希清单。
- 技术交接：docs/handoff/H2_INIT_ELF.md。
- manifest SHA256：8d96180d84a45145008df33e1265c279c2ac601615b3f0b75148fdd7000a94ff。
- 暂存69个文件，源码、原有用户程序及全部证据SHA256核对通过；git diff --cached --check通过。

## 当前边界与后续事项

本轮为固定QEMU virt、128 MiB、单核RV64环境下的内嵌首个静态ELF加载与退出验收。
首程序执行后退出，执行页面已回收；父进程为空的PCB仍保留为ZOMBIE，并未提供常驻init服务或Shell。
尚未实现exec系统调用或磁盘文件系统ELF加载，非空FD/cwd继承与回收、文件系统写入语义及F12另行联合验收。
include/kernel/asm_offsets.h和tools/__pycache__/仍为本地生成内容，未纳入提交。
本记录在功能提交上传成功后整理，作为独立H2X6文档提交。
