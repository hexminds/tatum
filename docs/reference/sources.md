---
title: Tatum 外部参考资料
doc_id: REF-SOURCES
version: 0.15
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: false
---

# 外部参考资料

本文件登记 Tatum 的**外部依据**：规范来自哪里、对拍基线用哪个工具、哪些方案被评估后否决。它不是权威——与 [`syntax-v0.1.md`](../syntax-v0.1.md)、[`design-insn-tables.md`](../design-insn-tables.md) 冲突时以那两份为准；此处只回答"这条结论凭什么"。

## 1. 使用规则

1. 引用外部资料前先查 §2 是否已登记；未登记的先补一行再引用。
2. **外部工具是核对手段，不是设计标准**：NASM/iced-x86 的行为差异只在能解释清楚时接受（[`AGENTS.md`](../../AGENTS.md) §8 明令不得擅自把其他汇编器行为当标准）。
3. 工具版本必须写进测试注释或 [`development-log.md`](../development-log.md)；只有版本号、没有校验和锁定的工具不得成为构建依赖（[`00-index.md`](../00-index.md) §1.4）。
4. 被否决的方案记在 §4，避免"翻案式复活"——重开讨论必须先读该条。
5. **本机路径一律写 `~/...`**：文档与脚本里引用本机检出、工具或手册时，不写含用户名的绝对路径（`C:/Users/<name>/...`、`/home/<name>/...`）。文档用 `~/github/...` 这类相对家目录的写法；脚本用 `Path.home()` / `os.path.expanduser()` 或环境变量（如 `NASM_EXE`、`NASMDOC_PDF`）兜底，保证换机器可跑、随仓库发布不带出用户名。
6. **两家厂商手册按"谁定义谁为准"取用**：Intel 起源的编码以 S-01 为准；AMD 起源的扩展（3DNow!、SSE4a、XOP/TBM/LWP、`clzero`、`monitorx`/`mwaitx`、`rdpru`、`prefetchw`）以 S-10 为准。同一编码两家形式表不一致时，先看硬件实测（ADR-0054 §9 的取证层级）；仍无法裁决则以 S-02 的字节为对拍基线，并在 ADR 里登记偏离。AMD 手册修订滞后于 Intel——AVX-512、APX、AVX10 只认 S-01。
7. **第二个独立汇编器只作结构旁证**：S-11（MASM `ml64`）是除 NASM 外唯一可跑的第二实现，用来裁决「这是 NASM 怪癖还是 x86 结构约束」，与 S-09（XED）同层。它**不作字节基线**（INV-01 的判据仍是 S-02 逐字节相同）、**语法不接受**（MASM 无 `{...}` 装饰符、`ptr` 写法与大小写规则都不同），且它**缺某个形式不构成该形式不存在的证据**（§3 末条：MASM 拒 `movsx ax, bx` 而 SDM/NASM/实测字节三方一致）。

## 2. 来源登记

