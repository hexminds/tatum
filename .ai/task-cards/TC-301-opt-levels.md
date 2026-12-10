---
card_id: TC-301
title: 实现 NASM -O0/-O1 的三档编码择优
level: L2
status: Done
owner: funnyddq
created: 2026-12-10
confirmed: 2026-12-10
related_adr: [ADR-0213]
related_task: ADR-0091 D2/D5/D6 的登记 gap（ADR-0074 §4.2）
related_inv: [INV-01, INV-02, INV-03, INV-07]
---

# TC-301 实现 NASM `-O0`/`-O1` 的三档编码择优

## 目标

`tatum -O0`、`tatum -O1` 从 `CL022` 拒收改为接受，并按 ADR-0213 §2.1 的
三档字节表选择编码；`-O2`/`-Ox`/不带 `-O` 的产物逐字节不变。改完后：

- `nasm -O0` 与 `tatum --syntax=nasm -O0` 对同一段源码逐字节相同；
- `nasm -O1` 与 `tatum --syntax=nasm -O1` 逐字节相同；
- `tatum -Oz`/`-OX`/`-O-1` 仍报 `CL022` 且退出码 2。

## 依据

- 规范条款：`docs/syntax-v0.1.md` §9.5（CLI 选项）、INV-01/INV-07
- 设计章节：`docs/design-insn-tables.md`（形式选择与优化模型）、
  `docs/comparison/nasm-architecture-analysis.md` §3（档位旗标）
- ADR：ADR-0213（批准后必须为 Accepted）、ADR-0091（被取代的 D2/D5/D6）、
  ADR-0031/0032（`mov r64` 立即数）、ADR-0036（松弛）
- 上游计划项：ADR-0074 §4.2 的 `-O0`/`-O1` gap

## 变更级别与理由

L2：改变语言可见的编码结果与 CLI 接受面（`CL022` 的语义收窄），需要
Accepted ADR。默认档位与既有产物不变，不属 L3。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `include/tatum/tatum.h`：`TatumOptions` 增加 `int opt_level`；新增
     `TATUM_OPT_FULL/NONE/IMM` 三个常量（0/1/2，零值=默认档 2）。
   - `src/cli_internal.h`：`CliArgs` 增加 `int opt_level`（初值 0）。
   - `src/cli_args.c`：解析后写档位；`-O0`/`-O1` 不再报 `CL022`；非法取值
     仍报；文案去掉「只支持 -O2」。
   - `src/cli_run.c`：把 `a->opt_level` 赋给 `TatumOptions.opt_level`。
   - `src/lang_run.c`：映射到 `LangAsmOptions.opt_level`。
   - `src/lang_asm.h` / `src/lang_asm_internal.h`：`LangAsmOptions` 与
     `Asm` 增加 `opt_level`；`asm_init()` 增加参数。
   - `src/lang_asm_output.c`：`asm_init()` 写入 `a->opt_level`。
   - `src/lang_asm.c`：档 1 关闭松弛（复用 `branch_relax == 1` 路径）；
     档 0 保持松弛；把档位传给两处 `asm_init()`/`relax_step()`。
   - `src/lang_asm_encode.c`：`emit_branch_form()` 在档 0 对普通 `jmp`
     强制近形且不登记松弛记录；`insn_imm_selectable()` 在档 0 挡
     `IMM_IBS`（显式 `byte`/`strict` 除外），在档 < 2 挡 `f->opt2`。
   - `tools/insns.dat`：两行 `mov gpr64,imm`（`B8/o+idz`、`C7/0+iz`）
     加 `O2` 旗标；内存目的行不加。
   - `tools/gen_insn_tables.py`：解析 `O2`，写 `InsnForm.opt2`，更新生成
     结构体与初始化器。
   - `src/lang_insn_tables.h`：重新生成，不手改。
   - `tests/unit_tests.py`：改写 `-O0`/`-O1` 的拒收断言为接受与字节断言；
     新增三档矩阵（立即数、`mov r64`、`jmp`、`jcc`、显式宽度/限定符）；
     保留 `-Oz`/`-OX`/`-O-1` 拒收；验证「最后生效」。
   - `tests/unit/test_lang_asm.c`：`LangAsmOptions.opt_level` 的档位断言
     （不依赖 CLI）。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：用例允许可选档位后缀，
     nasm 与 tatum 同时加 `-O0`/`-O1`；新增约 28 条 `same` 用例。
   - 文档：ADR-0213（新）、ADR-0091（勘误注记）、ADR-0074 §4.2、
     `docs/adr/README.md`、`docs/syntax-v0.1.md` §9.5、
     `docs/guide-user-manual.md`（选项表与诊断表）、`docs/diagnostics.md`
     的 `CL022`、`docs/design-insn-tables.md` §?（优化模型）、
     `docs/plan/roadmap.md` §12、status/log/handoff/session。

