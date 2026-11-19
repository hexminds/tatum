---
card_id: TC-052
title: 构建脚本固化并行度与环境清理
level: L1
status: Done
owner: funnyddq
created: 2026-11-19
related_adr: []
related_task: [P8]
related_inv: [INV-01]
---

# TC-052 构建脚本固化并行度与环境清理

> **L1**：新增 `tools/build.sh` 并同步 `docs/09-operations.md`，不碰编译器
> 选项、不改 CMake 配置、不改语言可见行为。用户 2026-11-19 指令：
> 「把 `CMAKE_BUILD_PARALLEL_LEVEL=6` 放到编译脚本里」——此前靠人肉
> `export`，漏一次就是 54 分 51 秒的全量构建。

## 目标

把 §3 表格里两条「每次构建都要手动做」的前置条件变成脚本默认行为：

| 前置 | 手动时的代价 |
| --- | --- |
| `CMAKE_BUILD_PARALLEL_LEVEL` | 漏设 → 16 个目标串行重链接，54 分 51 秒（并行实测 12 分 29 秒） |
| `unset` 代理变量与 `PYTHONPATH` | 漏做 → 假「找不到 C 编译器」/ Python 测试假失败 |

## 设计方案

1. **入口单一**：`tools/build.sh`，`-c debug|release|both`、`-t <target>`、
   `-j <n>`、`-d <dir>`、`--test`。默认 Debug 全量。
2. **并行度默认 6**，可由 `-j` 或既有 `CMAKE_BUILD_PARALLEL_LEVEL` 覆盖；
   脚本内导出给 CMake，CMake 转成 MSBuild 的并行度。
3. **环境清理在脚本内完成**：`unset` 四个大小写代理变量与 `PYTHONPATH`——
   宁可让使用者少一个坑，也不要求他记规矩。
4. **cmake/ctest 定位**：先看 `PATH`，不在则用 `vswhere` 找 VS 安装目录下的
   那份（§3 已登记该机器没有独立 CMake），不硬编码版本号路径。
5. **构建目录按配置分**：Debug `temp/build-v2`、Release `temp/build-rel`
   （本机现有两棵树，`.gitignore` 已忽略 `temp/`），可用 `-d` 覆盖。
6. **不覆盖既有指令**：脚本只封装「构建 + 可选 ctest」，不生成、不改表、
   不静默降级；命令实际执行的 `cmake --build …` 会打印出来，便于对照
   §2 的原始命令。

## 改动清单（白名单）

- 新增 `tools/build.sh`
- `docs/09-operations.md` §2（构建入口）、§3（两处前置条件指向脚本）
- `docs/development-log.md`、`.ai/sessions/`（按 §3 文档同步顺序）

## 验收

1. `tools/build.sh -t test_lang_asm` 在已是最新时秒回 0；改一次生成表后
   单目标构建耗时与此前手工并行构建相当。
2. `tools/build.sh -c release` 能构建 Release 树（配置名大小写由脚本处理）。
3. `tools/build.sh -c debug --test` 能跑通全量 ctest（内部重定向 stdin）。
4. `shellcheck` 无 error 级问题；脚本头部有用法与理由，不依赖注释之外的口口相传。

## 验证

见 `docs/testing.md` §1.1「纯文档 / 工具脚本」行：`check_docs.py` +
`doc_version.py --check` + `gen_test_docs.py --check` + `check_insn_tables.py`
+ 完整 ctest（脚本不改变产物，故不重跑 NASM 对拍）。
