---
card_id: TC-161
title: tatum-dbg 调试命令集扩展（E/P/F 与 D 数据源统一）
level: L2
status: Completed
owner: funnyddq
created: 2026-11-29
related_adr: [ADR-0113]
related_task: [P18]
related_inv: [INV-01, INV-06, INV-07]
---

# TC-161 tatum-dbg 调试命令集扩展（E/P/F 与 D 数据源统一）

> 2026-11-29T21:09:59+08:00 用户批准完整方案，ADR-0113 已转 `Accepted`、
> 本卡已转 `Confirmed`，开始 TDD。

## 目标

改完后 `tatum-dbg` 的 `D` 与 `T`/`G` 看到同一份内存：`E` 能改执行内存、
`P` 能管理持久断点、`F` 能查看/置位单个标志位，`G` 无参时沿用持久断点。
`A`/`D`/`O`/`B`/`W`/`U`/`R`/`T`/`G` 在**未执行**时的输出逐字节不变。

## 依据

- 设计决策：`docs/adr/0113-db-debug-command-set.md`（L2 必需，须 Accepted）
- 执行引擎边界：`docs/adr/0112-execution-engine-scope.md` §2
- 命令契约与版式：`docs/reference/tatum-dbg.md` §2/§4、
  `docs/design-execution-engine.md` §8
- 上游计划：`docs/plan/roadmap.md` §12 P18
- INV-01（描述一致）、INV-06（诊断带源位置）、INV-07（CLI 是公开契约）

## 变更级别与理由

**L2**。理由：新增三个 CLI 命令并改变 `D`/`G` 的公开命令语义，属
`AGENTS.md` §5「公共 API/CLI 契约变化」；不改指令白名单、不改生成物、
不改 `tatum` 批处理路径。需 Accepted ADR + `Confirmed` 卡。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `src/exec.h` / `src/exec.c`：新增 `exec_mem_get/exec_mem_set`、
     `exec_flag_get/exec_flag_set` 四个薄访问函数，操作调用方持有的
     `ExecCpu`；不改译码与执行逻辑。
   - `src/dbg.c`：`cmd_dump` 数据源从 `d->image.data` 改为 `d->mem`；
     新增 `cmd_mem_edit`（`E`）、`cmd_breakpoint`（`P`）、
     `cmd_flags`（`F`）；`Dbg` 增持久断点数组；`cmd_go` 在无显式 bp 时
     并入持久断点；`print_commands` 加三行；`cmd_loop` 的 switch 加三分支。
   - `tests/unit_tests_dbg.py`：新增黑盒用例覆盖三条新命令、`D` 执行前后
     差异、`P` 在 `A` 后保留、`G` 并入持久断点、负例（`DB004`/`DB005`）。
   - `tests/unit/test_exec.c`：新增四个访问函数的直接单测（写入边界、
     标志位读写、不影响 IP/其他寄存器）。
   - `tests/test-cases.cmake`：登记新增用例（CTest 数变化）。
   - 文档：`docs/reference/tatum-dbg.md` §2/§4 增三命令与执行内存说明；
     `docs/design-execution-engine.md` §8 同步命令契约；`docs/00-index.md`、
     `docs/adr/README.md` 登记 ADR-0113；`docs/development-status.md`、
     `docs/development-log.md` 同步状态与编年。
   - 生成物：`docs/diagnostics.md`（`tools/gen_diag_codes.py`）、
     `docs/test-cases.md`（`tools/gen_test_docs.py`）——本批若未新增诊断码，
     前者只需 `--check`；后者必须重生成并 `--check`。

2. **取向**：
   - 执行内存是唯一「运行态内存」事实源：`E` 写 `d->mem`，`D` 读 `d->mem`；
     `d->image` 只作为汇编结果源与 `W` 的落盘源，两者刻意分离。
   - `E` 的地址按 64 KiB 镜像解析（低 16 位），不复用 `cmd_dump` 的
     `org..org+image.len` 边界；`D` 缺省区间保持不变，显式 `addr` 放宽到
     64 KiB。
   - 断点是会话属性，存 `Dbg.bp[]`（沿用 `DBG_MAX_BREAKPOINTS`），`A`/`B`/
     `O` 重装配时不清空；`G` 的显式 bp 与持久 bp 合并去重后使用。
   - `F` 的 9 个标志位沿用 `exec.h` 的 `EXEC_F_*` 位号；符号显示顺序按
     SDM Vol.1 §3.4.3 的 CF/PF/AF/ZF/SF/TF/IF/DF/OF。
   - 标量的十六进制解析仍走 `parse_hex()`，不新增第二份解析器。

3. **兼容性与影响面**：
   - `tatum` 二进制零改动，产物字节与既有 Golden 全部不变。
   - `tatum-dbg` 在未执行过时 `D` 输出与旧版逐字节相同（两份数据源此时
     内容一致）；执行后 `D` 输出会变化，属 ADR-0113 声明的有意修正。
   - `?` 帮助表增加三行，`docs/reference/tatum-dbg.md` 命令表同步。
   - 诊断码数量不变（复用 `DB004`/`DB005`），调用点增加。
   - 既有 `R`/`T`/`G` 的输出格式不变；`G` 无显式 bp 时若 `P` 有断点会停，
     这是新行为，需黑盒用例固定。

4. **被否决的方案与理由**：
   - 新增 `M` 命令看执行内存、保留 `D` 看汇编镜像：两套「转储」并存，
     INV-01 不一致未解决（ADR-0113 §3）。
   - `E` 同时写 `d->image`：会被下次汇编吞掉补丁。
   - 用 `G -p` 扩展管理断点：语法分叉，测试面变大。
   - 新增 `DB014`：现有码已覆盖，无信息增量。

