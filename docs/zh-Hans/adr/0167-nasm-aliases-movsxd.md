---
title: P20 第四十四批：NASM 别名与 movsxd r32 补口
adr_id: ADR-0167
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0167 P20 第四十四批：NASM 别名与 movsxd r32 补口

- **状态**：Accepted（2026-12-01 用户经选项卡片选定「别名与小补口批」）
- **日期**：2026-12-01
- **影响范围**：`src/lang_asm.c`（别名解析与 `lang_is_mnemonic`）、
  `tools/insns.dat`（1 行）、`src/lang_insn_tables.h`（重新生成）、
  `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`、
  `docs/syntax-v0.1.md`、`docs/design-insn-tables.md`、
  `docs/plan/roadmap.md`、`docs/development-status.md`、
  `docs/development-log.md`、`docs/comparison/nasm-insn-coverage-audit-2026-11.md`、
  `.ai/nasm-bugs.md`、`.ai/sessions/`
- **相关**：ADR-0115（覆盖审计）、ADR-0001（数据驱动）、
  ADR-0002（行序首匹配）、ADR-0031 D4（movsxd 别名）、
  ADR-0074 D3（NASM 方言的宽度声明）、ADR-0118 / ADR-0121（源码层别名先例）

## 1. 背景与问题

P20 审计剩余 39 条候选里，有 7 条是 NASM 的**源码层别名或小补口**，
本仓全部报 `AS121`（或对 `movsxd` 报 `AS105`）：

| 候选 | 性质 |
| --- | --- |
| `movsxb eax, [ebx]` | NASM 宽度固定别名：等价 `movsx eax, byte [ebx]` |
| `movsxw eax, bx` | 同上：等价 `movsx eax, bx` |
| `movzxb eax, [ebx]` | 同上：等价 `movzx eax, byte [ebx]` |
| `movzxw eax, bx` | 同上：等价 `movzx eax, bx` |
| `salx eax, ebx, ecx` | NASM 对 `shlx` 的纯改名别名 |
| `vbcstnebf16ps xmm0, [eax]` | NASM 对 `vbcstnebf162ps` 的纯改名别名 |
| `movsxd eax, ebx` | 真 ISA 缺口：SDM 的 `MOVSXD r32, r/m32`（`63 /r`，无 `REX.W`） |

其余候选（数据伪指令、APX、未来 ISA、NASM 自身缺陷）不在本批；见 §5 的判读。

## 2. 上游依据与实测字节

NASM 3.02 `-f bin`、`bits 64` 实测；`iced-x86` 1.22 逐条解回：

| 源码 | NASM 字节 | iced-x86 |
| --- | --- | --- |
| `movsxb eax, [ebx]` | `67 0F BE 03` | `movsx eax, byte ptr [ebx]` |
| `movsxb eax, bl` | `0F BE C3` | `movsx eax, bl` |
| `movsxb ax, [ebx]` | `67 66 0F BE 03` | `movsx ax, byte ptr [ebx]` |
| `movsxw eax, bx` | `0F BF C3` | `movsx eax, bx` |
| `movsxw eax, [ebx]` | `67 0F BF 03` | `movsx eax, word ptr [ebx]` |
| `movsxw rax, [rbx+rcx]` | `48 0F BF 04 0B` | `movsx rax, word ptr [rbx+rcx]` |
| `movzxb eax, [ebx]` | `67 0F B6 03` | `movzx eax, byte ptr [ebx]` |
| `movzxw eax, bx` | `0F B7 C3` | `movzx eax, bx` |
| `movzxw rax, [rbx+rcx]` | `48 0F B7 04 0B` | `movzx rax, word ptr [rbx+rcx]` |
| `movsxd eax, ebx` | `63 C3` | `movsxd eax, ebx` |
| `salx eax, ebx, ecx` | `C4 E2 71 F7 C3` | 与 `shlx` 同编码 |
| `salx rax, rbx, rcx` | `C4 E2 F1 F7 C3` | 同上 |
| `vbcstnebf16ps xmm0, [eax]` | `67 C4 E2 7A B1 00` | 与 `vbcstnebf162ps` 同编码 |
| `vbcstnebf16ps ymm0, [eax]` | `67 C4 E2 7E B1 00` | 同上 |

