import struct
import hashlib
import os

# 1. 创建 16MB (32768 个 512 字节块) 的全零文件
img_path = "base.img"
if not os.path.exists(img_path):
    with open(img_path, "wb") as f:
        f.write(b'\x00' * (16 * 1024 * 1024))
    print("Created 16MB base.img")

# 2. 根据契约准备 Superblock (第 1 块，偏移 512 字节)
# 16 个 uint32_t，小端序 '<16I'
superblock_fields = [
    0x4c495448, # magic = 'LITH'
    1,          # format_version
    512,        # block_bytes
    32768,      # total_blocks
    256,        # inode_count
    20,         # inode_start
    32,         # inode_blocks
    52,         # bitmap_start
    8,          # bitmap_blocks
    60,         # data_start
    2,          # log_commit
    3,          # log_desc
    4,          # log_payload
    16,         # log_capacity
    1,          # root_ino
    0           # features
]
# 打包为 64 字节
sb_data = struct.pack('<16I', *superblock_fields)

# 读取文件，定位到偏移 512 字节（第 1 块）写入
with open(img_path, "r+b") as f:
    f.seek(512)
    f.write(sb_data)
    # 契约要求 508-511 字节是 CRC32，我们这里先留空（填0），或者你后面再加
    f.seek(512 + 64) # 跳到 64 字节之后（保留区域）
    f.write(b'\x00' * (512 - 64)) # 填充剩余的 448 字节

print("Superblock written to block 1.")

# 3. 计算并打印整个镜像的 SHA256
with open(img_path, "rb") as f:
    sha256 = hashlib.sha256(f.read()).hexdigest()
print(f"Image SHA256: {sha256}")
