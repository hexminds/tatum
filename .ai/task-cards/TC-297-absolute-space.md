---
card_id: TC-297
title: 在 --syntax=nasm 下支持 [absolute] 绝对空间
level: L2
status: Done
owner: funnyddq
created: 2026-12-10
confirmed: 2026-12-10
related_adr: [ADR-0209]
related_task: TC-294 登记的 [absolute] 缺口
related_inv: [INV-01, INV-04, INV-06]
---

# TC-297 在 --syntax=nasm 下支持 `[absolute]` 绝对空间

## 目标

`--syntax=nasm` 下，`[absolute expr]` 与裸写 `absolute expr` 进入绝对
空间：其中的标签成为绝对常量，`res*`/`alignb` 只推进偏移，数据与指令
发射报新增的 `AS279`，`section`/`[section]` 退出绝对空间。默认方言不变。

## 依据

- 规范条款：ADR-0209（Accepted）、ADR-0074 §4.2、ADR-0208
- 设计章节：无（纯前端语句分派与布局状态）
- 上游计划项：TC-294 登记的 `bracket-gap-absolute`

## 变更级别与理由

L2：新增 NASM 方言可见语法与布局语义，属语言可见行为；需 Accepted ADR
（ADR-0209，2026-12-10 用户选定 `[absolute]`）。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `src/lang_asm_internal.h`：`Asm` 增加 `abs_depth`/`abs_base`/
     `abs_off`；声明 `asm_absolute()`。
   - `src/lang_asm.c`：方括号白名单加入 `absolute`；新增裸写
     `absolute` 分派；绝对空间内拦截数据/指令/`incbin`/独立 `o16`/`o32`
     发射并报 `AS279`；第二趟前重置绝对状态。
   - `src/lang_asm_symbol.c`：`define_label` 在绝对空间内写 `equ` 常量；
     `asm_labels` 在绝对空间内第二趟也定义标签。
   - `src/lang_asm_directive.c`：新增 `asm_absolute()`（解析常量基址、
     设置状态、拒绝 struc 内嵌套）；`asm_section` 成功后清除绝对状态；
     `asm_org` 在绝对空间内直接返回。
   - `src/lang_asm_data.c`：`asm_res` 在绝对空间内只推进 `abs_off`；
     `asm_align_ex` 按 `align`/`alignb` 分别报错与推进。
   - `src/lang_asm_eval.c`：`$`/`$$` 在绝对空间内取绝对位置与基址。
   - `src/lang_asm_output.c`：`asm_init` 初始化三个字段。
   - `src/diag_codes.def`：新增 `AS278`、`AS279`；生成器重写
     `docs/diagnostics.md` 与 `src/diag_codes_table.h`。
   - `tests/unit/test_lang_asm.c`：正例与负例。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：`bracket-absolute-*` 与
     `absolute-*` 用例，关闭 `bracket-gap-absolute`。
   - `tests/test-cases.cmake`、`docs/test-cases.md`：同步矩阵描述与计数。
   - `docs/adr/0209-absolute-space.md`（新增）、
     `docs/adr/0074-nasm-syntax-mode.md` §4.2、`docs/adr/README.md`。
   - `docs/development-status.md`、`docs/development-log.md`、
     `.ai/handoff-practices.md`、`.ai/sessions/`、本卡。

2. **取向**：不建真实绝对段。复用 `equ` 常量表承载绝对标签（与 `struc`
   同路），布局状态只加一个「绝对空间」标志与两个整数偏移；发射拦截放在
   `asm_body` 的伪指令分派之前，避免每个数据处理器各改一遍。

3. **兼容性与影响面**：不带 `[absolute]` 的源码零变化；默认方言零变化；
   不改编码数据、生成表、CLI 与既有 Golden。对象格式里绝对标签不进
   符号表（ADR-0209 D6），矩阵只覆盖 `-f bin`。新增两个诊断码改变
   `docs/diagnostics.md` 与覆盖率统计。

4. **被否决的方案与理由**：见 ADR-0209 §3（真实绝对段、只做 `res*`、
   静默丢弃、只支持 bin、复用 AS277）。

5. **验证方式**：
   - 单元正例（NASM 3.02 实测字节）：
     `[absolute 0x100]` + `foo: resb 4` + `bar: resw 2` +
     `[section .text]` + `dd foo, bar` → `00 01 00 00 04 01 00 00`；
     `[absolute 0]` + `resb 1` → 0 字节；
     `[absolute 0x100]` + `x: resb 4` + `y equ $` + `dd y` →
     `04 01 00 00`；
     `[absolute 0]` + `x: resb 1` + `alignb 8` + `y: resb 1` +
     `dd x, y` → `00 00 00 00 08 00 00 00`。
   - 负例：`[absolute 0]` + `dd 1`/`nop` → `AS279`；`[absolute]`、
     `[absolute NOPE]`、struc 内 `[absolute]` → `AS278`；tatum 方言
     `[absolute 0]` 仍 `AS165`。
   - 矩阵：`bracket-absolute-*` 正例 `same`，数据/指令/未定义/空基址
     登记 `nasm_err`；`bracket-gap-absolute` 删除。0 条不符。
   - 完整 Debug/Release CTest 与文档门禁。

## 允许改动的文件（白名单）

