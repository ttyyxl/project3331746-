# C 第三阶段第五次交付接口

供 B 在 dev-C-p3-console 上集成。C 的上一个已发布版本为 aaef53045050460616314f94d01199317ecbcdbb。B 消费端核对版本为 ef29210fef3a5f020055439d43fba074eb8c08fc，记录为 0036f316e3d91e75b1611b43ad8cac20a3e8c886。B 之前完成的紧凑 ELF、串口与 ps 独立验证不计入本次 C 结果。

## 接入顺序

1. 由 B 保留 fd 预留、用户内存检查、安装、失败回收及系统调用。kernel/syscall.c 的 sys_open 目前提前拒绝 O_CREATE 和 O_TRUNC，请移除这条拒绝后传完整标志。创建和截断前先预留 fd，避免 EMFILE 时已经改盘。C 会先预留全局文件槽，失败返回 -ENFILE。
2. 对已有消费者，fs_open_at(cwd, path, mode, &f) 的低两位为 FS_FILE_READ=1、FS_FILE_WRITE=2、读写=3，允许附加 O_CREATE 和 O_TRUNC。直接使用用户标志时调用 fs_open_flags(cwd, path, flags, &f)，低两位为 0、1、2。两种表示切勿混用。file_new_inode 使用 O_RDONLY、O_WRONLY 或 O_RDWR，成功取得独立引用。旧 fs_open 和 fs_open_create 继续保留。
3. fs_lookup_dir 返回新引用，交由调用者 inode_put。fs_mkdir_at 与 fs_unlink_at 支持相对路径。后者只删普通文件，目录返回 -EISDIR。绝对路径忽略 cwd，空 cwd 默认根。只读打开目录后使用 file_getdents，cap 与返回值均按条目计，offset 按盘上槽计。跳过空槽，返回点项。共享打开对象共享偏移。file_stat 输出版本 1。沿用现有 dirent_v1 大小 40、自然对齐 4，未更改 ABI。
4. pipe_create 同时交付两个文件引用。file_read、file_write 使用内核缓冲区。dup 和 fork 仅 file_get，最后一次 file_put 才关闭端点。include/kernel/pipe.h、kernel/pipe.c、kernel/pipe_file.c 逐字沿用 B 的 0036f31，联合构建只链接一份。Console 用户地址继续走 B 已有 console_read 和 console_write 分支。
5. 旧磁盘 Exec 路径可继续用 fs_open、fs_pread、fs_close。建议改为 fs_exec_open(cwd,path,&ip)、fs_exec_pread(ip,dst,n,off)、fs_exec_close(ip)，执行引用阻止写入与截断。每次调用均检查负错误及 EOF。B 当前 proc_exec_path 仍排除相对路径，p3_console_fixture.py 仍限制 4096 字节。C 的测试程序独立创建真实大文件，可用首轮持久化镜像检查 /bin/app。该镜像不包含完整 Shell 套件。
6. fs_stats 统计当前启动的事务、恢复块和文件写入量。raw_block_writes 直接读取 block_successful_write_count()，包括本次启动该设备所有经驱动确认成功的 512 字节写请求。失败快照全部清零，消费方须校验 version 和 size。目录盘上仍以 32 字节为一槽。

## 可复现验证

在全新工作树使用 RV64 裸机 GCC、QEMU virt、OpenSBI 与 Python 3。旧版工具链按环境决定是否需要 -misa-spec=2.2。验证脚本仅在新目录创建镜像。

```bash
set -eo pipefail
make MODE=bc-fs-probe clean
make MODE=bc-fs-probe C_FILES_VERIFY=1 CC='riscv64-unknown-elf-gcc -misa-spec=2.2'
out=$(mktemp -d)
python3 -B tools/verify_c_files.py "$out/files"
```

第一次启动写入 /bin/app 与 /bin/limit。宿主按目录和索引独立逐字节核对，保留 persisted.img。第二次启动验证 Exec 引用、分段读取、共享偏移、目录分页、容量、截断和回收。两次均检查退出码、串口标记和 A4 结构。summary.json 记录本次构建的 ELF 哈希，调试路径差异可能改变不同构建间哈希。

## 需要 B 实际接入验证

- 用 Shell 执行相对路径创建、覆盖较短文件、目录分页及 ls。测试进程 fd 表已满时已有文件不被截断。
- 用 dup、fork 及多级管道测试超过 512 字节、读端提前关闭与 EOF，确保所有未用端点关闭。
- 用 B 启动器运行大于 4096 字节的用户 ELF，核对用户程序输出和退出码。C 只验证磁盘内容与读取，尚未验证 Shell 到用户程序执行。
- 与 A、B 确认正式挂载入口、用户 dirent 对齐、跨多次 file_write 的整体 EFBIG 预检和生产 trace。单次写入先检查 69632 字节总上限，尚未承诺跨多次调用的整体原子性。
