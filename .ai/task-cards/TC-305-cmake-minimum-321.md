---
card_id: TC-305
title: 最低 CMake 版本改为 3.21，CMakePresets 改为 schema 版本 3
level: L2
status: Done
owner: funnyddq
created: 2026-12-10
completed: 2026-12-10
updated: 2026-12-27
confirmed: 2026-12-10
related_adr: [ADR-0216, ADR-0275]
related_task: 用户要求「把cmake的最低版本要求改为3.21，CMakePresets里的version改为3」
related_inv: [INV-01, INV-05]
---

# TC-305 最低 CMake 版本改为 3.21，`CMakePresets` 改为 schema 版本 3

## 目标

1. `CMakeLists.txt` 的 `cmake_minimum_required` 由 3.23 改为 **3.21**。
2. `CMakePresets.json` 的 `"version"` 由 6 改为 **3**，`cmakeMinimumRequired` 同步为 `3.21.0`；预设名与字段不变。
3. 对外文档、镜像与工具提示统一为「CMake ≥ 3.21」，不留 3.23 的现行要求表述。
4. ADR-0216 标记 `Superseded`，由新的 Accepted ADR-0275 取代；不改写其历史决策。
5. 不引入 3.21 之后或 3.21 专属命令，不改变构建逻辑、编译选项、生成物、测试行为或 CLI 契约。

## 依据

- 用户要求：2026-12-27「把cmake的最低版本要求改为3.21，CMakePresets里的version改为3，不要遗漏」。
- 上位原因：macOS 11.7.11 系统 CMake 为 3.21（TC-449–TC-453 验证时曾被迫另装 CMake 4.5.1）；schema 版本 6 需 CMake 3.25+，与 3.21 下限不兼容。
- ADR-0275（Accepted，取代 ADR-0216）与 `docs/adr/README.md` §1「构建与跨平台策略变化」。
- 分级：`docs/process/change-control.md` §1 的 L2。
- INV-01（同一事实在各处表述一致）、INV-05（构建只依赖 C11 标准库与 CMake）。

## 变更级别与理由

L2：最低构建工具版本与 CMake 预设 schema 属于构建与跨平台策略，按 ADR README §1 需要 ADR；不改语言行为、公共 API/CLI 契约或生成物。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `CMakeLists.txt`：`cmake_minimum_required(VERSION 3.23)` → `VERSION 3.21`。
   - `CMakePresets.json`：`"version": 6` → `3`；`cmakeMinimumRequired.minor` 23 → 21；其余（`debug`/`release`、Ninja、`binaryDir`、`cacheVariables`）不动。
   - `docs/adr/0275-cmake-minimum-321.md`（新，Accepted）、`docs/zh-Hans/adr/0275-cmake-minimum-321.md`、`docs/adr/README.md`（新增 0275 行、0216 改 Superseded）、`docs/adr/0216-cmake-minimum-3.23.md`（Superseded）、`docs/adr/digests/0201-0232.md` 及其 zh-Hans 镜像。
   - `docs/technology-selection.md` §1 构建系统行、`docs/operations.md` 三平台 + §1.6 预设说明、`docs/reference/sources.md` S-05、`docs/onboarding/environment.md` §1 及各自 zh-Hans 镜像。
   - `README.md`、`README.zh-Hans.md` 徽章与「快速开始」。
   - `tools/doctor.py` 两条安装提示、`.ai/handoff-practices.md` macOS 基线条目。
   - `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`、本卡。
2. **取向**：只改下限值、预设 schema 头与派生表述；CMake 配置内容沿用现有命令与写法。`CMakeLists.txt` 为版本要求唯一事实源，ADR-0275 记录决策，其余文档是派生表述。
3. **兼容性与影响面**：现有开发机与 CI 的 CMake 均 ≥ 3.23，接受 schema 版本 3 与更低下限，配置与构建零变化；不改变产物字节、CTest 用例或退出码。CMake 3.21 现可读预设并配置；低于 3.21 的环境在配置阶段报版本不足。
4. **被否决的方案与理由**：见 ADR-0275 §备选方案（维持 3.23、降回 3.16、3.21 下限配 schema 6、去掉预设文件）。
5. **验证方式**：`cmake --preset debug`（经 `python tools/build.py`）配置成功并重生成；完整 Debug/Release `python tools/verify.py`；`python tools/verify.py --docs-only`、`python tools/format.py --check`、`git diff --check`；`git grep "3\.23"` 仅余历史记录。

