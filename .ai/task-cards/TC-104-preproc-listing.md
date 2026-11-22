---
card_id: TC-104
title: 传统前端支持 -l，输出预处理清单
level: L2
status: Completed
owner: funnyddq
created: 2026-11-22
related_adr: [ADR-0070, ADR-0064, ADR-0060]
related_task: [TC-091, TC-096]
related_inv: [INV-01, INV-07]
---

# TC-104 传统前端支持 `-l`，输出预处理清单

## 目标

`-l` 不再要求 `--frontend=lang`。传统前端（preproc）给出**预处理清单**：
行号 + 展开后语句 + （有展开时）宏展开链。不含段内地址与机器码字节。
lang 侧的汇编清单**一个字节都不许变**。

## 依据

- ADR-0070 D1–D7（本卡的实施依据，含格式与列定义）。
- 实测现状（2026-11-22，`build/bin/Debug/tatum.exe`）：
  - `tatum -l out.lst a.tasm` → `error[CL007]: --list requires
    --frontend=lang`，rc=2，并整篇打印 usage。
  - `tatum --frontend=lang -l out.lst l4.tasm` →
    ```
    ; tatum listing for .../l4.tasm
    ; format bin
        1  0000                           bits 16
    ; section .text
        3  0000  B8 01 00                 mov ax, 1
    ```
  - `tatum --line-markers l3.tasm` 已含闭包所需信息：
    `%line 5 "l3.tasm" "m"` / `    db 3` / `%line 6 "l3.tasm"` / `    db 1`。
- `docs/keywords.md` §7 现文把 `-l` 钉成 lang-only，需同步改写。

## 设计方案

### 1. 改动点与文件

- `src/preproc.c` / `src/preproc.h`：`PP` 加 `SBuf *listing`（非 NULL 即
  开清单）与 `src_line` / `src_file` / `src_chain`；`mark_output_line()`
  拆成「更新来源」+「按需发 `%line`」两步；新增 `listing_begin/line/end`；
  `run_stream()` 里在成功后把清单交给 `outfile_write_text()`（`"-"` 走
  stdout），与 `lang_run_stream()` 的写法同构。
- `src/cli.c`：删 `--list requires --frontend=lang` 那条 `CL007`
  调用点；新增 `-l` 与 `-M` 的 `CL006` 互斥；改 `--help` 里 `-l` 的描述。
  `opt.list_file` 已经在线路上（`cli.c:964`），preproc 侧直接读。
- `docs/keywords.md` §7、`docs/syntax-v0.1.md` §9.5.2（新增）、
  `docs/03-requirements.md`（FR-99）、`docs/07-traceability.md`、
  `docs/adr/README.md`（索引 0070 行）。

### 2. 取向

- **来源与 marker 解耦**（ADR-0070 D3）：`src_*` 每条语句无条件更新，
  不去重；`mark_output_line()` 改为读 `src_*` 再决定去重与发射，去重键
  与语义保持 ADR-0064 D3 不动。
- **清单渲染独立成函数**，不塞进 `pp_render` 家族：主体 `%5d  %s`，
  链尾注仅在 `src_chain` 非空时追加。语句文本必须是**已经按
  `--whitespace` / `--empty-ws` 渲染完的结果**，清单不二次规范化
  （ADR-0070 D6）。
- **清单流与输出流分开**：`pp->out` 是 `.pp` 产物（边展开边写），
  `pp->listing` 是 `SBuf`（纯追加），两者互不影响；`-l` 与 `-o` 同路径由
  既有 `CL010` 拦住。
- 失败不写清单（D5）：清单在内存里攒到 `pp_process_stream()` 返回，
  成功才落盘——不需要 `remove(temp_path)` 之类的补偿路径。

### 3. 兼容性与影响面

- **lang 清单零改动**是硬判据：`golden_lang_listing`、`unit_python` 里
  `test_pass_*list*` 必须字节不变。
- `CL007` 少一处调用点，诊断码集合不变（CL007 仍用于 `--dump-tokens`
  与 `--format`），覆盖率仍需 100%。
- `--help` 文本变 → `golden_cli_help` 的期望需同步（属预期改动）。
- 新增 `CL006` 一处互斥 → `golden_cli_*` 需要一条负向用例。

### 4. 被否决的方案

- **`-l` 隐式切 lang**：预处理源码不一定是合法汇编，`-o` 产物语义也会塌方。
- **新增 `--list-expanded`**：用户要的是 `-l` 本身可用，不是多一个开关。
- **两前端同格式、无地址时留空列**：暗示「本该有地址」，误导性强于不写。
- **直接复用 `--line-markers` 产物**：`%line` 去重后无法表达一对多展开。