| 编号 | 来源 | 版本 / 定位 | 用于 | 可信度 |
| --- | --- | --- | --- | --- |
| S-01 | *Intel 64 and IA-32 Architectures Software Developer's Manual* | Vol.2 指令集参考；16 位寻址表见 Vol.1 Table 2-2 | 编码规则、ModRM/SIB、前缀、16 位寻址组合 | 高（厂商规范，最终依据） |
| S-02 | NASM 汇编器 | 3.02 | 逐条字节对拍基线（`[BITS 16]`、VEX/EVEX、ELF64） | 高（仅作对拍，不作标准；已知 `smsw`/描述符族 64 位形式（BUG-015）、16 位 `movdir64b`/32 位 `enqcmd` 的地址尺寸缺陷（BUG-033）、`vcvt*2usi` 的 `{er}`/`{sae}` 装饰符漏登记（BUG-038）、AVX512-FP16 标量与 16 位广播的 disp8 刻度（BUG-040）） |
| S-03 | iced-x86（Rust/C# 编码解码库） | 1.22.0 | 解码回读核对（D4–D6 批次共 69 例） | 中高（第三方实现，用于交叉验证） |
| S-04 | ISO/IEC 9899（C99）与 MSVC / GCC 文档 | C99 子集 + 两平台编译器行为 | 语言子集选择、整数宽度、对齐与字节序 | 高 |
| S-05 | CMake / CTest 文档 | 最低 3.23（`CMakeLists.txt`，ADR-0216），实际开发用 VS 自带 CMake | 构建配置、用例注册与 `-P` 脚本驱动 | 高（工具文档） |
| S-06 | Node.js | 版本随开发机；未锁定 | 词法 DFA 的 C/JS 差分测试与网页演示器无头冒烟的运行器（缺失或版本不足时 CTest SKIP 77） | 中（仅测试期） |
| S-07 | Graphviz `dot` | 版本随开发机；未锁定 | `docs/web/img/*.svg` 重新渲染 | 中（仅生成期） |
| S-08 | NASM 测试套件（`nasm/test/*.asm`） | BSD-2-Clause | 宏与预处理器用例移植（`test_nasm_macros`） | 中（改写为本项目语义） |
| S-09 | Intel XED（x86 编解码库） | `v2026.11.29`，本地检出 `~/github/intelxed/xed`，HEAD `65b44ab`；Apache-2.0 | 字段语义裁决与规则核对（APX 的 ND/NF/SCC 重解释、ModRM/SIB 边角、往返差异属性 dump）；明细见 [`comparison/intelxed-crosscheck-2026-12.md`](../comparison/intelxed-crosscheck-2026-12.md) | 中高（厂商实现的第三方旁证，不进三判据；编码选择策略与 NASM 不同，只借结构不搬数据） |
| S-10 | *AMD64 Architecture Programmer's Manual*（Vol 1–5） | Vol 1 `24592` 应用编程、Vol 2 `24593` 系统编程、Vol 3 `24594` 通用与系统指令（Rev 3.37，2025-07）、Vol 4 `26568` 128/256 位媒体指令、Vol 5 `26569` 64 位媒体与 x87；AMD 开发者站点按卷发布，修订号随下载页更新 | AMD 起源扩展的规范依据（3DNow!、SSE4a、XOP/TBM/LWP、`clzero`、`monitorx`/`mwaitx`、`rdpru`、`prefetchw`）；Intel SDM 缺档或写法歧义处的补证（如 `8C`/`8E` 内存目的恒 2 字节的 `r32/m16`/`r64/m16` 记法、XOP 用 8/9/10 三个 map） | 高（厂商规范，与 S-01 同级）；但**修订滞后**：AVX-512、APX、AVX10 仍以 S-01 为准 |
| S-11 | MASM（`ml64.exe`，Microsoft Macro Assembler x64） | `14.52.37029.0`（VS 2026 Enterprise 18.12.12412.261 自带，工具链目录 `14.52.37025`；无公开源码）。路径 `C:/Program Files/Microsoft Visual Studio/18/Enterprise/VC/Tools/MSVC/14.52.37025/bin/Hostx64/x64/ml64.exe`（不在家目录下，不含用户名）；脚本用环境变量 `ML64_EXE`/`DUMPBIN_EXE` 兜底 | 第二个独立汇编器的结构旁证：APX（`push2`/`pop2`/`push2p`/`pushp`/`popp`、三操作数 ND、EGPR+REX2 自动选择）、AVX-512 的字节对照，以及「某形式到底能不能编」的第三方意见；明细与探针见 §3 四条结论与 `temp/probe_masm.py`（不入库） | 中（独立实现，不进三判据；不支持 `{...}` 装饰符，编码选择与 NASM 常不同，**缺形式不等于形式不存在**） |

## 3. 关键结论摘录

