---
card_id: TC-062
title: 构建目录统一为仓库根 build/
level: L1
status: Done
owner: funnyddq
created: 2026-11-20
related_adr: []
related_task: []
related_inv: [INV-01]
---

# TC-062 构建目录统一为仓库根 `build/`

> **L1**：只改构建/测试工具链的**默认路径**与文档，不碰编译器选项、不改
> CMake 配置、不改语言可见行为、不改变任何产物字节。用户 2026-11-20 指令：
> 「以后编译目录使用 build 文件夹」。

## 背景

`docs/09-operations.md` §2 一直把 `build/` 写成规范构建目录（首次配置
`cmake -S . -B build`，手工命令 `cmake --build build --config Debug`），
但 `tools/build.sh`（TC-052 引入）当时按本机两棵开发树固化成了
`temp/build-v2`（Debug）/ `temp/build-rel`（Release）。结果是**文档与脚本
各说一套**：照文档敲命令的人得到 `build/`，用脚本的人得到 `temp/build-*`，
两边的产物互不可见；`tests/gen_test_report.py`、`bench_assemble.py` 的示例
又跟着脚本走，进一步把 `temp/` 写进了正文。

同时 `build/` 里躺着 2026-11-15 配置、11-18 链接的旧产物（迁移期遗留），
自动查找逻辑因此刻意把 `build*` 排在 `temp/build*` 之后，并靠「最近链接」
兜底——那套优先级是为「`build/` 不可信」写的，现在前提反过来了。

## 决定

1. **唯一构建目录 = 仓库根的 `build/`**，Debug 与 Release 共用一棵树
   （Windows 是 VS 多配置生成器，产物分落在 `bin/<Config>/` 与
   `tests/unit/<Config>/`，`ctest` 必须带 `-C`）。不再按配置分树。
2. **`temp/build*` 降级为历史留档**：不删（里面是旧实验的可对照产物），
   但不再构建、不再作为默认值。
3. **`tools/build.sh` 的 `-d` 保留**，语义从「按配置选哪棵树」变成「临时
   换一棵树做试配置」；`-c both -d <dir>` 不再被拒（单棵树本来就装得下）。
4. **自动查找反过来**：`tests/unit_tests.py` 把 `build/` 排在最前，
   `temp/build*` 放后面；仍保留「取最近链接」的兜底，避免旧树抢先。
5. **不动历史记录**：ADR、`docs/development-log.md`、`.ai/sessions/`、
   已完成的任务卡里出现的 `temp/build-*` 是当时的实测环境，按项目惯例不改写。

## 改动清单（白名单）

- `tools/build.sh`（默认目录、`-d` 语义、`-c both` 校验）
- `tests/unit_tests.py`（`_candidate_paths` 的优先级与注释）
- `tests/gen_test_report.py`（`--build-dir` 默认值与用法示例）
- `tools/bench_assemble.py`（用法示例）
- `docs/09-operations.md` §2/§3、`docs/testing.md` §4、
  `docs/development-status.md` 维护者命令区
- 本卡

## 验收

- [x] `tools/build.sh` 无参数 = `cmake --build build --config Debug`；
      `-c release` 复用同一棵树
- [x] `tools/build.sh -c both --test` 在两配置间复用一棵树，且不被拒
- [x] `tests/unit_tests.py` 自动查找优先命中 `build/bin/<Config>/tatum.exe`
- [x] `tests/gen_test_report.py` 默认对 `build/` 生成报告
- [x] Debug/Release 全量 ctest 全绿；五道文档门禁全绿
- [x] `tatum` 与 `tatum-dbg` 产物字节与本批之前一致（只换目录，不改编码）

## 验收结果（2026-11-20）

| 项 | 结果 |
| --- | --- |
| Debug | `tools/build.sh` → `cmake --build build --config Debug`；产物 `build/bin/Debug/tatum.exe`、`tatum-dbg.exe` |
| Release | `tools/build.sh -c release` 在同一棵树 `build/` 构建；产物 `build/bin/Release/` |
| 两配置共用 | `tools/build.sh -c both --test` → Debug 243/243、Release 243/243，未被拒、不需要 `-d` |
| 全量 ctest | Debug **243/243**、Release **243/243**（`build/` 内） |
| 自动查找 | `tests/unit_tests.py` 打印 `tatum: ...\build\bin\Release\tatum.exe`（两条配置同一棵树，取最近链接者） |
| 报告脚本 | `python tests/gen_test_report.py` 默认对 `build/` 跑：243 用例、通过率 100%、耗时 28.9 s |
| 冒烟 | `bits 16` + `mov al, bl` → `88 D8`；`tatum-dbg` 逐行回显 `0100  B8 34 12  mov ax, 0x1234` |
| 门禁 | 五道全绿（99 docs / 52 ADRs / 243 用例 / 版本锁 OK） |

## 偏离项

1. **没有另建 Release 树**：卡里写「Debug 与 Release 共用一棵」，落地就是
   `build/` 一棵 VS 多配置树；`temp/build-v2`/`temp/build-rel` 原样留在盘上作
   历史留档（未删除、未改名）——删除属于高危动作，且它们是旧实验的可对照产物。
2. **`build/` 未清空重建**：原目录里是 2026-11-15 配置、11-18 链接的产物，缓存
   的 `CMAKE_HOME_DIRECTORY` 已指向当前源码根，因此走原地增量重建（今天改动的
   文件重编、其余复用），产物时间戳均为 2026-11-20 07:32/07:33。曾尝试把旧目录
   整体重命名留档，被 Windows 拒绝（`Access denied`，无占用进程、ACL 正常），
   于是改为原地重建；这条不影响结论，但记下来免得下次再试。
3. **`-d` 的校验删掉了**：原先 `-c both -d <dir>` 直接报错（两配置需要各自的树），
   单棵树之后这个组合合法，遂删除该校验，改为注释说明。

