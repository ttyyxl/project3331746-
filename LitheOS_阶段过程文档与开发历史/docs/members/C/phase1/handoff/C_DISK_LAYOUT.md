# C 模块磁盘格式与镜像说明

## 1. 基础信息
- 磁盘总大小：16 MiB (32768 * 512 字节)
- 块大小：512 字节
- 当前脚本：`tools/mkfs/mkfs.py`
- 生成镜像 SHA256：7aa9e15d9731a265d6136ecd8f837837cd4a0c97318f9f222037f37c307ce283


## 2. 区域划分
- Block 0: 保留
- Block 1: Superblock
- Block 2-19: 日志区
- Block 20-51: Inode 表
- Block 52-59: Bitmap 位图
- Block 60: Root 目录数据（包含 "." 和 ".."）
- Block 61-32767: 空闲数据区

## 3. 当前镜像预期状态
基于 `mkfs.py` 生成的 `base.img`，预期如下：
1. Superblock 包含正确的 Magic (LITH) 和 CRC32 校验。
2. Bitmap 中 Block 0-60 均被置为 1（已分配）。
3. Inode 1 为 Root 目录 (type=2)，指向 Block 60。
4. Block 60 内包含 2 个目录项：`.` (ino=1) 和 `..` (ino=1)。
5. 无其他普通文件，目录树为空。

A 的 fsck 可以基于以上预期进行独立解析验证。
