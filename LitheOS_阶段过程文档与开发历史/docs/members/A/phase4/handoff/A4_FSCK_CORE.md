# A4：独立只读文件系统检查器第一阶段交接

## 一、交付范围

开发基线：c15b70fc7a586b3251b1991709ed2135b701c044。

本次实现独立于C文件系统和mkfs内部代码的主机检查器，
依据LitheOS接口契约V1.0第10、15节进行独立字节解码。

当前实现CLI基础框架、F01和F02，不代表完整fsck已经完成。

## 二、程序入口

- tools/fsck/main.py：参数处理、只读镜像读取、SHA256和JSON报告。
- tools/fsck/superblock.py：F01磁盘格式及Superblock检查。
- tools/fsck/journal.py：F02日志完整性检查。
- tools/check_fsck_super.py：CLI及F01自动化回归。
- tools/check_fsck_journal.py：F02自动化回归。

## 三、调用方式

    python3 -B tools/fsck/main.py --image IMAGE --json OUT_JSON
    python3 -B tools/fsck/main.py --image IMAGE --expect EXPECT_JSON --json OUT_JSON

IMAGE、EXPECT_JSON和OUT_JSON为实际文件路径。
报告文件必须为新文件。检查器不修改原始磁盘镜像。
当前--expect仅检查JSON对象的基本合法性，不执行语义判定。

## 四、开发阶段退出状态

| 退出码 | 含义 |
|---|---|
| 1 | 已实现的检查项发现错误，INVALID |
| 2 | 参数、文件、报告或输入处理错误 |
| 3 | 已实现检查项未发现错误，但检查范围尚不完整 |
| 4 | 日志有效且存在已提交事务，需要先执行恢复 |

当前阶段不输出完整文件系统PASS结论。
正式交付前需与B统一完整检查器的退出码及报告协议。

## 五、F01检查规则

- 镜像严格为16777216字节，块大小512字节。
- Block 0必须全部为零。
- Block 1按小端序解析16个uint32_t字段。
- 核对Magic、版本、区域起止位置、容量、root inode和features。
- 偏移64至507必须为零。
- 将偏移508至511置零后对全部512字节计算CRC32。
- F01失败后停止后续日志解析。

## 六、F02检查规则

- Block 2为Commit，整块全零表示EMPTY。
- Block 3为Descriptor，Block 4至19为Payload。
- 核对Commit和Descriptor的Magic、版本、事务编号及记录数量。
- count必须为1至16，目标块范围为20至32767且不得重复。
- 核对Commit CRC、Descriptor CRC及每个完整Payload CRC。
- 核对保留字段、未使用描述项及填充区域。
- 有效已提交事务标记RECOVERY_REQUIRED，不执行重放。
- 非零非法Commit报告F02，不能作为空日志处理。

## 七、正式回归

    python3 -B tools/check_fsck_super.py
    python3 -B tools/check_fsck_journal.py

| 测试组 | 数量 | 结果 |
|---|---:|---|
| CLI与F01 | 28 | PASS |
| F02日志检查 | 33 | PASS |
| 合计 | 61 | PASS |

测试使用独立构造的合成数据；合法Superblock不代表完整文件系统合法。
输入镜像通过运行前后SHA256核对只读性。

## 八、C旧版镜像补充实验

固定C提交：89b0ff9b97922ad0c2ed4986a4f78b7e58540477。

原始镜像使用前508字节计算Superblock CRC，结果为224961f4。
契约要求CRC字段置零后计算完整512字节，结果为958e4a53。

原始镜像SHA256：
7aa9e15d9731a265d6136ecd8f837837cd4a0c97318f9f222037f37c307ce283

仅修正CRC的独立对照镜像SHA256：
909612ebc901c15cd708053e1c09358114ad98b9dc181c8d4751baf70bac332b

原始镜像被F01拒绝，对照镜像未发现F01错误。
该实验使用F02接入前的检查器版本，保留原始源码哈希。
两项实验独立记录，不计入61项正式回归。
上述C提交属于开发中间版本；对照镜像不是C正式交付镜像。

## 九、证据目录

- docs/evidence/A4_FSCK_CORE/summary.json
- docs/evidence/A4_FSCK_CORE/manifest.json
- docs/evidence/A4_FSCK_CORE/f01/
- docs/evidence/A4_FSCK_CORE/f02/
- docs/evidence/A4_FSCK_CORE/c-legacy/

## 十、后续工作

后续实现F03至F12，包括保留块位图、inode、索引块、
块归属、目录树、可达性、文件内容及语义预期检查。
等待C完成正式磁盘格式交付后重新开展兼容性验收。
当前阶段不宣称完成崩溃恢复、文件系统修复或完整一致性验收。
