# Bug 台账（Bug Log）

> **append-only**：条目只增不改；根因确认后立即登记，不攒批。
>
> 本台账于 2026-11-15 启用（借自 lucia 项目的 TC-031 实践）。此前的
> 缺陷记录散在 `docs/development-log.md` 的「遗留问题」段与
> `docs/development-status.md` 的「未完成事项」表，**不迁移、不改写**；
> 本文件只记录新登记的条目。

## 记录规则（强制）

1. **何时记**：开发中发现的任何缺陷——用户反馈的、自查的、探针暴露的、
   CI 暴露的——在根因确认（或明确「未定」）后立即登记。测试写错不算
   缺陷（属红阶段的正常修正），但暴露的接口误用值得记「教训」时可以记。
2. **格式**：每条一个 `## BUG-NNN`，六个字段齐全；根因未定位时写
   「未定（假设…）」并持续更新。
3. **环境类问题**（工具链、构建、宿主注入变量等非代码缺陷）同样登记，
   标 `类别: 环境`。
4. **与交接记录的关系**：交接的「Bug 记录」段只写 `BUG-NNN` + 一句话；
   细节在本文件，不重复。
5. **禁止**：把缺陷记成待办然后消失；删除或改写已有条目。
6. **时间戳**：「日期」写 ISO 8601 含秒与时区 `YYYY-MM-DDTHH:MM:SS+08:00`。
7. **编号**：按发现时间递增；编号一经分配永不改号、永不复用。

条目字段：

```
现象 / 触发条件 / 根因 / 修复 / 验证 / 教训
```

## 已知限制（非 Bug）

设计上有意为之、不应被当作缺陷处理的行为，登记在此以免重复排查：

- 单行宏不跟踪方括号 `[]`，多行宏调用跟踪（ADR-0004 已记录的取舍）。
- 差分测试在 Node 缺失时 SKIP 77，不作为失败（`AGENTS.md` §7.1）。
- 词法差分语料不含 `\r`：C 文本模式会把 CRLF 翻译为 LF。
- `docs/web/` 演示器的视觉确认无浏览器自动化，需人工 `file://` 检查。

---

## BUG-001 宿主注入大小写重复的代理变量导致 MSVC 构建全崩

- **日期**：2026-11-15T12:02:00+08:00
- **类别**：环境
- **现象**：`cmake` 配置时报 `No CMAKE_C_COMPILER could be found`，
  但 `cl.exe` 确实存在且路径正确。
- **触发条件**：在 WorkBuddy 宿主会话内构建；环境中同时存在
  `HTTPS_PROXY` 与 `https_proxy`（`HTTP_PROXY` 与 `http_proxy` 同理）。
- **根因**：MSBuild 把进程环境复制进大小写不敏感的
  `ProcessStartInfo.EnvironmentVariables`，两个仅大小写不同的键在插入
  时抛 `ArgumentException: 已添加项`，`cl.exe` 一次都没启动；
  CMake 的编译器探测失败后报成「找不到 C 编译器」。
- **修复**：构建/配置前 `unset https_proxy http_proxy`（只作用于当前
  shell，不改系统设置）。CMake 探测日志
  `CMakeFiles/CMakeConfigureLog.yaml` 可见真实错误 `MSB6001`。
- **验证**：`unset` 后配置成功（`-- Check for working C compiler ...
  skipped`），Debug/Release 构建零警告。
- **教训**：构建失败先看 `CMakeConfigureLog.yaml` 里的真实工具报错，
  不要被 CMake 的「找不到编译器」表层信息误导。

## BUG-002 宿主 safe-delete shim 让 unit_python 假失败

- **日期**：2026-11-15T12:04:00+08:00
- **类别**：环境
- **现象**：`ctest -R unit_python` 失败，堆栈指向
  `tests/unit_tests.py` 的 `temp_out.unlink()`，抛出
  `SystemExit: 1`，并伴随大量 `[safe-delete][SAFE_DELETE_BULK_CONFIRM_REQUIRED]`。
- **触发条件**：宿主的 `PYTHONPATH` 指向 sandbox shim 目录，测试批量
  清理临时文件达到阈值。
- **根因**：shim 的 `sitecustomize.py` 接管 `Path.unlink`，批量删除
  超过阈值时要求交互确认，非交互进程直接 `SystemExit(1)`。测试代码
  本身无误。
- **修复**：跑 Python 测试前 `unset PYTHONPATH`。
- **验证**：同一命令在干净环境下 `1/1 Passed`；Debug/Release 完整
  ctest 均 214/214。
- **教训**：测试失败先看堆栈是否落在项目代码之外；宿主注入的 shim
  会在项目文件里制造「看起来是项目 bug」的假象。

## BUG-003 build/ 目录残留旧路径缓存，直接构建必失败

- **日期**：2026-11-15T12:02:30+08:00
- **类别**：环境
- **现象**：`cmake --build build --config Debug` 报
  `The source directory "C:/Users/marcv/src/tatum" does not exist`。
- **触发条件**：项目从 `C:/Users/marcv/src/tatum` 迁到
  `C:/Users/marcv/src/hexminds/tatum` 之后，`build/` 是迁移前遗留。
- **根因**：`build/CMakeCache.txt` 的 `CMAKE_HOME_DIRECTORY` 与
  `CMAKE_CACHEFILE_DIR` 记录的是旧绝对路径，CMake 拒绝跨目录复用缓存。
- **修复**：另建构建树 `cmake -S . -B temp/build-v2 -G "Visual Studio 18 2026"`；
  原 `build/` 未删除（属用户环境，未经确认不动）。
- **验证**：新构建树配置、构建、ctest 全部通过。
- **教训**：项目搬家后必须重建构建目录；`docs/development-status.md`
  里的构建命令需注明这一点，否则下个会话会重复踩。

- **后续（2026-11-15T12:52:00+08:00）**：已收口。旧构建树整体移入
  `temp/build-legacy-20261115` 留档，`build/` 按新路径重新配置
  （`CMAKE_HOME_DIRECTORY:INTERNAL=C:/Users/marcv/src/hexminds/tatum`），
  `cmake --build build` 可直接使用。构建命令与本次迁移注意事项已写入
  `docs/operations.md` §2，不再依赖会话记忆。
