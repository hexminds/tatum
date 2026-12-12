---
card_id: TC-305
title: 最低 CMake 版本升至 3.23
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-10
confirmed: 2026-12-10
related_adr: [ADR-0216]
related_task: 用户要求「cmake最低版本更新至3.23」
related_inv: [INV-01, INV-05]
---

# TC-305 最低 CMake 版本升至 3.23

## 目标

1. `CMakeLists.txt` 的 `cmake_minimum_required` 由 3.16 改为 3.23。
2. 六处对外文档统一为「CMake ≥ 3.23」：技术选型、运维（三平台）、
   外部参考资料、新人环境、README 徽章与正文。
3. 不引入 3.23 专属命令，不改变构建逻辑、编译选项、生成物与测试行为。

## 依据

- 用户要求：2026-12-10「cmake最低版本更新至3.23」。
- ADR-0216（Accepted）与 [`adr/README.md`](../docs/adr/README.md) §1
  「构建与跨平台策略变化」。
- 分级：[`change-control.md`](../docs/process/change-control.md) §1 的 L2。
- INV-01（同一事实在各处表述一致）、INV-05（构建只依赖 C11 标准库与
  CMake）。

## 变更级别与理由

L2：最低构建工具版本属于构建与跨平台策略，按 ADR README §1 需要 ADR；
不改语言行为、公共 API/CLI 契约或生成物。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `CMakeLists.txt`：`cmake_minimum_required(VERSION 3.16)` →
     `VERSION 3.23`。
   - `docs/adr/0216-cmake-minimum-3.23.md`（新，Accepted）、
     `docs/adr/README.md`（索引行 + 版本）。
   - `docs/technology-selection.md` §1 构建系统行。
   - `docs/operations.md`：Windows / Linux / macOS 三节的最低版本与
     配置步骤。
   - `docs/reference/sources.md` S-05。
   - `docs/onboarding/01-environment.md` §1 工具表。
   - `README.md` 徽章与「快速开始」环境要求。
   - `docs/development-status.md`、`docs/development-log.md`、
     `.ai/sessions/`、`.ai/handoff-practices.md`、本卡。

2. **取向**：只改下限值与文档表述；配置文件继续使用现有命令与写法，
   不为 3.23 做重写。文档中的版本要求以 `CMakeLists.txt` 为唯一事实源，
   其余位置是派生表述。

3. **兼容性与影响面**：现有开发机与 CI 的 CMake 均高于 3.23，配置与
   构建零变化；不改变任何产物字节、CTest 用例或退出码。低于 3.23 的
   环境会在配置阶段直接报版本不足。

4. **被否决的方案与理由**：见 ADR-0216 §4（保持 3.16、跳到 4.x、
   只改 CMakeLists 不改文档）。

5. **验证方式**：`cmake -S . -B build` 配置成功并重新生成；完整 Debug
   CTest（288/288）；`check_docs.py --selftest`、
   `gen_test_docs.py --check`、`doc_version.py --check`、
   `check_context_budget.py`、`git diff --check`。无需 Release 全量：
   不改源文件与生成物，Debug 已覆盖配置与测试注册。

## 允许改动的文件（白名单）

- `CMakeLists.txt`
- `docs/adr/0216-cmake-minimum-3.23.md`（新）、`docs/adr/README.md`
- `docs/technology-selection.md`、`docs/operations.md`、
  `docs/reference/sources.md`、`docs/onboarding/01-environment.md`
- `README.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡

## 明确禁止

- 引入 3.23 专属命令或顺手重写构建逻辑。
- 只改 `CMakeLists.txt` 而不同步文档；或反向只改文档。
- 改语言行为、公共 API/CLI 契约、生成物与测试实现。
- 未获提交授权前 git commit/push。

## 测试计划

- `cmake -S . -B build`：配置成功，无新告警。
- `cmake --build build --config Debug`：增量构建成功。
- `ctest --test-dir build -C Debug --output-on-failure`：288/288。
- 文档门禁四条 + `git diff --check`。
- 人工核对：现行要求均为 3.23；`3.16` 只出现在历史叙述（ADR-0216
  背景、状态行、编年、任务卡与归档会话）中。

## 验收

- [ ] `CMakeLists.txt` 为 3.23，配置成功
- [ ] 六处文档一致为 ≥ 3.23
- [ ] Debug CTest 288/288；文档门禁全过
- [ ] 受控文档已升版
- [ ] 未获提交授权前不 git commit/push

## 需要同步的文档

- [ ] ADR-0216（新）与 ADR 索引
- [ ] `technology-selection.md`、`operations.md`、`reference/sources.md`、
      `onboarding/01-environment.md`、`README.md`
- [ ] `development-status.md`、`development-log.md`、交接记录

## 实际改动 / 偏离项（完成后填写）

**实际改动**

- `CMakeLists.txt`：`cmake_minimum_required(VERSION 3.23)`。
- `docs/adr/0216-cmake-minimum-3.23.md`（新，Accepted）：背景、决策、
  三条被否决方案与复审触发；`docs/adr/README.md` 索引新增 0216。
- 文档统一为 ≥ 3.23：`technology-selection.md` §1、`operations.md`
  三平台、`reference/sources.md` S-05、`onboarding/01-environment.md`
  §1、`README.md` 徽章与「快速开始」。
- `development-status.md`、`development-log.md`、
  `.ai/handoff-practices.md`、`.ai/sessions/SESSION-20261210-12.md`、
  本卡。

**偏离项**

- 顺带修正 TC-304 留下的 Node 依赖表述：`operations.md` 三平台、
  `technology-selection.md` §2、`reference/sources.md` S-06 原先只写
  `lexer_dfa_diff`，补上 `web_demo_smoke` 与 Node 22+。
- 关键数字随新 ADR 更新：文档 287→288 份、ID 引用 5803→5817 处、
  ADR 215→216 条。

**验收勾选**

- [x] `CMakeLists.txt` 为 3.23，`cmake -S . -B build` 配置成功
- [x] 六处对外文档一致为 ≥ 3.23
- [x] Debug CTest 288/288；文档门禁全过
- [x] 受控文档已升版（ADR 索引 1.144、tech 0.5、ops 0.44、
      sources 0.15、onboarding 0.3、status 2.208、log 0.394）
- [x] 未提交（未获授权）
