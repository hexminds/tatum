---
title: 学习中心
doc_id: LEARN-INDEX
version: 0.2
status: Draft
owner: funnyddq
last_reviewed: 2026-12-23
category: guide
source_of_truth: false
---

# 学习中心

> 面向汇编器 **tatum** 的递进式动手课程。[`guide-onboarding.md`](../guide-onboarding.md) 带你完成第一次构建，[`guide-user-manual.md`](../guide-user-manual.md) 是供查阅的参考手册；而本中心旨在**按顺序阅读并边读边敲**。每个模块结尾都附有你可以自行运行的实验。

本课程从「汇编一条指令」一路推进到「编写、汇编、链接、运行并调试一个完整可执行文件」，全面锻炼 tatum 的宏与汇编开发能力：两套宏系统（`#` 指令与 `%` 指令）、操作数与寻址、指令族与方言、目标文件、链接器、归档工具以及交互式调试器。

## 1. 前置条件

- 你能构建并运行这些工具（见 [`operations.md`](../operations.md) §2）。四个二进制分别是 `tatum`、`tatum-dbg`、`tatum-link`、`tatum-ar`。
- 你习惯在 shell 里运行命令。命令示例按 POSIX shell 书写；在 PowerShell 下 `echo '…' | tatum …` 的形式同样可用，或把输入写进文件。

## 2. 约定

- ```bash 代码块内是 shell 命令；```asm 代码块内是 tatum 源码；```text 代码块展示期望输出（重点是这一部分——把它与你的输出对照）。
- 所有示例都自包含，并已对照发布版二进制运行。手册解释的是*为什么*，本课程聚焦于*怎么做*，原理留给所链接的权威文档。
- 用 `-` 从标准输入读取，用 `-o` 写结果；`-E` 把展开后的源码打印到 stdout 而不汇编。

## 3. 课程地图

| # | 模块 | 你将学到 | 覆盖的能力 |
| --- | --- | --- | --- |
| 1 | [`01-foundations.md`](01-foundations.md) | 四个工具、四种方言、八种输出格式，以及你的第一批汇编字节 | CLI 界面、方言、`-f`、`bits`/`org`/`section`、列表 |
| 2 | [`02-lang-macros.md`](02-lang-macros.md) | `#` 指令（原生 `lang`）宏系统：常量、表达式、变量、宏、导入、条件与循环 | `#const` `#expr` `#var` `#macro` `#local` `#import` `#if` `#while` `#repeat` `#for` `#break` `#continue` `#return` |
| 3 | [`03-preproc-macros.md`](03-preproc-macros.md) | `%` 指令（NASM 兼容）宏系统：单行/多行宏、重复、条件、上下文栈，以及完整的预处理器函数族 | `%define` `%macro` `%rep` `%if…` `%push`/`%pop` `%+` `%defstr` `%deftok` `%substr` `%strcat` … 外加所有 `%name(...)` 函数 |
| 4 | [`04-assembly.md`](04-assembly.md) | 语句、数据伪指令、标签、操作数与寻址、前缀、EVEX/VSIB、指令族与四种方言 | `db`/`resb`/`times`/`incbin`、寻址形式、`strict`、`LOCK`/`REP`、`--syntax`、诊断 |
| 5 | [`05-toolchain.md`](05-toolchain.md) | 目标文件、链接器、归档工具与交互式调试器/执行引擎——一个完整的端到端可执行文件 | `tatum-link`、`tatum-ar`、`tatum-dbg`（汇编/转储/反汇编/执行/断点/监视点） |

## 4. 技能清单

完成全部五个模块后，你应当能够：

- 解释 `tatum`、`tatum-dbg`、`tatum-link`、`tatum-ar` 的区别，以及各自的使用时机。
- 为任务选择正确的方言（`tatum`、`nasm`、`masm`、`asm86`）与输出格式。
- 用 `#` 指令**和** `%` 指令编写编译期逻辑，并知道为什么两者并存。
- 描述全部四种语法方言下的操作数与寻址。
- 为 ELF/COFF/Mach-O 汇编目标文件、链接出可运行的可执行文件、归档目标文件，并用 `tatum-dbg` 检查或单步执行代码。

## 5. 下一步

- 任何主题的权威参考：[`guide-user-manual.md`](../guide-user-manual.md)（用户手册）及其链接到的底层设计。
- 深入 `%` 指令系统：[`macro-system.md`](../macro-system.md)。
- 深入 `#` 指令系统：[`syntax-v0.1.md`](../syntax-v0.1.md)。
- 调试器命令手册：[`reference/tatum-dbg.md`](../reference/tatum-dbg.md)。
- 链接器与归档设计：[`design-linker.md`](../design-linker.md)。