#ifndef LITHEOS_CONSOLE_H
#define LITHEOS_CONSOLE_H

/*
 * C Console 文件对象契约（第三阶段，交付 B）。
 * 基于 A 的 UART RX 候选 feat/a-p3-uart-rx@721d762（include/kernel/uart_rx.h）。
 * 完整交接见 docs/handoff/C_P3_CONSOLE_FILE_CONTRACT.md。
 *
 * 构造：file_new_console(mode, out)
 *   mode == 0 (O_RDONLY)：仅输入
 *   mode == 2 (O_RDWR)  ：输入 + 输出
 *   其他模式（含 O_WRONLY）返回 -EINVAL。
 *   成功时 *out 获得 ref=1 的文件对象；失败时 *out 不变，
 *   文件池耗尽返回 -ENOMEM。
 *
 * 读写：console_read / console_write（见函数注释）。
 * 引用：file_get / file_put（与文件层共用）；末次 put 即关闭，
 *       console 对象无 inode 释放、无额外 close 调用、无待释放资源。
 *
 * 锁：console_read 可能阻塞。调用方（B）必须先经 fd_get 取得文件引用、
 *     释放 FD 表自旋锁之后再调用；Console 层不跨阻塞读持有
 *     io_mutex/fs_lock/buffer 锁。
 */

#include <kernel/fs.h>
#include <stddef.h>
#include <stdint.h>

int file_new_console(uint32_t mode, struct file **out);

/*
 * 从 Console 读取（UART RX 环）。ubuf 为用户态地址，Console 层负责
 * 范围检查与 256B 内核弹跳的分段 copy-out。
 * 返回实际读得字节数（>0）；n>0 且环为空时阻塞直到有输入；
 * n=0 返回 0（仍校验 fd/type/mode）。允许短读。
 * Console 无共享 offset（f->offset 恒 0），无 EOF：n>0 不会返回 0。
 * 错误码：-EBADF、-EINVAL、-EPERM（无当前进程/用户地址空间）、
 * -EFAULT（用户范围无效；已读到的环内字节被消费，无文件状态副作用）、
 * -EAGAIN（RX 未初始化，UART_INPUT=1 构建中不会发生）。
 */
int console_read(struct file *f, void *ubuf, size_t n);

/*
 * 向 Console 写入（UART TX）。ubuf 为用户态地址，Console 层负责
 * 范围检查与 copy-in，按 128B 短段输出（单 hart 短段不可抢占）。
 * 返回写入字节数；n=0 返回 0；中途 copy-in 失败时返回已完成的
 * 正字节数，仅一字节都未完成时返回负错误
 * （-EBADF/-EINVAL/-EPERM/-EFAULT）。
 */
int console_write(struct file *f, const void *ubuf, size_t n);

#endif
