---
card_id: TC-060
title: `%assign` 恢复纯数值语义并在折叠处告警
level: L2
status: Done
owner: funnyddq
created: 2026-11-20
related_adr: [ADR-0051]
related_task: [preproc-parity]
related_inv: [INV-01]
---

# TC-060 `%assign` 恢复纯数值语义并在折叠处告警

> 2026-11-20 用户复核 ADR-0050 的效果后判定「`%assign` 不该存字符串」，
> 在卡片上选定 **甲：定义点告警 + 使用点报错**。本卡据此 `Confirmed`，
> 取代 TC-058 的 D1 实现。

## 目标

1. `%assign` / `%iassign` 只产出数值宏：删除「单个字符常量记号保留原文」
   的例外分支，一律 `expr_eval` 后存 `int64`。
2. 折叠字符常量时在**定义点**发一条 warning，说清原文、数值与替代写法。
3. `db ch`（`ch` 由字符常量折叠而来）继续按 ADR-0031 D2 报
   `value 25185 out of range for db`，**不改截断**。

不在范围内：`src/expr.c` 的字符常量打包规则；lang 前端 `db 300` 的值域
报错；`%define` 路径。

## 依据

- 实测（本卡开工前，tatum Debug）：
  - `%assign ch 'ab'` + `db ch` → 端到端 `61 62`（2 字节），NASM 只写 `61`；
  - `%assign ch 'abcdefgh'` + `db ch` → 端到端 8 字节，`db` 宽度校验被绕过；
  - `%if ch` / `%rep ch` 仍按 25185 求值（`%rep` 重复 25185 次，不报错）——
    即「保留原文」只影响 `db/dw/dd/dq` 四个数据指令
- 实现证据：`src/preproc.c` 的 `handle_define`（`MK_NUM` 分支）、
  `src/diag.h` 的 `diag_warn(file, line, fmt, ...)`
- ADR：**ADR-0051**（Accepted，2026-11-20，取代 ADR-0050 D1）
- 规范：`docs/macro-system.md` §3.1、`docs/keywords.md` §3.5

## 变更级别与理由

`change-control.md` §1 的 L2 判据「语言可见行为」：`%assign` 的宏形态
与 `db ch` 的产物（2 字节 → 报错）都会变，且新增一条诊断输出。

## 设计方案（编码前必填）

1. **改动点**：`src/preproc.c` 的 `MK_NUM` 分支——删掉 `m->kind = MK_LAZY`
   分支；在 `expr_eval` 成功的路径上，若折叠前宏体是单个 `TK_STRING`，
   调 `diag_warn(file, line, ...)` 后照旧 `m->value = val` 并清空宏体。
2. **顺序**：仍先 `expr_eval` 再判形态——空常量、超 8 字节、双引号三处
   校验都在求值里，先判形态会让它们绕过校验（TC-058 偏离项已记录过）。
3. **告警文案**（英文，与既有诊断风格一致，`%` 在 printf 里转义）：
   `character constant 'ab' folded into 25185 in '%assign ch'; use %define for a string macro`
4. **诊断位置**：定义点（`file` 与 `%assign` 那一行的 `line`），不是使用点。
5. **被否决的方案**：ADR-0051 §3 四条（保持 0050、`db` 改截断、`%assign`
   拒收字符常量、只改 `db` 报错文案）。
6. **验证方式**：`golden_assign` 四行期望恢复 `25185`；单测覆盖折叠数值、
   `'ab' + 0`、8 字节上限、9 字节与双引号负例、warning 是否出现；
   `db ch` 端到端必须报错且无产物；Debug 全量 ctest 与五道门禁。

## 允许改动的文件（白名单）

- `src/preproc.c`
- `tests/golden/expected/assign.asm`（`cases/assign.tasm` 不变）
- `tests/unit_tests.py`、`tests/unit/test_directives.c`、
  `tests/test-cases.cmake`、`docs/test-cases.md`（生成）
- `docs/macro-system.md`、`docs/keywords.md`
- `docs/adr/0051-assign-charconst-numeric-warning.md`、`docs/adr/README.md`、
  `docs/adr/0050-assign-charconst-preserve.md`（置 Superseded）
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/task-cards/TC-058-assign-charconst.md`（标注被取代）、
  `.ai/task-cards/TC-060-assign-charconst-numeric-warning.md`

## 明确禁止

- 不得改 `src/expr.c` 的字符常量打包规则（`'ab'` 仍为 25185）
- 不得把 `db` 的越界改成告警后截断（ADR-0031 D2）
- 不得让 `%assign` 参与运算时返回字符串（`'ab' + 0` 必须仍是 25185）
- 通用禁止项见 `AGENTS.md` §8

## 测试计划（先于实现填写）

- 修改：`golden_assign` 四行期望从 `'ab'` 改回 `25185`
- 修改：`test_assign_charconst_*` 五例——四宽度改回数值；`'ab' + 0`；
  8 字节上限改回 `7523094288207667809`；9 字节与双引号保持报错
- 新增：`test_assign_charconst_warns`——`%assign ch 'ab'` 的 stderr 含
  `folded into 25185`，退出码为 0
- 修改：`test_directives` 的 `db TOTAL, CH` 断言改回 `db 7, 25185`
- 红阶段：先改期望与断言，`golden_assign` 与单测应失败（实际输出 `'ab'`）

## 验收

- [x] `%assign ch 'ab'` 展开为 `25185`，`db/dw/dd/dq ch` 文本层为 `db 25185`
- [x] 定义点产生一条 warning，含原文与数值，退出码 0
- [x] `db ch` 端到端报 `value 25185 out of range for db` 且无产物
- [x] `%assign x 'ab' + 0` 仍为 25185，不产生 warning
- [x] `test_assign_charconst_*`、`golden_assign`、`test_directives` 全绿
- [x] Debug 全量 ctest 242/242，五道门禁全绿
- [x] ADR-0050 置 Superseded，`macro-system.md` §3.1 与 ADR-0051 口径一致

## 验收结果（2026-11-20）

| 项 | 结果 |
| --- | --- |
| 用户原始片段 | preproc 输出 `db 7, -5, 16, 8` / `db 25185` / `dw|dd|dq 25185`；stderr 一条 warning；lang 端 `db ch` 报越界、`rc=1`、无产物 |
| 可用写法 | 去掉 `db ch` 后 `dw/dd/dq` 端到端 `61 62 / 61 62 00 00 / 61 62+6×00`；`%define ch 'ab'` + `db ch` → `61 62` |
| 单测 | `TestExpression` 7 例全过；`test_directives` 681 项全过（含 `run_warn` + `last_msg` 断言） |
| golden | `golden_assign` 通过 |
| CTest | **242/242**（Debug，`unset PYTHONPATH` 后 33.6 s） |
| 门禁 | 五道全绿（97 docs / 51 ADRs / 242 用例） |

## 偏离项

无。实现与设计稿一致；`%iassign` 走同一分支，告警文案按 `dname` 输出
真实指令名（`assign` / `iassign`），未写死 `%assign`。
