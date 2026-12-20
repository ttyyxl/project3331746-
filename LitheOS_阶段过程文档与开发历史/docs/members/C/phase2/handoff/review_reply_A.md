# 给 A 的 code review 六条答复

基线：`dev-C-phase2 @ e4972f8`（A 审查的版本）
修复批：`dev-C-phase2 @ 7de9203`（四个 commit：3db3583 / 69583a7 / 29be93c / 7de9203）
答复日期：2026-12-16

---

## 第 1 条：bwrite 忽略 block_write 错误并清 dirty；bread 读盘失败永久循环

**判定：属实，已修复**

### 根因核对（e4972f8）

`kernel/buf.c:50-55`：
```c
void bwrite(struct buf* b) {
    if (b->valid && b->dirty) {
        block_write(b->bno, b->data);   // 返回值被丢弃
        b->dirty = 0;                  // 无论写成功与否都清 dirty
    }
}
```
写失败时 dirty 被清 → 下次永远不会再尝试写，内存修改永久丢失。

`kernel/buf.c:30` 与 `43` 两处：
```c
if (block_read(bno, b->data) < 0) {
    while(1);                          // 无任何诊断输出
}
```
QEMU virtio-blk 实际不太会返回负，但一旦出问题只能靠"开机卡壳"定位，零信息。

### 修复（commit 3db3583）

```c
void bwrite(struct buf* b) {
    if (b->valid && b->dirty) {
        // 调用 A 的写接口；只有写成功才清 dirty，
        // 失败时保留 dirty，下次驱逐会重试写
        if (block_write(b->bno, b->data) == 0) b->dirty = 0;
    }
}
```
bread 两处 `while(1)` 前加 `uart_puts("PANIC: bread 读盘失败\n");`，buf.c 顶部 include `"kernel/uart.h"`。

### 设计决定

读盘失败时仍 panic（`while(1)` + 诊断），不做"return NULL 让调用者处理"的路径——当前无盘故障恢复逻辑，改 return NULL 要同步改 11 个 fs.c 调用点，对裸机内核是过度设计。后续若 A 那边引入 virtio-blk 错误恢复，再升级这条路径。

---

## 第 2 条：固定驱逐末槽无引用/锁，需排除并发/重入

**判定：设计如此，当前被约束排除；已补注释写成契约**

### 安全性论证

驱逐前先 `bwrite(b)`（buf.c:40），所以盘上副本总是最新的，驱逐不丢数据。唯一残余风险是"持有 buf* 的同时嵌套 bread，被驱逐的恰是 bcache[NBUF-1]"——但我逐个审了 fs.c 全部 13 个 bread 调用点（main.c 不直接使用缓存），全部是"bread → 用 → bwrite/丢弃"的同步序列：

| bread 所在函数 | 持有 buf* 期间是否再调 bread |
|---|---|
| bitmap_set / bitmap_clear / bitmap_test | 否（bread 后直接 bwrite 返回） |
| inode_alloc | 否（bread 后直接扫描下一块） |
| inode_by_ino | 否（bread 后 memcpy，指针立即释放） |
| iupdate | 否（bread 后写盘返回） |
| dir_lookup | 否（bread 后读 dirent，指针立即释放） |
| dir_link 两个分支 | 否（bread 后写 dirent，bwrite 返回） |
| fs_mkdir | 否（bread 后清零写 dot，bwrite 返回） |
| fs_unlink 空判定 + 清 dirent | 否（两个 bread 不在同一嵌套层） |
| fs_read 循环 | 否（每次迭代都是新 bread，上一轮指针已丢弃） |
| fs_write 循环 | 否（同上） |

运行时侧：单 hart + 内核态不可重入（无中断驱动的 fs 活动）→ 不存在并发 bread。

**结论**：当前固定驱逐是安全的，靠调用者纪律维持。

### 改进（commit 3db3583）

buf.c bread 函数里补了一段契约注释，明确约束条件，后续改动时必须保持：

