---
title: P20 第四十三批：Intel RAO-INT 指令族
adr_id: ADR-0166
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0166 P20 第四十三批：Intel RAO-INT 指令族

- **状态**：Accepted（2026-12-01 用户经选项卡片选定「RAO-INT 指令族」）
- **日期**：2026-12-01
- **影响范围**：`tools/insns.dat`（8 行）、`tools/cpus.dat`（1 个 `[isa]` 键）、
  `tools/xref_access.dat`（4 条）、`src/lang_insn_tables.h` 与
  `src/lang_cpu_tables.h`（重新生成）、`tests/unit/test_lang_asm.c`、
  `tests/unit/test_lang_disasm.c`、`tests/compare_nasm/nasm_syntax_matrix.py`、
  `docs/syntax-v0.1.md`、`docs/design-insn-tables.md`、`docs/plan/roadmap.md`、
  `docs/development-status.md`、`docs/development-log.md`、
  `docs/comparison/nasm-insn-coverage-audit-2026-11.md`、`.ai/sessions/`
- **相关**：ADR-0115（覆盖审计）、ADR-0001（数据驱动）、
  ADR-0002（行序首匹配）、ADR-0065 D3（访存分类）

## 1. 背景与问题

P20 审计里 `aadd`/`aand`/`aor`/`axor` 四条候选被模板探出（`[eax], eax`），
本仓全部报 `AS121`。它们是 **Intel RAO-INT**（Remote
Atomic Operations）的四个助记符：以内存为读改写目的、
GPR 为源，前缀区分四种运算。属于真实 ISA 缺口，不是别名或语法糖。

## 2. 上游依据与实测字节

NASM 3.02 `-f bin`、`bits 64` 实测，`iced-x86` 1.22 逐条解回一致：

| 源码 | 字节 |
| --- | --- |
| `aadd [rax], rax` | `48 0F 38 FC 00` |
| `aadd [eax], eax` | `67 0F 38 FC 00` |
| `aand [rax], rax` | `66 48 0F 38 FC 00` |
| `aand [eax], eax` | `67 66 0F 38 FC 00` |
| `aor [rax], rax` | `F2 48 0F 38 FC 00` |
| `aor [eax], eax` | `67 F2 0F 38 FC 00` |
| `axor [rax], rax` | `F3 48 0F 38 FC 00` |
| `axor [eax], eax` | `67 F3 0F 38 FC 00` |
| `aadd [rax+8], rbx` | `48 0F 38 FC 58 08` |
| `axor [eax+16], ecx` | `67 F3 0F 38 FC 48 10` |

判读：

- 四个助记符共用一个操作码 `0F 38 FC`，仅强制前缀不同：`aadd` 无（NP）、
  `aand` = `66`、`aor` = `F2`、`axor` = `F3`；
  与 `sha1msg1` 一类的传统 `0F 38` 映射同构。
- 目的恒为**内存**，源为同宽 GPR；ModRM.reg 装源、
  rm 装目的，因此编码规格用存储形式 `/s`。
- 两种宽度各一行：`m32,r32` 与 `m64,r64`；
  64 位行的 REX.W 由 `SSE.W` 显式给出（与 `crc32` 的 `SSE.W.F2...` 同例），不靠操作数宽度推断。
- 模式口径：NASM 3.02 在 `bits 32`/`bits 16` 下报 "instruction
  not supported in 32-bit mode"，但 LLVM 的 `i686` MC 测试覆盖 `aaddl`，
  iced-x86 在 16/32/64 三种模式下都能解码。本批按「编码无模式限制」
  处理，不新增 SSE 的 `B64` 机制；`rao-int` 键的 `min_bits`
  取 32（与 `movdir` 同口径），仅用于 `cpu` 型号表的一致性校验。
- `aadd [rax], eax` 这类「64 位地址 + 32 位操作数」
  是合法的 32 位形态（`0F 38 FC 00`）：内存宽度由源操作数推出，`m32`/`m64` 的前缀可省略。
  本仓与 NASM/iced 一致编成 32 位运算，不另行要求 `dword` 前缀。

## 3. 决策

**D1 追加 8 行数据**

