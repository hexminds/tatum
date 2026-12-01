---
card_id: TC-228
title: P20 第四十五批：空数据声明、空 org 与独立 o16/o32 前缀
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-01
related_adr: [ADR-0168]
related_task: [P20 §12]
related_inv: [INV-01, INV-06]
---

# TC-228 空数据声明、空 org 与独立 o16/o32 前缀

## 状态

Confirmed（2026-12-01T23:07:55+08:00 用户经选项卡片确认「按方案开工」；
ADR-0168 已置 Accepted，可以写实现代码）

## 目标

消化审计剩余 34 条候选中的 11 条前端伪指令/前缀写法：8 条空数据声明
（`db`/`dw`/`dd`/`dq`/`dt`/`do`/`dy`/`dz`）、1 条空 `org`、2 条独立
`o16`/`o32` 前缀。产 0 字节或按模式发独立 `66`；不改指令编码表与能力键。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01、INV-06）
- 设计章节：`docs/syntax-v0.1.md` §9.2（org 位置语义）、`docs/design-insn-tables.md`
- ADR：ADR-0168（本批，须 Accepted）；ADR-0115（审计）、ADR-0074（NASM 方言）、
  ADR-0020 D1（`want_size_prefix`）
- 上游计划项：`docs/plan/roadmap.md` §12 P20
- 取证：NASM 3.02 `-f bin` 实测 11 条 + 六种位宽形态 +
  重叠前缀 + 不持久性验证（`temp/probe-pseudo.txt`）

## 变更级别与理由

L2：新增/放宽语言可见行为（原先报错的 11 种写法改为接受），不触及指令编码表、
公共 API、CLI 契约、诊断码表或生成物契约。按 `change-control.md` §1 必须有
Accepted 的 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `src/lang_asm.c`：`asm_data()` 空操作数分支改为成功返回；`asm_org()`
     空操作数分支改为成功返回；`asm_body()` 增加独立 `o16`/`o32` 语句处理
     （按 `want_size_prefix` 写 `66`）。
   - `tests/unit/test_lang_asm.c`：新增 11 条正例 + 位宽/重叠/负例/字节守卫。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc228-*` 用例。
   - 文档：本 ADR、ADR 索引、`syntax-v0.1.md`、`plan/roadmap.md`、
     `development-status.md`、`development-log.md`、审计报告、本卡、交接。
2. **取向**
   - 空声明按「无输出语句」处理（不写字节、不动 `max_align`、不动 `seen_stmt`）。
   - 空 `org` 按 NASM 的「空宏调用」处理：成功但不改 origin、不置 `seen_org`、
     不检查首条语句。
   - 独立前缀按行独立发射 `0x66`（第一趟加长度、第二趟写字节），不引入跨语句状态。
3. **兼容性与影响面**
   - 纯增量：11 条由报错转为接受；既有带操作数的数据声明、`org expr`、
     指令形式的字节零变化；诊断码与生成物不变。
   - 审计：候选 34→**23**、两侧成功 1244→**1255**、未定 599 不变（预期，实测为准）。
4. **被否决的方案与理由**：见 ADR-0168 §4——持久状态位、同行多前缀、
   前缀修饰指令、通用宽数据伪指令、新增 warning、跟进 `o64`/`a16`。
5. **验证方式**
   - 期望字节来源：ADR-0168 §2（NASM 3.02 实测）。
   - 正例：11 条候选 + bits 16/32/64 六形态 + 重叠两行。
   - 负例：`dt 1`、`do 1`、`o16 o32`、`o16 nop`、`org` 重复、`org` 非 bin。
   - 守卫：带操作数的数据声明、`float`/`double`、`mov ax,1` 三模式。
   - 矩阵：`tc228-*` 全 `same`；全量矩阵无新增不符。
   - 审计：重新生成 + `--check`。
   - 全量：Debug/Release 构建 + CTest；文档门禁。

## 允许改动的文件（白名单）

- `docs/adr/0168-empty-data-and-standalone-oprefix.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-228-empty-data-and-oprefix.md`
- `src/lang_asm.c`
- `tests/unit/test_lang_asm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/diagnostics.md`（调用点 883→881，重新生成）
- `docs/syntax-v0.1.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）
- `.ai/sessions/`（本批交接记录）

## 明确禁止

