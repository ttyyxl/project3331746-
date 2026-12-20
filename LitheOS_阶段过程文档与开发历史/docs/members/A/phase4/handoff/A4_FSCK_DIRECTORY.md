# A4：目录项、目录树与链接关系检查交接

## 一、交付范围

基于A4第二次功能提交e2d7fa1继续开发独立只读fsck。
本轮实现F08目录项、F09目录可达性及F10链接关系检查，
并与原有超级块、日志、位图、inode和块归属检查集成。

## 二、新增实现

- tools/fsck/dirents.py：目录项解码及合法性检查。
- tools/fsck/tree.py：目录图遍历、循环及不可达节点检测。
- tools/fsck/links.py：链接计数及单命名所有权检查。
- tools/fsck/main.py：检查顺序与错误阻断。

## 三、F08目录项检查

磁盘目录项为32字节，包含4字节inode编号和28字节名称字段。
检查名称终止、空名称、非法斜杠、重复名称及空槽清零。
检查目录项引用的inode是否存活。
检查点目录项指向自身，双点目录项指向正确父目录。
根目录双点项必须指向根目录自身。
名称按字节处理，不依赖宿主文件系统字符编码。

## 四、F09目录树检查

从根inode 1遍历普通目录边，点目录项不作为普通边。
检查根目录存在性、普通目录的多重引用及不可达inode。
使用非递归方式检查整个目录图的循环，包括与根目录断开的分量。
为F10提供普通名称引用计数。

## 五、F10链接检查

V1存活inode的nlink固定为1。
根目录普通引用数应为0，其他存活inode普通引用数应为1。
不将点目录项计入普通名称引用数量。
禁止普通文件拥有多个普通名称。

## 六、检查流程

超级块、日志、位图、inode和块归属检查通过后进入目录检查。
按F08、F09、F10顺序执行，前一步发现错误则阻断后续依赖检查。
存在有效未恢复事务时不进入文件系统普通扫描。
检查器不修改输入镜像，不执行日志重放。

## 七、复现入口

    python3 -B tools/check_fsck_super.py
    python3 -B tools/check_fsck_journal.py
    python3 -B tools/check_fsck_bitmap.py
    python3 -B tools/check_fsck_inode.py
    python3 -B tools/check_fsck_ownership.py
    python3 -B tools/check_fsck_dirents.py
    python3 -B tools/check_fsck_tree.py
    python3 -B tools/check_fsck_links.py
    python3 -B tools/check_fsck_e2e.py
    python3 -B tools/check_fsck_dir_e2e.py

## 八、验收结果

| 测试组 | 数量 | 结果 |
|---|---:|---|
| CLI及F01 | 28 | PASS |
| F02日志 | 33 | PASS |
| F03位图 | 26 | PASS |
| inode及块指针 | 41 | PASS |
| 块归属 | 15 | PASS |
| F08目录项 | 25 | PASS |
| F09目录树 | 16 | PASS |
| F10链接关系 | 16 | PASS |
| 原有端到端 | 12 | PASS |
| 目录端到端 | 16 | PASS |
| 合计 | 228 | PASS |

228为十组测试条目合计，部分覆盖范围重叠。

## 九、测试用例修正记录

首次目录端到端测试中的root-cycle镜像同时违反父目录关系，
实际由F08提前发现问题，未进入F09。
后续保留该镜像作为root-parent-conflict测试，
另构造根目录普通名称自引用场景验证F09循环检测。
修正后16项端到端测试全部通过，生产检查逻辑未因此修改。
首次失败运行不计入正式验收数量。

## 十、证据及验收边界

证据目录：docs/evidence/A4_FSCK_DIRECTORY/。
包含十组原始测试记录、源码哈希、证据哈希与总摘要。
当前尚未完成F12文件内容及语义预期验证。
合法合成镜像继续保持INCOMPLETE，不输出完整fsck通过结论。
C正式交付后还需进行实际镜像兼容性及恢复后联合验收。