## 允许改动的文件（白名单）

- `CMakeLists.txt`、`CMakePresets.json`
- `docs/adr/0275-cmake-minimum-321.md`（新）、`docs/zh-Hans/adr/0275-cmake-minimum-321.md`、`docs/adr/README.md`、`docs/adr/0216-cmake-minimum-3.23.md`、`docs/zh-Hans/adr/0216-cmake-minimum-3.23.md`、`docs/adr/digests/0201-0232.md`、`docs/zh-Hans/adr/digests/0201-0232.md`
- `docs/technology-selection.md`、`docs/operations.md`、`docs/reference/sources.md`、`docs/onboarding/environment.md` 及对应 `docs/zh-Hans/` 镜像
- `README.md`、`README.zh-Hans.md`
- `tools/doctor.py`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/sessions/`、`.ai/handoff-practices.md`、`.ai/task-cards/TC-305-*`、`.ai/task-cards/INDEX.md`

## 明确禁止

- 引入 3.21 之后才有的 CMake 特性或顺手重写构建逻辑。
- 只改 `CMakeLists.txt`/`CMakePresets.json` 而不同步文档、镜像与工具提示。
- 改写 ADR-0216 的历史决策正文（只加 Superseded 标记）。
- 改语言行为、公共 API/CLI 契约、生成物与测试实现。
- 未获提交授权前 git commit/push。

## 测试计划

- `cmake --preset debug` 与 `cmake --preset release` 配置成功，无新告警。
- `python tools/verify.py`：Debug/Release 构建与 CTest 全绿（Windows 既定 SKIP 不变）。
- 文档门禁：`python tools/verify.py --docs-only`、`python tools/format.py --check`、`git diff --check`。
- 人工核对：现行要求均为 3.21；`3.23` 只出现在历史叙述（ADR-0216 标题/背景、编年旧条目、任务卡历史、会话）中。

## 验收

- [x] `CMakeLists.txt` 为 3.21，`CMakePresets.json` 为 schema 3 + `cmakeMinimumRequired` 3.21.0
- [x] 对外文档、镜像、工具提示一致为 ≥ 3.21
- [x] 完整 Debug/Release CTest 全绿；文档门禁全过
- [x] 受控文档已升版
- [ ] 未获提交授权前不 git commit/push

## 需要同步的文档

- [x] ADR-0275（新）、ADR-0216（Superseded）、ADR 索引与摘要行
- [x] `technology-selection.md`、`operations.md`、`reference/sources.md`、`onboarding/environment.md`、`README.md`、`README.zh-Hans.md`
- [x] `development-status.md`、`development-log.md`、交接记录

## 历史（第一轮，2026-12-10，已被 ADR-0275 取代）

- 原始目标：`cmake_minimum_required` 3.16 → 3.23，六处文档统一为 ≥ 3.23，不引入 3.23 专属命令；交付 ADR-0216（Accepted）与原文件 `TC-305-cmake-minimum-323.md`。
- 2026-12-27：本卡随新下限更名（`TC-305-cmake-minimum-321.md`），ADR-0216 状态改为 `Superseded`，现行要求改由 ADR-0275 与下节「实际改动」为准。第一轮改动记录见 `docs/development-log.md` 2026-12-10 条目与 ADR-0216。

## 实际改动 / 偏离项（完成后填写）

**实际改动（2026-12-27 第二轮）**

- `CMakeLists.txt`：`cmake_minimum_required(VERSION 3.21)`；`CMakePresets.json`：`"version": 3`、`cmakeMinimumRequired` 3.21.0（其余字段不变）。
- 新 ADR-0275（Accepted）+ zh-Hans 镜像；ADR-0216 与摘要行标 Superseded；索引新增 0275。
- 文档、镜像、`tools/doctor.py`、`.ai/handoff-practices.md` 统一为 ≥ 3.21；`operations.md` §1.6 补充预设 schema 版本 3 说明。
- `development-status.md`、`development-log.md`、`.ai/sessions/SESSION-20261227-08.md`、本卡；`python tools/gen_ai_index.py` 重建 `INDEX.md`。

**偏离项**

- 无（第一轮 3.16→3.23 记录保留在「历史」一节与 ADR-0216 正文）。

**验收勾选（第二轮）**

- [x] 配置与构建/测试见 `SESSION-20261227-08.md`
- [x] 文档门禁与格式检查全过
- [x] 受控文档已按 `doc_version.py --bump` 升版
- [ ] 未提交（未获授权）