判读：

- `movsxb`/`movsxw`/`movzxb`/`movzxw` 只固定**源**宽度，
  其余与 `movsx`/`movzx` 完全同构；内存源不需要显式宽度词（别名自带宽度），寄存器源必须是同宽 GPR。
- `salx` 与 `vbcstnebf16ps` 是纯改名，操作数个数与类型、CPU 门控、字节全同基础指令。
- `movsxd eax, ebx` 是 SDM 明列的 `MOVSXD r32, r/m32`（`63 /r`、
  无 `REX.W`，仅 64 位模式）；本仓此前只有 `gpr64` 形式，故 32 位目标被 `AS105` 拒绝。
- 反例（不作为本批依据）：`bswap ax` 被 NASM 编成 `86 C4`（`xchg al, ah`）；
  `jmpe ax` 被编成 `66 0F 00 F0`，iced-x86 解为 `(bad)`。
  二者是 NASM 缺陷，记入 `.ai/nasm-bugs.md`，本仓维持拒绝。
- `movsx ax, bx` / `movzx ax, bx`（`66 0F BF/B7`）
  虽被 NASM 与 iced 接受，但 Intel SDM 没有 `MOVSX/MOVZX r16, r/m16` 形式；
  本仓以 SDM 为设计标准，不登记该形式（见 §4）。

## 3. 决策

**D1 追加 1 行数据**：`movsxd` 的 32 位形式，仅 64 位模式可选。

```text
movsxd      gpr32,rm32        GPR.B64.NONE:63/r          -
```

紧跟既有 `movsxd gpr64,rm32` 行，保持同助记符形式连续。
内存源与既有 `movsxd rax, dword [rbx]` 同口径：必须显式写宽度词（`AS119`，TC-168 / ADR-0120）。

**D2 源码层宽度固定别名**：在 `lang_asm.c` 新增一张 6 项别名表，
命中后把助记符改写成基础指令，并按需固定源操作数宽度：

| 别名 | 基础 | 固定源宽度 |
| --- | --- | --- |
| `movsxb` | `movsx` | 1 字节 |
| `movsxw` | `movsx` | 2 字节 |
| `movzxb` | `movzx` | 1 字节 |
| `movzxw` | `movzx` | 2 字节 |
| `salx` | `shlx` | 不固定（纯改名） |
| `vbcstnebf16ps` | `vbcstnebf162ps` | 不固定（纯改名） |

宽度固定的判据：

- 内存源：`width == 0` 时补成固定宽度（等价写 `byte`/`word`）；
  已写宽度且与固定宽度不符时报 `AS120`（`operand size mismatch`）。
- 寄存器源：宽度必须等于固定宽度，否则报
  `AS105`（`operand N of '<别名>' must be a <w>-bit general register`）。
- `movsxw`/`movzxw` 的 16 位目标：SDM 无 `r16, r/m16` 形式，
  报 `AS105`（`operand 1 of '<别名>' must be a 32-bit or 64-bit general register`），不顺着
  NASM 的未登记编码实现。
- 其余操作数种类（立即数等）交给基础指令的既有匹配报错。

**D3 纯改名别名的编码路径**：`salx`/`vbcstnebf16ps`
改写助记符后直接走 `insn_db_lookup()` + `enc_insn_db()`，
不新增操作数、不复制数据行；CPU 门控、反汇编与访存分类原样复用基础指令。
反汇编仍输出基础助记符（与 ADR-0118/ADR-0121 的源码层别名一致）。

**D4 高亮识别**：`lang_is_mnemonic()` 增加别名表查询，
使 6 个别名在编辑器高亮中按助记符处理；不新增寄存器名、不改 `lang_is_register()`。

