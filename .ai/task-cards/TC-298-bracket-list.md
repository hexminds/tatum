---
card_id: TC-298
title: 在 --syntax=nasm 下支持 [list] 清单开关
level: L2
status: Done
owner: funnyddq
created: 2026-12-10
confirmed: 2026-12-10
related_adr: [ADR-0210]
related_task: TC-294 登记的 [list] 缺口
related_inv: [INV-01, INV-04, INV-06]
---

# TC-298 在 `--syntax=nasm` 下支持 `[list]` 清单开关

## 目标

`--syntax=nasm` 下，`[list +]` / `[list -]` 控制后续源码行是否进入 `-l`
清单；参数首字符非法或缺失报 `AS280`。默认方言、目标字节、符号区与
统计不变。

## 依据

- 规范条款：ADR-0210（Accepted）、ADR-0074 §4.2、ADR-0208
- 设计章节：无（前端语句分派 + 清单渲染）
- 上游计划项：TC-294 登记的 `bracket-gap-list`

## 变更级别与理由

L2：新增 NASM 方言可见语法，并改变清单（`--list`）这一用户可见产物的
内容；需 Accepted ADR（ADR-0210，2026-12-10 用户选定 `[list]`）。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `src/lang_asm_internal.h`：`Asm` 增加 `bool list_on`；`LstRec` 增加
     `bool listed`；声明 `asm_list()`。
   - `src/lang_asm.c`：方括号白名单加入 `list`；`asm_stmt` 在语句开始时
     把 `list_on` 写入 `r->listed`（两趟一致）；第二趟前重置。
   - `src/lang_asm_directive.c`：新增 `asm_list()`（首字符判据、`AS280`）。
   - `src/lang_asm_output.c`：`asm_init` 置 `list_on = true`；
     `render_listing` 跳过 `!listed` 的行。
   - `src/diag_codes.def`：新增 `AS280`；生成器重写 `docs/diagnostics.md`
     与 `src/diag_codes_table.h`。
   - `tests/unit/test_lang_asm.c`：清单可见性、参数边界与 `AS280` 负例。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：`bracket-list-*` 用例，
     删除 `bracket-gap-list`。
   - `tests/test-cases.cmake`、`docs/test-cases.md`：计数同步。
   - `docs/adr/0210-bracket-list.md`（新增）、
     `docs/adr/0074-nasm-syntax-mode.md` §4.2、`docs/adr/README.md`。
   - `docs/development-status.md`、`docs/development-log.md`、
     `.ai/handoff-practices.md`、`.ai/sessions/`、本卡。

2. **取向**：不新增清单子系统。沿用 `LstRec`，只加一个布尔可见性字段；
   指令在 `asm_stmt` 执行前采样状态，因此 `[list -]` 行可见、`[list +]`
   行不可见，与 NASM 实测一致。参数只读首个记号的首字符，后缀忽略。

3. **兼容性与影响面**：`[list]` 只出现在 `--syntax=nasm`；默认方言仍报
   `AS165`。未使用 `[list]` 的源码清单输出零变化（`listed` 恒真）。
   目标字节、CLI 选项、符号区、交叉引用与统计不变。新增一个诊断码改变
   `docs/diagnostics.md` 与覆盖率统计。

4. **被否决的方案与理由**：见 ADR-0210 §3（接受但不生效、严格参数、
   跳过字节、复用 `AS277`）。

5. **验证方式**：
   - 单元正例（NASM 3.02 实测）：`bits 16` + `db 1` + `[list -]` +
     `db 2` + `[list +]` + `db 3`，字节 `01 02 03`；清单中有 `db 1`、
     `[list -]`、`db 3`，没有 `db 2` 与 `[list +]`。
   - 参数边界：`[list +/-]`、`[list -x]`、`[list ++]` 按首字符生效；
     `[list]`、`[list foo]`、`[list x-]` 报 `AS280`；无 `--list` 时也报。
   - 默认方言 `[list -]` 仍 `AS165`。
   - 矩阵：`bracket-list-*` 正例 `same`，缺参/坏参 `nasm_err`；删除
     `bracket-gap-list`。
   - 完整 Debug/Release CTest 与文档门禁。

## 允许改动的文件（白名单）

