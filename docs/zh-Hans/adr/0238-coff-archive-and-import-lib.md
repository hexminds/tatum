---
title: "tatum-link 与 tatum-ar 支持 COFF .lib 静态归档与导入库（L2）"
adr_id: ADR-0238
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-15
source_of_truth: true
---

# ADR-0238 COFF `.lib` 静态归档与导入库支持（L2）

- **状态**：Accepted（2026-12-15 用户批准）
- **日期**：2026-12-15
- **范围**：`tatum-link`（`src/link/`）在 PE32/PE32+ 模式读取 COFF `.lib`，以及 `tatum-ar`（`src/ar/`）打包与维护 COFF `.lib` 归档。
- **前序**：ADR-0219（PE32+）、ADR-0222（PE32）、ADR-0225（OMF `.lib`）、ADR-0226 / ADR-0227（`tatum-ar`）。

## 1. 背景

PE32/PE32+ 模式下 `tatum-link -l <name>` 目前只搜索 `.dll`（`resolve_dll()`）；`tatum-ar` 与 `tatum-link` 的静态库按需拉取仅支持 OMF Microsoft Library。为支撑 `matum` 后续多模块静态 `.lib` 编译以及直接消费标准 COFF 导入库，需要为两者补齐 COFF `ar`（`!<arch>\n`）归档能力。

## 2. 决策

- **D1 — COFF `.lib` 读取（`src/link/`）**：
  - 支持标准 COFF `!<arch>\n` 归档（60 字节成员头、`/` 第一/二链接成员符号索引、`//` 长名表）。
  - 识别归档内两类成员：
    1. **COFF `.obj` 成员**：按未定义符号迭代不动点按需拉取，保持 `LK004`/`LK005` 语义；
    2. **COFF short-import 成员**（`Sig1 = 0x0000`、`Sig2 = 0xFFFF`、`IMPORT_OBJECT_HEADER`）：提取 `(dll_name, export_name/ordinal, import_type)` 并接入 `LinkDll` / `LinkImport` 导入解析，无需链接期同时存在 `.dll`。
- **D2 — PE 模式 `-l` 搜索顺序**：
  - PE 模式下当 `-l <name>` 显式带 `.lib` 后缀（或在 `-L` / `LIB` 中命中 `<dir>/<name>.lib`）时按 COFF `.lib` 读取；其余情形保持现有 `.dll` 搜索（`-L` / `SystemRoot\System32` / 当前目录），确保去 SDK 的 `-l kernel32` 行为不变。
- **D3 — `tatum-ar` COFF 归档模式（`src/ar/`）**：
  - 自动识别输入成员格式（`coff` vs `omf`，混放报 `AR008`）。
  - 对 COFF `.obj` 输入生成标准 COFF `!<arch>\n` 归档（含 `/` 第一/二链接成员与 `//` 长名表），复用 `r`/`d`/`t`/`x` 子命令并保证跨平台逐字节确定性（`INV-08`）。

## 3. 影响与兼容性

- 不影响既有 OMF 链接、OMF `tatum-ar` 及去 SDK 的 `-l kernel32` / `-l kernel32.dll` 行为。
- 配套新增 `TC-374` 单元与端到端回归用例。