2. **取向**：档位是**编码选择的上限**，不是第二套编码器。立即数复用既有
   「宽形式已在表内、窄形式被值域挡掉」的回落机制，只把挡掉的条件从
   「值域」扩为「档位」；分支复用既有松弛，只用新的 `Asm.opt_level`
   分支表达「`jmp` 恒近」。`O2` 旗标让 `mov r64` 的两条窄形式由数据决定，
   不在 C 里按助记符/操作码特判。

3. **兼容性与影响面**：默认档 2 的产物、Golden、矩阵零变化；
   `TatumOptions` 增加一个零值安全的字段（源代码兼容）。会变的只有显式
   `-O0`/`-O1` 的产物与 `CL022` 的触发面。生成表增加 `opt2` 字段，形式数
   与助记符数不变。矩阵条数增加；`test_lang_asm` 检查数增加。

4. **被否决的方案与理由**：见 ADR-0213 §4（维持拒收、静默按 -O2 产字节、
   只做 -O1、复刻多趟优化器、按助记符硬编码、改成配置键）。

5. **验证方式**：
   - 单元（`test_lang_asm.c`）：`opt_level = 1/2/0` 三档下断言
     `add eax,1`、`push 1`、`imul eax,eax,2`、`mov rax,1`、`mov r8,1`、
     `mov rax,-1`、`mov qword [rax],1`、`jmp`、`jz`（0/127/128/后向）、
     `jmp short`、`jz near`、`add eax,byte 1` 的字节；期望值来自
     ADR-0213 §2.1（NASM 3.02 实测）。
   - CLI（`unit_tests.py`）：`-O0`/`-O1` 接受且退出码 0；同源码三档产物
     与期望 hex 相同；`-Oz`/`-OX`/`-O-1`/空值仍 `CL022`+rc 2；
     `-O2 -O0` = `-O0`，`-O0 -O2` = 默认。
   - 矩阵（`nasm_syntax_matrix.py`）：约 28 条 `-O0`/`-O1` 两侧同档用例，
     判 `same`；现有 2200 条默认档用例不变。
   - 生成物：`python tools/gen_insn_tables.py` 后
     `python tests/check_insn_tables.py`。
   - 完整 Debug/Release 构建 + CTest；文档门禁 `check_docs.py`、
     `gen_test_docs.py --check`、`doc_version.py --check`、
     `check_context_budget.py`。

## 允许改动的文件（白名单）

- `include/tatum/tatum.h`
- `src/cli_internal.h`、`src/cli_args.c`、`src/cli_run.c`、`src/lang_run.c`
- `src/lang_asm.h`、`src/lang_asm_internal.h`、`src/lang_asm.c`、
  `src/lang_asm_output.c`、`src/lang_asm_encode.c`
- `tools/insns.dat`、`tools/gen_insn_tables.py`
- `src/lang_insn_tables.h`（仅重新生成）
- `tests/unit_tests.py`、`tests/unit/test_lang_asm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/adr/0213-opt-levels.md`（新）、`docs/adr/0091-nasm-opt-level.md`、
  `docs/adr/0074-nasm-syntax-mode.md`、`docs/adr/README.md`
- `docs/syntax-v0.1.md` §9.5、`docs/guide-user-manual.md`、
  `docs/diagnostics.md`、`docs/design-insn-tables.md`、
  `docs/plan/roadmap.md`、`docs/development-status.md`、
  `docs/development-log.md`
- `.ai/handoff-practices.md`、`.ai/sessions/`、本卡

## 明确禁止

- 手改 `src/lang_insn_tables.h`；按助记符/操作码在 C 里硬编码 `mov` 规则。
- 改变默认档（不带 `-O`）或 `-O2`/`-Ox` 的任何字节。
- 顺便修 `push dword/word <imm>` 的 `0x66` 缺口或 8086 `jcc` 门控。
- 实现 `-Ov`/`--info`/`-Oz`；给 `-O` 增长选项或配置键。
- 为过测试放宽矩阵判据或删除既有 `-O` 负例。

## 测试计划（先于实现填写）

- 新增/修改：`test_lang_asm.c` 的 `opt_level` 子块（约 30 条断言）；
  `unit_tests.py` 的三档 CLI 用例；矩阵约 28 条 `-O0`/`-O1` 用例。
- 红阶段命令与预期失败：
  - `ctest --test-dir build -C Debug -R unit_python --output-on-failure`
    → 新增断言失败，`-O0`/`-O1` 仍报 `CL022`。
  - `ctest --test-dir build -C Debug -R nasm_diff_8086 --output-on-failure`
    → 新增矩阵用例判 `tatum_err`。
  - `test_lang_asm`：`-O0`/`-O1` 期望字节与当前全择优字节不符。
