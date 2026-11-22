---
card_id: TC-110
title: 把 NASM 宏/预处理器差距转正为常设判据（nasm_macro_matrix + EXPECT + CTest）
level: L1
status: Done
owner: funnyddq
created: 2026-11-23
done: 2026-11-23T04:40:00+08:00
related_adr: [ADR-0074]
related_task: [TC-108, TC-109]
related_inv: [INV-01]
---

# TC-110 把 NASM 宏差距转正为常设判据

## 目标

把 `tools/probes/nasm_macro_compat.py` 那 130 条取证用例**升格成门禁**：

- 新增 `tests/compare_nasm/nasm_macro_matrix.py`：用例表 + `EXPECT` 表 +
  与实际结果的比对，`gap:` / `diff:` / `nasm_err` 三档与
  `nasm_syntax_matrix.py` 同构；
- 注册 CTest 用例 `nasm_macro_matrix`，找不到 nasm 时以 77 跳过；
- **零行为改动**：tatum 的代码一行不改，本卡只把「现状」钉成登记项。

验收：`nasm_macro_matrix` 全绿（130 条的实际类别与 `EXPECT` 一致）；
后续 TC-111～117 每卡结束时把对应行从 `gap:`/`diff:` 改成 `same`，
忘改就红。

## 依据

- 取证与缺口分类见 `docs/comparison/nasm-macro-gap-2026-11.md`
  （2026-11-23 实测：`same` 38 / `bytes_diff` 18 / `gap` 73 / `nasm_reject` 1）。
- 判据同 `nasm_syntax_matrix.py`：**逐字节相同**才算过，不是「能编过」。
- 防漂移：登记为 `gap`/`diff` 的用例一旦实际变成 `same`，脚本判失败
  并提示更新 `EXPECT`——否则缺口修好了没人知道，指标会长期停在旧数。

## 设计方案

### 1. 用例表单一来源

`CASES` 表（`(section, name, src, extra)`）放矩阵脚本里，探针脚本
`tools/probes/nasm_macro_compat.py` 改为**从矩阵导入同一张表**，只保留
「打印实际类别、不做判定、恒退出 0」的取证语义。两处各抄一份必然漂移。

### 2. `EXPECT` 表的粒度

按名字登记，不按 section——同一节里有的已稳、有的缺。91 条登记项
（73 `gap` + 18 `diff`）逐条写原因，便于和报告 §3 的分块对照；未登记者
默认 `same`（38 条）。`define-mixed-overload` 登记 `nasm_err`
（NASM 自己拒绝「同名宏既有参又无参」）。

### 3. `diff` 与 `gap` 分开

`diff`（两侧都过但字节不同）比 `gap` 危险：用户侧静默发生。两档在
输出里分列，且 TC-111 的验收口径是「17 条 `diff` 转 `same`」。

## 影响文件

- 新增 `tests/compare_nasm/nasm_macro_matrix.py`
- 改 `tools/probes/nasm_macro_compat.py`（改用矩阵的用例表）
- 改 `tests/CMakeLists.txt`（注册 `nasm_macro_matrix`）
- 改 `tests/test-cases.cmake` + 重新生成 `docs/test-cases.md`
  （顺带修正 `nasm_syntax_matrix` 里过时的 56/47/5 数字）
- 改 `docs/plan/roadmap.md`、`docs/comparison/nasm-macro-gap-2026-11.md` §5
  （把「计划转正」改成「已转正 + 用例名」）、`docs/development-{status,log}.md`

## 不做

- 不修任何缺口（tatum 的 `src/` 一行不改）；
- 不把探针放进 CTest（探针是取证工具，判定归矩阵）；
- 不改 `nasm_syntax_matrix.py` 的既定用例（两矩阵分工：一个管写法，
  一个管宏/预处理器）。
