---
title: 开发环境隔离与体检机制
doc_id: REF-DEV-ENV
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-28
category: process
source_of_truth: false
---

# 开发环境隔离与体检机制

> 说明 `tatum` 如何在项目分发后避免因开发者环境变量与工具路径不同导致的构建/测试故障（参照 `matum` 的 `env_config.py` / `.matum.local.example.json` / `doctor.py` 三件套，仅依赖 Python 3 标准库，符合 `INV-05` 与 `INV-08`）。各平台安装要求与排障详见 [`operations.md`](../operations.md)。

## 1. 设计原则

**不要求每位开发者手工把系统环境变量配对**，而是在仓库工具层统一收口三件事：

1. **环境变量清洗**：在 `tools/env_config.py:sanitized_env()` 中统一剔除已知“毒变量”（大小写不敏感：`http_proxy`、`https_proxy`、`PYTHONPATH`、`PYTHONHOME`），并强制 `PYTHONIOENCODING=utf-8`。
2. **确定性工具探测**：所有工具解析走同一条优先级链，不再各脚本各自调用 `os.environ.get(...)`。
3. **只读一键体检**：任意开发者克隆后可直接运行 `python tools/doctor.py`（或 `python tools/build.py --doctor`）检查必选/可选依赖并获得准确修复命令。

## 2. 三件套架构

| 组件 | 作用 | 是否入库 |
| --- | --- | --- |
| [`tools/env_config.py`](../../tools/env_config.py) | 共享 `sanitized_env()`、`detect_duplicate_case_env()`、`detect_poison_env()`、`load_local_config()`、`vs_install_path()` 与 `resolve_tool()` | 是 |
| [`.tatum.local.example.json`](../../.tatum.local.example.json) | 可选的本机路径覆盖模板；开发者复制为 `.tatum.local.json` 使用 | 模板入库；`.tatum.local.json` 已加入 `.gitignore` |
| [`tools/doctor.py`](../../tools/doctor.py) | 只读环境自检（支持 `--json`、`--strict`），也可通过 `python tools/build.py --doctor` 调用 | 是 |

### 工具解析优先级

```text
1. 命令行显式参数（调用方支持时）
2. 显式环境变量（TATUM_CMAKE、TATUM_CTEST、TATUM_NINJA、TATUM_NASM、TATUM_NODE、CLANG_FORMAT、CC）
3. 仓库本地 .tatum.local.json（gitignore）
4. 系统 PATH
5. 平台标准安装位置（如 Windows 下通过 vswhere.exe 定位 Visual Studio）
```

> **说明**：与 `matum/setup_env.ps1` 不同，`tatum` **不需要**额外的 `vcvars64.bat` + Windows Kits 注册表扫描脚本。`tools/build.py` 已通过 `Launch-VsDevShell.ps1` 原生加载 MSVC 与 Windows SDK；`doctor.py` 在 Windows 下也优先检查 `cl` / VS 安装而不是 `PATH` 上的 `clang.exe`，确保与 `if(MSVC)` 分支一致。

## 3. `tools/doctor.py` 检查项

| 检查项 | 级别 | 防护的问题 |
| --- | --- | --- |
| `python` | 必选（`FAIL`） | 解释器缺失或 `< 3.10`；Windows Store `python3.exe` 空壳别名 |
| `local_config` | 可选（`WARN`） | `.tatum.local.json` JSON 语法错误 |
| `env_poison_vars` | 可选（`WARN`） | 代理或 `PYTHONPATH`/`PYTHONHOME` shim 污染 CMake 或 `unit_python` |
| `env_duplicate_case` | 可选（`WARN`） | 大小写重复环境变量（如 `HTTP_PROXY` + `http_proxy`） |
| `git_hooks` | 可选（`WARN`） | 本地 `core.hooksPath` 未指向 `.githooks` |
| `cmake` / `ctest` / `ninja` | 必选（`FAIL`） | 冷终端 `PATH` 缺少构建工具 |
| `c_compiler` | 必选（`FAIL`） | 缺少 MSVC（Windows）或 GCC/Clang（Linux/macOS） |
| `nasm` | 可选（`WARN`） | 偏离 `3.02` 基线（`TC-427` 证实 Ubuntu apt `3.01` 会挂 5 条差分用例） |
| `iced_x86` | 可选（`WARN`） | 缺失导致 `iced_check_8086` `SKIP 77` |
| `node` | 可选（`WARN`） | 缺失或 `< 22` 导致 `lexer_dfa_diff` / `web_demo_smoke` `SKIP 77` |
| `clang_format` | 可选（`WARN`） | 偏离锁定的 `23.1.4` 导致 pre-commit 与 CI 断行不一致 |

