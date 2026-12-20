# A/B绑定与用户返回交接

A基础源码：e8af4bf；B进程与绑定源码：13dfb51。
新增A封装：arch/riscv/proc_return.c。
复现入口：python3 tools/check_ab_return.py。

实际验证：bind、return均PASS。
使用真实A分配器、地址空间和B自旋锁、内核栈及绑定实现。
handler实际SP位于B拥有的一页内核栈内，且16字节对齐。
两次U模式ecall往返及返回值恢复通过。

arch_user_return仅通过proc_kstack_top、proc_aspace、
proc_trapframe取得资源，并核对as_trapframe匹配性。
调用者必须维持进程、地址空间及内核栈生命周期。

这是隔离构造测试，使用B私有预留函数仅用于测试。
没有设置RUNNING或proc_current，没有实现调度、exec或exit。
C用户trap handler仍为测试实现，未接入正式syscall分派。
当前测试关闭中断源，不验证正式时钟调度路径。

A2未合并B生产代码；proc_return.c暂不加入普通Makefile，
需要B新版公共头文件、实现和正式trap handler配套链接。
脚本固定读取双方提交，不代表整分支集成完成。

证据位于docs/evidence/A_stage2_ab_return。
最终上传提交号见对应成功上传过程记录。
