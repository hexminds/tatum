---
card_id: TC-084
title: --show-suppressed 抑制统计（CL020，ADR-0059）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-21
related_adr: [ADR-0059, ADR-0057, ADR-0056]
related_task: [TC-081, TC-083]
related_inv: [INV-06, INV-07]
---

# TC-084 `--show-suppressed` 抑制统计

## 目标

给抑制加一条自查通道：开关打开时，运行末尾在 stderr 报一行

```text
tatum: note[CL020]: suppressed 15 diagnostics: AS014 x3, PP072 x12
```

被抑制的诊断**仍然完全丢弃**（ADR-0057 D4 不变），新增的只是「丢弃了多少、
丢的是哪些码」。

同批复审 ADR-0057 §6 的条件 2（按文件抑制），结论是**维持不做**，理由写进
ADR-0059 D1，本次不产生代码。

## 依据

- `docs/adr/0059-suppress-scope-review-and-show-suppressed.md` D1–D7
- `docs/adr/0057-diagnostic-suppression.md` §3（否决日志）、D4（完全丢弃）、
  §6 条件 2/3（复审触发条件）
- 用户已定：按文件抑制维持不做；形态是末尾一条汇总；来源只 CLI

## 变更级别与理由

L2：新增 1 个 CLI 选项与 1 个码（`CL020`），`Diag` 与 `TatumOptions` 各加
字段，`disasm_run_file` 加一个入参。默认运行行为与 stderr 一字不改，退出码
不变（`CL020` 是 note，不计入 `errors`）。

## 设计方案（编码前必填）

1. **改动点与文件**

   | 文件 | 改什么 |
   | --- | --- |
   | `src/diag.h` / `src/diag.c` | `Diag` 加按码计数槽（32 个 `{code[6], n}` + 溢出数）；`is_suppressed` 命中时同步累加；新增 `void diag_report_suppressed(void)`，内部直接调 `emit()` 绕开抑制判定（D3） |
   | `src/diag_codes.def` | 追加 `CL020`（note） |
   | `src/diag_codes_table.h` / `docs/diagnostics.md` | 重新生成 |
   | `src/cli.c` | 新增 `--show-suppressed`（只有长选项）；传给 `TatumOptions` 与 `disasm_run_file` |
   | `src/preproc.c` | `tatum_run_file` / `tatum_run_stream` 在 `diag_unbind` 之前调 `diag_report_suppressed()`（D5） |
   | `src/disasm_cmd.c` / `.h` | 入口加 `int show_suppressed` 入参；返回前（解绑之前）调汇总 |
   | `src/opts.h`（`TatumOptions`） | 加 `int show_suppressed` |
   | `tests/unit/test_diag.c` | 计数与顺序、溢出、D3 的「`--suppress CL` 下仍输出」 |
   | `tests/golden/CMakeLists.txt` + `cases/` + `expected/` | 两个用例：批处理路径、`--disasm` 路径 |
   | `tests/test-cases.cmake` | 两个新用例的说明 |

2. **取向：计数槽的形状**

   ```c
   #define DIAG_SUPPRESS_SLOTS 32
   typedef struct { char code[6]; int n; } DiagSuppSlot;   /* 码最长 5 字符 */
   ```

   放进 `Diag` 里**按值嵌入**，不动态分配——`Diag` 有栈上实例
   （`preproc.c:bind_diag` 的局部变量）与文件级实例（`dbg.c:g_diag`），
   引入堆分配就得管所有权，收益为零。32 × 12 字节 ≈ 384 字节，可接受。

   累加点在 `report()` 里判 `is_suppressed` 的那一支：先按码查槽（线性，
   ≤32 项），命中就 `n++`，否则追加新槽；槽满只 `overflow++`。
   **`d->suppressed` 的总数照旧累加**（单测与将来统计都用它）。

3. **取向：汇总行的推导与渲染**

   ```
   总数 == 0            → 什么都不输出（连开关打开也不输出）
   总数 > 0             → "suppressed %d diagnostic%s: <按首次命中的码>, ..."
                          单个时用 diagnostic，复数用 diagnostics
   溢出（overflow > 0） → 末尾追加 ", +%d more code%s"
   ```

   `file == NULL, line == 0, col == 0`，因此默认 sink 渲染成
   `tatum: note[CL020]: …`；`tatum-dbg` 的 `dbg_sink` 会走它的工具级分支
   渲染成 `tatum-dbg: note[CL020]: …`（首版不会触发，它没有抑制入口）。

   为什么不是 `diag_note_c("CL020", …)`：那条路要过 `report()` 的抑制判定，
   用户在 `--suppress CL` 下会把自查也关掉（ADR-0059 D3）。

4. **兼容性与影响面**

   - 不开 `--show-suppressed` 时**一个字节都不变**：既有 golden 无需改动。
   - `--disasm` 的 `diasm_run_file` 多一个入参，`cli.c` 是唯一调用方。
   - 退出码不变：`CL020` 是 note，`diag_error_count()` 不受影响。
   - `--show-config actual` **不**因为新增选项而改变（它是 CLI 开关，不是
     配置项，D6）；也不需要回显——回显是 suppress **生效表**的职责。
   - 库调用方：`TatumOptions.show_suppressed` 默认 0，行为与今天一致。