退出码：无 `FAIL`（`--strict` 下亦无 `WARN`）返回 `0`，否则返回 `1`。

## 4. 新开发者快速上手命令

```sh
python tools/doctor.py                  # 检查本机环境
python tools/doctor.py --json           # 输出机器可读 JSON
python tools/build.py --doctor          # 通过构建入口执行体检
python tools/build.py -c both --test    # Debug/Release 构建 + 全量 CTest
```

若工具位于非标准路径，只需将 `.tatum.local.example.json` 复制为 `.tatum.local.json` 并填写需要覆盖的项。

## 5. 本机实测基线（2026-12-26，Windows 11）

```text
tatum environment doctor
----------------------------------------------------------------
[OK  ] python             3.15.2
[OK  ] local_config       not set (optional; copy .tatum.local.example.json to .tatum.local.json)
[OK  ] env_poison_vars    clean
[OK  ] env_duplicate_case none
[OK  ] git_hooks          git version 2.56.1.windows.1 (PATH); core.hooksPath=.githooks
[OK  ] cmake              cmake version 4.3.1-msvc1 (fallback: VS 18 Enterprise)
[OK  ] ctest              ctest version 4.3.1-msvc1 (fallback: VS 18 Enterprise)
[OK  ] ninja              1.13.2 (fallback: VS 18 Enterprise)
[OK  ] c_compiler         MSVC via Launch-VsDevShell.ps1 (VS 18 Enterprise; auto-loaded by tools/build.py)
[OK  ] nasm               NASM version 3.02 compiled on Jun 28 2026 (PATH)
[OK  ] iced_x86           iced-x86 1.22.0
[OK  ] node               v26.13.1 (PATH)
[OK  ] clang_format       clang-format version 23.1.4 (PATH)
----------------------------------------------------------------
Summary: 13 OK, 0 WARN, 0 FAIL
```

## 6. 与 `matum` 的对照

| 维度 | `matum` | `tatum` |
| --- | --- | --- |
| 环境清洗与工具解析 | `tools/env_config.py` | `tools/env_config.py`（相同优先级模式） |
| 本地覆盖文件 | `.matum.local.example.json` | `.tatum.local.example.json` |
| 体检入口 | `python tools/doctor.py` | `python tools/doctor.py` / `python tools/build.py --doctor` |
| MSVC 环境初始化 | 已内置于 `tools/build.py`（`Launch-VsDevShell.ps1`） | 已内置于 `tools/build.py`（`Launch-VsDevShell.ps1`） |
| 检查目标 | `matumc`、`tatum`、`bochs`、`MATUM_LIB_PATH` | `cmake`、`ctest`、`ninja`、`nasm`（3.02）、`iced-x86`、`node`（≥ 22）、`clang-format`（23.1.4） |

## 7. 跨仓上游探针与 `.ai/inbox/` 命名规范

1. **上游修复 → 下游探针**：凡 `tatum` 修复曾阻塞下游（`matum` / `atalanta`）的 ABI、编码或 CLI 缺陷，下游 `tools/doctor.py` 保留 1 秒级能力探针（如 COFF64 长符号名编码探针），及时拦住旧二进制。
2. **`.ai/inbox/` 统一命名**：三仓交接单与回执统一采用 `YYYYMMDD-<from>-<topic>.md`，保留 `.ai/inbox/.gitkeep`，处理完删除来单以保持「空 = 无待办」。
