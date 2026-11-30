---
title: PCLMULQDQ 别名族（4 个传统名与 4 个 VEX 名）
adr_id: ADR-0121
version: 1.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# ADR-0121 PCLMULQDQ 别名族（4 个传统名与 4 个 VEX 名）

- **状态**：Accepted（2026-11-30T09:55:09+08:00，用户在选项卡片上选定
  「批准并实现本批」，即批准 D1–D6 与 TC-169 实施）
- **日期**：2026-11-30
- **影响范围**：`src/lang_asm.c`（别名表与解析、`lang_is_mnemonic()`）、
  `tests/compare_nasm/nasm_syntax_matrix.py`、`tests/unit/test_lang_asm.c`、
  `docs/syntax-v0.1.md`、`docs/comparison/nasm-insn-coverage-audit-2026-11.md`
  （重新生成快照）
- **相关**：ADR-0115（覆盖审计，报告 §候选缺口列出 8 条 `pclmul*` 候选）、
  ADR-0116/0118（谓词别名族，同一「源码层注入 imm8」机制）、
  ADR-0074 D3（VEX 省略中位只在 `--syntax nasm` 下成立）、ADR-0054（取证层级）

## 1. 背景与问题

TC-163 审计报告把 8 个助记符列为候选（传统 4 个 + VEX 4 个）：

| 源码 | NASM 3.02 字节 | tatum |
| --- | --- | --- |
| `pclmullqlqdq xmm0, xmm1` | `66 0f 3a 44 c1 00` | `AS121 unsupported instruction 'pclmullqlqdq'` |
| `pclmulhqlqdq xmm0, xmm1` | `66 0f 3a 44 c1 01` | 同上 |
| `pclmullqhqdq xmm0, xmm1` | `66 0f 3a 44 c1 10` | 同上 |
| `pclmulhqhqdq xmm0, xmm1` | `66 0f 3a 44 c1 11` | 同上 |
| `pclmulhqhqdq xmm0, [ebx]` | `67 66 0f 3a 44 03 11` | 同上 |
| `vpclmulhqhqdq xmm0, xmm1, xmm2` | `c4 e3 71 44 c2 11` | 同上 |
| `vpclmulhqhqdq ymm0, ymm1, ymm2` | `c4 e3 75 44 c2 11` | 同上 |
| `vpclmulhqhqdq zmm0, zmm1, zmm2` | `62 f3 75 48 44 c2 11` | 同上 |
| `vpclmulhqhqdq xmm0, xmm1`（`--syntax nasm`） | `c4 e3 79 44 c1 11` | 同上 |
| `pclmulhqhqdq xmm0, xmm1, 0x11` | NASM 拒绝（`invalid combination`） | — |

两侧基础指令字节完全一致（探针实测 `pclmulqdq xmm0, xmm1, 0` =
`66 0f 3a 44 c1 00`、`pclmulqdq xmm0, [ebx], 0x11` = `67 66 0f 3a 44 03 11`、
`vpclmulqdq zmm0, zmm1, zmm2, 0x11` = `62 f3 75 48 44 c2 11` 均与 NASM
逐字节相同），所以缺的**只是名字**，不是编码。

判定为遗漏而非有意偏离的依据：

1. SDM 把 `PCLMULLQLQDQ`/`PCLMULHQLQDQ`/`PCLMULLQHQDQ`/`PCLMULHQHQDQ`
   定义为 `PCLMULQDQ` 的**等价别名**，imm8 固定为 `00h/01h/10h/11h`；
   VEX/EVEX 版同名同规则（`VPCLMULQDQ` 的别名）。
2. 基础形式 `pclmulqdq`（`66 0F 3A 44 /r ib`，行 2898）、`vpclmulqdq`
   （VEX，2899）、EVEX 512 位（2903）都已在表内，门控 `pclmul`/`avx`。
3. 这些名字是 GNU as / NASM / iced 都接受的写法；GCC 的
   `_mm_clmulepi64_si128(a, b, 0x11)` 在 `-S` 输出里就写成
   `pclmulhqhqdq`。

## 2. 决策

- **D1 只做 8 个名字，不加任何数据行。** `insns.dat` / `xref_access.dat` /
  `gen_insn_tables.py` / 反汇编零改动；能力（`pclmul`、`avx`、`vpclmulqdq`）
  随基础指令自动继承。
