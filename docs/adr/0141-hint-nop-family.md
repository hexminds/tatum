---
title: P20 第二十一批：HINT_NOP 保留多字节 NOP 族
adr_id: ADR-0141
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# ADR-0141 P20 第二十一批：HINT_NOP 保留多字节 NOP 族

- **状态**：Accepted（2026-11-30，用户确认「按方案开工」：23 助记符 /
  69 形式，全部挂空能力键 `-`）
- **日期**：2026-11-30
- **影响范围**：`tools/insns.dat`（69 个形式）、
  `tools/xref_access.dat`（23 条）、`tools/gen_insn_tables.py`（放行
  助记符中的 `_`，见 §3 D4）、`src/lang_insn_tables.h`（重新生成）、
  `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`、`docs/syntax-v0.1.md`、
  `docs/design-insn-tables.md`、`docs/plan/roadmap.md`、
  `docs/development-status.md`、`docs/development-log.md`、审计报告、
  `.ai/sessions/`
- **相关**：ADR-0054（取证层级）、ADR-0065 D3（访存分类）、ADR-0115 D5
  （候选补码须独立 ADR/TC）、ADR-0140（上一批，明确后续候选）

## 1. 背景与问题

审计报告 `docs/comparison/nasm-insn-coverage-audit-2026-11.md` 的候选表
列出 NASM 3.02 文档中的 `hint_nop21`～`hint_nop43` 共 23 条，tatum 侧
全部报 `AS121: unsupported instruction`。当前 `insns.dat` 只有
`nop void FIXED.90`，没有 `0F 18`～`0F 1D` 的 ModRM 形式。

本批补 23 个助记符 / 69 个形式，全部挂空能力键 `-`（与既有 `nop`
一致；这些编码是 architectural NOP，无 CPUID 门控）：每个助记符 3 行，
分别为 `r16/m16`（`SSE.66.0F:opcode/reg`）、`r32/m32`
（`SSE.NP.0F:opcode/reg`）、`r64/m64`（`SSE.W.NP.0F:opcode/reg`）。
不新增能力键、CPU 预设、类型词、`BC` 标记或诊断码；编码器与反汇编器
核心零改动。

## 2. 上游依据与实测字节

SDM/Felix Cloutier 的 `NOP` 页列出 `NP 0F 1F /0 NOP r/m16` 与
`NOP r/m32`，Operand 1 为 `ModRM:r/m (r)`，并明确「不读寄存器、
不发起内存操作」。`0F 18`～`0F 1D` 的其余 `/reg` 值是同一批保留的
多字节 NOP 编码；NASM 3.02 文档把它们命名为 `hint_nop1`～
`hint_nop43`，审计候选取其中 21～43。按 ADR-0054 的取证层级，
SDM 给出编码族与语义，助记符名称与逐字节判据取 NASM 3.02 这个
参考实现，不以解码器字段反推硬件行为。

助记符编号到 opcode/reg 的映射（NASM 3.02 全族实测推导）：

| 编号 | opcode | ModRM.reg |
| --- | --- | --- |
| 1～7 | `0F 18` | 1～7 |
| 8～15 | `0F 19` | 0～7 |
| 16～23 | `0F 1A` | 0～7 |
| 24～31 | `0F 1B` | 0～7 |
| 32～39 | `0F 1C` | 0～7 |
| 40～43 | `0F 1D` | 0～3 |

本批 21～43 落点：`0F 1A /5`～`/7`（21～23）、`0F 1B /0`～`/7`
（24～31）、`0F 1C /0`～`/7`（32～39）、`0F 1D /0`～`/3`（40～43）。

NASM 3.02 实测（`bits 64`，`-f bin`；本批所有对照的唯一字节源）：

| 源码 | 字节 | 关键字段 |
| --- | --- | --- |
| `hint_nop21 ax` | `66 0f 1a e8` | `0F1A /5`，66 前缀 |
| `hint_nop21 eax` | `0f 1a e8` | 同上，无 66 |
| `hint_nop21 rax` | `48 0f 1a e8` | REX.W |
| `hint_nop21 [rax]` | `66 0f 1a 28` | 默认 16 位操作数 |
| `hint_nop21 dword [rax]` | `0f 1a 28` | 显式 32 位 |
| `hint_nop21 r8w` | `66 41 0f 1a e8` | REX.B 扩展 rm |
| `hint_nop43 ax` | `66 0f 1d d8` | `0F1D /3` |
| `hint_nop8 ax` | `66 0f 19 c0` | `0F19 /0`（族首边界，仅探针） |

