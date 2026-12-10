---
card_id: TC-294
title: 在 --syntax=nasm 下支持 7 个映射型方括号伪指令
level: L2
status: Done
owner: funnyddq
created: 2026-12-10
confirmed: 2026-12-10
related_adr: [ADR-0208]
related_task: TC-293 登记的 NASM 方括号伪指令缺口
related_inv: [INV-01, INV-04, INV-06]
---

# TC-294 在 --syntax=nasm 下支持 7 个映射型方括号伪指令

## 目标

`--syntax=nasm` 下，语句首的 `[bits …]`、`[org …]`、`[section …]`、
`[global …]`、`[extern …]`、`[cpu …]`、`[default …]` 与不带方括号的
写法逐字节相同；非法方括号写法报新增的 `AS277`。默认方言不变。

## 依据

- 规范条款：ADR-0208（Accepted）、ADR-0074 §4.2、ADR-0083、ADR-0168
- 设计章节：`docs/design-insn-tables.md` 不涉及（纯前端语句分派）
- 上游计划项：无；由 TC-293 的缺口登记转出

## 变更级别与理由

L2：新增 NASM 方言可见语法 `[directive …]`，属语言可见行为；需 Accepted
ADR（ADR-0208，2026-12-10 用户选定 7 个映射型）。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `src/lang_asm.c`：`asm_body` 在取到 head 后、`LANG_TOK_IDENT`
     检查前，识别 `a->nasm && head == "["`；新增静态函数
     `asm_bracket_directive()`：找首个 `]`、拒绝缺失/残留/空括号、
     校验 7 个名字、构造内层 `LangIrStmt` 切片并递归 `asm_body`。
   - `src/diag_codes.def`：新增 `AS277`。
   - `docs/diagnostics.md`：由 `tests/gen_diag_codes.py` 重新生成。
   - `tests/unit/test_lang_asm.c`：新增方括号正例 7 组、`AS277` 负例
     3 组、tatum 方言仍 `AS165` 1 组。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：7 个支持项转 `same`，
     另加 3 个 `nasm_err` 与 4 个 `gap:AS277`。
   - `tests/test-cases.cmake`、`docs/test-cases.md`：同步矩阵描述。
   - `docs/adr/0074-nasm-syntax-mode.md` §4.2：更新方括号行。
   - `docs/development-status.md`、`docs/development-log.md`、本卡、
     `.ai/handoff-practices.md`、`.ai/sessions/`。

2. **取向**：复用既有伪指令处理器，不在括号层重写语义；递归调用的
   内层语句只含「名字 + 参数」，`line/col` 取名字记号。识别只在
   `--syntax=nasm`，默认方言走原 `AS165` 路径。

3. **兼容性与影响面**：不带括号的写法零变化；默认方言零变化；不改
   编码数据、生成表、对象格式或 CLI。新诊断码使 `docs/diagnostics.md`
   与覆盖率统计变化，但不改既有码的文案。

4. **被否决的方案与理由**：见 ADR-0208 §3（词法层剥离、一次做 11 个、
   静默无操作、复用 AS165 合并四类错误）。

5. **验证方式**：
   - 单元字节判据来自 NASM 3.02（2026-12-10 实测）：
     `[bits 64]`+`mov rax,rbx`=`48 89 D8`；`[org 0x100]`+`db 1`=`01`；
     `[section .text]`+`db 1`=`01`；`[global f]`+`f:`+`ret`=`C3`；
     `[extern puts]`=0 字节；`[cpu 8086]`+`mov ax,bx`=`89 D8`；
     `[default rel]`+`mov rax,[x]`=`48 8B 05 00…`（15 字节）。
   - 负例：`[bits 64` 由分组层报 `PA011`；`[bits 64] db 1`、`[db 1]`
     报 `AS277`；tatum 方言 `[bits 64]` 仍 `AS165`。
   - 矩阵 0 条不符；完整 Debug/Release CTest。

## 允许改动的文件（白名单）

