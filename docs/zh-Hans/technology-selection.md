---
title: 技术选型
doc_id: TECH
version: 0.17
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
category: overview
source_of_truth: true
---

# 技术选型

> 记录**结论**与理由；逐条决策的完整推演在 `adr/`。本文件只写"用什么、为什么、什么不引入"，避免每次新会话重新论证一遍。

## 1. 构建与语言

| 项 | 选型 | 理由 | 备选与否决原因 |
| --- | --- | --- | --- |
| 实现语言 | **C11**（`CMAKE_C_STANDARD 11`，`REQUIRED ON`） | 目标场景是字节级编码与内存布局控制；C11 足够（`_Static_assert`、匿名结构），且三大平台编译器均完整支持 | C++：模板与异常对汇编器无收益，却引入 ABI 与编译期复杂度；Rust：生态与工具链在本项目规模下是负担，且与既有代码不兼容 |
| 构建系统 | **CMake ≥ 3.21**（ADR-0275） | 单一配置覆盖 MSVC / GCC / Clang（[`operations.md`](operations.md) §2、[`high-level-design.md`](high-level-design.md) §7） | 手写 Makefile：Windows 上无法统一；Meson/Ninja：多一层依赖，收益不明显 |
| 警告级别 | MSVC `/W4 /utf-8`；GCC/Clang `-Wall -Wextra -Wpedantic` | 告警归零是 [`process/definition-of-done.md`](process/definition-of-done.md) §2 的完成条件 | 更低级别：会掩盖初始化与符号转换问题 |

## 2. 工具脚本

| 项 | 选型 | 理由 |
| --- | --- | --- |
| 生成器与检查脚本 | **Python 3 标准库**（无第三方包） | 生成/校验只需文本处理与正则；零安装成本，Windows 上无需额外工具链 |
| 词法 DFA 文档化 | `tools/gen_lexer_dfa.py` 产出 JS + SVG + 文档 AUTOGEN 区 | 让规范与实现共用一份 DFA 数据，避免图与代码漂移 |
| 差分测试与演示器的 JS 侧 | **Node.js（可选）** | 用于 C/JS 词法差分与网页演示器无头冒烟（`lexer_dfa_diff`、`web_demo_smoke`）；缺失或版本不足时 SKIP 77，不作为失败（[`index.md`](index.md) §1.4） |

脚本不得引入 `pip install`依赖——INV-05 要求克隆即可运行。

## 3. 外部核对工具（非构建依赖）

| 工具 | 用途 | 约束 |
| --- | --- | --- |
| **NASM** | 生成对照字节码，验证编码正确性 | 版本记录在测试注释或 [`../../tracking/development-log.md`](development-log.md) |
| **iced-x86** | 独立解码器，验证编码可解释 | 与 NASM 冲突时以 Intel SDM 为准并记录差异 |

这两个工具**只用于验证**，不参与构建；缺失时相关测试应明确报错或跳过，不得静默通过。

## 4. 依赖清单

- **运行时**：无。产物 `tatum` 只链接 C 标准库。
- **构建时**：CMake、C 编译器。
- **开发时**：Python 3、Node.js（可选）、NASM / iced-x86（可选，核对用）。

新引入任何依赖必须跑一遍本表并说明理由；引入第三方运行时依赖属 L3 变更（INV-05）。

## 5. 暂不引入

| 候选 | 不引入的原因 | 重新评估的触发条件 |
| --- | --- | --- |
| 词法生成器（flex / re2c） | 现有 DFA 已由 Python 生成并文档化，手写扫描器便于加诊断位置 | DFA 规模增长到手工维护不可行时 |
| 单元测试框架（Unity / CMocka） | 现有断言宏 + CTest 已够用，且要满足 INV-05 | 断言类型需求超出宏能表达的范围时 |
| 多平台 CI（Windows / macOS） | 已在 `.github/workflows/ci.yml` 落地（`ubuntu-latest`、`windows-latest`、`macos-latest` × `debug`/`release`，走 Ninja preset 与 `tools/check_inv08_golden.py`，见 [ADR-0268](adr/0268-ci-multi-platform-and-sanitizer-jobs.md)） | 如运行分钟数吃紧再评估裁剪矩阵 |
| CI 内存安全 / fuzz 任务 | 已在 `.github/workflows/sanitizers.yml` 落地（每周定期 + 手动触发 `ubuntu-latest` Clang ASan/UBSan + 语料回放，见 [ADR-0268](adr/0268-ci-multi-platform-and-sanitizer-jobs.md)） | 如语料显著增长再评估是否增加 PR 级冒烟 |

## 6. 版本策略

- 软件版本在 `CMakeLists.txt` 的`project(tatum VERSION x.y.z)` 维护，当前 `0.1.0`。
- 未经用户确认不升版本号；升版本属 L2 变更，需同步 [`docs/index.md`](index.md)与 [`development-status.md`](development-status.md) 的关键数字。
- 对外发布形态为 CPack 归档加 `cmake --install`（见 `operations.md` §5）。
