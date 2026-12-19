# 无日志 mkdir 第一次写后反例

解压镜像 SHA256 为 9daa14744eacdccf410cbc506c6fdc1346ae9e5c303c26b259b1c6aee9582586。恢复前后逐字节相同。inode 2 引用块 61，位图仍标为空闲，fsck 报 F05。

使用本轮固定 A 的 fsck，在新的临时目录执行以下命令。预期 fsck 退出 1。

    sample=docs/phase4/integration/b410/counterexample
    tmp=$(mktemp -d)
    gzip -dc "$sample/mkdir-cut-1.img.gz" > "$tmp/cut.img"
    sha256sum "$tmp/cut.img"
    python3 -B /tmp/b410-final/tree/tools/fsck/main.py --image "$tmp/cut.img" --expect "$sample/expect.json" --json "$tmp/check.json"
