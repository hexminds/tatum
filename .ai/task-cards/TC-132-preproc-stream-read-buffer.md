---
card_id: TC-132
title: 预处理器可切换流式读入与可配置缓冲区
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-25
related_adr: [ADR-0096, ADR-0071, ADR-0074, ADR-0095]
related_task: [TC-131]
related_inv: [INV-01]
---

# TC-132 预处理器可切换流式读入与可配置缓冲区

## 目标

新增 `--read-buffer <N>` 与配置键 `read-buffer`：`N = 0`（默认）保持现行
`fgets` 按行读入；`N > 0` 启用流模式，N 为每次 `fread` 的块大小（1…
16 MiB）。流模式的读块固定，跨块长行由已有 `SBuf` 自动翻倍扩容。
两种模式的 `-E` 文本、行标记、诊断位置与对象产物必须逐字节相同。

## 依据

- 用户要求：增加命令行/配置选项支持流式读入、可设缓冲大小、满时自动
  扩容，参考其它语言设计，高效代价小，事后跑测试对比两种方案。
- 决策与理由：ADR-0096 D1–D6（环形缓冲 + 满时翻倍扩容、状态挂 `Src`、
  恒等判据、NUL 不承诺、范围只限 preproc 文件源）。
- 取证：`src/preproc.c:4565`（唯一读入函数）、`:4621`（`Src`）、
  `:4665/:4681`（唯二调用点）、`:8098`（字节恒等快速路径）；
  `src/strutil.c:25-39`（翻倍扩容）；`src/cli.c:19/223/874`；
  `src/config.c:634/707/1144`；`src/diag_codes.def:20`（`CL003`）。

## 变更级别与理由

L2：新增公共 CLI 选项与配置键（用户可见契约），改预处理读入实现，
但不改任何默认行为与产物字节，不新增诊断码。需 ADR-0096 转 Accepted
且本卡转 Confirmed 后方可写实现。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `include/tatum/tatum.h`：`TatumOptions` 增 `size_t read_buffer`
     （0 = 内置默认的行模式）；常量区加 `TATUM_DEFAULT_READ_BUFFER = 0`
     与上限 `TATUM_MAX_READ_BUFFER = 16777216`。
   - `src/cli.c`：`OPTIONS[]` 加 `{ "read-buffer", 0, true }`；`usage()`
     加一行；扫描分支用 `parse_limit()` + 上限校验（非法报 `CL003`）；
     配置覆盖区加 `if (read_buffer >= 0) cfg.read_buffer = (size_t)read_buffer;`
     （`-1` 是「未指定」哨兵）；组装 `TatumOptions` 时写入。
   - `src/config.h/.c`：`TatumConfig` 增 `size_t read_buffer`；
     `config_defaults()` 置 0；`KeyKind`/`key_kind()`/`parse_object()`
     登记 `read-buffer`（含 `seen_*` 去重，复用 `parse_positive_int` 逻辑
     但允许 0）；`config_print()` 输出该键。
   - `src/preproc.c/.h`：`Src` 增 `char *ring; size_t ring_cap, ring_head,
     ring_tail, ring_used;`；`src_init_file()` 按 N 分配、`src_destroy()`
     释放。`read_logical_line(Src *s, int *start)` 走环形路径：`fread`
     填空闲区允许回绕、两段分别填（不 `memmove`）；`memchr` 在
     `head..tail` 两段找 `\n`，片段按逻辑顺序 `sbuf_putn()` 进 `s->buf`；
     环满仍无 `\n` 时容量翻倍并把 `[head, head+used)` 线性化到 `[0, used)`。
     逐字节复刻物理行计数、剥 `\r\n`、续行反斜杠与 EOF 语义。`PP` 增
     `size_t read_buffer`，经 `run_stream_into()` → `pp_do_stream()` →
     `src_init_file()` 传递。
   2. **取向**：环形读缓冲自身在满时翻倍（用户选定的方案），跨圈双段
     处理与扩容线性化必须有专项用例。状态按 `Src` 实例保存（`%include`
     递归互不干扰）。不改词法、宏引擎、行标记、`%line`、位置表、
     `lang_run.c` 的 `read_all()` 与 `strutil.c`。
   3. **兼容性与影响面**：默认 `N = 0` 走原 `fgets` 路径，所有既有
     golden、三判据与对象产物零变化；`--read-buffer` 覆盖配置文件值；
     NUL 字节不在支持输入集（ADR-0096 D5），测试语料不含 NUL。
   4. **被否决的方案与理由**：见 ADR-0096 §4（全文 token 流 / 主块翻倍 /
     环形缓冲 / 只加配置 / lang 前端 / 新增诊断码）。
   5. **验证方式**：新增 `TestReadBuffer` 双模式对照类；先红后绿；
     再跑 Debug/Release CTest、`unit_tests.py`、三判据、七道门禁；
     最后用 `tools/bench/preproc_read.py` 跑对比基准并写报告。