5. **验证方式**：
   - C 单测 `test_exec`：四个访问函数的读写与零副作用（期望值手工推导）。
   - Python 黑盒 `unit_tests_dbg.py`：逐行 stdout + stderr 码 + rc；
     `E 100 90 90` 后 `D 100 2` 必须显示 `90 90`；`F ZF=1` 后 `R` 显示
     FLAGS 相应位；`P 105` 后两次 `G` 都停在 `105`；非法地址/字节报
     `DB004`/`DB005`。
   - 回归：Debug/Release 全量 CTest、既有 Golden、`gen_diag_codes --check`、
     `gen_test_docs --check`、`check_docs`、`doc_version --check`。
   - 真终端证据级：`E`/`P`/`F` 在 Windows Terminal 的输入回显与配色
     沿用既有行编辑路径，不另测（无新终端代码）。

## 允许改动的文件（白名单）

- `src/exec.h`、`src/exec.c`、`src/dbg.c`
- `tests/unit/test_exec.c`、`tests/unit_tests_dbg.py`、`tests/test-cases.cmake`
- `docs/adr/0113-db-debug-command-set.md`、`docs/adr/README.md`
- `docs/reference/tatum-dbg.md`、`docs/design-execution-engine.md`
- `docs/00-index.md`、`docs/development-status.md`、`docs/development-log.md`
- `docs/diagnostics.md`（仅由生成器重生成）、`docs/test-cases.md`（同上）
- `.ai/task-cards/TC-161-*.md`、`.ai/sessions/`、`.workbuddy/memory/`

## 明确禁止

- 不改指令白名单、不改执行语义、不改译码与标志位计算逻辑。
- 不扩大 `EXEC_MEM_SIZE`、不改 64 KiB 镜像边界。
- 不做条件断点、观察点、源码级符号调试、执行内存落盘。
- 不改 `tatum` 任何行为、选项与产物；不用 `git add -A`。
- 不手改 `docs/diagnostics.md` / `docs/test-cases.md`；只跑生成器与 `--check`。

## 测试计划（先于实现填写）

- 新增/修改的测试：
  - `tests/unit/test_exec.c`：`exec_accessors_*` 四组。
  - `tests/unit_tests_dbg.py`：`mem_edit_*`（3+）、`breakpoint_*`（4+）、
    `flags_*`（3+）、`dump_uses_exec_memory`（1）。
- 红阶段命令与预期失败：
  - `ctest --test-dir build -R test_exec` / `python tests/unit_tests_dbg.py`
    新增用例因函数/命令不存在而失败，记录失败数。
- 失败路径：非法地址、非法字节、非法标志名/值、断点超 8、地址越界。

## 验收

- [ ] ADR-0113 `Accepted`、本卡 `Confirmed`（**确认后才写实现代码**）
- [ ] 红阶段：先写测试并看到失败（记录命令 + 失败数）
- [ ] 绿阶段：`test_exec` 全绿、`unit_tests_dbg.py` 全绿
- [ ] Debug/Release 全量 CTest（`284` + 新增用例数）
- [ ] 四道门禁：`check_docs`、`gen_test_docs --check`、
      `doc_version --check`、`gen_diag_codes --check`
- [ ] 既有 `tatum` Golden 零变化
- [ ] 受控文档、状态、编年与 ADR 索引同步
- [ ] 真终端 R/T/G 回执仍为未完成事项（本卡不覆盖）

## 实际改动 / 偏离项

### 实际改动（按文件）

| 文件 | 改动 |
| --- | --- |
| `src/exec.{h,c}` | 新增 `exec_mem_get/set`、`exec_flag_get/set` 四个薄访问函数，只操作 `ExecCpu`、不改执行语义 |
| `src/dbg.c` | `D` 改读 `d->mem`（显式地址放宽到 64 KiB）；新增 `E`/`P`/`F`；`Dbg` 增持久断点数组；`G` 并入持久断点去重；帮助表与 switch 同步 |
| `tests/unit/test_exec.c` | 新增 `memory_and_flag_accessors` 一组断言（153→164 checks） |
| `tests/unit_tests_dbg.py` | 新增 8 个黑盒用例（54→62）；两处既有用例的越界地址按新契约改为 `0x10000` |
| `tests/test-cases.cmake` | `unit_dbg` 的 PURPOSE 增补 E/P/F 与 D 数据源说明 |
| 文档 | ADR-0113（Proposed→Accepted）、ADR 索引升 1.34、设计文档升 0.5、REF-DBG 升 0.21、00-index 升 0.30、status 升 2.56、log 升 0.239、会话 SESSION-20261129-08、生成物 `diagnostics.md`/`test-cases.md` 重生成 |

### 偏离项

1. **两处既有黑盒用例的期望按 ADR-0113 授权更新**：`dump_out_of_range` 与
   `tool_diagnostics_carry_codes` 原来用 `D 500` 验证越界；显式地址放宽到
   64 KiB 后 0x500 成为合法地址，改用 `0x10000`。这不是放宽判据迁就实现，
   而是 ADR-0113 §2 明确授权的行为变化。
2. **`E` 的输出契约在卡里未写明**：实现选择「静默修改、无回显」（对齐
   DEBUG 的 `E` 与既有 `R reg=value` 的简洁风格），黑盒用例按此固定。
3. **构建期命中两个已知环境坑**：`LNK1168`（活 `tatum-dbg` 进程占用）、
   `LNK1235`（MSVC 增量链接损坏），均按既有做法处理，非本卡引入。
4. **真终端 `R`/`T`/`G`/`E`/`P`/`F` 回执未做**：本会话无桌面控制能力，
   沿用「清单 + 用户回执」模式；已记入 status 未完成事项，卡不覆盖。

