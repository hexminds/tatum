---
title: Tatum 外部参考资料
doc_id: REF-SOURCES
version: 0.10
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# 外部参考资料

本文件登记 Tatum 的**外部依据**：规范来自哪里、对拍基线用哪个工具、哪些方案被评估后否决。它不是权威——与 [`syntax-v0.1.md`](../syntax-v0.1.md)、[`design-insn-tables.md`](../design-insn-tables.md) 冲突时以那两份为准；此处只回答"这条结论凭什么"。

## 1. 使用规则

1. 引用外部资料前先查 §2 是否已登记；未登记的先补一行再引用。
2. **外部工具是核对手段，不是设计标准**：NASM/iced-x86 的行为差异只在能解释清楚时接受（[`AGENTS.md`](../../AGENTS.md) §8 明令不得擅自把其他汇编器行为当标准）。
3. 工具版本必须写进测试注释或 [`development-log.md`](../development-log.md)；只有版本号、没有校验和锁定的工具不得成为构建依赖（[`00-index.md`](../00-index.md) §1.4）。
4. 被否决的方案记在 §4，避免"翻案式复活"——重开讨论必须先读该条。

## 2. 来源登记

| 编号 | 来源 | 版本 / 定位 | 用于 | 可信度 |
| --- | --- | --- | --- | --- |
| S-01 | *Intel 64 and IA-32 Architectures Software Developer's Manual* | Vol.2 指令集参考；16 位寻址表见 Vol.1 Table 2-2 | 编码规则、ModRM/SIB、前缀、16 位寻址组合 | 高（厂商规范，最终依据） |
| S-02 | NASM 汇编器 | 3.02 | 逐条字节对拍基线（`[BITS 16]`、VEX/EVEX、ELF64） | 高（仅作对拍，不作标准；已知 `smsw`/描述符族 64 位形式（BUG-015）、16 位 `movdir64b`/32 位 `enqcmd` 的地址尺寸缺陷（BUG-033）、`vcvt*2usi` 的 `{er}`/`{sae}` 装饰符漏登记（BUG-038）、AVX512-FP16 标量与 16 位广播的 disp8 刻度（BUG-040）） |
| S-03 | iced-x86（Rust/C# 编码解码库） | 1.22.0 | 解码回读核对（D4–D6 批次共 69 例） | 中高（第三方实现，用于交叉验证） |
| S-04 | ISO/IEC 9899（C99）与 MSVC / GCC 文档 | C99 子集 + 两平台编译器行为 | 语言子集选择、整数宽度、对齐与字节序 | 高 |
| S-05 | CMake / CTest 文档 | 最低 3.16（`CMakeLists.txt`），实际开发用 VS 自带 CMake | 构建配置、用例注册与 `-P` 脚本驱动 | 高（工具文档） |
| S-06 | Node.js | 版本随开发机；未锁定 | 词法 DFA 的 C/JS 差分测试运行器（缺失时 CTest SKIP 77） | 中（仅测试期） |
| S-07 | Graphviz `dot` | 版本随开发机；未锁定 | `docs/web/img/*.svg` 重新渲染 | 中（仅生成期） |
| S-08 | NASM 测试套件（`nasm/test/*.asm`） | BSD-2-Clause | 宏与预处理器用例移植（`test_nasm_macros`） | 中（改写为本项目语义） |

## 3. 关键结论摘录