- `src/lang_asm.c`、`src/diag_codes.def`
- `docs/diagnostics.md`（仅重新生成）
- `tests/unit/test_lang_asm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `tests/test-cases.cmake`、`docs/test-cases.md`（仅重新生成）
- `docs/adr/0208-bracket-pseudo-instructions.md`（新增）
- `docs/adr/0074-nasm-syntax-mode.md`、`docs/adr/README.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/handoff-practices.md`、`.ai/sessions/`、本卡

## 明确禁止

- 手改 `docs/diagnostics.md` 或 `docs/test-cases.md`。
- 实现 `[absolute]`/`[map]`/`[list]`/`[warning]`/`[error]`。
- 修改默认方言行为、编码数据、生成表或 CLI 契约。
- 为过测试放宽 `AS277` 判据或删既有用例。

## 测试计划（先于实现填写）

- 新增/修改的测试：`test_lang_asm.c` 的方括号块；
  `nasm_syntax_matrix.py` 的 `bracket-*` 组。
- 红阶段命令与预期失败：先加单元测试，编译后运行 `test_lang_asm`，
  预期 7 组正例因 `AS165` 失败、3 组负例因无 `AS277` 失败。
- 失败路径：缺失 `]`、`]` 后有残留、空括号、未识别名字。

## 验收

- [ ] 红阶段：先写测试并看到失败（记录命令 + 失败数）
- [ ] 绿阶段：实现后相关测试全绿（记录命令 + 通过数）
- [ ] 按 `AGENTS.md` §2.2「编码器/词法/解析器/执行器核心代码」执行：
      模块测试 + 完整 Debug/Release CTest
- [ ] `docs/diagnostics.md` 已重新生成并通过 `--check`
- [ ] 矩阵 7 个支持项 `same`、4 个剩余项 `gap:AS277`、3 个 `nasm_err`
- [ ] 受控文档已升版且本卡只做一轮 `+0.1`
- [ ] 无新增编译警告

## 需要同步的文档

- [ ] `docs/development-status.md`
- [ ] `docs/development-log.md`
- [ ] `docs/adr/0074-nasm-syntax-mode.md` §4.2、`docs/adr/README.md`
- [ ] `.ai/handoff-practices.md`、交接记录

## 实际改动 / 偏离项（完成后填写）

- `src/lang_asm.c`：`asm_body` 在 head 的标识符检查前识别 nasm 方言的
  `[`，新增 `asm_bracket_directive()`；以首个 `]` 结束，拒绝残留/空括号/
  未识别名字，构造内层切片递归调用 `asm_body`。
- `src/diag_codes.def`：新增 `AS277`（518 码 / 915 调用点），生成器
  重写 `docs/diagnostics.md` 与 `src/diag_codes_table.h`。
- 测试：`test_lang_asm` **14419** checks（新增 7 组正例 + 4 组负例；
  红阶段 10 条失败）；矩阵 2166→**2177**（7 条转 `same`、4 条
  `gap:AS277`、4 条 `nasm_err`，0 不符）。
- 文档：新增 ADR-0208；ADR-0074 §4.2 拆成「已支持 7 个」与「剩余 4 个」，
  §5 条数改 2177；ADR README 加索引；status/log/handoff/session 同步。
- 升版：ADR-0074 0.22→0.23、ADR README 1.136→1.137、
  status 2.199→2.200、development-log 0.383→0.384；ADR-0208 新增 0.1。
- 偏离：初始方案把「缺少 `]`」记为 `AS277`，红阶段发现语句分组层
  `parse_raw` 已报 `PA011`；已改 ADR-0208 D2/D3 与测试，实现按新方案。
  单测 `[cpu 8086]` 补 `[bits 16]`（tatum 默认 64 位、NASM `-f bin`
  默认 16 位），避免 `AS095` 误伤。
- 验证：Debug/Release 全量构建零告警；CTest 各 287/287；文档门禁全过。
- 未提交 git（未获授权）。
