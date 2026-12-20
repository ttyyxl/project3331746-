# 第三方来源、工具与授权边界

## 核查范围

本清单依据本地固定提交 cbf9110d9961ff4567aabedef8c94f9eb055a3e1 的当前源码、README 和阶段记录整理。扫描 arch、drivers、include、kernel、mm、user、tools、tests 中的版权、SPDX、常见许可正文及来源标记，未发现现成第三方许可声明。这是文本扫描结果，不能证明所有历史代码均独立创作，也不构成完整法律兼容性审查。

团队原创源码、汇编、构建和测试脚本采用 MIT（根目录 LICENSE）；团队原创文档按 LICENSE-DOCS.md 采用 CC BY-SA 4.0。第三方内容不被重新许可。

## 外部依赖与参考资料

|项目或材料|在 LitheOS 中的用途|分发与许可处理|
|---|---|---|
|RISC-V ISA、特权架构及 SBI 规范|指令、页表、中断及调用约定参考|规范引用不等于复用其软件；引用的文字或图表仍按各规范版权页处理。不得将规范材料统一宣称为 MIT。|
|VirtIO 规范|块设备 MMIO、队列及完成协议参考|规范原文和图表保留发布方许可；本次未进行逐行来源比对。|
|QEMU（https://www.qemu.org/）|外部仿真运行工具|未纳入团队原创代码授权；QEMU 主体为 GPL-2.0，组件可有其他许可，实际分发以使用版本的许可文件为准。|
|OpenSBI（https://github.com/riscv-software-src/opensbi）|QEMU 默认启动固件|上游采用 BSD-2-Clause，具体文件另有声明的按原声明；若分发固件须附相应版权和许可。|
|RISC-V GCC、GNU binutils、GNU Make、Bash|外部构建和运行工具|保留各上游许可；编译工具的许可不自动成为原创内核代码的许可。若另行分发工具链，按该版本组件及运行库例外处理。|
|Python 3|宿主测试、镜像及审计脚本解释器|外部运行依赖，保留 Python 上游许可；团队脚本与解释器分别授权。|
|赛事章程、技术方案、教材与其他参考材料|要求核对与设计参考|不属于团队原创，不纳入团队的 MIT 或 CC 授权；引用时注明名称、版本与来源。|
|ChatGPT、OpenAI Codex、Trae 辅助产物|开发、核验与文档辅助，具体以真实使用披露为准|工具名称不是源代码许可证；AI 辅助不证明产物无第三方权利，成员仍需审查来源与内容。|

## 增量贡献与历史来源

团队贡献的实现与验证入口见 docs/members/A/README.md、docs/members/B/README.md、docs/members/C/README.md，接口及存储约定见 docs/contracts/，固定版本与实验来源见 docs/integration/ 和 docs/evidence/。这些材料记录项目工作，不自动证明所涉及的全部代码均由团队从零编写。

本轮未找到能够据此确认的 xv6 或其他教学内核直接复用声明，因此不自行编造上游提交、作者或“未复用第三方代码”的结论。若成员曾复制或改写外部代码、脚本、图片、模板，应在发布本次许可变更前逐项补充：本项目路径、上游 URL、版本或提交、原版权人、原许可、实际改动，以及随附许可文件的位置。发现原声明缺失时恢复原声明，不能用团队 LICENSE 覆盖。

历史证据包可能包含内核、ELF、磁盘或运行环境内容；外部依赖的许可不会因归档而消失，分发归档需检查其实际内容。

## 成员声明与当前归档状态

成员声明统一存放于 [docs/licensing/](docs/licensing/README.md)：

- [A 声明](docs/licensing/A_SOURCE_AND_LICENSE.md)：已由 A 确认，包含代码、文档与图表许可；两份团队模板确认为 A 自编。
- [B 声明](docs/licensing/B_SOURCE_AND_LICENSE.md)：保留最新原文、适用 SHA 及对团队最终源码协议的同意；本工程提供 MIT，文档采用 CC BY-SA 4.0。
- [C 声明](docs/licensing/C_SOURCE_AND_LICENSE.md)：覆盖发布基线，明确 MIT／CC BY-SA 4.0，并附 Journal 原线 0703ffb344aeb196feaa7af469daeb16e23b98db 的来源说明及内部复用边界。

按团队决定不另要求声明日期。A/B/C 责任范围以各声明为准，不把成员自述或工具说明写成独立法律鉴定。Trae 前期说明的 fca4de1 与 Journal 原线是历史版本范围，不能等同最终集成实现；后续移植修正由 C 声明另行记录。

模板、图示生成脚本、图片字节匹配及性能数据来源摘要见 [归档清单](docs/licensing/ASSET_PROVENANCE.json)。V1.8 内嵌 image5 为内存图、image6 为 Trap 图、image7 为块设备图、image8 为 Journal 图；内嵌序号不等同正文图号。

代码适用基线为 cbf9110d9961ff4567aabedef8c94f9eb055a3e1，本次许可证及归档是其后的材料变更。对于新发现的外部来源或之后新增的代码，继续补列原作者、链接、版本、许可、实际复用范围及修改，不把本次记录扩展为任意未来版本的来源保证。
