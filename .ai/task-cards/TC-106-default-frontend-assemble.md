---
card_id: TC-106
title: 默认前端改为汇编流水线，无 -o 时按输入名派生
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-22
related_adr: [ADR-0072, ADR-0071, ADR-0070, ADR-0006, ADR-0039]
related_task: [TC-105, TC-104]
related_inv: [INV-01, INV-07]
---

# TC-106 默认前端改为汇编流水线，无 `-o` 时按输入名派生

## 目标

把默认前端从 `preproc` 翻到 `asm`，让 `tatum a.tasm` 直接出产物：

- `tatum a.tasm` → 当前目录下 `a.bin`（`-f elf64` → `a.o`，`-f win64` → `a.obj`）。
- `tatum -E a.tasm` → 展开文本（原默认行为，现在必须点名）。
- `-M` 在未指定前端时回落 `preproc`，依赖生成这条路不被堵死。
- 标准输入无法派生名字 → 新码 `CL021`，rc=2。

## 依据

- ADR-0072 D1–D7（默认值、派生规则、三类例外、`-M`、`-l`、迁移、测试口径）。
- 实测（2026-11-22T20:45+08:00）：`tatum a.tasm` 在 HEAD 与 TC-103 之前的
  二进制（`build-clang`，02:15）上输出**逐字节相同**，说明本轮改动前**没有
  回归**；分歧只在默认值，这正是本卡要改的那一项。

## 设计方案

### 1. 改动点与文件

- `src/cli.c`
  - `int frontend = TATUM_FRONTEND_ASM;`（原 `PREPROC`）。
  - `-M` 归一化：`if (dependencies && !frontend_given && !assemble)
    frontend = TATUM_FRONTEND_PREPROC;`——放在「`-M` × `asm` 互斥」判定之前。
  - 产物名派生（放在前端校验之后、`-l` 路径冲突判定之前，让下游只看见
    最终 `output`）：
    ```c
    if (!output && !disasm && frontend != TATUM_FRONTEND_PREPROC &&
        !emit_asm && !dump_tokens && !show_config) {
        output = derive_output_name(input, format);   /* malloc */
        if (!output) -> CL021
    }
    ```
  - `static const char *format_suffix(int format)`：`bin`→`.bin`、
    `elf32/elf64/macho32/macho64`→`.o`、`win32/win64`→`.obj`，未知回落 `.bin`。
  - `static char *derive_output_name(const char *input, int format)`：取
    basename（`/` 与 `\\` 都切）、去掉最后一个扩展名（点在首位时保留）、
    拼后缀。返回堆内存，`done:` 处 `free`。
  - `--help`：`-o` 补「默认按输入名派生」；`--frontend` 默认值改 `asm`；
    `-E` 说明「唯一能只出展开文本的入口」。
- `src/diag_codes.def`：追加 `CL021`（error）：「汇编时无法从标准输入派生
  输出文件名，需要显式 -o」。
- `tests/golden/run_case.cmake`：ARGS 未点名前端/模式时注入
  `--frontend=preproc`（正则排除 `--frontend`、`-a`、`--assemble`、`-E`、
  `--preprocess`、`--emit-asm`、`--dump-tokens`、`--disasm`）。
- `tests/unit_tests.py`：`run_tatum()` 同样注入 `-E`（同一套排除规则）。
- `docs/*`：见「文档」。

### 2. 取向

- **派生名只由「输入名 + 格式」决定**：不掺时间戳、不递增，保证同一输入
  同一命令得到同一路径（可写进 Makefile）。
- **不做备份/不覆盖输入**：派生名与输入同名时走既有 `CL010`，不偷偷改名。
- **派生只在「真的要产物」时发生**：`-E`、`--emit-asm`、`--dump-tokens`、
  `--disasm`、`--show-config` 一律跳过，避免出现 `a.bin` 里装着文本。
- **测试靠注入而非改用例内容**：两处 harness 各注入一次，95 条 golden 与
  全部预处理单测的断言文本零改动。

### 3. 兼容性与影响面

| 旧命令 | 新行为 | 迁移 |
| --- | --- | --- |
| `tatum a.tasm` | 生成 `a.bin` | `tatum -E a.tasm` |
| `tatum a.tasm -o a.pp` | `a.pp` 是二进制 | `tatum -E a.tasm -o a.pp` |
| `tatum a.tasm -l a.lst` | 汇编清单 | `tatum -E a.tasm -l a.lst` |
| `tatum -M a.tasm` | 不变（隐含 preproc） | 无需改 |
| `tatum -a a.tasm` | 不变 | 无需改（`-a` 成为冗余写法） |

- `--help` 字符串变 → `golden_cli_help` 期望同步。
- 诊断码 443 → **444**，覆盖率口径随之重算。
- `tatum-dbg` 不走 CLI 前端选择，不受影响。

### 4. 被否决的方案

见 ADR-0072 §3：默认 `asm` 但仍写 stdout、保留默认再加开关、按输入目录
派生、后缀不区分格式。

### 5. 验证方式

| 用例 | 期望 | 来源 |
| --- | --- | --- |
| `tatum a.tasm` | 生成 `a.bin`，与 `-a -o a.bin` 逐字节相同 | ADR-0072 D2 |
| `tatum -f elf64 a.tasm` | 生成 `a.o`，与两步式逐字节相同 | 同上 |
| `tatum -E a.tasm` | 文本进 stdout，无文件生成 | D3 |
| `tatum -M a.tasm` | 依赖规则，无产物 | D4 |
| `tatum a.tasm -l a.lst` | 汇编清单（有地址与字节） | D5 |
| `echo nop \| tatum -` | `CL021`，rc=2 | D3 |
| `echo nop \| tatum - -o -` | rc=0，stdout 是二进制 | D3 |
| `tatum --emit-asm a.tasm` | IR 进 stdout，无 `a.bin` | D3 |
| 判据自检 | 把派生条件里的 `!emit_asm` 去掉 → `--emit-asm` 会写出 `a.bin`，新增用例必须红 | D3 |