### 5. 验证方式

| 用例 | 期望 | 期望值来源 |
| --- | --- | --- |
| `golden_pp_list` | 清单文本逐行一致 | ADR-0070 D2 的格式 |
| `golden_pp_list_macro` | 有链才写尾注；`%rep` 同一行两轮是两行 | 手工推导 + `--line-markers` 对照 |
| `golden_lang_listing` | **字节不变** | 现状入库 |
| `golden_cli_list_deps` | `-l` + `-M` → `CL006`，rc=2 | ADR-0070 D4 |
| 单测 | rc=1 时不产出清单；`-l -` 无 `-o` 报 `CL010` | ADR-0070 D4/D5 |

## 测试计划

- `tests/golden/cases/pp_list.tasm` + `expected/pp_list.lst`：
  `bits 16` / 标签 / 普通语句各一条，无宏（钉住「无链不写尾注」）。
- `tests/golden/cases/pp_list_macro.tasm` + `expected/pp_list_macro.lst`：
  `%define` 单行展开 + `%macro` 多行 + `%rep 2`，钉住链尾注与去重差异。
- `tests/golden/CMakeLists.txt`：两条新用例走 `run_case` 风格的文本比对。
- `tests/test-cases.cmake` + `docs/test-cases.md`：同步重生成（269 → 271）。
- 判据自检：`src_*` 改回「marker 开着才更新」→ `golden_pp_list` 必须红。

## 验收标准

- Debug / Release ctest 全绿，用例数 269 → ≥271。
- `tatum -l out.lst a.tasm`（默认前端）rc=0 且清单内容符合 ADR-0070 D2。
- `tatum -l out.lst -M a.tasm` → `CL006`，rc=2。
- lang 清单回归零差异（`golden_lang_listing` 与 `unit_python` 全过）。
- 五道门禁全绿；`--help` 与 `docs/keywords.md` §7、
  `docs/syntax-v0.1.md` §9.5.2 与实现一致。

## 实际改动

- `src/cli.c`：删 `--list requires --frontend=lang` 的 `CL007`；新增
  `-l` × `-M` 的 `CL006`；`--help` 的 `-l` 描述改成两类清单各一句。
- `src/preproc.h` / `src/preproc.c`：`PP` 加 `SBuf *listing`、
  `src_line` / `src_file` / `src_chain`、`list_cur_file`；
  `mark_output_line()` 拆成 `set_output_src()`（无条件、不去重）+
  marker 发射（读 `src_*`、去重键不变）；新增 `listing_line()` 与
  `pp_write_line()`，三处 `fputs + fputc('\n')` 收敛到后者；
  `run_stream()` 里清单攒 `SBuf`、成功后 `outfile_write_text`。
- 测试：删 `golden_lang_list_preproc`（它断言的正是被删掉的行为），新增
  `golden_pp_list` / `golden_pp_list_macro` / `golden_pp_list_deps`；
  `tests/unit_tests.py` 新增 `TestListing` 三条。ctest 269 → **271**，
  python 199 → **202**。
- 文档：ADR-0070（D1–D7）、`keywords.md` §7、`syntax-v0.1.md` §9.5.2
  与 §9.5.1 的指路句、FR-99、追踪表、ADR 索引。

验证：Debug 35.8 s / Release 36.8 s 均 **271/271**；`golden_lang_listing`
改前改后 `diff` 无输出；`--line-markers` 在单宏与 `%rep 2` 上逐字节一致；
五道门禁全绿（123 docs / 70 ADR / 2292 refs）。

## 偏离项

- **新增了方案里没有的 `; file <path>` 标记**：写清单时才发现 `%include`
  之后行号从 1 重新开始，只有行号列分不清文件。已补进 ADR-0070 D2 与
  `syntax` §9.5.2，并让 `golden_pp_list_macro` 覆盖切换点。
- **删掉了一条既有用例** `golden_lang_list_preproc`：它断言
  `--list requires --frontend=lang`，而这正是本卡要删的行为。没有「改成
  断言别的东西」——那条用例的存在理由已经消失，留着会误导。
- 方案里的「单测（`test_preproc` 或等价）」落到 `tests/unit_tests.py` 的
  `TestListing`：C 侧没有 `test_preproc`，而这三条都是「跑可执行文件 + 看
  文件系统副作用」，用黑盒测更直接。
- `-l` 与 `-o` 同路径的 `CL010` 没有新增用例：它与 `-l -` 的冲突检查在
  `cli.c` 同一段代码里，lang 侧已有两条覆盖，重复建设无收益。
