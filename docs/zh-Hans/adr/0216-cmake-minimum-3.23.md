---
title: 最低 CMake 版本升至 3.23
adr_id: ADR-0216
version: 0.6
status: Superseded
owner: funnyddq
last_reviewed: 2026-12-27
source_of_truth: true
---

# ADR-0216 最低 CMake 版本升至 3.23

- **状态**：**Superseded**（2026-12-27；ADR-0275 将最低版本降回 3.21 以匹配 macOS 11 系统 CMake，并把 `CMakePresets.json` 改为 schema 版本 3）
- **被取代**：ADR-0275
- **日期**：2026-12-10
- **影响范围**：`CMakeLists.txt`、`docs/technology-selection.md`、`docs/operations.md`、`docs/reference/sources.md`、`docs/onboarding/environment.md`、`README.md`
- **相关**：INV-01（规范与实现一致）、INV-05（只依赖标准库与 CMake）、[`process/change-control.md`](../process/change-control.md) §1、[`adr/README.md`](README.md) §1（构建与跨平台策略变化）

## 1. 背景与问题

项目自建立起 `cmake_minimum_required(VERSION 3.16)`，文档也一直写「CMake ≥ 3.16」。这个下限已经与实际验证环境脱节：

- Windows 验证机使用 Visual Studio 18 自带的 CMake，版本远高于 3.16；
- Linux 验证环境是 Ubuntu 26.04，CMake 来自发行版包管理器；
- macOS 走 Homebrew 或官网安装包。

下限过低并不会让旧机器受益，反而要求配置文件长期回避 3.16 之后的策略与诊断，并让下游按一个从未被验证过的版本准备环境。

## 2. 决策

最低版本改为 **CMake 3.23**：

- `CMakeLists.txt` 的 `cmake_minimum_required` 置 `3.23`；
- 对外文档统一为「CMake ≥ 3.23」：技术选型、运维（Windows / Linux / macOS 三节）、外部参考资料、新人环境、README 徽章与正文。

本决策**只提高下限**，不引入任何 3.23 专属命令，不改变现有构建逻辑、编译选项、生成物或测试行为。

## 3. 理由

- 3.23 已覆盖 Windows / Linux / macOS 当前发行版与主流安装方式的默认版本，升级不增加安装负担。
- 与已经实际验证的 CMake 版本对齐，消除「文档下限远低于实测版本」的长期漂移（INV-01）。
- 提高下限后，配置文件可以按现代 CMake 的默认策略编写，减少为兼容 3.16 而保留的判断与绕行。

## 4. 被否决的方案与理由

- **保持 3.16**：用户明确要求升级；继续保留会维持文档与实测环境的漂移，并迫使配置继续回避 3.16 之后的策略。
- **直接跳到最新 4.x**：会把尚未升级 CMake 的开发机挡在门外；当前配置不需要 4.x 能力，按最小够用原则选 3.23。
- **只改 `CMakeLists.txt`、不改文档**：下游会按错误的「≥ 3.16」准备环境，违反 INV-01；本决策要求六处文档一并同步。

## 5. 影响面与验证

- 不改任何 C 源文件、编译选项、生成物或 CTest 行为；只改配置下限与文档表述。
- 验证：`cmake -S . -B build` 配置成功；完整 Debug CTest 通过；`check_docs.py --selftest`、`gen_test_docs.py --check`、`doc_version.py --check`、`check_context_budget.py` 全过；`git diff --check` 无输出。

## 6. 复审触发条件

- 项目开始使用 3.23 之后才提供的 CMake 特性，且需要继续提高下限时，另开 ADR 取代本文件。
- 下游出现必须支持 3.23 以下 CMake 的明确需求时，同样另开 ADR 记录取舍，不原地改写本决策。
