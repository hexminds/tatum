---
card_id: TC-057
title: P13 语言侧对齐项定案（`%rotate` / `%00` / `%?` 不纳入 lang 语法）
level: L2
status: Done
owner: funnyddq
created: 2026-11-20
related_adr: [ADR-0049]
related_task: [P13]
related_inv: [INV-01]
---

# TC-057 P13 语言侧对齐项定案

> **L2（决策批）**：不改代码、不改语法、不改生成物，产出是**规范口径**
> ——`syntax-v0.1.md` §10/§11 的三行 TBD 变成可判定的「不纳入」。
> 2026-11-20 用户从「下一批」卡片选定 **B：只做决策批**，本卡据此
> `Confirmed` 并开工；无代码偏离（见末节）。

## 目标

`tatum --frontend=lang` 的语法**不变**；变的是文档结论：`%rotate`、`%00`、
`%?` 及连带的「字符串宏指令」四项在 lang 前端**不纳入**，理由固定进
ADR-0049，`syntax-v0.1.md` §10 不再有 TBD。判据：`grep -c TBD
docs/syntax-v0.1.md` 中 §10/§11 相关行归零（§1 的「TBD 标注」说明保留）。

不在范围内：preproc 前端的 `%rotate`/`%00`/`%?`（`src/macro.c`、
`macro-system.md`、`keywords.md` 一律不动）；`#rotate` 的任何实现；
字符串编译期值的引入。

## 依据

- 规范条款：`docs/syntax-v0.1.md` §10（差异表）、§11（未决事项）、
  §4.4（参数类别是调用点契约）、§4.5（`#local` 新鲜名）、§5.2（`#for`
  的 `tokens` 参数按顶层逗号切分）、§8.2（替换是记号并置）、§8.3（编译期值只有 int64）
- 实现证据：`src/lang_exec.c:1762`（`LANG_SEQ_SOURCE` 分支按逗号切分绑定）
- ADR：**ADR-0049**（Accepted，2026-11-20）
- 上游计划项：`docs/plan/roadmap.md` §12 的 P13

## 变更级别与理由

`change-control.md` §1 的 L2 判据「语言可见行为」。本批虽不改实现，但它在
规范层面**关闭**三条语法提案（并顺带关闭第四行），属于对语言边界的结论性
判断——比照「新增/删除助记符的语义」取 L2，走 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**：`docs/adr/0049-*.md` 新建；`docs/adr/README.md` 索引加行
   并升版；`docs/syntax-v0.1.md` §10 两行 + §11 末句改写并升版；
   `docs/guide-user-manual.md`/`.tex` §4.1「没有的」清单补一项并升版；
   `docs/plan/roadmap.md` §12 的 P13 改「已定案」；`docs/development-status.md`
   同步（含清掉「`_temp_*` 待定位」这条已修条目）；`docs/development-log.md`
   追加批次；`.ai/task-cards/`、`.ai/sessions/` 各一份。
2. **取向**：理由按「已有等价机制 / 前提机制不存在」二分归因，而不是逐条
   与 NASM 对比——前者可复用（`#for`、`#local`、`is_macro`），后者能挡住
   「照抄 NASM」的直觉。文档同步按 `change-control.md` §3 的顺序：
   规范 → 状态 → 编年 → 交接 → ADR 索引。
3. **兼容性与影响面**：无字节、无诊断、无 CLI、无生成物变化；CTest 仍 242 项，
   五道门禁除文档计数外数值不变。既有用例不受影响。
4. **被否决的方案与理由**：ADR-0049 §3 五条（限全 `tokens` 实现 `#rotate`、
   跨类别轮转、`local_prefix()`、`macro_name()`、保持 TBD）。
5. **验证方式**：五道文档门禁（`check_docs.py`、`gen_test_docs.py --check`、
   `check_doc_cpu_names.py`、`doc_version.py --check`、`check_insn_tables.py`）
   + `grep TBD` 人工核对；纯文档批按 `testing.md` §1.1 的「纯文档」行免跑构建。

## 允许改动的文件（白名单）

- `docs/adr/0049-lang-macro-parity-decisions.md`、`docs/adr/README.md`
- `docs/syntax-v0.1.md`、`docs/guide-user-manual.md`、`docs/guide-user-manual.tex`
- `docs/plan/roadmap.md`、`docs/development-status.md`、`docs/development-log.md`
- `.ai/task-cards/TC-057-lang-macro-parity.md`、`.ai/sessions/SESSION-20261120-01.md`

## 明确禁止

- 不得改 `src/` 下任何文件（含 `src/macro.c` 与 `src/lang_exec.c`）
- 不得改 `tests/`（本批无新增用例，`docs/test-cases.md` 不重生成）
- 不得顺手统一 `syntax-v0.1.md` 其它节的措辞（只动 §10、§11）
- 通用禁止项见 `AGENTS.md` §8

## 测试计划（先于实现填写）

- 新增/修改的测试：无（决策批）
- 红阶段：不适用；替代证据是文档门禁在改动前全绿、改动后仍全绿
- 失败路径：`doc_version.py --check` 会拦住「改了正文没升版」，逐份用 `--bump` 升

## 验收

- [x] `check_docs.py` 通过（ADR 编号连续、索引与新文件一致）
- [x] `gen_test_docs.py --check` 通过（未新增 CTest，产物不变）
- [x] `check_doc_cpu_names.py` 通过（§9.3 未动）
- [x] `doc_version.py --check` 通过（四份受控文档各 `+0.1`）
- [x] `check_insn_tables.py` 通过（数据表未动）
- [x] `grep -n TBD docs/syntax-v0.1.md` 只剩 §1 的标注说明，§10/§11 无 TBD

## 验收结果（2026-11-20）

| 项 | 结果 |
| --- | --- |
| 代码/测试/生成物 | 零变更（`git status` 只出现文档与 `.ai/`） |
| CTest 注册 | **242**（不变） |
| 五道门禁 | 全绿 |
| `syntax` §10/§11 | 两行 TBD → 「不纳入（ADR-0049）」，§11 末句改为已定案 |

## 偏离项

无。ADR 的 D1–D4 与卡面口径一致；D5 的文档口径在实施时多加了
`guide-user-manual.tex` 的同步（白名单内）。
