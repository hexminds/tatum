---
card_id: TC-157
title: 用现行三判据复核 16/32/64 指令与反汇编覆盖
level: L0
status: Done
owner: funnyddq
created: 2026-11-29
related_adr: []
related_task: [P8/P12 判据复核]
related_inv: [INV-01]
---

# TC-157 用现行三判据复核 16/32/64 指令与反汇编覆盖

## 目标

在不动产品代码的前提下，用现行判据回答「16/32/64 位指令与反汇编覆盖是否
完备」：产出一份实测报告，列出每条判据的原始结果、登记缺口与现行边界。

## 依据

- 规范条款：`docs/01-charter.md` §5、`AGENTS.md` §2.2 验证矩阵
- 设计章节：`docs/design-disassembler.md` §7、§8.1
- ADR：无（只读探针，L0）
- 上游计划项：P8 / P12 既有判据

## 变更级别与理由

L0（补测试/文档措辞、只读探针）：不改产品代码、不改 CLI 契约、不改生成物，
只新建一份取证报告并登记索引。

## 设计方案（编码前必填）

1. **改动点与文件**：新建 `docs/comparison/instruction-coverage-probe-2026-11.md`
   记录实测；`docs/comparison/README.md` 与 `docs/00-index.md` 各加一行登记；
   STATUS 同步文档数字。
2. **取向**：只读运行既有判据脚本，不写新探针、不扩充用例表；报告只记原始
   输出与判读，数字以 `development-status.md` 为准。
3. **兼容性与影响面**：无字节/API/CLI 变化；不改任何 Golden 与生成物。
4. **被否决的方案与理由**：不按 SDM 新指令族扫——需新判据与新 ADR，属另一张
   卡；不在本卡扩大战线。
5. **验证方式**：CTest 全量、语法矩阵、宏矩阵、真实语料、反汇编往返单测，
   期望值与既有登记一致（详见报告 §1）。

## 允许改动的文件（白名单）

- `docs/comparison/instruction-coverage-probe-2026-11.md`（新建）
- `docs/comparison/README.md`
- `docs/00-index.md`
- `docs/development-status.md`（仅文档数字）

## 明确禁止

- 不得改 `src/`、`tests/`、`tools/` 下任何文件
- 不得改生成物（ADR-0003）
- 不得把 5 条反汇编文本边界当 bug 修（design-disassembler.md §8.1）

## 测试计划（先于实现填写）

- 新增/修改的测试：无（只读探针）
- 红阶段命令与预期失败：不适用（L0 无实现）
- 失败路径：CTest 首次单跑 `golden_str_substr` 偶发失败，单独重跑与全量复跑
  均通过，判定为偶发，不计回归（已记入报告 §1）

## 验收

- [x] 五条判据全部实跑并记录原始输出（报告 §1）
- [x] 报告区分「登记缺口 / 有意偏离 / 文本表达力边界」三类
- [x] 三道文档门禁绿（check_docs / gen_test_docs --check / doc_version --check）
- [x] 未改产品代码：`git status` 只含文档文件

## 实际改动 / 偏离项

（本卡为只读探针对照，无实现偏离。）