固定 `/reg` 三宽度并存的写法沿用 `rdrand` 的先例
（`SSE.66.0F:C7/6`、`SSE.NP.0F:C7/6`、`SSE.W.NP.0F:C7/6`）。
访存分类按 ADR-0065 D3 记 `a`（`r/m` 可为内存，但 NOP 不读写数据）。

## 3. 决策

1. **数据补码**：只在 `insns.dat` 末尾追加 69 行、`xref_access.dat`
   追加 23 条，重生成 `lang_insn_tables.h`；不改编码器源码。
2. **门控 `-`**：与 `nop`、`clac`、`stac` 一致，不新建能力键；
   NASM 3.02 对这些助记符无 `cpu` 要求。
3. **完整宽度**：同助记符 3 行相邻，`r16/m16`、`r32/m32`、
   `r64/m64`；避免 `rax`/`r8w`/显式 `dword [rax]` 等已实测形态
   留下新的字节差异。
4. **生成器偏离 D4**：`gen_insn_tables.py` 原先把助记符严格限制为
   `isalnum()`，拒绝 NASM 名称里的 `_`。`src/lang_lexer.c` 的标识符
   规则本就允许任意位置的 `_`，生成物中助记符只作字符串键，因此把
   校验放宽为「小写字母数字或 `_`」，不改变任何既有行的判定。
5. **范围边界**：只取审计候选 21～43；`hint_nop1`～`hint_nop20`
   虽同样为 NASM 接受的保留 NOP 别名，但不在 NASM 文档候选表内，
   本批不纳入，留作后续单列。SDM 的 `0F 1F /0 NOP r/m16/r/m32`
   多字节形式同样缺失，但会改动既有 `nop` 助记符的行组，另批
   处理，本批不动。

## 4. 被否决的方案

| 方案 | 否决理由 |
| --- | --- |
| 把 43 个全族一次补完 | 1～20 不在审计候选与 NASM 文档清单里，缺独立判据，混批会扩大无据范围 |
| 只补 `ax`/`eax` 两行，不补 r64 | NASM 实测接受 `rax` 与 `r8w`，留缺口会制造新的逐字节差异 |
| 在编码器里把 `0F 18`～`0F 1D` 当 `nop` 别名解析 | 助记符名含固定编号，静态数据行更直接；源码改动会波及所有 NOP 路径 |
| 新建 `hintnop` 能力键 | 无对应 CPUID 位；NASM 无门控，新建键会让默认汇编失败 |
| 为 `/reg` 内存形式记 `r`/`w` | SDM 明确 NOP 不发起内存操作，按 ADR-0065 D3 应记 `a` |
| 把助记符改名 `hintnopNN` 绕开生成器校验 | 丢掉 NASM 名称，对拍矩阵与审计判据都不成立；放宽校验只影响命名合法性，不动编码逻辑 |
| 在源码层为 `hint_nopNN` 加静态别名表 | 比生成器放行多一层查找，且别名表只接受立即数为零的特殊情形，不适合纯寄存器/内存形式 |

## 5. 验证与风险

- 红阶段：23 个助记符在汇编单测与矩阵中报 `AS121`，反汇编用例失败。
- 绿阶段：69 行数据 + 23 条 xref，`gen_insn_tables.py` 与
  `check_insn_tables.py` 通过；矩阵新增条目全部 `same`，单测与
  反汇编往返全绿，反向例（不支持的伪助记符、错误宽度）保持拒绝。
- 审计重生成后候选 169→146（以实测为准），`--check` 逐字节复现。
- 风险：助记符编号→opcode/reg 映射来自 NASM 实测推导，须在 ADR
  表格中留全映射。`r16/m16` 与固定 `/reg` 组合已被生成器接受，
  无需退回纯寄存器操作数；唯一的工具改动是 D4 的下划线放行。