## 允许改动的文件（白名单）

- `include/tatum/tatum.h`、`src/cli.c`、`src/config.h` / `src/config.c`、
  `src/preproc.h` / `src/preproc.c`
- `tests/unit_tests.py`、`tests/unit/test_config.c`、
  `tests/golden/expected/show_config_default.json`、
  `tests/golden/expected/show_config_actual.json`、
  `tests/test-cases.cmake`（若新增 CTest 注册）
- `tools/bench/preproc_read.py`（新）、
  `docs/comparison/preproc-read-buffer-2026-11.md`（新）
- `docs/adr/0096-preproc-stream-read-buffer.md`、`docs/adr/README.md`、
  `docs/guide-user-manual.md`（CLI 选项表 + 配置表 + NUL 口径）、
  `docs/plan/roadmap.md`、`docs/development-status.md`、
  `docs/development-log.md`
- `.ai/sessions/`、`.ai/task-cards/TC-132-preproc-stream-read-buffer.md`

## 明确禁止

- 不改默认（`N = 0`）路径的任何行为；不改任何产物字节与既有 golden。
- 不改 NASM 对拍矩阵的 `EXPECT` 标签（若出现 `diff`，先修实现）。
- 不改 `src/strutil.c` 的 SBuf 扩容策略；不改 `lang_run.c` 的 `read_all()`。
- 不新增诊断码；非法参数一律复用 `CL003`。
- 不改 `%line` / `line_changed` / `-l` 清单 / 位置表的语义。
- 不改 `tests/compare_nasm/` 与 `tools/corpus/` 的用例与语料字节。

## 测试计划（先于实现填写）

- 红阶段（新增 `TestReadBuffer`，注册进 `INLINE_TEST_CLASSES`）：
  - `test_buffer_default_unchanged`：默认与 `--read-buffer=0` 的 `-E`
    输出逐字节相同（守卫）。
  - `test_stream_matches_line`：同一源文件在 `64`/`4096`/`65536` 三种
    块大小下的 `-E` 输出与行模式逐字节相同。
  - `test_stream_long_line_growth`：单条 > 200 KiB 的行，验证环形缓冲
    多次翻倍与线性化后输出仍与行模式相同。
  - `test_stream_ring_wrap`：块大小 16/32 时行恰好跨环尾回绕（`head > tail`），
    双段扫描与双段填充的输出与行模式相同。
  - `test_stream_ring_grow_boundary`：`N = 1/2/8` 且行长落在
    `N−1 / N / N+1` 三个边界，验证扩容恰在环满时发生、无丢字节。
  - `test_stream_continuation`：`--read-buffer=16` 下反斜杠续行跨多个
    读块，`__LINE__` 与输出一致。
  - `test_stream_block_comment`：块注释跨读块，拼接后的 `\n` 与行模式一致。
  - `test_stream_crlf_eof`：CRLF 与末尾无换行的文件，输出一致。
  - `test_stream_include`：`%include` 嵌套时 `%line` 标记与诊断文件/行号一致。
  - `test_stream_stdin`：stdin 走流模式与行模式一致。
  - `test_config_read_buffer`：配置文件 `read-buffer` 生效、
    `--read-buffer` 覆盖之，`--show-config actual` 打印该键；两份 golden
    同步。
  - `test_read_buffer_invalid`：`-1`、`abc`、`16777217` 报 `CL003`，
    退出码 2，不产对象。
