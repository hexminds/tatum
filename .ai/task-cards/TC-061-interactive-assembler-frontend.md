---
card_id: TC-061
title: 新增 `tatum-dbg` 交互式汇编前端
level: L2
status: Done
owner: funnyddq
created: 2026-11-20
related_adr: [ADR-0052]
related_task: [interactive-frontend]
related_inv: [INV-06, INV-07]
---

# TC-061 新增 `tatum-dbg` 交互式汇编前端

> 2026-11-20 用户提出「增加一个二进制输出目标程序，类似 DOS DEBUG；进入
> 命令行状态，敲 `A` 进汇编状态，输入汇编语句后显示编出的二进制代码」，
> 并在选项卡片上确认：默认 `bits 16` + `org 0x100`、首版命令集
> `A/D/O/B/W/Q/?`。本卡据此 `Confirmed`。

## 目标

1. 新增可执行目标 `tatum-dbg`：启动进入 REPL，`A` 进汇编模式，逐行回显
   `地址  字节  源码`，空行返回命令态。
2. 逐行提交后**重汇编整个会话**，取新增语句的地址与字节；失败行回滚。
3. 命令集：`A`（汇编）、`D [addr [len]]`（转储）、`O [addr]`（起点）、
   `B [16|32|64]`（位宽）、`W [file]`（写 bin）、`Q`（退出）、`?`（帮助）；
   `U` 给「反汇编器属 P12、未实现」的提示。
4. 为「逐语句字节」在汇编器里加可选收集 `LangAsmSpans`，并给 `lang_run`
   加内存装配入口 `lang_run_image`。

不在范围内：反汇编（P12）、执行/单步/寄存器（无模拟器，`01-charter.md`
Non-goals）、对象格式输出（交互器只按 flat binary 语义）、`cpu`/`section`
的会话内切换。

## 依据

- 需求与默认值：用户选项卡片（2026-11-20）——默认模式 `bits 16` + `org 0x100`；
  命令集 `A/D/O/B/W/Q/?`。
- ADR：**ADR-0052**（Accepted，2026-11-20）。
- 既有能力：`lang_run_stream`（`src/lang_run.c`）的 lex→parse→exec→asm 链、
  `LstRec` 逐语句布局记录（`src/lang_asm.c`）、`lang_obj_write_bin`。
- 实测（开工前，`temp/build-v2/bin/Debug/tatum.exe`）：`bits 16` + `org 0x100`
  下 `mov ax, 0x1234` 清单地址为 `0100`、字节 `B8 34 12`，`jmp` 短形式为
  `EB FE`，可作黑盒测试的期望值来源。

## 变更级别与理由

`change-control.md` §1 的 L2 判据「公共 API/CLI 契约」：新增一个可执行产物与
其命令集、选项名、stdout/stderr 分工、退出码，都属于新的对外契约。

## 设计方案（编码前必填）

1. **改动点**
   - `src/lang_asm.h/.c`：新增 `LangAsmSpan` / `LangAsmSpans` 与
     `LangAsmOptions.spans`（`NULL` = 不收集），`lang_asm_spans_free`。
   - `src/lang_run.h/.c`：新增 `LangRunImage`（字节 + spans）与
     `lang_run_image` / `lang_run_image_free`；只跑 bin 语义的装配链。
   - `src/dbg.c`：REPL 与全部命令；`src/CMakeLists.txt` 新增 `tatum-dbg`。
   - `tests/unit_tests_dbg.py`（新）、`tests/unit/test_lang_asm.c`、
     `tests/CMakeLists.txt`、`tests/test-cases.cmake`。
2. **取向**
   - 会话 = `bool` 前导（`bits N` / `org X`）+ 语句文本（`SBuf`）；每次提交
     重新拼装源码，`lang_run_image` 返回字节与 spans，`spans` 中行号大于
     「上次语句数 + 前导行」的就是本次新增语句。
   - spans 直接复用 `LstRec`（`sec/off/base/b_off/b_len`）——不新增遍历、不
     解析清单文本；`want_list` 在 `spans != NULL` 时同样打开。
   - 诊断：`tatum-dbg` 绑定自己的 `Diag` 接收器，`file` 统一写 `<dbg>`、
     行号减去前导行得到**会话语句序号**。
   - 提示符仅在 `stdin` 是终端时输出（`_isatty` / `isatty`）；
     `compat.h` 增加 `tatum_isatty(FILE *)`。
   - 地址列宽：`bits == 16` 用 4 位，其余 8 位；字节每行 8 个。
   - 数字一律十六进制解析（允许 `0x` 前缀）。
   - 会话源码上限 1 MiB（`DBG_MAX_SRC`），超限拒绝新行。
