import struct
import hashlib
import os
import zlib

img_path = "base.img"
if not os.path.exists(img_path):
    with open(img_path, "wb") as f:
        f.write(b'\x00' * (16 * 1024 * 1024))
    print("Created 16MB base.img")

# 1. 写 Superblock (Block 1, 偏移 512)
superblock_fields = [
    0x4c495448, 1, 512, 32768, 256, 20, 32, 52, 8, 60, 2, 3, 4, 16, 1, 0
]
sb_data = bytearray(struct.pack('<16I', *superblock_fields))
# 补齐到 512 字节（包含最后 4 个字节的 CRC 占位符）
sb_data.extend(b'\x00' * (512 - len(sb_data)))
# 计算完整的 512 字节的 CRC32
crc = zlib.crc32(sb_data) & 0xffffffff
# 把算出来的 crc 覆盖到最后 4 个字节
struct.pack_into('<I', sb_data, 508, crc)

with open(img_path, "r+b") as f:
    f.seek(512)
    f.write(sb_data)

# 2. 初始化 Bitmap (Block 52-59, 占用 0-60 位)
bitmap = bytearray(4096) # 8 块 * 512 字节
# 把前 61 个 bit 置为 1（即前 8 个字节全 1，第 9 个字节的前 5 个 bit 为 1）
for i in range(61):
    bitmap[i // 8] |= (1 << (i % 8))
with open(img_path, "r+b") as f:
    f.seek(52 * 512)
    f.write(bitmap)

# 3. 初始化 Inode 表 (Block 20-51)
# Inode 0 保留为全 0
# Inode 1 是 Root 目录
root_inode = struct.pack('<HHI8III4I',
    2,      # type=2 (目录)
    1,      # nlink
    0,      # size (初始为空)
    60,     # direct[0] = 60
    0, 0, 0, 0, 0, 0, 0,  # direct[1-7]
    0,      # indirect
    0,      # generation
    0, 0, 0, 0  # reserved
)
# 此时 Inode 1 的结构体大小为 64 字节，偏移在 Block 20 的第二个 64 字节处
with open(img_path, "r+b") as f:
    f.seek(20 * 512 + 64)
    f.write(root_inode)

# 4. 初始化 Root 目录数据 (Block 60)
root_dir_data = bytearray(512)
# 写入 "." 和 ".."
# 结构：ino(4B) + name[28]
struct.pack_into('<I28s', root_dir_data, 0, 1, b'.')
struct.pack_into('<I28s', root_dir_data, 32, 1, b'..')
# 更新 size 为 64 字节
with open(img_path, "r+b") as f:
    f.seek(60 * 512)
    f.write(root_dir_data)

# 更新 Root 目录大小
with open(img_path, "r+b") as f:
    f.seek(20 * 512 + 64 + 4) # 跳过 type 和 nlink，定位到 size 字段
    f.write(struct.pack('<I', 64))

print("Formatted base.img with Root directory and Bitmap.")
with open(img_path, "rb") as f:
    sha256 = hashlib.sha256(f.read()).hexdigest()
print(f"Image SHA256: {sha256}")
