---
card_id: TC-105
title: 传统前端一条命令走完宏替换与汇编，-E 单出展开结果
level: L2
status: Completed
owner: funnyddq
created: 2026-11-22
related_adr: [ADR-0071, ADR-0070, ADR-0063, ADR-0064, ADR-0039]
related_task: [TC-104, TC-103]
related_inv: [INV-01, INV-07]
---

# TC-105 传统前端一条命令走完宏替换与汇编，`-E` 单出展开结果

## 目标

补齐「宏替换」与「汇编清单」之间缺的那一步：

- `tatum --assemble -o a.bin -l a.lst a.tasm` **一条命令**完成
  preproc → lang，产物是二进制，清单是**汇编清单**（行号回指 `.tasm`、
  宏展开链、段内地址、机器码字节）。
- `tatum -E a.tasm` 显式只做宏替换，输出展开文本（等价今天的默认行为）。
- 默认前端 `preproc` 与 `lang` 的行为、270 条既有用例、lang 清单字节
  **一律不变**。

## 依据

- ADR-0071 D1–D8（本卡的实施依据，含校验矩阵与表头去重）。
- 实测现状（2026-11-22，`build/bin/Debug/tatum.exe`）：
  - `tatum -o m1.pp m1.tasm` → `    db 3`（宏已展开，纯文本）。
  - `tatum --frontend=lang -f bin -l m1.lst m1.tasm` → rc=1，
    `AS165 expected label, directive or instruction, got '%'`（lang 不预处理）。
  - 两步式拼起来才有汇编清单：
    ```
        9  0000  AA                       db 0xAA  ; <- @1 <- %fill
       10  0003  B8 34 12                 mov ax, 0x1234
    ```
    且**必须**在第一步手动加 `--line-markers`，否则行号是 `.pp` 的、宏链没有。

## 设计方案

### 1. 改动点与文件

- `include/tatum/tatum.h`：新增 `#define TATUM_FRONTEND_ASM 2`，注释写明
  「预处理 + 汇编，一条命令两段」。
- `src/cli.c`：
  - `OPTIONS[]` 加 `{"assemble", 'a', false}`，另加 `{"preprocess", 'E', false}`；
    `--frontend` 接受 `asm`。
  - 归一化：`--assemble` → `frontend = ASM`；与显式 `--frontend=preproc|lang`
    同时给 → `CL006`。
  - `-E` → `frontend = PREPROC` 且记 `preprocess_only`；与 `--assemble` /
    `--frontend=asm|lang` → `CL006`。
  - 校验矩阵按 ADR-0071 D7 把 `frontend != LANG` 改成 `frontend == PREPROC`：
    `-f` 非 bin、`--emit-asm`、`--dump-tokens`、`--number-overflow`、
    `--branch-relax`；`-M` × `asm` 新增 `CL006`；`--disasm` 的排除列表加
    `--assemble`。
  - `--help` 文案：`--frontend <preproc|lang|asm>`、`-E`、`-a/--assemble`、
    `-l` 的两类清单（已有一句，补 `asm` 落哪一类）。
- `src/preproc.c`：
  - `run_stream()` 拆出 `run_stream_into(FILE *in, const char *input_name,
    const char *output, FILE *sink, const TatumOptions *opt)`：`sink` 非 NULL
    时直接写它，跳过 temp/commit 与 `-M` 分支；对外 `run_stream()` 传
    `sink = NULL`，行为零变化。
  - 新增 `run_pipeline()`：`tmpfile()` → 复制 opt（`frontend = PREPROC`、
    `emit_line_markers = 1`、`list_file = NULL`、`emit_dependencies = 0`、
    `emit_asm = 0`、`dump_tokens = 0`）→ `run_stream_into(... sink = mid)` →
    失败直接返回（不级联）→ `fflush` + `rewind` → 复制 opt
    （`frontend = LANG`）→ `lang_run_stream(mid, input_name, output, ...)` →
    `fclose(mid)`。
  - `tatum_run_file()` / `tatum_run_stream()` 的二分派改成三分派。
  - `bind_diag()`：`frontend != PREPROC` 时设 `max_errors`（`asm` 也走这条，
    对应 ADR-0071 D7 的已知副作用）。
- `src/lang_asm.c`：`render_listing()` 里源文件只有一个且 `strcmp(src0,
  a->file) == 0` 时省略 `(source ...)`（ADR-0071 D8）。

### 2. 取向

- **流水线不做自己的渲染或编码决策**：它只负责把两段接起来。凡是
  「清单长什么样」「产物怎么编码」都由 `lang` 阶段既有代码决定。
- **强制行标记只作用于中间流**：不进 `-o`、不落盘，因此不改变任何
  用户可见契约（D4）。
- **失败不级联**：预处理 `rc != 0` 立即返回，产物与清单都不写（与
  ADR-0070 D5 的「不留半个清单」同一条线）。
- **默认值不动**：`preproc` 仍是默认前端（D2）。

### 3. 兼容性与影响面

- 既有 271 条用例全部按默认前端或显式 `--frontend=lang` 运行，**零改动**；
  `golden_lang_listing` 表头在 `lang` 下不变（输入名是 `.pp`，与源文件不同）。
- `--help` 字符串变 → `golden_cli_help` 期望需同步（预期改动）。
- 诊断码不新增码（复用 `CL006` / `CL007` / `CL010` / `IO007`），
  覆盖率口径不变。

### 4. 被否决的方案

见 ADR-0071 §3：默认前端翻转、`-l` 隐式串联、只留枚举值或只留开关、
中间 `.pp` 落盘、`-E` 输出带 `%line`。

### 5. 验证方式