3. **兼容性与影响面**
   - `tatum` 与其产物**零变化**：`LangAsmOptions` 新增字段默认为 `NULL`，
     现有调用点与 Golden 不动；`lang_run_stream` 逻辑不变（新增函数与其并列）。
   - 新增一个可执行目标 → `09-operations.md` §2/§4 与发布清单同步。
4. **被否决的方案**（详见 ADR-0052 §3）：`tatum` 子命令；真增量汇编；
   解析 `-l` 清单取字节；preproc 前端；首版就做 `U`。
5. **验证方式**
   - C 单测：`test_lang_asm.c` 断言 spans 的 `addr/len/bytes` 与
     `lang_obj_write_bin` 的字节、与清单地址一致；不收集时字节不变。
   - 黑盒：`tests/unit_tests_dbg.py`（CTest `unit_dbg`）逐行比对 stdout，
     断言 stderr 与 rc；用例见「测试计划」。
   - 全量 Debug/Release ctest + 五道门禁。

## 允许改动的文件（白名单）

- `src/dbg.c`（新）、`src/CMakeLists.txt`、`src/compat.h`
- `src/lang_asm.h`、`src/lang_asm.c`、`src/lang_run.h`、`src/lang_run.c`
- `tests/unit_tests_dbg.py`（新）、`tests/CMakeLists.txt`、
  `tests/unit/test_lang_asm.c`、`tests/test-cases.cmake`、
  `docs/test-cases.md`（重新生成）
- `docs/adr/0052-interactive-assembler-frontend.md`（新）、`docs/adr/README.md`
- `docs/reference/tatum-dbg.md`（新）、`docs/00-index.md`
- `docs/09-operations.md`、`docs/testing.md`、`docs/plan/roadmap.md`、
  `docs/development-status.md`、`docs/development-log.md`
- `.ai/task-cards/TC-061-interactive-assembler-frontend.md`（本卡）

## 明确禁止

- 不得改 `tatum` 的选项表、退出码与既有诊断文案（INV-07）；
- 不得改 `lang_asm_assemble` 在**未请求 spans** 时的任何行为或产物字节；
- 不得为通过测试放宽既有 Golden 或删除用例；
- 不得在交互器里引入模拟器/执行能力（`01-charter.md` Non-goals）；
- 通用禁止项见 `AGENTS.md` §8。

## 测试计划（先于实现填写）

`tests/unit/test_lang_asm.c`（新增 2 例）：

- `spans` 打开时三语句的 `addr/len` 与 `lang_obj_write_bin` 字节切片一致，
  `line` 与语句行号一致；`spans` 为 `NULL` 时产物字节与打开时相同。

`tests/unit_tests_dbg.py`（新，CTest `unit_dbg`）：

| 用例 | 期望 |
| --- | --- |
| 启动 banner | `tatum-dbg <ver> (bits 16, org 0x100)` 一行 |
| `a` + `mov ax, 0x1234` + 空行 + `q` | `0100  B8 34 12` + 源码列 |
| `b 64` 后 `a` + `mov rax, 1` + `ret` | 8 位地址列、`48 C7 C0 01 00 00 00`、`C3` |
| 跨行向后引用 `l1: nop` / `jmp l1` | 第二行取最短形式 `EB FD` |
| 同一行前向引用 `jmp l1; l1: ret` | 整行一起松弛：`EB 00` + `C3` |
| 跨行前向引用 `jmp l1` 而 `l1:` 未来 | 报 `undefined symbol`、回滚，后续行照常 |
| 错误行 `mov ax, 0x12345`（bits 16） | stderr 一条 `<dbg>:1:` 错误，会话仍可继续，后续行正常 |
| `d` | 从 `org` 起的十六进制 + ASCII 列 |
| `o 200` + `a` + `nop` | 地址变 `0200` |
| `b 16`/`b 99` | 前者回显当前位宽，后者拒绝并保持原值 |
| `w <tmpfile>` + `q` | 文件字节等于镜像，stdout 报告字节数 |
| `q` / EOF | rc 0 |
| `-h` / `-V` | rc 0，文本含用法/版本 |
| 未知命令 `z` | stderr 提示，rc 仍 0，会话继续 |
| `u` | 提示「反汇编器属 P12、未实现」 |