| 结论 | 依据 | 落在哪 |
| --- | --- | --- |
| 16 位寻址只有 8 种 rm 形态，无 SIB、无比例 | S-01（Table 2-2） | [`syntax-v0.1.md`](../syntax-v0.1.md) §9.6、[`design-insn-tables.md`](../design-insn-tables.md) §5 |
| `mod=00, rm=110` 是 disp16 绝对地址，不是 `[bp]`；`[bp]` 必须 `mod=01` + `disp8=0` | S-01 + S-02 实测 | 同上（首轮实现曾把 `[bp+si]` 也加位移，由对拍发现） |
| 默认操作数 16 位时 16 位操作数不发 `0x66` | S-01 + S-02 | [`syntax-v0.1.md`](../syntax-v0.1.md) §9.6 |
| `loop`/`jcxz` 只有 rel8，不参与分支松弛 | S-01 | [`design-insn-tables.md`](../design-insn-tables.md) §5（G1） |
| 段寄存器宽度 2 但编码域独立，不能当通用寄存器 | S-01（`8C`/`8E`、`06`/`0E`…） | [`design-insn-tables.md`](../design-insn-tables.md) §5、[`guide-add-instruction.md`](../guide-add-instruction.md) 陷阱 50 |
| 与本项目不同的编码选择一律写进对拍差异分类，不静默接受 | S-02 | [`development-log.md`](../development-log.md) G1 条目（122 例：114 相同、7 等价、1 关键字差异） |
| NASM 3.02 对 `smsw r16` 不发 `0x66`（32/64 位默认宽度下变成 `smsw eax`），描述符族的 64 位形式不发 `REX.W`（`sldt rax` → `sldt eax`），两者都静默无告警 | S-02 实测 + S-03 解码判责（BUG-015） | [`.ai/nasm-bugs.md`](../../.ai/nasm-bugs.md) BUG-015、[`syntax-v0.1.md`](../syntax-v0.1.md) §9.7、ADR-0011 §3 |
| NASM 3.02 在 `bits 16` 把 `movdir64b eax, [bx]` 的 `[bx]` 静默编成 `[edi]`（发 `0x67` 后仍按 16 位基址求值），在 `bits 32` 误拒合法的 `enqcmd eax, [ebx]`（报 `invalid 16-bit effective address`） | S-02 实测 + S-03 解码判责（BUG-033） | [`.ai/nasm-bugs.md`](../../.ai/nasm-bugs.md) BUG-033、ADR-0126 §1 |
| NASM 3.02 拒绝 `vcvt{s,d}2usi` 的 `{rn-sae}` 与 `vcvtt{s,d}2usi` 的 `{sae}`（`not an expected decorator`），但裸字节与 tatum 一致；iced-x86 对同一字节解码出相应装饰符 | S-02 实测 + S-03 解码判责（BUG-038） | [`.ai/nasm-bugs.md`](../../.ai/nasm-bugs.md) BUG-038、ADR-0132 §1/§D4 |
| NASM 3.02 把 AVX512-FP16 的 `vmaxsh`/`vminsh`/`vsqrtsh` 标量与全部 `*ph` 的 `m16bcst` 广播按 4 字节元组压缩 disp8（SDM 为 2 字节），`+2` 退成 disp32、`+4` 编成 disp8=01；tatum 按 T2 编出 `01`/`02`，iced-x86 回读地址正确 | S-02 实测 + S-03 解码判责（BUG-040） | [`.ai/nasm-bugs.md`](../../.ai/nasm-bugs.md) BUG-040、ADR-0133 §1/§D2 |
| NASM 3.02 拒绝 FP16 转换的 5 条 128 位 `m16bcst` 广播、`vcvtuqq2ph` 全部广播与 `vcvtudq2ph`/`vcvtuqq2ph` 的 512 位 `{rn-sae}`（共 10 条）；iced-x86 1.22 按 SDM 编码/解码正确 | S-02 实测 + S-03 编码判责（BUG-041） | [`.ai/nasm-bugs.md`](../../.ai/nasm-bugs.md) BUG-041、ADR-0134 §1/§D5 |

## 4. 备选与否决记录（防止方案无记录复活）

| 方案 | 结论 | 理由 | 记录位置 |
| --- | --- | --- | --- |
| 做 NASM 语法兼容层 | 否决（Non-goal） | 兼容目标会锁死语法演进；只借鉴设计，不以其他汇编器行为为标准 | [`01-charter.md`](../01-charter.md) §3.1、[`AGENTS.md`](../../AGENTS.md) §8 |
| 引入第三方运行时依赖（编码库 / ELF 库） | 否决（Non-goal） | 与"零运行时依赖 + 自持编码表"冲突，且无法逐字节解释产物 | [`01-charter.md`](../01-charter.md) §3.6、INV-05 |
| 手写编码器迁移到生成器（E1–E3 评估） | 暂不迁移 | E1 不可迁移、E2 可迁移但不做、E3 收益边际；重启条件已写入设计文档 | [`development-log.md`](../development-log.md)（2026-11-18 E 组条目）、[`design-insn-tables.md`](../design-insn-tables.md) §5 |
| 指令表用完美哈希 | 否决 | 生成复杂、收益未验证，与"简单优先"冲突 | [`plan/roadmap.md`](../plan/roadmap.md) §10（F2） |
| 目标文件同时支持 COFF / Mach-O | 暂缓 | 本阶段只做 ELF64 `ET_REL`，其余沿用同一架构待评估 | [`design-object-files.md`](../design-object-files.md) §1、[`plan/roadmap.md`](../plan/roadmap.md) §5 |

## 5. 待补充

- S-01 的具体页码/表号只在 [`design-insn-tables.md`](../design-insn-tables.md) §5 零散出现，未逐条登记。
- S-02/S-03 只记版本号，没有校验和；若将来进入 CI 固定环境，应补锁定方式。
- 缺"Linux 平台上 NASM 与 Tatum 的差异抽样"记录（当前对拍在 Windows 完成，[`05-high-level-design.md`](../05-high-level-design.md) §7 要求声明未验证范围）。