| 用例 | 期望 | 期望值来源 |
| --- | --- | --- |
| `golden_asm_pipeline_listing` | 清单文本与两步式逐行一致（除表头名） | 手工两步式产物 |
| `golden_asm_pipeline_bin` | `.bin` 与两步式逐字节一致 | 同上 |
| `golden_asm_pipeline_elf64` | 与 `--frontend=lang -f elf64` 逐字节一致 | 同上 |
| `-E` 文本 | 与默认前端 stdout 逐字节一致 | 现状 |
| 负向：`-E --assemble` / `--assemble -M` / `--assemble --frontend=lang` | `CL006`，rc=2 | ADR-0071 D7 |
| 负向：预处理失败 | rc=1，无 `-o`、无 `-l` 产物 | ADR-0039 D2 / ADR-0070 D5 |
| 判据自检 | 把 `emit_line_markers = 1` 改回 0 → 清单行号变 `.pp`、宏链消失，`golden_asm_pipeline_listing` 必须红 | D4 |

## 测试计划

- `tests/golden/cases/asm_pipeline.tasm`（`%define` + `%macro` + `%rep` +
  `%include` + 标签 + 分支）+ `expected/asm_pipeline.lst`。
- `tests/golden/CMakeLists.txt`：三条新用例（清单、bin、elf64），走
  `run_pipeline` 风格的自定义命令（`--assemble` 单次调用，不是两段）。
- `tests/unit_tests.py`：新增 `TestAssemble`——`-E` 等价性、三条 `CL006`
  负向、预处理失败无产物。
- `tests/test-cases.cmake` + `docs/test-cases.md`：同步重生成。

## 验收标准

- Debug / Release ctest 全绿，用例数 271 → ≥274。
- `tatum --assemble -o a.bin -l a.lst a.tasm` rc=0，清单含地址、字节、
  源行号与宏链，且与两步式（手动 `--line-markers`）逐字节一致。
- `tatum -E a.tasm` 与 `tatum a.tasm` 输出逐字节相同。
- 既有 271 条全过；`golden_lang_listing` 字节不变。
- 五道门禁全绿；`--help`、`keywords` §7、`syntax` §9.5.1 与实现一致。

## 实际改动

- `include/tatum/tatum.h`：`TATUM_FRONTEND_ASM 2`。
- `src/cli.c`：`-a/--assemble`、`-E/--preprocess`、`--frontend` 接受 `asm`；
  归一化（`--assemble` → `frontend = ASM`，与显式 `preproc`/`lang` 冲突报
  `CL006`；`-E` 与任何会汇编的前端冲突）；校验矩阵把
  `frontend != LANG` 改成 `frontend == PREPROC`；`-M` × `asm` 新增
  `CL007`；`--disasm` 排除列表加 `--assemble`/`-E`；帮助文案同步。
- `src/preproc.c`：`run_stream()` 拆成 `run_stream_into(..., FILE *sink, ...)`
  （`sink` 非 NULL 时直接写、跳过 temp/commit 与 `-M`）+ 薄包装；
  新增 `run_pipeline()`（`tmpfile()` → 强制行标记的 preproc → `rewind` →
  `lang_run_stream`，失败不级联）；两处入口改三分派；`bind_diag()` 的
  「只给 lang 设错误上限」判据改成 `!= PREPROC`。
- `src/lang_asm.c`：`render_listing()` 表头在「源文件 == 输入名」时整段省略
  `(source ...)`。
- 测试：`tests/golden/cases/asm_pipeline.tasm` +
  `expected/asm_pipeline.lst` / `expected/asm_pipeline.hex`；
  `golden_asm_pipeline`、`golden_asm_pipeline_bin` 两条；
  `tests/unit_tests.py` 新增 `TestAssemble` 七条。ctest 271 → **273**，
  python 202 → **209**。
- 文档：ADR-0071（D1–D8）、`keywords` §7、`syntax` §9.5 / §9.5.1、
  `design-object-files` §6、FR-100、追踪表、ADR 索引。

验证：Debug / Release 均 **273/273**（38.01 s / 38.99 s）；`TestAssemble`
7/7；`golden_lang_listing` 字节零变化；一条命令与两步式的 `.bin` 与
`-f elf64` 对象**逐字节相同**，清单除表头一行外逐行相同；五道门禁全绿
（124 docs / 71 ADR / 2314 refs / 273 用例）；诊断码 443 / 覆盖率
**655/655**（新增 6 个调用点）。

## 偏离项

- **`-a` 短选项**：方案里只写了 `--assemble`。实际给了短选项，理由是它有
  唯一自然映射且与 `-E` 对称；`--frontend=asm` 仍保留为等价写法。
- **`-E` 与 `-l` 允许组合**：方案里没写死。实现上允许（产出预处理清单），
  因为「只到宏替换 + 要看展开清单」是自洽的组合，禁掉反而要多一条规则。
- **`--emit-asm` / `--dump-tokens` 的 `asm` 支持**：方案只说「同样有效」，
  实际要求把校验从 `!= LANG` 改成 `== PREPROC`，同时把三条诊断文案扩成
  `... requires --frontend=lang or --assemble`（保留原前缀，既有 golden
  的正则不用改）。
- **`test_assemble_conflicts_with_dependencies` 要带 `-o`**：`-M` + stdin
  会先撞 `CL008`（依赖输出需要输出文件），与 `asm` 的 `CL007` 抢顺序。
  用例改成文件输入 + `-o`，断言才落到 `CL007` 上。
- **`test_assemble_elf64_matches_two_step` 用 64 位源**：`bits 16` 与
  `-f elf64` 天然冲突（`AS090`），用例另写了一份 `bits 64` 的源。