- 不得改指令编码表 `insns.dat`、能力键、生成物或诊断码表。
- 不得把 `o16`/`o32` 实现成持久尺寸状态，不得顺手实现「前缀修饰指令」。
- 不得把 `dt`/`do`/`dy`/`dz` 扩成通用宽数据伪指令。
- 不得更新 Golden、放宽判据、删用例或跳过测试来绕过失败。

## 测试计划

### 红阶段（先失败）

- 现二进制：8 条空声明报 `AS127`/`AS121`，空 `org` 报 `AS143`，
  独立 `o16`/`o32` 报 `AS121`。
- 矩阵 `tc228-*` 在 tatum 侧失败。

### 绿阶段

- 改 `lang_asm.c` 三处；补单测与矩阵用例。

### 验证

- 单测：`test_lang_asm` 全绿；矩阵 `tc228-*` 全 `same`。
- 审计：重新生成报告并 `--check`，记录实测计数。
- 全量：Debug/Release 构建 + CTest；文档门禁。

## DoD

- [ ] ADR-0168 置 Accepted；本卡置 Confirmed 后再写实现。
- [ ] 三处前端改动落地，红/绿证据记录在交接。
- [ ] 单测、矩阵、审计、双配置 CTest、文档门禁全部通过。
- [ ] 关键数字按实测刷新；交接记录写卡号 TC-228。

## 需要同步的文档

- [ ] `docs/adr/0168-empty-data-and-standalone-oprefix.md`（0.1，Accepted）
- [ ] `docs/adr/README.md`
- [ ] `docs/syntax-v0.1.md`
- [ ] `docs/plan/roadmap.md`
- [ ] `docs/development-status.md`
- [ ] `docs/development-log.md`
- [ ] `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成）
- [ ] `.ai/sessions/`（SESSION-20261201-33）

## 实际改动 / 偏离项（完成后填写）

### 实际改动

- `src/lang_asm.c`：`asm_data()` 空操作数分支改为成功返回（0 字节）；
  新增 `is_wide_data_directive()` 并在 `asm_body()` 放行 `dt`/`do`/`dy`/`dz`
  空写法；`asm_org()` 顶部拦截空 org（空宏语义）；`asm_body()` 在 `times`
  之后增加独立 `o16`/`o32` 逐行发射 `0x66`（两趟一致，清单归 `LST_KIND_INSN`）。
- `tests/unit/test_lang_asm.c`：新增 11 条候选正例 + 位宽/重叠/不持久性守卫，
  翻转两处旧拒绝断言（`asm_fail("db")` / `asm_fail("org")`）；顺带用显式强转
  消除两处既有 C4057 警告；`test_lang_asm` 12771→**12815**。
- `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc228-*` 18 条，全 `same`；
  全量 1278→**1296**（1272 `same`、不符 0）。
- `docs/diagnostics.md`：删去一处 `AS127` 与一处 `AS143` 调用点，重新生成后
  881/881（100%），码仍 504；`docs/adr/0168…` 0.1→0.2（Accepted）、
  ADR 索引 1.93→1.94、`syntax-v0.1.md` 1.51→1.52、`plan/roadmap.md`
  0.153→0.154、`development-status.md` 2.127→2.128、`development-log.md`
  0.309→0.310、审计报告 0.6→0.7（重新生成）。
- 审计：两侧成功 1244→**1255**、候选 34→**23**、未定 599，`--check` 一致。
- 全量：Debug/Release 构建 0 warning（消除 C4057 后）、CTest 各 **284/284**；
  `check_docs`（235 份 / 4630 引用 / 168 ADR）、`gen_test_docs --check`、
  `doc_version --check`、`git diff --check` 全绿。

### 偏离项

- 审计 `check_docs` 计数在收口时为 235/4630/168（落 ADR 索引后的实测）。
- Debug 构建出现一次 `LNK1235: 损坏或无效的 COFF 符号表`（`tatum_core.lib`），
  串行重建恢复，判为环境瞬态，非代码回归（与 TC-227 同现象）。
- 首次 `tc228` 矩阵 filter 运行时与后台构建抢占 `tatum.exe` 报
  `PermissionError [WinError 32]`；构建结束后全量矩阵复跑，18 条全 `same`。
- `docs/diagnostics.md` 调用点 883→881 是删去两处拒绝分支的结果，码数不变。
