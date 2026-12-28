---
id: TC-208
title: P20 第三十批：x87 零操作数隐式形式
status: Done
level: L2
phase: P20
owner: funnyddq
created: 2026-12-01
completed: 2026-12-01
adr: ADR-0151
---

# TC-208 x87 零操作数隐式形式

## 状态

Draft（2026-12-01 起草；用户确认「按方案开工」后已置 Confirmed，ADR-0151 同步转 Accepted）

## 目标

补 22 个零操作数形式，全部按 NASM 3.02 实测字节：

- 装载/存储：`fld`=`D9 C1`、`fst`=`DD D1`、`fstp`=`DD D9`（隐含 `st(1)`）。
- 算术：`fadd`=`DE C1`、`fmul`=`DE C9`、`fsub`=`DE E9`、`fsubr`=`DE E1`、`fdiv`=`DE F9`、`fdivr`=`DE F1`（隐含 `p` 形式 `st(1), st(0)`）。
- 比较/控制：`ffree`=`DD C1`、`fcomi`=`DB F1`、`fcomip`=`DF F1`、`fucomi`=`DB E9`、`fucomip`=`DF E9`。
- 条件移动：`fcmovb`=`DA C1`、`fcmove`=`DA C9`、`fcmovbe`=`DA D1`、`fcmovu`=`DA D9`、`fcmovnb`=`DB C1`、`fcmovne`=`DB C9`、`fcmovnbe`=`DB D1`、`fcmovnu`=`DB D9`。

不新增能力键、CPU 预设、类型词、`BC` 标记或诊断码；不改编码器、匹配器、生成器与反汇编核心。不做 `hint_nop0`/44–63、KeyLocker、TBM/XOP、AMX。

## 依据

- 规范条款：`docs/charter.md` §5（INV-01～INV-04、INV-08）
- 设计章节：`docs/design-insn-tables.md`（`FIXED` 无操作数形式、`X87` 种类、三层边界）
- ADR：ADR-0151（本批）、ADR-0122（x87 `FIXED` 先例）、ADR-0115（P20 流程）、ADR-0054（取证层级）
- 上游计划项：`docs/plan/roadmap.md` §12 P20

## 变更级别与理由

L2：22 个既有助记符新增语言可见的零操作数形式，并改变部分字节的反汇编文本；按 `change-control.md` §1 须有 Accepted ADR。既有显式形式的字节、行序语义与全部非零操作数输入不变。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：新增 22 条 `void FIXED.<HEX> -` 行，位置紧贴各族（`fld`/`fst`/`fstp` 在装载与存储；六条算术在该族首行；`ffree`/`fcomi` 簇在比较与控制；8 条 `fcmov*` 在条件移动）。
   - `src/lang_insn_tables.h`：跑 `python tools/gen_insn_tables.py` 重新生成。
   - `tests/unit/test_lang_asm.c`：新增 22 条正例（逐字节对齐 NASM），保留既有负例（`fld st8` 等）。
   - `tests/unit/test_lang_disasm.c`：新增 22 条 DecCase（零操作数文本）与一条整段往返。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：新增 22 条 `tc208-*`，全部 `same`。
   - 文档：ADR-0151 与索引、`syntax-v0.1.md`、`design-insn-tables.md`、`roadmap.md`、`development-status.md`、`development-log.md`、审计报告（仅 `--check` 复核）、本卡、交接记录。
2. **取向**：复用既有 `FIXED` kind 与 `void` 操作数；每条一行，字节直接写在 `FIXED.<HEX>`。不新增类型词；零操作数形式在 `xref_access.dat` 无条目（无可访存操作数，生成器写 `acc=0`），但 `fld`/`fst`/`fstp` 因此出现两个操作数个数，既有条目须改写为 `fld:1`/`fst:1`/`fstp:1`。
3. **兼容性与影响面**：既有行不改、不重排；`fcom`/`fcomp`/`fucom`/`fucomp`/`fxch` 的文本行为不变。新增 `FIXED` 行以 rank 0 胜出且同字节按行序取靠前行，全部 22 个字节模式（含 `DE C1` 等 6 组算术）的反汇编文本变成零操作数写法；重编字节不变，既有 DecCase 未钉住这些字节（已核查）。不触碰 Golden、`--show-config`、CLI 契约与诊断码。
4. **被否决的方案与理由**：见 ADR-0151 §4——匹配器省略操作数（会编出 `D8 C1`，与 NASM 不符）、源码层注入默认操作数（需按助记符硬编码，违反 INV-03）、只补算术族（留一半缺口）、新增 x87 专用编码种类（`FIXED` 已足够）、限定 `--syntax nasm`（隐含操作数是 SDM 语义）。
5. **验证方式**：NASM 3.02 逐字节（ADR-0151 §2 表）；单测正反例；矩阵 22 条 `same`；反汇编 DecCase + 整段往返；`check_insn_tables.py`；审计重新生成 + `--check`；Debug/Release 全量 CTest 与文档门禁。

