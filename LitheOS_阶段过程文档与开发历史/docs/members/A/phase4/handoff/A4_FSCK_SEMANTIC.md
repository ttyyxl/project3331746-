# A4：独立只读fsck语义检查与CLI交接

## 一、交付范围

开发基线：b23e28fa9bd9e1570664a7bc2673342c325869d0。

在已有结构检查基础上接入F12预期状态检查，统一CLI退出码和JSON报告。
检查器独立读取磁盘镜像，不调用C的文件系统实现或mkfs内部逻辑。

## 二、新增实现

- tools/fsck/content.py：路径解析、文件逻辑内容读取及SHA256计算。
- tools/fsck/expect.py：预期状态解析及完整状态匹配。
- tools/fsck/main.py：结构检查、日志状态判断、F12调用及报告输出。

文件摘要仅覆盖有效文件内容，不包含间接索引块及末块无效尾部。
文件名最多27字节，路径最多127字节，均不含结尾NUL。

## 三、调用方式

仅结构检查：

    python3 -B tools/fsck/main.py --image IMAGE --json OUT_JSON

结构及语义检查：

    python3 -B tools/fsck/main.py --image IMAGE --expect EXPECT_JSON --json OUT_JSON

输入镜像及预期状态文件只读，输出报告拒绝覆盖已有文件。

## 四、退出码

- 0：结构检查通过，且已提供的语义检查通过。
- 1：结构或语义不一致。
- 2：参数错误、格式版本不支持或输入不可读取。
- 3：存在有效已提交日志，必须先恢复。
- 4：日志损坏，无法按V1安全解释。

检查器不执行日志重放或文件系统修复。

## 五、EXPECT_JSON接口草案

    {
      "schema": 1,
      "allowed_states": [
        {
          "/a": {
            "exists": true,
            "type": "file",
            "size": 0,
            "sha256": "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"
          },
          "/d": {"exists": true, "type": "dir"},
          "/gone": {"exists": false}
        }
      ]
    }

每个合法状态必须包含相同路径集合。
所有路径必须同时满足同一个合法状态，禁止从不同候选状态中分别选择匹配结果。
未列出的路径不作F12内容承诺。
文件要求类型、长度和完整小写SHA256；目录要求类型；不存在的路径单独声明。

本格式为A侧当前实现草案，需与B的正式场景及oracle生成接口确认。
具体切点允许哪些状态由联合实验的事务提交语义决定。

## 六、JSON报告与检查边界

主要字段包括schema、image_sha256、disk_version、structural_checked、
structural_ok、semantic_checked、semantic_ok、needs_recovery、counts、
errors、warnings、status、exit_code和matched_state。

- 未提供--expect时，semantic_checked=false，semantic_ok=null。
- 结构正常但语义错误时，structural_ok=true，semantic_ok=false。
- 日志待恢复、日志损坏或结构异常时，不执行F12。
- matched_state从0开始编号，无匹配或未进行语义检查时为null。
- 参数或输入错误可能在报告生成前返回退出码2。

## 七、正式回归

本轮使用同一份最终工作区源码执行13组、300项测试，全部通过。

| 测试组 | 数量 |
|---|---:|
| super | 28 |
| journal | 33 |
| bitmap | 26 |
| inode | 41 |
| ownership | 15 |
| dirents | 25 |
| tree | 16 |
| links | 16 |
| content | 28 |
| expect | 24 |
| e2e | 12 |
| dir_e2e | 16 |
| f12_e2e | 20 |
| 合计 | 300 |

各组存在覆盖重叠，不将此前各次上传的测试数量重复累计。

复现入口：

    for suite in super journal bitmap inode ownership dirents tree links content expect e2e dir_e2e f12_e2e; do
        python3 -B tools/check_fsck_${suite}.py || exit 1
    done

## 八、验收证据

- docs/evidence/A4_FSCK_SEMANTIC/summary.json
- docs/evidence/A4_FSCK_SEMANTIC/manifest.json
- docs/evidence/A4_FSCK_SEMANTIC/full/
- docs/evidence/A4_FSCK_SEMANTIC/下各测试组目录

归档包含JSON及日志，记录开发基线、实际源码哈希和证据哈希。
不提交测试镜像、缓存或可执行文件。

## 九、后续联合验收

本轮为独立检查器的合成V1镜像回归。
尚未完成与C正式mkfs及文件系统镜像的完整兼容性验收，
也未完成B切点重建、恢复流程及正式oracle的联合验收。

后续由A、B、C依据冻结接口和实际交付版本开展联合实验。
本轮测试通过不代表真实崩溃恢复实验已经通过。
