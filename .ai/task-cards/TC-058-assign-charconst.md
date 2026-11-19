---
card_id: TC-058
title: `%assign` 遇到纯字符常量时保留原文
level: L2
status: Done
owner: funnyddq
created: 2026-11-20
related_adr: [ADR-0050]
related_task: [preproc-parity]
related_inv: [INV-01]
---

# TC-058 `%assign` 遇到纯字符常量时保留原文

> 2026-11-20 用户探针 `%assign ch 'ab'` + `db ch` 暴露出 preproc 输出
> `db 25185`、下游必然越界；用户在卡片上选定 **A：保留字符常量文本**，
> 本卡据此 `Confirmed` 并开工。
>
> **已被取代**：同日用户复核后发现「保留原文」让 `%assign` 的语义随操作数
> 形态漂移，且 `db ch` 静默写出与 NASM 不同的字节（2 字节 vs 1 字节），
> 判定不合理。本卡的 D1 实现由 **TC-060 / ADR-0051** 撤回——`%assign`
> 恢复纯数值，折叠处改为在定义点告警。本卡保留作为决策留痕，不再改动。

## 目标

`%assign` / `%iassign` 展开后若宏体**恰好是一个字符常量记号**，按原文保存
（等价 `%define` 的展开形态），使 `db ch` 写出 `61 62` 而不是折成
`db 25185` 后越界。判据：`%assign ch 'ab'` 后 `db/dw/dd/dq ch` 的字节与
`%define ch 'ab'` 逐字节相同。

不在范围内：`%assign` 参与运算的数值语义（`'ab' + 1` 仍为 25186）；
lang 前端的值域检查（`db 300` 仍报错，ADR-0031 D2 不动）；`%define` 路径。

## 依据

- 实测：NASM 3.02 `%assign` 折成 25185、`db` 截断成 `61`；`%define` 保留
  `'ab'`、`db` 写出 `61 62`；tatum 改前与 NASM 的 `%assign` 文本层一致但
  下游报错
- 实现证据：`src/preproc.c` 的 `handle_define`（`MK_NUM` 分支）、
  `src/expr.c:118` 的 `parse_charconst`（1..8 字节小端打包）
- ADR：**ADR-0050**（Accepted，2026-11-20）
- 规范：`docs/macro-system.md` §3.1（`MK_NUM` 语义）

## 变更级别与理由

`change-control.md` §1 的 L2 判据「语言可见行为」：同一份源在 `db` 上的
产物字节会变（1 字节 → 2 字节），属于宏展开语义变更，走 ADR。

## 设计方案（编码前必填）

1. **改动点**：`src/preproc.c` 的 `MK_NUM` 分支加一个判据——展开后
   `body.n == 1 && body.v[0].kind == TK_STRING` 时把 `m->kind` 置为
   `MK_LAZY` 并保留宏体，不求值；其余情形保持原路径。
2. **取向**：不新增字段、不新增 kind，复用 `MK_LAZY` 的「宏体原文展开」
   形态——`%assign` 与 `%define` 对字符常量的存储因此天然同构，释放路径
   也不需要新分支（`macro_free` 已按 body 是否为空处理）。
3. **兼容性与影响面**：`%assign` 的数值路径零变化；`%rep ch` 一类把字符
   常量当计数器的写法会从「折成 25185」变成「报非数值参数」，属 ADR-0050
   §4 的已知负向，需在 `macro-system.md` 写清。
4. **被否决的方案**：ADR-0050 §3 三条（报错要求改 `%define`、改 `db`
   截断告警、由下游宽度决定）。
5. **验证方式**：`golden_assign`（四行期望改成 `'ab'`）、
   `tests/unit_tests.py` 的 `test_assign_charconst_*` 五例、两步端到端
   （preproc 产物再喂 `--frontend=lang`）逐字节比对 `%define` 路径，
   以及 Debug 全量 ctest 与五道门禁。

## 允许改动的文件（白名单）

- `src/preproc.c`
- `tests/golden/cases/assign.tasm`、`tests/golden/expected/assign.asm`
- `tests/unit_tests.py`、`tests/test-cases.cmake`、`docs/test-cases.md`（生成）
- `docs/macro-system.md`、`docs/keywords.md`（`%assign` 条目）
- `docs/adr/0050-assign-charconst-preserve.md`、`docs/adr/README.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/task-cards/TC-058-assign-charconst.md`、`.ai/sessions/`

## 明确禁止

- 不得改 `src/expr.c` 的字符常量打包规则（`'ab'` 仍为 25185）
- 不得改 lang 前端的 `emit_value` 值域检查
- 不得让 `%assign` 的**运算**结果变成字符串（只认单个记号）
- 通用禁止项见 `AGENTS.md` §8

## 测试计划（先于实现填写）

- 修改：`golden_assign` 期望四行从 `db 25185` 等改为 `db 'ab'` 等
- 新增：`test_assign_charconst_preserved`（四宽度原文）、
  `test_assign_charconst_in_expression`（`'ab' + 1` 仍为 25186）
- 保留：8 字节上限、9 字节超长、双引号拒收三例（行为不变）
- 红阶段：改 `preproc.c` 前先改期望文件，`golden_assign` 应失败（实际输出
  `db 25185`）

## 验收

- [x] `%assign ch 'ab'` 后 `db/dw/dd/dq ch` 与 `%define` 路径逐字节相同
- [x] `%assign x 'ab' + 1` 仍输出 `dd 25186`
- [x] `golden_assign`、`test_assign_charconst_*` 全绿
- [x] Debug 全量 ctest 242/242
- [x] 五道门禁全绿
- [x] `docs/macro-system.md` §3.1 与 ADR-0050 口径一致

## 验收结果（2026-11-20）

| 项 | 结果 |
| --- | --- |
| 四宽度端到端 | `61 62` / `61 62` / `61 62 00 00` / `61 62`+6×`00`，与 `%define` 逐字节相同 |
| 8 字节边界 | `'abcdefgh'` 保留原文；`'abcdefghi'` 仍报 `character constant too long` |
| 单测 | `test_assign_charconst_*` 5 例、`test_directives` 更新后 676 项全过 |
| CTest | **242/242**（Debug） |
| 门禁 | 五道全绿（96 docs / 50 ADRs / 242 用例） |

## 偏离项

设计稿 D1 原写「先判记号形态再求值」，实现时改为**先求值后判形态**：
否则 `'abcdefghi'`（超 8 字节）与 `"ab"`（双引号）会绕过校验直接保留原文，
三条既有负例当场变红。求值一次即可完成全部校验，代价可忽略；其余
（不新增字段、复用 `MK_LAZY`）与设计稿一致。