## 允许改动的文件（白名单）

- `docs/adr/0151-x87-implicit-zero-operand.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-208-x87-implicit-zero-operand.md`
- `tools/insns.dat`
- `tools/xref_access.dat`（仅 `fld`/`fst`/`fstp` 三个键加 `:1`）
- `src/lang_insn_tables.h`（仅重新生成）
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（仅 `--check` 复核）
- `docs/syntax-v0.1.md`
- `docs/design-insn-tables.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/SESSION-20261201-13.md`

## 明确禁止

- 不得手改 `src/lang_insn_tables.h`；只能跑生成器。
- 不得改动既有 x87 行的字节、行序或 `feat`；不得改 `tools/xref_access.dat` 的其它条目、`tools/cpus.dat`、能力键、类型词、`BC` 标记或诊断码。
- 不得让零操作数写法落到 `D8`/`DC` 的显式寄存器形式（必须与 NASM 的 `DE`/`DD`/`DB`/`DF`/`DA` 字节一致）。
- 不得顺带补 `fmul` 以外的未列助记符、`hint_nop0`/44–63、KeyLocker、TBM/XOP、AMX。

## 测试计划

### 红阶段（先失败）

- `tests/unit/test_lang_asm.c`：22 条正例当前报 `AS081`（已实测，`fadd`/`fld` 等）。
- `tests/unit/test_lang_disasm.c`：新增 DecCase 当前渲染成显式 `st1` 文本或解码失败。
- `tests/compare_nasm/nasm_syntax_matrix.py`：新增条目当前 tatum 侧报错。

### 绿阶段

- 追加 22 条 `FIXED` 行，重生成表；`python tests/check_insn_tables.py` 通过。

### 验证

- 矩阵新增条目全 `same`；单测绿；反汇编往返绿。
- 审计重新生成 + `--check` 逐字节复现；记录实测计数。
- Debug/Release `--clean-first` 各 0 warning/0 error，CTest 全绿；文档门禁全绿。

## DoD

- [x] ADR-0151 Accepted、本卡 Confirmed（用户确认后）
- [x] 红阶段失败证据留存
- [x] 22 条数据行 + 生成表
- [x] 单测/矩阵/反汇编/审计全绿
- [x] 文档与数字同步（`development-status.md` 统一取数）
- [x] 交接记录已写；提交待单独授权

## 实际改动 / 偏离项

- **偏离项**：方案原写「不改 xref」，但 `fld`/`fst`/`fstp` 新增 0 操作数个数后，生成器要求既有键显式写操作数个数（`xref_access.dat:165 'fld' has 2 operand counts`）。改为把三个既有键写成 `fld:1`/`fst:1`/`fstp:1`，语义不变；ADR-0151 §3/§4 与本卡白名单/禁止项已同步。
- **反汇编裁决修正**：实测同字节按行序取靠前行（不是靠后行），`DE C1`/`DE C9`/`DE E9`/`DE E1`/`DE F9`/`DE F1` 也渲染成零操作数文本（`fadd` 等），DecCase 期望已按实测填写；ADR-0151 §3(5)/§5 已同步。
- 验证实测：红阶段 `test_lang_asm` 22/11862、`test_lang_disasm` 17/6260 失败、矩阵 22 条不符；绿阶段 **11884** / **6329**，矩阵 **1038** 条（1014 `same`、不符 0）；审计两侧成功 **1176**、候选 **102**、未定 599 且 `--check` 一致；生成表 **1562** 助记符 / **3290** 形式；Debug/Release 全量 CTest 各 **284/284**。
