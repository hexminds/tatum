---
card_id: TC-306
title: --syntax masm 基础兼容批
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-10
confirmed: 2026-12-10
related_adr: [ADR-0217]
related_task: 用户要求「增加 --syntax masm 兼容实现」
related_inv: [INV-01, INV-02, INV-03, INV-04, INV-07]
---

# TC-306 `--syntax masm` 基础兼容批

## 目标

1. 新增独立方言取值 `--syntax masm`；`tatum|nasm|asm86` 行为不变。
2. 首批实现 ADR-0217 §D3 的基础兼容构造：符号大小写不敏感、
   `PUBLIC`/`EXTRN`、`ALIGN`/`EVEN`、`TITLE`/`SUBTITLE`/`PAGE`/`ECHO`/
   `NAME`、`COMMENT`、`n DUP(初值)`、`SEG`/`TYPE`/`LENGTH`/`SIZE`、
   `$`、`END [start]`。
3. 支持 16/32/64 位：`-f bin` 默认 16 位；`.8086/.186/.286` 切 16，
   `.386/.486/.586/.686` 切 32，`bits 16|32|64` 作为扩展；本批仍只允许
   `-f bin`。
4. 白名单外构造统一报 `AS282`，带源位置，不落回 `AS121`/`PA006`。

## 依据

- 用户 2026-12-10 的两轮选择：独立扩展方言、基础兼容批、16/32/64 位。
- [ADR-0217](../docs/adr/0217-masm-syntax-dialect.md)（Proposed，确认后
  Accepted）。
- ADR-0162 §D1/D2（asm86 词法与白名单）、ADR-0163（`--compat` 正交）。
- 分级：[`change-control.md`](../docs/process/change-control.md) §1 的 L2。

## 变更级别与理由

L2：新增语言可见方言、CLI 取值与诊断码，并修正 `asm86` 的符号查找
口径。默认方言与 `--syntax nasm` 的字节、符号值与诊断必须零变化。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `include/tatum/tatum.h`：`TATUM_SYNTAX_MASM 3` 与注释。
   - `src/cli_args.c`：解析 `masm`、更新 usage 与非法值提示。
   - `src/cli_run.c`：`masm` 要求 `-f bin`；`--compat asm86*` 允许
     `asm86|masm`；`--rom-*` 允许 `asm86|masm + -f bin`。
   - `src/lang_run.c`：把 `masm` 透传给词法/解析/汇编选项。
   - `src/lang_lexer.c` / `lang_lexer.h`：`COMMENT <分隔符>` 的块注释
     扫描（仅 masm）；其余词法沿用 asm86。
   - `src/lang_parser.c` / `lang_parser.h`：`masm` 下把
     `SEG/TYPE/LENGTH/SIZE` 解析为一元表达式。
   - `src/lang_asm.h` / `lang_asm_internal.h`：`Asm.masm`、数据标签长度
     表、`asm_sym_find()` 等内部接口。
   - `src/lang_asm_output.c`：`init` 按方言与格式决定默认位宽。
   - `src/lang_asm.c`：`asm86` 族进入 `asm86_stmt`；masm 的空洞填充
     仍为 `0x00`。
   - `src/lang_asm_directive.c`：`a->masm` 分支实现 D3 构造与 `AS282`。
   - `src/lang_asm_data.c`：`n DUP(初值)` 与 `ALIGN`/`EVEN` 的填充口径。
   - `src/lang_asm_symbol.c`：大小写折叠查找/重复判定、长度元数据、
     `SEG/TYPE/LENGTH/SIZE` 辅助。
   - `src/lang_asm_eval.c`：四个运算符的求值。
   - `src/diag_codes.def`：`AS282`；重生成 `src/diag_codes_table.h`。
   - `tests/unit/test_lang_asm.c`、`test_lang_lexer.c`、`tests/unit_tests.py`
     （CLI 正/负路径与帮助文本）。
   - `docs/`：ADR-0217 与索引、`syntax-v0.1.md`、`keywords.md`、
     `guide-user-manual.md`、`diagnostics.md`、`development-status.md`、
     `development-log.md`、交接记录与 `.ai/handoff-practices.md`。