**D5 审计判读（只写文档，不改行为）**：本批落地 6 个别名与 `movsxd r32`；
审计对应候选 5 条转正（`movsxb`、`movzxb`、`salx`、`vbcstnebf16ps`、
`movsxd eax`）。`movsxw`/`movzxw` 的 32/64 位目标已可用，
但审计模板用的是 16 位目标（`movsxw ax, bx` / `movzxw ax, bx`），
故这两条仍留候选。同批把 `bswap ax`、`jmpe ax` 记为 NASM 缺陷，
把 `movsx ax, bx`/`movzx ax, bx`/`movsxw ax, *`/`movzxw ax, *`
记为「SDM 无形式的未登记编码」，其余候选按原分类留待后续批次。

## 4. 被否决的方案

| 方案 | 否决理由 |
| --- | --- |
| 用数据行登记 `movsxb`/`movsxw` 等 6 行 | `rm8`/`rm16` 类型词要求内存源**显式**写宽度（`OPF_FIXED_SRC`），无法复现「别名自带宽度、内存可省略」；为此新增类型词比源码层别名改动大 |
| 补 `movsx gpr16,rm16` / `movzx gpr16,rm16` 以覆盖 16 位目标 | Intel SDM 无 `MOVSX/MOVZX r16, r/m16` 形式；NASM 接受、iced 可解不等于规范有定义。本仓以 SDM 为设计标准，保留为有意偏离 |
| 把 `salx`/`vbcstnebf16ps` 也写成数据行 | 同一编码出现两套助记符，反汇编要多一次「选哪个名字」的裁决；源码层改名与既有 cmp/pclmul 别名同构，且反汇编输出不变 |
| 允许 `movsxd eax, [ebx]` 隐式取 `dword` | 与 TC-168 收口的 `AS119` 口径（内存必须显式宽度）冲突；NASM 的隐式推断不作为设计标准 |
| 跟随 NASM 实现 `bswap ax`/`jmpe ax` | 前者编成 `xchg al, ah`，后者编成未分配的 `0F 00 /6`（iced 解 `(bad)`）；实现它们等于复制外部工具缺陷 |

## 5. 验证与风险

- **红阶段**：上表 6 个别名与 `movsxd eax, ebx` 在当前二进制分别报 `AS121`/`AS105`。
- **正例**：§2 表中 14 条字节各一条单测，另加 `movsxb ax, byte [r8]`、
  `movsxw eax, [ebx+ecx]`、`salx` 的 32/64 位、`vbcstnebf16ps` 的 xmm/ymm。
- **负例**：`movsxb eax, bx`、`movsxw eax, bl`、`movsxb eax, word [ebx]`、
  `movsxw ax, bx`、`movzxw ax, bx`、`salx eax, ebx, 3`、`salx ax, bx, cx`、
  `movsxd eax, ebx` 在 `bits 32`、`movsxd eax, [ebx]`（缺宽度词）。
- **反汇编**：`63 C3` → `movsxd eax, ebx`（新增）；
  `63` 在 `bits 32` 仍走 `arpl`；`48 63 C3` 仍输出 `movsx rax, ebx`（行序首匹配）。
- **矩阵**：新增 `tc227-*` 覆盖别名与 `movsxd` 的可执行形态，全部 `same`。
- **审计**：重跑 `audit_insn_coverage.py`，候选 39→**34**、
  两侧成功 1239→**1244**，未定 599 不变；报告 `--check` 复核。
  `movsxw ax, bx` / `movzxw ax, bx` 两条（16 位目标）仍留作候选，理由见 §4。
- **生成物**：形式 3519→**3520**、助记符 1704 不变（新形式挂在既有助记符下）、
  能力键 101 不变；`insns.dat` 4284→**4287** 行（1 行数据 + 注释调整）。
- **风险**：别名表按名字精确匹配，不与数据表冲突；
  `movsxd gpr32` 行带 `B64`，不影响 16/32 位的 `arpl`。

## 6. 复审触发条件

- Intel SDM 补上 `MOVSX/MOVZX r16, r/m16` 形式时，另立批次评估。
- NASM 修正 `bswap ax`/`jmpe ax` 的行为时，更新 `.ai/nasm-bugs.md` 与审计判读。
- 若后续要求「别名也进入反汇编文本」，
  需新 ADR（当前与 ADR-0118/0121 一致，只接受别名、不输出别名）。