5. **验证方式**

   - **单测**（`test_diag`）：① 用 `test_diag` 的 sink 收集器，喂
     `--suppress PP072` 后报 3 条 `PP072`、2 条 `PP071`，断言汇总为
     `suppressed 5 diagnostics: PP072 x3, PP071 x2`（首次命中顺序）；
     ② 只报 1 条时用 `diagnostic`；③ 灌 33 个不同码，断言总数正确且末尾
     有 `+1 more code`；④ 抑制表含 `CL` 前缀时汇总**仍输出**。
   - **golden**：`golden_cli_show_suppressed`——用现有的
     `fail_cases/suppress_warn.tasm`（产 `PP071`/`PP072`），加
     `--suppress PP072 --show-suppressed`，断言 stderr 含
     `note[CL020]: suppressed N diagnostics: PP072 xN`；
     `golden_disasm_show_suppressed`——`--disasm --suppress DS --show-suppressed`
     断言汇总行为 `1 of 7 bytes` 的 DS005 不再出现、但 `CL020` 出现。
     两个用例都驱动 `run_fail.cmake`（`PASS_REGULAR_EXPRESSION`），
     因为 `run_case.cmake` 丢弃 stderr。
   - **回归**：Debug + Release 完整 ctest；既有 260 项全绿且 golden 期望不变。

6. **文档**：`09-operations.md` §7、`guide-user-manual.md` 选项表与排查节、
   `diagnostics.md`（生成）、`adr/README.md` 登记 ADR-0059 并把 ADR-0057 §6
   条件 2/3 标注为「已复审」、`development-status.md`、`development-log.md`。

## 验收标准

- [x] 不开开关时 stderr 与改动前逐字节相同（既有 golden 不改一个字节）
- [x] 开开关后汇总按**命中的码**分别计数，顺序是首次命中，单数用
      `diagnostic`
- [x] 超过 32 个不同码时总数正确且出现 `+N more codes`
- [x] `--suppress CL` 下汇总**仍然输出**（D3）
- [x] `--disasm` 路径也能出汇总，且 DS005 的抑制语义不变
- [x] `CL020` 进码表、`diagnostics.md` 重新生成；码表 437 → **438**
- [x] 退出码不变；`--show-config actual` 输出不变
- [x] Debug + Release 完整 ctest 全绿（各 **262/262**）；两配置 0 警告
- [x] 受控文档升版；ADR-0059 登记进 `adr/README.md`
- [x] 提交信息含 type 前缀与编号锚点

## 实际改动 / 偏离项（完成后填写）

**落地与设计一致**：`CL020`（note）；`Diag` 加 32 个按值嵌入的
`DiagSuppSlot` + `supp_overflow`；`supp_count()` 在 `report()` 的抑制分支里
累加；`diag_report_suppressed()` 走 `emit()` 绕开抑制判定；
`TatumOptions.show_suppressed`；`--show-suppressed`（只有长选项）；
`preproc.c` 的 `finish_diag()` 与 `disasm_run_file` 各在解绑前出统计。

**偏离 2 处**：

1. **`diag_reset()` 一并复位抑制计数**（计划里没写）。`diag_reset()` 本来只
   清 `errors`/`warnings`/`over_limit`；抑制计数同属「本次运行的计数」，不复位
   会在复用 `Diag` 的路径上留下上一轮的数字。当前调用点（`lang_run_stream`
   开头）每次都是新绑定的 `Diag`，所以这条是防御性的，不改变现有行为。
2. **DS005 汇总在 DS 全被抑制时不发**——这不是新行为，是 TC-082 就有的口径
   （被抑制的类不计数 → `ds_summary` 看不到 db 字节就提前返回），但
   `golden_disasm_show_suppressed` 把它钉成了契约：期望里只有
   `DS001 x1, DS003 x1` 两条，不是三条。

**顺带修的一处**：`src/diag_codes.def` 里 `CL019` 的描述多了半个括号
（`上限 64))`），已改成 `上限 64)`。

**验证结果**：

- `test_diag` 100 → **124** 检查项（新增 4 组：按码分档与顺序、单数形态、
  32 槽溢出、无丢弃时不输出；另把「`--suppress CL` 下汇总仍输出」并进第 2 组）。
- CTest 260 → **262**；Debug 与 Release 全量均通过；两配置 0 警告。
- 码表 437 → **438**、覆盖率 622/622；`--self-test` 8/8。
- 默认运行 stderr 逐字节不变：既有 260 项 golden 无一改动。
- 门禁：`check_docs`（112 docs / 59 ADRs / 1866 id refs）、`doc_version`、
  `gen_test_docs`（262）、`gen_diag_codes --check`、`check_insn_tables`、
  `check_doc_cpu_names` 全绿。

**踩到的坑**：`-DARGS=--suppress=PP072;--show-suppressed` 的分号被 CMake 当
列表分隔符，后半截成了独立参数，选项根本没传给被测程序——而失败信息只显示
「Required regular expression not found」，看不出是参数没传进去。整串加引号
（`"-DARGS=…;…"`）才对，与其它用例的写法一致。

**未解决问题**：按文件抑制按 ADR-0059 D1 维持不做；tatum 变成「一次编多个
输入文件」时重开（ADR-0059 §6 条件 1）。