```c
// 调用契约：固定槽 + 驱逐写穿，无引用计数与锁。安全性依赖
//    两点（当前均成立，改动时必须保持）：
//    1) 单 hart 且内核态不可重入，不存在并发/重入的 bread；
//    2) 调用者不得在持有 buf* 期间再发起 bread（嵌套调用
//       可能恰好驱逐 bcache[NBUF-1] 使该指针失效）。fs.c 全部
//       调用点均为"bread -> 用 -> bwrite/丢弃"的同步序列。
```

若将来引入多核或中断驱动的 fs 活动，需改为 LRU + 引用计数的完整缓存管理器。

---

## 第 3 条：unlink 对目录只查/只收首块

**判定：属实，已修复**

### 根因核对（e4972f8）

`kernel/fs.c:433-444` 空判定：
```c
// 目录为空的判定：首块 slot 2..15 全部 ino == 0
// （dir_link 总是先填满首块再扩容，扫首块即完备，与 size 无关）
if (ip->disk_inode.type == 2) {
    b = bread(ip->disk_inode.direct[0]);   // 只扫 direct[0]
    ...
}
```

`kernel/fs.c:458-464` 块回收：
```c
// 2) 回收数据块（目录至多 direct[0] 一块；文件最多 8 块）
if (ip->disk_inode.type == 2) {
    if (ip->disk_inode.direct[0] != 0) block_free(ip->disk_inode.direct[0]);
}
```

但 `dir_link:248` 明明支持目录扩容到 direct[1..7]：
```c
if (dp->disk_inode.size >= 8 * 512) return -ENOSPC;    // V1 目录上限 4KB
```

所以当一个目录首块被清空、但已扩容的 direct[1..7] 仍有 dirent 时：
- 空判定只扫 direct[0] → 误判"空" → unlink 成功
- 回收只收 direct[0] → direct[1..7] 泄漏

当前公开 API 下子目录无法扩容（create/mkdir 只链入 root），所以这个 bug 一直没被触发。但 main.c test 7 用 `dir_link(d2, "inner", 1)` 制造了一个非空子目录 `/d2`，它是通过"首块非空"被挡在 -ENOTEMPTY 之外的——如果有人（或将来的 API）在扩容块里加了项再把首块清空，就会触发误判。

### 修复（commit 69583a7）

空判定扫全部 8 个直接块，首块跳过 "." / ".."（slot 0/1），扩容块扫全部 16 槽：

```c
if (ip->disk_inode.type == 2) {
    for (i = 0; i < 8; i++) {
        if (ip->disk_inode.direct[i] == 0) continue;
        b = bread(ip->disk_inode.direct[i]);
        de = (struct disk_dirent_v1 *)b->data;
        for (j = (i == 0) ? 2 : 0; j < 512 / sizeof(struct disk_dirent_v1); j++) {
            if (de[j].ino != 0) { r = -ENOTEMPTY; goto out; }
        }
    }
}
```

块回收统一扫 8 块（目录与文件都最多 8 个直接块）：

```c
for (i = 0; i < 8; i++)
    if (ip->disk_inode.direct[i] != 0) block_free(ip->disk_inode.direct[i]);
```

---

## 第 4 条：忙碌检查未覆盖 cwd

**判定：属实，当前不可达；属 B 联调范围**

### 核对（e4972f8）

`kernel/fs.c:423-428`：
```c
for (i = 0; i < MAX_INODES; i++) {
    if (file_table[i].ref > 0 && file_table[i].ip == ip) {
        r = -EBUSY;
        goto out;
    }
}
```

只扫 `file_table[]`。但本分支（dev-C-phase2）没有进程表、没有 PCB、没有 cwd——B 的 `dev-B-phase3` 里才有进程/cwd 实现，且 cwd 确实持有 `struct inode*`（我们在 C_FS_API_SYNC.md 第 3 节写了 PCB 要存 cwd 引用）。

### 后续处理

等 B 把 PCB/cwd 合进 main 后，在上面这段循环里加一行"扫所有进程的 cwd inode 是否匹配 ip"即可。改动廉价，但当前分支无进程上下文，无法独立实现。这条留到 B 联调合入后处理。

---

## 第 5 条：tests 在普通启动路径 + dir_link(d2,"inner",1) 是 hack

