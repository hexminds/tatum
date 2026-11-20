---
title: 诊断错误码
doc_id: DIAGNOSTICS
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-21
source_of_truth: false
---

# 诊断错误码

> 本文档由 `tests/gen_diag_codes.py` 从 `src/diag_codes.def` 自动生成，请勿手工编辑。
> 新增或修改码时改数据文件后重新生成（`python tests/gen_diag_codes.py`）；
> CTest 用例 `diag_codes_check` 会强制校验码表与源码的一致性与本文同步。

## 1. 契约

诊断行的形态（ADR-0056 D2）：

```text
<文件>:<行>:<列>: error[AS014]: <消息>      # 已打码
<文件>:<行>:<列>: error: <消息>             # 尚未打码，格式与打码前一致
tatum: error[CL005]: <消息>                 # 无文件上下文的工具级诊断
```

级别固定为三级：`error`（出现即退出码 1）、`warning`（不影响退出码）、
`note`（附注，如宏展开回溯链，不计数）。码一旦发布即不再改含义、不再
复用；废弃只标注不删号。

`too many errors (limit N), stopping` 这条终止说明**不带码**：它描述诊断
机制本身（错误条数已达 `--max-errors` 上限），不属于任何模块。

## 2. 覆盖率

码是可选契约，按模块分批推进（ADR-0056 D2/D7）。当前进度：

| 指标 | 数值 |
| --- | --- |
| 诊断调用点总数 | 496 |
| 已打码调用点 | 49 |
| 覆盖率 | 9.9% |
| 已登记码 | 19 |
| 阶段前缀 | 2 / 11 |

未打码的诊断按 `error: <消息>` 输出，用户可见格式与打码前完全一致。

## 3. 码表

### CL — 命令行解析与配置

| 码 | 级别 | 含义 |
| --- | --- | --- |
| `CL001` | error | 枚举型选项的取值不在允许集合内（如 --format、--frontend、--comment、--whitespace、--show-config、--disasm-bits） |
| `CL002` | error | 字符型选项的取值非法（如 -p 的前缀字符、--comment 的注释起始符） |
| `CL003` | error | 数值型选项越界或非数字（--max-depth、--max-include、--max-rep、--max-errors） |
| `CL004` | error | 地址类选项无法解析（--base） |
| `CL005` | error | 同一选项被重复指定（如两个 -o、两个 --list） |
| `CL006` | error | 选项组合互斥（如 --config 与 --no-config、--list 与 --emit-asm） |
| `CL007` | error | 选项依赖的前置选项未满足（如 --emit-asm 要求 --frontend=lang） |
| `CL008` | error | 缺少必需的命令行参数（无输入文件、输出文件名或清单文件名称为空） |
| `CL009` | error | 给出多个输入文件 |
| `CL010` | error | 输出目标冲突（清单与产物同时指向标准输出或同一路径） |
| `CL011` | error | 命令行选项语法错误（未知选项、选项缺参数、短选项组合非法） |
| `CL012` | error | 显式指定的配置文件无法打开 |
| `CL013` | error | 配置文件内容非法（语法错误或取值不合法） |
| `CL014` | error | 内部错误：选项表与分发逻辑不一致，出现未处理的选项 |
| `CL015` | error | 配置中的注释条目数量超过上限 |

### IO — 文件读写与内存

| 码 | 级别 | 含义 |
| --- | --- | --- |
| `IO001` | error | 内存分配失败（致命，立即以退出码 2 终止） |
| `IO002` | error | 写入标准输出失败 |
| `IO003` | error | 无法创建或打开输出文件 |
| `IO004` | error | 写入输出文件失败 |
