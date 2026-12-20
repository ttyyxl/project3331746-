# A4：位图、inode及块归属检查交接

## 一、交付范围

基于A4第一次功能提交8141fc3继续开发独立只读检查器。
本次增加Bitmap、inode、直接块、间接索引、重复占块及泄漏检查，
并接入原有CLI、Superblock和日志检查流程。

## 二、新增模块

- tools/fsck/bitmap.py：固定保留块检查及位图解析。
- tools/fsck/inode.py：inode解码、长度和块指针检查。
- tools/fsck/ownership.py：引用归属、重复引用与泄漏检查。
- tools/fsck/main.py：统一检查流程及JSON报告。

## 三、主要检查规则

F03：Block 0至59必须在Bitmap中标记为已分配。
Block 60属于初始根目录拥有的数据块，不属于固定保留区。

F04：检查inode类型、长度、保留字段及空闲inode残留字段。
允许空闲inode保留generation；尚未实现跨镜像代际变化验证。

F05：非零数据块及间接索引块必须位于数据区且已分配。
数据区范围为Block 60至32767。

F06：禁止同一inode内部、多个inode之间重复引用数据块，
同时检测索引块与数据块冲突、索引块自引用和共享索引块。

F07：文件长度需要的指针必须存在，未使用的指针必须为零。
普通文件最多8个直接块及128个间接数据块，最大69632字节。
目录最大2048字节，按32字节目录项对齐，不使用间接索引。

F11：比较数据区已分配块和有效引用归属集合。
对无归属的已分配块报告泄漏，对重复引用单独报告F06。
当inode或索引解析不完整时，暂停泄漏判定，避免误报。

## 四、检查顺序

1. 镜像大小、保留块及Superblock检查。
2. Commit、Descriptor及Payload完整性检查。
3. 仅在前置检查通过且日志为空时执行位图、inode及归属检查。
4. 有效已提交事务返回RECOVERY_REQUIRED，等待恢复后重新检查。
5. 当前未完成目录遍历及语义检查，不输出完整文件系统PASS。

## 五、自动化回归入口

    python3 -B tools/check_fsck_super.py
    python3 -B tools/check_fsck_journal.py
    python3 -B tools/check_fsck_bitmap.py
    python3 -B tools/check_fsck_inode.py
    python3 -B tools/check_fsck_ownership.py
    python3 -B tools/check_fsck_e2e.py

## 六、验收结果

| 测试组 | 数量 | 结果 |
|---|---:|---|
| CLI与F01 | 28 | PASS |
| F02日志 | 33 | PASS |
| F03位图 | 26 | PASS |
| inode及块指针 | 41 | PASS |
| 块归属 | 15 | PASS |
| 端到端CLI | 12 | PASS |
| 合计 | 155 | PASS |

155为六组实际测试条目合计，包含部分覆盖重叠。
早期临时用例未重复计入。
端到端测试通过独立合成镜像检查主程序调用顺序、错误定位和输入只读性。

## 七、证据目录

docs/evidence/A4_FSCK_OWNERSHIP/

包含总摘要、源码哈希、证据哈希及六组原始回归结果。
不包含磁盘镜像、ELF及Python缓存。

## 八、接口与未完成边界

当前开发状态码：1表示INVALID，2表示输入或运行错误，
3表示INCOMPLETE，4表示RECOVERY_REQUIRED。

后续继续实现F08目录项、F09可达性、F10链接关系及F12语义检查。
尚未完成目录树合法性、完整文件内容验证、真实恢复后镜像联合验收。
C正式交付后需使用其正式版本重新开展兼容性验证。
本工具不修改磁盘、不执行日志重放、不负责文件系统修复。