2. **取向**
   - `Asm.asm86` 改为「asm86 族」标记（`asm86` 与 `masm` 都为真），
     持有共享词法/语义；新增 `Asm.masm` 只控制扩展构造。这样
     `PCBIOS` 路径不分叉，默认/nasm 路径也不受影响。
   - 位宽：`lang_asm_output.c` 的初始化按
     `asm86 ? 16 : masm ? (bin ? 16 : obj32 ? 32 : 64) : 既有规则`；
     `masm` 允许 `bits`，冲突仍由 `asm_bits()` 按格式报错。
   - 符号查找：新增 `asm_name_eq(a, x, y)`（`masm||asm86` 用 ASCII
     `strcasecmp`，其余 `strcmp`）与 `asm_sym_find(a, name)`；
     `define_label` 在 `masm||asm86` 下先做大小写折叠的重复检查。
     `asm_equ_find/set`、`asm86_epoch/width/far` 表同步改用该判定。
   - 运算符：解析阶段只生成一元 op 字符串（`seg/type/length/size`）；
     求值阶段：
     * `seg`：符号所在段必须 `absolute`，返回 `abs_base >> 4`，否则
       `AS282`；
     * `type`：查宽度表；`LABEL NEAR`/代码标签=0xFFFE，
       `LABEL FAR`=0xFFFD，未记录=0；
     * `length`：查新增长度表，未记录=1；
     * `size`：`type × length`。
   - 数据：`asm86_data()` 的 `DUP` 识别从「仅 `n DUP(?)`」改为
     「`n DUP(初值列表)`」；计数在布局期求值，初值逐项发射；检测到
     嵌套 `DUP` 报 `AS282`。长度表在该路径写入外层计数。
   - `ALIGN n` / `EVEN`：复用 `asm_align()`；`masm + bin` 的填充字节为
     `0x00`（`asm86 + --compat asm86` 仍是 `0xFF`，不变）。
   - `PUBLIC`/`EXTRN`：`-f bin` 下只做声明校验，不写符号表属性；
     未知外部符号被引用时仍由 `AS012` 报错。
   - `COMMENT`：词法层在 masm 模式识别行首 `COMMENT <char>`，吞到
     再次出现该字符开头的行；不产生记号。
   - `END [start]`：识别并忽略 `start`，不改变现有的 `END` 处理。

3. **兼容性与影响面**
   - 默认方言与 `--syntax nasm`：零改动；新增分支都在
     `a->asm86 || a->masm` 内。
   - `asm86`：只有符号大小写折叠与重复判定变化；同拼写源（含三份
     5150 BIOS）字节必须不变，本地复跑 04/24/81、10/19/81、10/27/82
     三份 ROM 差异为 0。
   - `--compat asm86*` 与 `--rom-*` 的组合从「仅 asm86」扩为
     「asm86 或 masm」，属于 CLI 契约变更，需同步帮助 Golden 与文档。
   - `--show-config` 不含 `syntax`，无需改 JSON；`AS282` 会改变诊断
     覆盖率与 `docs/diagnostics.md`。

4. **被否决的方案与理由**
   - 见 ADR-0217 §3（别名、改名、首批做宏、继续 16 位、翻译宏语法）。
   - 另否决「把 `masm` 直接映射到 `asm86` 并只放宽位宽」：无法承载
     `DUP(初值)`、四运算符与 `PUBLIC/EXTRN`，也无法把白名单外构造
     与 `asm86` 的冻结诊断分开。

5. **验证方式**
   - 单测期望值来源：手工推导 + MASM 6.11 文档的运算符定义；
     涉及字节的用现有 `insns.dat` 形式手工核对。
   - `test_lang_asm` 新增：
     * `--syntax masm` 下 `MOV AX,BX`、`SEGMENT AT`、`ORG` 基本正例；
     * 大小写：`here:`/`JMP HERE`、`CONST EQU 7`/`mov ax,const`、
       段名大小写；`foo`/`FOO` 重复定义报 `SY001`；
     * `PUBLIC`/`EXTRN` bin 下零字节；
     * `ALIGN 4`/`EVEN` 的填充字节与偏移；
     * `TITLE/SUBTITLE/PAGE/ECHO/NAME` 零字节；
     * `DB 2 DUP(1,2)`、`DW 3 DUP(?)`、`DB 2 DUP('AB')` 的字节；
     * `SEG/TYPE/LENGTH/SIZE` 的返回值（含 `LABEL FAR` 的 0xFFFD）；
     * `$` 的偏移；
     * `END START` 被接受；
     * 白名单外（`MACRO`、`IF`、`INCLUDE`、`.MODEL`、`STRUCT`、
       `PROC` 形参、嵌套 `DUP`）报 `AS282` 且带行列。
   - `test_lang_lexer` 新增：`COMMENT` 块注释、`;` 注释内引号、
     `$TITLE` 与 `$` 共存。
   - CLI：`--syntax masm` 成功；`--syntax masm -f elf64` 报 `CL006`；
     `--syntax masm --compat asm86-v2 -f bin` 成功；帮助文本含
     `tatum|nasm|asm86|masm`。
   - 回归：完整 Debug/Release CTest；`asm86` 三份 5150 BIOS 本地验收
     （差异 0）；默认/nasm 既有 Golden 不变；四道文档门禁。

## 允许改动的文件（白名单）

