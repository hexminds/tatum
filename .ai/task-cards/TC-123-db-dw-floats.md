---
card_id: TC-123
title: NASM db/dw 的 8/16 位浮点字面量
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-24
related_adr: [ADR-0087, ADR-0074, ADR-0068]
related_task: [TC-122]
related_inv: [INV-01]
---

# TC-123 NASM `db`/`dw` 的 8/16 位浮点字面量

## 目标

在 `--syntax=nasm` 下让 `db 1.5` 写出 `3c`、`dw 1.5` 写出 `003e`，与
NASM 3.02 逐字节相同；tatum 默认方言仍报 `AS011`。已登记的 2 条 dw
中点值 `diff:` 不算通过，但必须显式登记而非静默。

## 依据

- 事实与源码取证：ADR-0087 §2（NASM 3.02 `fp_formats[]` / `float_const()`
  与 112 个逐字节探针）。
- 决策与理由：ADR-0087 D1–D6。
- 防漂移：矩阵新增 `db-float` / `dw-float` 族，含 2 条 `diff:` 登记。

## 变更级别与理由

L2：改浮点求值分支 + 新诊断码 + 测试与文档；不碰指令编码、对象格式
与 CLI。黄区按完整流程执行。

## 设计方案（编码前必填）

1. **改动点与文件**：`src/lang_asm.c` 的 `eval_float_bits()` 与
   `emit_data_value()`；`src/diag_codes.def` 加 `AS254`；矩阵与
   `tests/unit/test_lang_asm.c`；文档同步升版。
2. **取向**：`eval_float_bits()` 按 width 显式分三路（1/2/4/8）；
   1/2 路用 `strtod()` + `frexp()`，按 ADR-0087 D2/D3 舍入并写回
   `uint64_t`；`emit_data_value()` 的浮点分派从 `width == 4 || 8`
   扩到 `a->nasm` 下的四种宽度。
3. **兼容性与影响面**：`dd`/`dq` 与 `float`/`double` 路径零改动；默认
   方言的 `AS011` 反例钉住；诊断码 484 → 485。
4. **被否决的方案与理由**：两方言都支持推翻 ADR-0074 D3（A）；完整
   移植 NASM 任意精度转换器收益仅覆盖二进制中点字面量（B，见 ADR-0087
   §8）；只支持精确值会放大 gap（C）；按 OCP E4M3FN 实现与 NASM 的
   `db 480.0` 冲突（D）。
5. **验证方式**：NASM 3.02 `-f bin` 逐字节样本（ADR-0087 §2.2）；
   `diff:` 用例必须报 `bytes_diff` 且与 EXPECT 一致。

## 允许改动的文件（白名单）

- `src/lang_asm.c` / `src/diag_codes.def` / `src/diag_codes_table.h`（生成物）
- `tests/compare_nasm/nasm_syntax_matrix.py` / `tests/unit/test_lang_asm.c`
- `docs/adr/0087-db-dw-floats.md` / `docs/adr/0074-nasm-syntax-mode.md` /
  `docs/adr/README.md` / `docs/syntax-v0.1.md` / `docs/diagnostics.md`（生成物）
- `docs/plan/roadmap.md` / `docs/development-status.md` / `docs/development-log.md` /
  `.ai/sessions/`
- `.ai/task-cards/TC-123-db-dw-floats.md`

## 明确禁止

- 不改 tatum 默认方言的 `AS011`。
- 不改 `dd`/`dq` / `float` / `double` 的既有字节。
- 不改 `insns.dat`、CLI 与语料目录。
- 不手改生成物。

## 测试计划（先于实现填写）

- 新增/修改的测试：矩阵新增 10 条 `db-float*` / `dw-float*`（原有
  `dd`/`dq` float 2 条不重复计），其中 2 条登记 `diff:`；
  `tests/unit/test_lang_asm.c` 加逐字节与方言隔离断言。
- 红阶段命令与预期失败：`python tests/compare_nasm/nasm_syntax_matrix.py
  --tatum build/bin/Debug/tatum.exe --filter float --verbose` → 新正例
  `tatum_err`（`AS011`）。
- 失败路径：无法解析的浮点字面量、默认方言、中点 `diff:` 两条。

## 验收

- [x] 红阶段：先写测试并看到失败（8 条正例全 `AS011`）
- [x] 绿阶段：实现后相关测试全绿（float filter 11 条 9 same /
      2 登记 diff；全量 116 条 92 same / 2 diff / 2 gap）
- [x] 按 `AGENTS.md` §2.2 对应行执行完整验证（Debug/Release CTest、
      `unit_tests.py` 268、三判据脚本、七道门禁）
- [x] 生成物已重新生成并通过检查脚本（`diag_codes_table.h` /
      `docs/diagnostics.md`，485 码 / 覆盖 771）
- [x] 受控文档已升版（ADR-0087 0.1→0.2、log 0.181→0.182、status 1.94、
      ADR 索引 0.96、syntax 0.95、roadmap 0.84）
- [ ] 提交信息含 type 前缀与编号锚点（待用户授权提交）
- [x] 无新增编译警告

## 需要同步的文档

- [x] `docs/development-status.md`、`docs/development-log.md`
- [x] `docs/adr/README.md`、`docs/plan/roadmap.md`、`docs/syntax-v0.1.md` §9.5
- [x] ADR-0074 §4.2

## 实际改动 / 偏离项（完成后填写）

- **红阶段**：矩阵先加 8 条 `db-float*` / `dw-float*` 正例
  （`python tests/compare_nasm/nasm_syntax_matrix.py --filter float`），
  8 条全部 `tatum_err`（`AS011`）；2 条中点值预登记 `diff:`。
- **实现**：`src/lang_asm.c` 加 `nasm_small_float_bits()`（`db` exp4/mant3
  bias 7、`dw` exp5/mant10 bias 15，`strtod()` + ties 向下 + 非规格化与
  Inf 饱和），`eval_float_bits()` 按 width 1/2/4/8 显式分支；
  `emit_data_value()` 的浮点分派在 `a->nasm` 下扩到四种宽度。
  `src/diag_codes.def` 加 `AS254`（484 → 485），生成物由脚本重生成。
- **绿阶段**：语法矩阵 float filter 11 条（9 same / 2 登记 diff /
  0 EXPECT 不符），全量 116 条（92 same / 2 diff / 2 gap /
  0 EXPECT 不符）；`test_lang_asm` 8877 → **8909 checks**；宏矩阵 186 条
  183 same；语料 71/71；Debug CTest 280/280（unit_python 首轮因 `_temp_*`
  残留触发批量删除守卫，清理后重跑全绿）。
- **偏离项**：dw 中点值按 ties 向下实现，与 NASM 的 round-half-even
  差 1 LSB，矩阵登记 2 条 `diff:`（`dw-float-tie1` / `dw-float-tie2`）。
  收口期全枚举取证发现差异面更广（二进制中点 2932/10240），但现实
  十进制写法 190/190 一致；详情与「本卡不修、另立 ADR」的理由见
  ADR-0087 §8。
- **状态**：实现与文档同步完成，待用户授权提交。