- **D2 复用谓词别名的注入路径。** 把 `CmpAlias` 改名为 `InsnAlias`
  （字段不变：`base` / `imm` / `vex`），新增
  `pclmul_alias_parse()`，`dispatch_insn()` 里与 `cmp_alias_parse()`
  并列判定；命中后把静态 imm8 追加成 `OP_IMM` 操作数，再走
  `enc_insn_db(a, base, ol, ...)`。诊断与诊断码集不变（复用基础指令的
  诊断，`AS081` 仍按别名原文报操作数个数）。
- **D3 imm8 映射是「首段→bit0、次段→bit4」**：

  | 名字 | imm8 |
  | --- | --- |
  | `pclmul` + `lq` + `lq` + `dq` | `0x00` |
  | `pclmul` + `hq` + `lq` + `dq` | `0x01` |
  | `pclmul` + `lq` + `hq` + `dq` | `0x10` |
  | `pclmul` + `hq` + `hq` + `dq` | `0x11` |

  以静态 8 项表登记（4 个传统名 + 4 个 `v` 前缀名），不做前缀解析：
  名字形状固定、没有类型后缀，表比解析更直白且可 grep。
- **D4 操作数个数**：传统名 2 个操作数（+注入 imm8 = 3，与
  `pclmulqdq xmm,xmm/m128,imm8` 对齐）；VEX 名 3 个（+imm8 = 4）。
  两操作数的 VEX 写法（`vpclmulhqhqdq xmm0, xmm1`）只在
  `--syntax nasm` 下接受，由 `enc_insn_db()` 既有的「省略中位取目的」
  规则（ADR-0074 D3）补齐；tatum 方言按 `AS081` 拒绝，与 `vcmp` 别名
  口径一致。显式写第三操作数 imm8（`pclmulhqhqdq xmm0, xmm1, 0x11`）
  一律拒绝——别名不接受立即数操作数，与 NASM 相同。
- **D5 `lang_is_mnemonic()` 同步识别**：配色分类器复用这张表，
  不给帮助/高亮留「别名不是指令」的第二份名单（ADR-0103 D6）。
- **D6 判据**：4 条传统 + 5 条 VEX（含 `zmm` 与 `--syntax nasm`
  两操作数）加入 `nasm_syntax_matrix.py`；单测覆盖字节、两操作数在
  tatum 方言被拒、显式 imm8 被拒、`cpu 8086` 能力门控；审计报告重新
  生成后 8 条候选消失（334→326）。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 把别名写成 `insns.dat` 数据行 | 需要「可选 imm8 带缺省值」这一新增规格种类（现有 `+ib` 没有缺省），会让生成器与反汇编都多一条规则；源码层注入 imm8 已证明可行（ADR-0116/0118） |
| 用 `%macro`/`%imacro` 预置别名 | NASM 里这些是内建指令而不是宏；预置宏会污染用户宏命名空间，且 `-E` 展开文本、宏矩阵判据都会出现用户可见差异 |
| 用前缀解析（`v?pclmul(lq|hq)(lq|hq)dq`）生成 imm8 | 4 项固定表即可覆盖，解析分支只会更贵；谓词别名需要解析是因为有 46 个 token × 4 类型 |
| 只登记缺口不补 | 这 8 个名字是编译器输出的常见写法，缺了就在 AES-GCM/CRC 热路径上撞 `AS121` |

## 4. 后果

**正面**：以纯源码层改动补齐 8 个常用别名，汇编侧能力与 NASM 对齐；
反汇编与生成物零变化，回归面最小。

**负面**：`lang_asm.c` 多一张 8 项表与一个解析函数；矩阵与单测用例数
增加；文档需在指令覆盖清单里登记别名族与 imm8 映射。

**复审触发**：若将来给编码规格加「可选立即数带缺省」，本批的源码层
注入应重估为数据行表达（届时别名表可退化为一行 `alias` 声明）。

**验收**：9 条矩阵用例逐字节一致；单测正负例通过；审计报告 8 条候选
消失且 `--check` 逐字节复现；三判据与 Debug/Release CTest 全绿、
构建零 warning。