```text
aadd  m32,r32  SSE.NP.0F38:FC/s     rao-int
aadd  m64,r64  SSE.W.NP.0F38:FC/s   rao-int
aand  m32,r32  SSE.66.0F38:FC/s     rao-int
aand  m64,r64  SSE.W.66.0F38:FC/s   rao-int
aor   m32,r32  SSE.F2.0F38:FC/s     rao-int
aor   m64,r64  SSE.W.F2.0F38:FC/s   rao-int
axor  m32,r32  SSE.F3.0F38:FC/s     rao-int
axor  m64,r64  SSE.W.F3.0F38:FC/s   rao-int
```

**D2 追加能力键**

```text
rao-int  RAO-INT  i686  ortho  32   # CPUID.(EAX=7,ECX=1):EAX[3]
```

只追加到 `[isa]` 末尾。父级取 `i686`：编码基于 `0F 38`，
任何支持 RAO-INT 的处理器都必然具备 P6 基线；这样 `cpu rao-int` 可单独启用，
也能通过 `cpu` 的基线一致性检查。现有型号没有 RAO-INT 的逐项证据，
按「不推测补录型号」政策不挂任何型号；测试用 `cpu rao-int` 显式启用。

**D3 访存分类**：四个形式的目的都是内存且先读后写，`xref_access.dat` 追加 `aadd x r`、
`aand x r`、`aor x r`、`axor x r`。

**D4 零代码改动**：编码、匹配、反汇编全部复用既有 SSE 路径、`/s` 存储形式与 `m32`/`m64` 类型词；
生成器、`lang_asm.c`、`lang_disasm.c` 均不改。

## 4. 被否决的方案

| 方案 | 否决理由 |
| --- | --- |
| 跟随 NASM 把 RAO-INT 限制为 64 位 | LLVM 的 i686 测试与 iced 的 16/32 位解码都表明编码无模式限制；SSE 编码种类也没有 `B64` 旗标，为此新增机制不值 |
| 用 `r32/m32` 允许寄存器目的 | SDM 与 NASM 都只接受内存目的；`r32/m32` 会错误放行 `aadd eax, ebx` |
| 用 `memg` 共享源宽度 | 行为与 `m32`/`m64` 接近，但 `memg` 专为 `lea` 的「只取地址」语义设计，复用会让访存分类与宽度推断更难读；保持两个 `m` 行更直白 |
| 把四个助记符压成一条 `$group` 模板 | 前缀不同、操作码相同虽适合模板，但四条各只有两个宽度行、没有重复结构，模板收益低于可读性成本 |
| 要求内存必须写 `dword`/`qword` 前缀 | `m32`/`m64` 的既有语义是「宽度前缀可省略」，由源操作数定宽；另行加限制会与其他 `mK` 行不一致 |
| 把 `rao-int` 挂到 `sapphirerapids` 或 `graniterapids` | 无逐项证据，且这两个型号当前未在 `[cpu]` 中登记；违反「不推测补录型号」 |
| 顺带补 APX 的 `push2`/`pop2` | 需要 REX2 前缀与新的编码路径，超出本批范围，另立批次 |

## 5. 验证与风险

- **红阶段**：四个助记符在当前二进制全部报 `AS121`。
- **正例**：上表 10 条字节各一条单测，
  另加 `aadd [rax], eax` /`aand [rax], eax` 两条 32 位形态，
  覆盖 32/64 位、四种前缀、`disp8` 与高位寄存器；另加 `cpu rao-int` 能力键正例。
- **负例**：`aadd eax, ebx`（目的必须是内存）、
  `aadd [rax], ax`（无 16 位形式）、三操作数、缺能力键。
- **反汇编**：每个助记符至少两条 DecCase（32/64 位）与整段往返。
- **矩阵**：新增 `tc226-*` 覆盖 8 个形式，全部 `same`。
- **审计**：重跑 `audit_insn_coverage.py`，候选 43→**39**、
  两侧成功 1235→**1239**（四个候选转正），未定 599 不变；报告用 `--check` 复核。
- **生成物**：形式 3511→**3519**、助记符 1700→**1704**、能力键 100→**101**、
  类型词 91 不变；`insns.dat` 4272→**4284** 行（8 行数据 + 4 行注释）。
- **风险**：新键追加在 `[isa]` 末尾，既有位序不变；四个助记符不与既有行冲突。

## 6. 复审触发条件

- Intel SDM 明确 RAO-INT 的模式限制（若为 64 位专用），
  另立批次补 SSE 的 `B64` 支持并收紧本批。
- 有型号数据手册明确列出 `rao-int` 时，按证据挂型号（另卡）。
- APX 正式落地时，`push2`/`pop2` 等另立批次。