| 结论 | 依据 | 落在哪 |
| --- | --- | --- |
| 16 位寻址只有 8 种 rm 形态，无 SIB、无比例 | S-01（Table 2-2） | [`syntax-v0.1.md`](../syntax-v0.1.md) §9.6、[`design-insn-tables.md`](../design-insn-tables.md) §5 |
| `mod=00, rm=110` 是 disp16 绝对地址，不是 `[bp]`；`[bp]` 必须 `mod=01` + `disp8=0` | S-01 + S-02 实测 | 同上（首轮实现曾把 `[bp+si]` 也加位移，由对拍发现） |
| 默认操作数 16 位时 16 位操作数不发 `0x66` | S-01 + S-02 | [`syntax-v0.1.md`](../syntax-v0.1.md) §9.6 |
| `loop`/`jcxz` 只有 rel8，不参与分支松弛 | S-01 | [`design-insn-tables.md`](../design-insn-tables.md) §5（G1） |
| 段寄存器宽度 2 但编码域独立，不能当通用寄存器 | S-01（`8C`/`8E`、`06`/`0E`…） | [`design-insn-tables.md`](../design-insn-tables.md) §5、[`guide-add-instruction.md`](../guide-add-instruction.md) 陷阱 50 |
| 与本项目不同的编码选择一律写进对拍差异分类，不静默接受 | S-02 | [`development-log.md`](../development-log.md) G1 条目（122 例：114 相同、7 等价、1 关键字差异） |
| NASM 3.02 对 `smsw r16` 不发 `0x66`（32/64 位默认宽度下变成 `smsw eax`），描述符族的 64 位形式不发 `REX.W`（`sldt rax` → `sldt eax`），两者都静默无告警 | S-02 实测 + S-03 解码判责（BUG-015） | [`external-tools/nasm-bugs.md`](../external-tools/nasm-bugs.md) BUG-015、[`syntax-v0.1.md`](../syntax-v0.1.md) §9.7、ADR-0011 §3 |
| NASM 3.02 在 `bits 16` 把 `movdir64b eax, [bx]` 的 `[bx]` 静默编成 `[edi]`（发 `0x67` 后仍按 16 位基址求值），在 `bits 32` 误拒合法的 `enqcmd eax, [ebx]`（报 `invalid 16-bit effective address`） | S-02 实测 + S-03 解码判责（BUG-033） | [`external-tools/nasm-bugs.md`](../external-tools/nasm-bugs.md) BUG-033、ADR-0126 §1 |
| NASM 3.02 拒绝 `vcvt{s,d}2usi` 的 `{rn-sae}` 与 `vcvtt{s,d}2usi` 的 `{sae}`（`not an expected decorator`），但裸字节与 tatum 一致；iced-x86 对同一字节解码出相应装饰符 | S-02 实测 + S-03 解码判责（BUG-038） | [`external-tools/nasm-bugs.md`](../external-tools/nasm-bugs.md) BUG-038、ADR-0132 §1/§D4 |
| NASM 3.02 把 AVX512-FP16 的 `vmaxsh`/`vminsh`/`vsqrtsh` 标量与全部 `*ph` 的 `m16bcst` 广播按 4 字节元组压缩 disp8（SDM 为 2 字节），`+2` 退成 disp32、`+4` 编成 disp8=01；tatum 按 T2 编出 `01`/`02`，iced-x86 回读地址正确 | S-02 实测 + S-03 解码判责（BUG-040） | [`external-tools/nasm-bugs.md`](../external-tools/nasm-bugs.md) BUG-040、ADR-0133 §1/§D2 |
| NASM 3.02 拒绝 FP16 转换的 5 条 128 位 `m16bcst` 广播、`vcvtuqq2ph` 全部广播与 `vcvtudq2ph`/`vcvtuqq2ph` 的 512 位 `{rn-sae}`（共 10 条）；iced-x86 1.22 按 SDM 编码/解码正确 | S-02 实测 + S-03 编码判责（BUG-041） | [`external-tools/nasm-bugs.md`](../external-tools/nasm-bugs.md) BUG-041、ADR-0134 §1/§D5 |
| APX 的 EVEX.b 是 **ND** 位（3 操作数 NDD 的形式取 1），EVEX.aaa[2] 是 **NF**，aaa 低两位必须为 0；XED 在 `EVAPX()` 里以 `MASK=0 / MASK=4` 硬拒绝其它取值 | S-09（`datafiles/apx-f/apx-evex-dec.txt`、`apx-fields.txt`）+ S-02 实测（`push2 rax{k5}, rbx` 被 NASM 拒绝） | [`comparison/intelxed-crosscheck-2026-12.md`](../comparison/intelxed-crosscheck-2026-12.md) §3.2/§3.3 |
| 描述符族的 `8C`/`8E` 内存目的恒为 2 字节，`66`/`REX.W` 只改寄存器侧位宽；AMD 的 `r32/m16`/`r64/m16` 记法比 Intel SDM 的两行（`r/m16`、`REX.W + r/m64`）准确 | S-10 记法 + 硬件实测（探针见 ADR-0018 §1.4；ADR-0054 §9 的取证层级：硬件 > 手册） | ADR-0018 §1.4/§D4、TC-068、[`development-status.md`](../development-status.md) 第 27 条 |
| MASM 14.52 **已支持 APX 首批**，字节与 NASM 一致：`push2 rax, rbx` = `62 F4 7C 18 FF F3`、`push2p` = `62 F4 FC 18 FF F3`、`pop2` = `62 F4 7C 18 8F C3`、`pushp rax` = `D5 08 50`、`popp rax` = `D5 08 58` | S-11 实测（`ml64 /c` 后 `dumpbin /disasm`） | ADR-0170/0171 的字节表旁证；[`design-insn-tables.md`](../design-insn-tables.md) §5 的 APX 两条 |
| APX 三操作数与立即数形式两家**字段分配不同、字节都合法**：`add rax, rbx, rcx` NASM = `62 f4 fc 18 03 d9`（reg=op1、rm=op2，`03 /r`），MASM = `62 F4 FC 18 01 CB`（rm=op1、reg=op2，`01 /r`）；`add rax, rbx, 1` MASM = `62 F4 FC 18 83 C3 01`（vvvv=op0、rm=op1、`83 /0` + imm8） | S-11 实测 + S-02 实测（ADR-0174 §2 表） | ADR-0174 §6 批次二/立即数形状的取向参考；**不能拿任一家的字段分配当规范**（SDM 两种形式都列） |
| MASM 对 APX 的扩展寄存器**自动选 REX2**：`add rax, r16` = `D5 18 03 C0`、`mov r16, rax` = `D5 48 8B C0`；`push2 r16, rbx` = `62 F4 7C 10 FF F3`（vvvv bit4 落 P2 bit3，与 ADR-0172 一致） | S-11 实测 | ADR-0174 §6 批次三的目标字节；本仓当前把 `add rax, r16` 静默截断成 `r8`，属已知缺陷 |
| MASM **不支持** `{nf}`/`{evex}`/`{k}` 装饰符（`add {nf} rax, rbx` → `A2008`、`push2 rax{k5}, rbx` → `A2150`），且拒 `movsx ax, bx`/`movzx ax, ax`（`A2070`）——后者 SDM Vol.2B、NASM 3.02 与实测字节（`66 0F BF C3`）三方一致 | S-11 实测 + S-01（MOVSX/MOVZX 条目）+ S-02 实测 | 结论：NF 建模与 r16 形式**都不能拿 MASM 当裁判**；`push2` 拒掩码虽与 BUG-049 结论同向，但文案不同，不能当判据 |
| 3DNow! 不在 Intel SDM 内，助记符以 AMD 手册为准（`pmulhrw` 而非 NASM 3.02 的 `pmulhrwa`）；NASM 删掉某个词条不构成"该指令不存在"的证据 | S-10 + S-02 实测（`0F 0F CA B7` 字节一致、词条名不同）+ S-03 回读 | ADR-0043 §D6 与 2026-11-20 补记、[`comparison/nasm-gap-analysis-2026-11.md`](../comparison/nasm-gap-analysis-2026-11.md) §7.1 |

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
- **S-10 属追溯补登**（2026-12-02）：ADR-0018（`r32/m16` 记法）、ADR-0043 §D6（3DNow! 命名）、ADR-0054 §9（手册层级）、ADR-0153（XOP 的 8/9/10 三个 map）、ADR-0154 早已直接引用 AMD 手册而未在 §2 登记。补登只补登记、不改任何既有结论，形式为"先引用后登记"。此后引用先查 §2（§1 第 1 条）。
- **卷号待订正**：ADR-0043 §D6 写"3DNow! 权威是 AMD APM Vol 3"，但 3DNow! 的指令参考在 **Vol 5**（"64-Bit Media and x87 Floating-Point Instructions"）；Vol 3 是通用与系统指令，只覆盖同族的 `prefetch`（`0F 0D /0`）。ADR 是冻结文档，未径改，待下次修订 ADR-0043 时一并订正。
- S-02/S-03 只记版本号，没有校验和；若将来进入 CI 固定环境，应补锁定方式。
- **S-11 的版本号取自 `ml64` 横幅**（`14.52.37029.0`），与工具链目录名（`14.52.37025`）不同号；VS 更新会同时改两者，登记时以横幅为准。S-11 无公开源码、无校验和，只在本机可用（换机器须重新探测路径），因此**不得成为任何脚本或 CI 的硬依赖**——用 `ML64_EXE` 环境变量，缺失时跳过而不是失败。
- 缺"Linux 平台上 NASM 与 Tatum 的差异抽样"记录（当前对拍在 Windows 完成，[`05-high-level-design.md`](../05-high-level-design.md) §7 要求声明未验证范围）。