- `src/lang_asm.c`、`src/lang_asm_internal.h`、`src/lang_asm_directive.c`
- `src/lang_asm_output.c`、`src/diag_codes.def`
- `docs/diagnostics.md`、`src/diag_codes_table.h`（仅重新生成）
- `tests/unit/test_lang_asm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `tests/test-cases.cmake`、`docs/test-cases.md`（仅重新生成）
- `docs/adr/0210-bracket-list.md`（新增）
- `docs/adr/0074-nasm-syntax-mode.md`、`docs/adr/README.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/handoff-practices.md`、`.ai/sessions/`、本卡

## 明确禁止

- 手改 `docs/diagnostics.md`、`docs/test-cases.md` 或
  `src/diag_codes_table.h`。
- 实现 `[map]`/`[warning]`，或让 `[list]` 影响目标字节、符号区、统计。
- 支持裸写 `list`（NASM 自己把它当标签）。
- 修改默认方言行为、编码数据或 CLI 契约。
- 为过测试放宽 `AS280` 判据或删既有清单用例。

## 测试计划（先于实现填写）

- 新增/修改的测试：`test_lang_asm.c` 的清单段新增 `[list]` 子块；
  `nasm_syntax_matrix.py` 的 `bracket-list-*` 组。
- 红阶段命令与预期失败：先加测试，运行 `test_lang_asm` 预期 `[list -]`
  仍按 `AS277` 失败；矩阵 `bracket-list-*` 预期 `tatum_err`。
- 失败路径：缺参数、首字符非法、默认方言仍拒收。

## 验收

- [x] 红阶段：先写测试并看到失败（`test_lang_asm` 7 条失败；矩阵子集
      4 条不符）
- [x] 绿阶段：实现后相关测试全绿（`test_lang_asm` 14468 checks；
      矩阵全量 2195 条、不符 0）
- [x] 按 `AGENTS.md` §2.2「编码器/词法/解析器/执行器核心代码」执行：
      模块测试 + 完整 Debug/Release CTest（各 287/287）
- [x] `docs/diagnostics.md` 已由 `tests/gen_diag_codes.py` 重写
      （521 码 / 924 调用点）
- [x] 矩阵 `bracket-list-*` 符合 EXPECT，`bracket-gap-list` 已删除
- [x] 受控文档已升版且本卡只做一轮 `+0.1`
- [x] 无新增编译警告

## 需要同步的文档

- [x] `docs/development-status.md`
- [x] `docs/development-log.md`
- [x] `docs/adr/0074-nasm-syntax-mode.md` §4.2、`docs/adr/README.md`
- [x] `.ai/handoff-practices.md`、交接记录

## 实际改动 / 偏离项（完成后填写）

- `src/lang_asm_internal.h`：`LstRec.listed`、`Asm.list_on`、`asm_list` 声明。
- `src/lang_asm.c`：白名单加 `list`；`asm_stmt` 在语句开始时采样
  `list_on` 写入 `listed`；第二趟前重置。
- `src/lang_asm_directive.c`：`asm_list()` 首字符判据，缺参/坏参报 `AS280`。
- `src/lang_asm_output.c`：`asm_init` 置 `list_on = true`；
  `render_listing` 跳过 `!listed` 的行。
- `src/diag_codes.def`：新增 `AS280`（521 码 / 924 调用点）。
- 测试：`test_lang_asm` **14468** checks（红阶段 7 条失败）；矩阵
  2189→**2195**（NASM 通过 2085、逐字节相同 2035、不符 0；新增 4 条
  `same` + 3 条 `nasm_err`，删除 `bracket-gap-list`）。
- 文档：新增 ADR-0210；ADR-0074 §4.2 拆出 `[list]` 已完成行，剩余
  `[map]`/`[warning]` 两条 gap；ADR README、status、log、handoff、session
  同步。
- 升版：ADR-0074 0.24→0.25、ADR README 1.138→1.139、status
  2.201→2.202、development-log 0.387→0.388；ADR-0210 新增 0.1。
- 偏离：无实现偏离。红阶段测试自身修正了一处空缓冲区 `memcmp` 崩溃。
- 验证：Debug/Release 全量构建零告警；CTest 各 287/287；文档门禁
  （`check_docs`、`gen_test_docs --check`、`doc_version --check`、
  `check_context_budget`）全过。
- 未提交 git（未获授权）。