- 失败路径：`-Oz`/`-OX`/`-O-1`/空值仍 `CL022`+rc 2；`-O2 -O0` 与
  `-O0 -O2` 的最后生效；显式 `byte`/`short`/`near` 在 `-O0` 不被档位改写。

## 验收

- [x] 红阶段：先写测试并看到失败（记录命令 + 失败数）
      红：`python tests/unit_tests.py -k OptimizeFlag` → 20 个 subTest 失败
      （`-O0`/`-O1` 仍报 `CL022`）。
- [x] 绿阶段：实现后相关测试全绿（记录命令 + 通过数）
      绿：`test_lang_asm` 14561 checks；`TestOptimizeFlag` 6 组全绿。
- [x] 按 `AGENTS.md` §2.2「编码器核心代码」行执行：模块测试 + 完整
      Debug/Release CTest（各 287/287）
- [x] 生成物已重新生成并通过 `check_insn_tables.py`
- [x] 矩阵 `-O0`/`-O1` 用例为 `same`；既有默认档用例零变化
      （2244 条；NASM 通过 2133、逐字节相同 2085、不符 0）
- [x] 受控文档已升版且本卡只做一轮 `+0.1`
- [x] 无新增编译警告
- [x] 未获提交授权前不 git commit/push

## 需要同步的文档

- [x] `docs/development-status.md`（矩阵条数、`test_lang_asm` 检查数、
      `-O0/-O1` 从「未支持项」移出）
- [x] `docs/development-log.md`（编年条目）
- [x] `docs/adr/0091-nasm-opt-level.md`（勘误：§2.2 `mov rax,1` 的
      `-O1` 行；D2/D5/D6 由 ADR-0213 取代）
- [x] `docs/adr/0074-nasm-syntax-mode.md` §4.2（删除 `-O0`/`-O1` gap）
- [x] `docs/adr/README.md`（索引行与版本）
- [x] `docs/syntax-v0.1.md` §9.5、`docs/guide-user-manual.md`、
      `docs/diagnostics.md`、`docs/design-insn-tables.md`、
      `docs/plan/roadmap.md`
- [x] `.ai/handoff-practices.md`、交接记录（`SESSION-20261210-08`）

## 实际改动 / 偏离项（完成后填写）

- `include/tatum/tatum.h`：`TatumOptions.opt_level` 与
  `TATUM_OPT_FULL/NONE/IMM`（0/1/2，零值 = 默认全择优）。
- `src/cli_internal.h` / `src/cli_args.c` / `src/cli_run.c`：解析
  `-O<level>`（0→档 1、1→档 2、2+→档 0），`CL022` 只保留非法取值，
  帮助文案更新；`-O` 不进配置与 `--show-config`。
- `src/lang_run.c` / `src/lang_asm.h` / `src/lang_asm_internal.h` /
  `src/lang_asm_output.c`：`LangAsmOptions`、`Asm` 增加 `opt_level`，
  `asm_init()` 增加参数并初始化。
- `src/lang_asm.c`：`-O1` 时 `relax = false`（复用 `branch_relax == NONE`
  路径）；两处 `asm_init` 传档。
- `src/lang_asm_encode.c`：`insn_imm_selectable()` 在档 <2 挡
  `f->opt2`、在档 1（`-O0`）挡 `IMM_IBS`（显式 `byte`/`strict` 先行
  放行）；`emit_branch_form()` 在档 1（`-O0`）对普通 `jmp` 强制
  `mode = 1` 且不登记松弛（`!compat_asm86`）。
- `tools/insns.dat` / `tools/gen_insn_tables.py` / `src/lang_insn_tables.h`：
  两行 `mov gpr64,imm` 加 `O2`，生成器写 `InsnForm.opt2`，重新生成；
  内存目的行不加。`check_insn_tables.py` 通过。
- `tests/unit_tests.py`：`TestOptimizeFlag` 三档期望、最后生效、非法
  取值；显式宽度/限定符用例加 `--syntax=nasm`（写法本身是 NASM 方言）。
- `tests/unit/test_lang_asm.c`：`opt_level = 1/2/0` 的 22 组字节断言
  （14523→14561 checks）。
- `tests/compare_nasm/nasm_syntax_matrix.py`：22 个源码 × 2 档 = 44 条
  `opt-o0-*`/`opt-o1-*` 用例，nasm 与 tatum 同加档位，判 `same`。
- **偏离项 1（白名单）**：`src/diag_codes.def` 不在原白名单，但
  `docs/diagnostics.md` 由它生成。为落实 ADR-0213 D5「文案删除
  `-O0/-O1` 不支持」，更新 `CL022` 描述并重新生成诊断文档与表
  （调用点 924→923，诊断码数量不变）。
- **偏离项 2（测试写法）**：`add eax, byte 1`、`jmp short`、`jz near`
  仅在 NASM 方言可解析，相关用例显式加 `--syntax=nasm`；档位与方言
  仍正交，未改变产品行为。