红阶段：先落这两个测试文件（并注册用例），此时 `tatum-dbg` 目标不存在，
`unit_dbg` 与 `test_lang_asm` 的 spans 断言应失败。

## 验收

- [x] `tatum-dbg` 构建产出，`bin/<Config>/tatum-dbg(.exe)`
- [x] `A` 模式逐行回显 `地址/字节/源码`，空行退出；错误行回滚后可继续
- [x] `D`/`O`/`B`/`W`/`Q`/`?`/`U` 行为与 ADR-0052 §2 D4 一致
- [x] `tatum` 侧产物与既有 Golden **零变化**，全量 ctest 全绿
- [x] 五道文档门禁全绿；`09-operations`、`testing`、`reference/tatum-dbg.md`、
      `roadmap`、`status`、`log`、`test-cases.md` 同步
- [x] ADR-0052 与实现一致，偏离项记在本卡

## 验收结果（2026-11-20）

| 项 | 结果 |
| --- | --- |
| 产物 | `temp/build-v2/bin/Debug/tatum-dbg.exe`（Release 同路径），与 `tatum` 同输出目录与静态链接策略 |
| `A` 模式 | `mov ax, 0x1234` → `0100  B8 34 12   mov ax, 0x1234`；`int 0x21` → `0103  CD 21`；空行返回命令态 |
| 标签 | 跨行向后引用 `l1: nop` / `jmp l1` → `EB FD`；同行 `jmp l1; l1: ret` → `EB 00` + `C3`；跨行前向引用报 `undefined symbol 'l1'` 并回滚 |
| 回滚 | `mov ax, 0x12345`（bits 16）报 `<dbg>:1:9: error: value 74565 out of range for mov`，下一行仍从 `0100` 开始 |
| 其它命令 | `D`/`D addr len`/`O`/`B`/`W`/`Q`/`?`/`U`/未知命令与 `-b`/`--org`/`-h`/`-V`/非法参数 rc 2 全部按契约 |
| 黑盒用例 | `tests/unit_tests_dbg.py` **21/21**（CTest `unit_dbg`） |
| 单测 | `test_lang_asm` **8516** 项（含 spans 的地址/长度/字节与 flat binary 切片一致、不改变产物字节） |
| 全量 | Debug ctest **243/243**、Release ctest **243/243** |
| 门禁 | 五道全绿（99 docs / 52 ADRs / 243 用例） |
| 性能 | 管道输入 50 行 0.018 s、100 行 0.036 s、200 行 0.107 s（200 行时单次提交约 0.5 ms） |

## 偏离项

1. **`--org` 多了短选项 `-o`**：卡里只写 `--org`。加 `-o` 是因为 `tatum-dbg` 的
   选项表独立（ADR-0052 D1），不存在与 `tatum -o`（输出文件）的冲突，且 DOS 用户
   会习惯性地敲单字母。用法文本与 `reference/tatum-dbg.md` 都写了两种写法。
2. **`B` 的位宽按十进制、地址与长度按十六进制**：卡里只写「数字一律十六进制」。
   实测必须分开——`b 16` 若按十六进制会读成 22 并被拒。ADR-0052 §2 D4 已按此更正。
3. **新增两条卡外的会话内约束**：`bits`/`org`/`section` 在汇编模式里被拒并提示改用
   `B`/`O`；提示符只在 stdin/stdout 都是终端时输出。前者是状态一致性（用户手写
   `bits` 会让工具自己的 `bits` 记录与实际编码不一致），后者是测试可行性（管道
   输出必须是纯结果）。两条都写进了 ADR-0052 §2 D6 与手册。
4. **`LangAsmSpan.bytes` 是副本而不是指向 `LangObj`**：卡里未写所有权。实现中发现
   上层当场 `lang_obj_free`，借指针就是悬垂（Debug 堆把释放内存填成 `0xDD`，
   回显出 `DD DD DD`），因此改为复制。ADR-0052 §4 已记这笔。
5. **`-b 16/32/64` 在命令行也走手写十进制比较**（与 `opts.c` 共用解析器，只是取值
   校验自己写）：保持 `tatum` 与 `tatum-dbg` 的 GNU 风格行为一致，没有另写解析器。