**判定：属实，有意为之；当前团队流程是"启动即自检"**

### 核对（e4972f8）

`kernel/main.c:239-247`：
```c
// 7) 非空目录 unlink 必须失败：先 mkdir /d2 再借内部接口塞一项
//    （本阶段还没有"在子目录里建文件"的能力，只能用 dir_link 制造条件）
if (fs_mkdir("/d2") == 0) {
    struct inode *d2 = namei("/d2", 0, name_buf);
    if (d2) {
        dir_link(d2, "inner", 1);   // hack：把根 inode 链进 d2
        inode_put(d2);
    }
}
```
/d2 在整个 main.c 里从未被删除——双启动验证需要它跨重启存活，所以 hack 进来的 inner（ino=1，根）也是故意保留。这段代码只在本阶段验证块里用，不会泄漏到生产路径。

### 关于"隔离到专用测试模式"

当前团队约定是"干净镜像单次启动即自检"——A/B 也是把验证块直接写进 `kernel/main.c` 启动路径。改 `#ifdef TEST_FS` 门控可以做，但需要团队统一决定是否切换到"测试二进制与正式二进制分离"的模式，否则只有 C 单边隔离、A/B 仍走启动即自检，流程会分裂。

### 收尾计划

本阶段所有联调接口交付后，main.c 里的 tests 1–19 整块删除。在此之前维持现状。

---

## 第 6 条：create/mkdir 缓存槽失败回滚需补测

**判定：回滚已实现；create 路径已被 test 14 隐式覆盖；mkdir 缺专项断言 → 已补**

### 回滚实现核对（e4972f8）

create（fs.c:294-322）：
```c
ino = inode_alloc();
if (ino == 0) return 0;
ip = inode_by_ino(ino);
if (!ip) {
    inode_release(ino);     // ← 回滚：释放已分配的 inode
    return 0;
}
```

mkdir（fs.c:349-356）：
```c
ino = inode_alloc();
if (ino == 0) return -ENOSPC;
ip = inode_by_ino(ino);
if (!ip) {
    inode_release(ino);     // ← 同分支回滚
    return -ENOSPC;
}
```

### 已有覆盖（create）

test 14（main.c:351-368）：root 常驻 1 槽 + 持有 31 个 inode = 32 槽占满，`create("/s99", 1)` 必须失败，释放后 create 必须恢复——这条正是 `inode_alloc 成功 + inode_by_ino 失败 + inode_release 回滚` 的完整路径。"释放后 create 恢复" 直接证明回滚没有泄漏。

### 缺失（mkdir）

test 14 对 mkdir 没有同路径断言。已补（commit 29be93c）：

```c
// 在"PASS: 缓存满 create 已拒绝"之后加：
if (fs_mkdir("/m99") != 0) uart_puts("PASS: 缓存满 mkdir 已拒绝\n");
else uart_puts("FAIL: 缓存满 mkdir\n");

// 在 "T15a: 清理 /s* 32 项" 之前加：
if (fs_mkdir("/m99") == 0) {
    if (fs_unlink("/m99") == 0) uart_puts("PASS: 释放后 mkdir 恢复\n");
    else uart_puts("FAIL: 释放后 mkdir 删除\n");
} else uart_puts("FAIL: 释放后 mkdir\n");
```

干净镜像单次启动新增两行 PASS：
```
PASS: 缓存满 mkdir 已拒绝
PASS: 释放后 mkdir 恢复
```

---

## 改动汇总

| commit | 改动 | 对应 review |
|---|---|---|
| 3db3583 | bwrite 写失败保留 dirty；bread 失败打印诊断；buf.c 补驱逐契约注释 | #1 + #2 |
| 69583a7 | fs_unlink 空判定扫 8 块；块回收统一扫 8 块 | #3 |
| 29be93c | test 14 补 mkdir 缓存满回滚与恢复断言 | #6 |
| 7de9203 | docs/evidence/C_stage2_upload5/ 构建与双启动验收日志 | 证据留存 |

未改动：#4（cwd 忙碌，属 B 联调范围）、#5（tests 隔离，团队流程决策 + 本阶段收尾删除）。