- 绿阶段：上述用例全过；既有 `unit_tests.py` 全量不减；Debug/Release
  CTest 全绿；语法矩阵 117（0 diff）、宏矩阵 186、语料 71/71 不漂移。
- 基准（手动，不进 CTest）：`tools/bench/preproc_read.py` 对固定语料
  （91 文件 / 36,881 行）+ 合成长行文件，两种模式各 7 轮取中位
  wall time；结果写入 `docs/comparison/preproc-read-buffer-2026-11.md`，
  说明内存上界差异，不把机器相关的绝对值当契约。

## 验收

- [x] ADR-0096 已转 Accepted，本卡已转 Confirmed（用户在选项卡片中选定环形缓冲方案）
- [x] 红阶段：新用例在旧二进制上 9/9 失败（`git stash` 掉 src/include 重建）
- [x] 绿阶段：双模式逐字节恒等；新用例全过；既有 golden 零变化
- [x] 完整验证：Debug/Release CTest 各 280/280、`unit_tests.py` 312/312、
      三判据与七道门禁全绿
- [x] 基准报告已生成并写入结论（真实语料 ±1%，默认仍为 N=0）
- [x] 受控文档已升版（ADR 索引、手册、路线图、状态、日志）
- [ ] 提交信息含 type 前缀与编号锚点（待用户授权）

## 需要同步的文档

- `docs/adr/README.md`：登记 ADR-0096 并升版。
- `docs/guide-user-manual.md`：CLI 选项表（≈:184）、配置表（≈:887）
  加 `read-buffer`，写明 0 默认与 NUL 口径。
- `docs/plan/roadmap.md`：持续项登记本次引入的双路径维护成本。
- `docs/development-status.md` / `docs/development-log.md`：指标与编年。

## 实际改动 / 偏离项（完成后填写）

- 代码：`include/tatum/tatum.h`（`TATUM_DEFAULT_READ_BUFFER=0`、
  `TATUM_MAX_READ_BUFFER=16 MiB`、`TatumOptions.read_buffer`）；
  `src/config.{c,h}`（新键、允许 0、去重、`config_print`）；
  `src/cli.c`（`--read-buffer`、帮助、`CL003` 校验、配置覆盖）；
  `src/preproc.{c,h}`（`Src` 环形状态、双段填充/扫描、满时翻倍与线性化、
  两条读入路径分派、`PP.read_buffer` 接线）。
- 测试：`tests/unit_tests.py` 新增 `TestReadBuffer` 9 例并注册；
  `tests/unit/test_config.c` 增 7 项；两份 `show_config*.json` 补键。
- 基准与报告：`tools/bench/preproc_read.py`（新）、
  `docs/comparison/preproc-read-buffer-2026-11.md`（新）。
- 验证：红阶段 9/9 全红；绿阶段全过；CTest Debug/Release 各 280/280；
  `unit_tests.py` 303 → **312**；七道门禁全绿（151 份 / 2916 引用 /
  96 ADR；490 码 / **794** 调用点）。
- 偏离项：**NUL 字节两模式行为不同**（按行路径经 `strlen` 截断、
  环形路径按字节处理），按 ADR-0096 D5 登记为不承诺兼容；
  环形缓冲容量随最长行翻倍，`%include` 递归时各源各持一份。
- 未提交：等待用户授权。