- `src/lang_asm.c`、`src/lang_asm_internal.h`、`src/lang_asm_symbol.c`
- `src/lang_asm_directive.c`、`src/lang_asm_data.c`、`src/lang_asm_eval.c`
- `src/lang_asm_output.c`、`src/diag_codes.def`
- `docs/diagnostics.md`、`src/diag_codes_table.h`（仅重新生成）
- `tests/unit/test_lang_asm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `tests/test-cases.cmake`、`docs/test-cases.md`（仅重新生成）
- `docs/adr/0209-absolute-space.md`（新增）
- `docs/adr/0074-nasm-syntax-mode.md`、`docs/adr/README.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/handoff-practices.md`、`.ai/sessions/`、本卡

## 明确禁止

- 手改 `docs/diagnostics.md`、`docs/test-cases.md` 或
  `src/diag_codes_table.h`。
- 实现 `[map]`/`[list]`/`[warning]`/`[error]`。
- 建真实绝对段、改对象符号表或重定位契约。
- 修改默认方言行为、编码数据、生成表或 CLI 契约。
- 为过测试放宽 `AS278`/`AS279` 判据或删既有用例。

## 测试计划（先于实现填写）

- 新增/修改的测试：`test_lang_asm.c` 的 `[absolute]` 块；
  `nasm_syntax_matrix.py` 的 `bracket-absolute-*`/`absolute-*` 组。
- 红阶段命令与预期失败：先加测试，编译后运行 `test_lang_asm`，预期
  正例因 `AS277` 失败、负例因无 `AS278`/`AS279` 失败；矩阵
  `bracket-absolute-*` 预期 `tatum_err`。
- 失败路径：缺基址、未定义基址、数据/指令发射、`align` 需填充、
  struc 内嵌套。

## 验收

- [x] 红阶段：先写测试并看到失败（`test_lang_asm` 13 条失败；
      矩阵子集 11 条中 7 条不符）
- [x] 绿阶段：实现后相关测试全绿（`test_lang_asm` 14449 checks；
      矩阵全量 2189 条、不符 0）
- [x] 按 `AGENTS.md` §2.2「编码器/词法/解析器/执行器核心代码」执行：
      模块测试 + 完整 Debug/Release CTest（各 287/287）
- [x] `docs/diagnostics.md` 已由 `tests/gen_diag_codes.py` 重新生成
      （520 码 / 922 调用点）
- [x] 矩阵 `bracket-absolute-*` 与 `absolute-*` 类别符合 EXPECT，
      `bracket-gap-absolute` 已删除
- [x] 受控文档已升版且本卡只做一轮 `+0.1`
- [x] 无新增编译警告

## 需要同步的文档

- [x] `docs/development-status.md`
- [x] `docs/development-log.md`
- [x] `docs/adr/0074-nasm-syntax-mode.md` §4.2、`docs/adr/README.md`
- [x] `.ai/handoff-practices.md`、交接记录

## 实际改动 / 偏离项（完成后填写）

- `src/lang_asm_internal.h`：`Asm` 增加 `abs_depth`/`abs_base`/`abs_off`，
  声明 `asm_absolute()`。
- `src/lang_asm.c`：方括号白名单加 `absolute`；新增裸写 `absolute` 分派；
  数据/指令/`incbin`/独立 `o16`/`o32` 的发射拦截报 `AS279`；第二趟前
  重置绝对状态。
- `src/lang_asm_symbol.c`：`define_label` 在绝对空间内写 `equ` 常量；
  `asm_labels` 的三个定义分支在绝对空间内第二趟也定义标签。
- `src/lang_asm_directive.c`：新增 `asm_absolute()`（常量基址、点名未定义
  符号、拒绝 struc 内嵌套）；`asm_section` 成功后清除绝对状态；
  `asm_org` 在绝对空间内直接返回。
- `src/lang_asm_data.c`：`asm_res` 只推进 `abs_off`；`asm_align_ex` 对
  `alignb` 推进偏移、对需要填充的 `align` 报 `AS279`。
- `src/lang_asm_eval.c`：`$`→`abs_base + abs_off`、`$$`→`abs_base`。
- `src/lang_asm_output.c`：`asm_init` 初始化三个字段。
- `src/diag_codes.def`：新增 `AS278`/`AS279`（520 码 / 922 调用点）。
- 测试：`test_lang_asm` **14449** checks（红阶段 13 条失败）；矩阵
  2177→**2189**（NASM 通过 2082、逐字节相同 2031、不符 0；新增 9 条
  `same` + 4 条 `nasm_err`，删除 `bracket-gap-absolute`）。
- 文档：新增 ADR-0209；ADR-0074 §4.2 拆出 `[absolute]` 已完成行并登记
  对象格式符号偏离；ADR README、status、log、handoff、session 同步。
- 升版：ADR-0074 0.23→0.24、ADR README 1.137→1.138、status
  2.200→2.201、development-log 0.386→0.387；ADR-0209 新增 0.1。
- 偏离：无。实现前补测了 `align 8`（无填充时通过）与裸写 `absolute`
  两种 NASM 行为，均按 ADR-0209 D2/D4 实现。
- 验证：Debug/Release 全量构建零告警；CTest 各 287/287；文档门禁
  （`check_docs`、`gen_test_docs --check`、`doc_version --check`）全过。
- 未提交 git（未获授权）。