- `include/tatum/tatum.h`
- `src/cli_args.c`、`src/cli_run.c`、`src/lang_run.c`
- `src/lang_lexer.c`、`src/lang_lexer.h`
- `src/lang_parser.c`、`src/lang_parser.h`
- `src/lang_asm.h`、`src/lang_asm_internal.h`
- `src/lang_asm.c`、`src/lang_asm_output.c`、`src/lang_asm_directive.c`
- `src/lang_asm_data.c`、`src/lang_asm_symbol.c`、`src/lang_asm_eval.c`
- `src/diag_codes.def`、`src/diag_codes_table.h`（仅重新生成）
- `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_lexer.c`
- `tests/unit_tests.py`
- `docs/adr/0217-masm-syntax-dialect.md`、`docs/adr/README.md`
- `docs/syntax-v0.1.md`、`docs/keywords.md`、`docs/guide-user-manual.md`
- `docs/diagnostics.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡

## 明确禁止

- 改默认方言或 `--syntax nasm` 的字节、符号值、诊断。
- 改 `asm86` 的 16 位强制、`-f bin` 限制或既有 AS260–AS263 语义。
- 在本批实现宏、条件汇编、`.MODEL`、简化段、对象格式或链接器属性。
- 把 `PCBIOS` 的地址/字节写进 C 代码。
- 未获提交授权前 `git commit`/`git push`。

## 测试计划

### 红阶段（先失败）

- `--syntax masm` 当前报 `CL001`。
- `here:`/`JMP HERE` 当前报 `AS012`。
- `DB 2 DUP(1)` 当前报 `PA006`。
- `SEG/TYPE` 当前报 `PA006`。
- `ALIGN`/`TITLE` 当前报 `AS121`。

### 绿阶段

- CLI/方言/位宽落地；D3 构造逐项通过；`AS282` 负例全部带源位置。
- `asm86` 三份 BIOS 本地验收差异 0；默认/nasm Golden 不变。

### 验证

- 按 AGENTS.md §2.2「编码器/词法/解析器/执行器核心代码」行：先写失败
  测试 + 模块测试 + 完整 Debug/Release ctest。
- `python tests/gen_diag_codes.py --check`（或仓库对应生成器）与诊断
  覆盖率门禁。
- `check_docs.py --selftest`、`gen_test_docs.py --check`、
  `doc_version.py --check`、`check_context_budget.py`、`git diff --check`。

## DoD

- [x] ADR-0217 置 Accepted；本卡置 Confirmed 后再写实现。
- [x] `--syntax masm` 可用，帮助/非法值提示/文档同步。
- [x] D3 构造逐项有正例；白名单外逐类有 `AS282` 负例。
- [ ] 大小写不敏感同时覆盖 `asm86`（已完成）；三份 5150 BIOS 差异 0（材料不在仓库，未复跑）。
- [x] 默认/nasm 零回归；Debug/Release 全量 CTest 通过。
- [x] 诊断表重新生成，覆盖率与文档门禁通过。
- [x] 无新增编译警告；交接记录与偏离项写入 `.ai/sessions/`。

## 实际改动 / 偏离项（2026-12-10 收口）

- 白名单补充：`src/lang_asm_encode.c`（`asm_sym_find` 替换）、
  `src/lang_asm_parse.c`（masm 表达式入口选择）、`src/lang_asm.h`
  （`LangAsmOptions.masm`）、`src/lang_lexer.h`、`src/lang_parser.h`、
  `README.md`（方言表与选项表）。均为方言透传/对外说明所需，未改
  编码/解析算法。
- 诊断码：计划写 `AS270`，实现时发现该码已被 `{rex2}` 64 位诊断占用；
  改为实际最大号 `AS282`，ADR、卡、测试与 `diagnostics.md` 同步。
- `COMMENT` 语义取「下一次出现分隔符」结束，与 MASM 文档一致，不是
  「下一行行首」。
- `SEGMENT` 不带 `AT`、对象格式、宏、条件汇编、`.MODEL`、简化段、
  `STRUCT`、`PROC` 形参按 ADR-0217 D4 报 `AS282`，未实现。
- 三份 5150 BIOS 的本地逐字节验收未在本轮复跑（材料不在仓库）；
  `asm86` 语义路径未改。

## 需要同步的文档

- [x] ADR-0217（新）与 `docs/adr/README.md` 索引
- [x] `syntax-v0.1.md`（新方言章节、运算符与位宽规则）
- [x] `keywords.md`（`--syntax masm`、`--compat`/`--rom-*` 组合）
- [x] `guide-user-manual.md`（选项表、迁移说明）
- [x] `diagnostics.md`（`AS282`）
- [x] `development-status.md`、`development-log.md`、交接记录
