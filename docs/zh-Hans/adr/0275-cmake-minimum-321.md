---
title: "将 CMake 最低版本降至 3.21，并把 CMakePresets.json 改为 schema 版本 3"
adr_id: ADR-0275
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-27
category: decision
source_of_truth: false
---

# ADR-0275 将 CMake 最低版本降至 3.21，并把 `CMakePresets.json` 改为 schema 版本 3

## 背景

ADR-0216 曾把最低 CMake 版本从 3.16 升到 3.23，对外文档也统一写「CMake ≥ 3.23」。此后实测的 macOS 11.7.11 主机（TC-449–TC-453）系统自带 CMake 3.21，低于该下限：macOS 验证不得不另装 CMake 4.5.1 到 `/tmp/tatum_cmake/cmake/data/bin` 才能配置。TC-415 后来加入的 `CMakePresets.json` 使用 schema `"version": 6` 与 `cmakeMinimumRequired` 3.23.0；schema 版本 6 本身要求 CMake 3.25+，即使 `CMakeLists.txt` 允许，3.21 主机也读不了该预设文件。

2026-12-27 所有者指令：CMake 最低版本改为 3.21，`CMakePresets.json` 的 `"version"` 改为 3。项目没有使用任何高于 3.21 的 CMake 命令：全部构建逻辑只依赖 `add_library`/`add_executable`/`target_*`/`add_test`/`install`/CPack/`find_package(Python3)` 等在 3.21 之前早已具备的能力，预设也只用到 schema 版本 2–3 已有的字段（`generator`、`binaryDir`、`cacheVariables`、`inherits`、configure/build 预设）。

## 决策

1. `CMakeLists.txt`：`cmake_minimum_required(VERSION 3.21)`。
2. `CMakePresets.json`：`"version": 3`，`cmakeMinimumRequired` 为 `{major 3, minor 21, patch 0}`；清单内容与预设名（`debug`、`release`）、生成器（`Ninja`）、`binaryDir`、`cacheVariables` 均不变。
3. 对外文档凡原写 3.23 处统一为「CMake ≥ 3.21」：`technology-selection.md` §1、`operations.md`（Windows / Linux / macOS 三节）、`reference/sources.md` S-05、`onboarding/environment.md` §1、`README.md` 与 `README.zh-Hans.md`（徽章与快速开始），以及 `docs/zh-Hans/` 镜像、`tools/doctor.py` 的安装提示与 `.ai/handoff-practices.md` 的 macOS 基线条目。
4. 将 ADR-0216 标记为 `Superseded`（英中两版、ADR 索引与摘要行），并指向本 ADR；不改写其历史决策。

## 备选方案

- **维持 3.23 下限**：没有现实需求，还会迫使 macOS 11 主机继续私有安装 CMake 4.5.1；系统自带 CMake 3.21 已足够支持全部配置。按所有者指令否决。
- **一路降回 3.16（ADR-0216 之前的下限）**：还需把 `CMakePresets.json` 重写为 schema v1 之前的形态（schema v1 没有 `cmakeMinimumRequired` 与 build 预设），并丢掉跨仓标准使用的 3.20+ 预设能力；3.21 是支持 schema 版本 3 的最低版本，也正是 macOS 11 系统 CMake 的版本。否决。
- **下限 3.21 但保留 schema 版本 6**：自相矛盾——CMake 3.21 会拒绝 `"version"` 高于其理解范围的预设文件，下限承诺名存实亡。否决。
- **去掉 `CMakePresets.json`，只文档化手写 `cmake -S/-B`**：丢掉与 `matum` 对齐的跨仓预设契约（TC-415）与 CI 路径。否决。

## 兼容性与影响

- 不改任何 C 源码、编译选项、生成物、CTest 用例或 CLI 契约；只改最低版本声明、预设 schema 头、文档/工具提示措辞与 ADR 记账。
- 现有开发机与 CI 的 CMake 均不低于 3.23（Windows VS 自带、Ubuntu 发行版、GitHub Actions runner），它们照常接受 schema 版本 3 与更低下限，配置与构建结果不变。
- CMake 3.21（macOS 11 系统 CMake）现可用 `cmake --preset debug` 配置、读取 `CMakePresets.json` 并构建测试；迁移到 schema 3 未丢失任何预设字段。
- 引用最低版本的诊断（`tools/doctor.py` 提示）随其他文档一并改为 3.21。

## 验证

- 用改写后的预设文件 `cmake --preset debug`（或 `python tools/build.py`）配置成功；`python tools/verify.py` 完整 Debug/Release CTest 通过。
- `python tools/verify.py --docs-only`、`python tools/format.py --check`、`git diff --check` 通过。
- `git grep "3\.23"` 在历史记录（ADR-0216、编年、任务卡、会话）之外没有残留的现行要求文本；现行引用均为 3.21。

## 复审触发

- 项目开始需要 3.21 之后引入的 CMake 特性，或预设需要高于 3 的 schema 版本：另开 ADR 取代本文件。
- 跨仓预设契约（`matum`）再次升级 schema 版本，或下游需要低于 3.21 的 CMake：在新的 ADR 中记录取舍，不原地改写本决策。