## 测试计划

- `tests/unit_tests.py`：新增 `TestDefaultFrontend`（派生名与字节、`-E` 文本、
  `-M` 依赖、`CL021`、`-o -`、`--emit-asm` 不派生、默认 `-l` 是汇编清单）。
- 既有：`TestListing` 的预处理用例改显式 `--frontend=preproc`；
  `TestAssemble.test_preprocess_flag_matches_default` 改成「默认出产物」。
- `tests/golden/run_case.cmake` 注入；`golden_cli_help` 期望按新 `--help` 重生成。
- `tests/test-cases.cmake` + `docs/test-cases.md` 重生成。

## 验收标准

- Debug / Release ctest 全绿，用例数 273 → ≥278。
- `unit_tests.py` 全绿（209 → ≥214）。
- `tatum a.tasm` 产物与 `tatum -a -o a.bin a.tasm` 逐字节相同；`-E` 输出与
  改动前的默认输出逐字节相同。
- 五道门禁全绿；诊断码 444 / 覆盖率 656/656（或按实际调用点重算）。
- `--help`、`keywords` §7、`syntax` §9.5、用户手册与实现一致。

## 实际改动

- `src/cli.c`：默认 `frontend = TATUM_FRONTEND_ASM`；新增
  `format_suffix()` / `derive_output_name()`（派生产物名）与 `output_stdout`
  （`-o -` 与「没给 -o」分开）；`-E` 先自选 `preproc` 再判冲突；`-M` 未点名
  前端时回落 `preproc`；派生块放在所有 `-o`/`-l` 冲突判定之前；`done:` 释放
  派生名；帮助文案（抬头、`-o`、`--frontend`、`-a`、`-E`、`-M`、`--emit-asm`
  与末尾派生说明）。
- `src/diag_codes.def`：新增 `CL021`（error，标准输入无法派生产物名）；
  `docs/diagnostics.md` 重生成（444 码 / 657 调用点，覆盖率 657/657）。
- `include/tatum/tatum.h`：只改注释——`0` 是结构体零值，CLI 默认是 `ASM`。
- `tests/golden/run_case.cmake` / `run_fail.cmake`：ARGS 未点名前端/模式时注入
  `--frontend=preproc`（正则排除 `--frontend`/`-a`/`--assemble`/`-E`/
  `--preprocess`/`--emit-asm`/`--dump-tokens`/`--disasm`）。
- `tests/unit_tests.py`：`MODE_ARGS` + `_explicit_mode()` + `_with_preproc_default()`；
  `run_tatum()` 与 golden 生成器统一注入；`TestListing` 两条、`TestAssemble`
  两条两步式对照、`--emit-asm`/`--dump-tokens` 负向用例改成显式前端；
  新增 `TestDefaultFrontend` 八条。
- 新 golden：`cases/default_derive.tasm`、`expected/default_derive.hex`、
  `run_default.cmake`（绝对路径输入 + 独立 cwd，断言产物落在 cwd 且字节为
  `03 eb fd`）、CTest `golden_cli_default_derives_bin`。
- 文档：ADR-0072（新增）、ADR-0071 D2 加注并升 0.2、`adr/README`（0.81，
  0071 状态注明 D2 被取代 + 0072 行）、`keywords` §7、`syntax` §9.5 / §9.5.2 /
  开头说明、`05-high-level-design`（公共 API 与 CLI 段）、`03-requirements`
  FR-101、`07-traceability`、`guide-user-manual` 1.1、`development-status`
  第 67 条、`development-log` 新章、`test-cases.cmake` 五条说明。

验证：Debug / Release 均 **274/274**（37.75 s / 36.14 s）；`unit_tests.py`
**217/217**（Debug 与 Release 各跑一遍）；五道门禁全绿（125 docs / 72 ADR /
2356 refs）。判据自检：去掉派生条件里的 `!emit_asm` → `test_emit_asm_does_not_derive`
红；去掉 `output_stdout` 判据 → `test_stdin_with_dash_output_writes_stdout` 红；
`syntax` §9.5.2 的「进入方式」与 `keywords` §7 已同步。

## 偏离项

- **ctest 274 而不是 ≥278**：默认行为的断言主体放进 `unit_tests.py`，而它在
  CTest 里是**一个**聚合用例（`unit_python`），条数不体现在 ctest 计数上。
  只补了一条端到端 golden（派生名 + 字节 + 落 cwd），其余由
  `TestDefaultFrontend` 八条逐项钉住。
- **`-M` 隐含 `preproc`**：方案里没写。不写就把「依赖生成」这条既有用法
  改坏了（`-M` 与 `asm` 互斥），所以未点名前端时回落。
- **`golden_lang_list_stdout` 改断言对象**：原判据「`-o` 缺省时 `-l -` 冲突」
  在派生下已不成立，改成显式 `-o -` + `-l -` 才冲突。这是语义变了，不是
  为了变绿。
- **`golden_fail_fatal` / `golden_cli_output_unwritable` 靠 harness 注入**：
  这两条钉的是预处理阶段的行为（部分输出、写盘失败），注入 `--frontend=preproc`
  后断言一字未改。

