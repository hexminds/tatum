---
card_id: TC-002
title: 16 位段超越前缀与远指针（G2）
level: L2
status: Draft
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0009]
related_task: [G2]
related_inv: [INV-01, INV-03, INV-04]
---

# TC-002 16 位段超越前缀与远指针（G2）

> **状态说明**：本卡为 `Draft`。开工前置条件：ADR-0009 由 `Proposed`
> 转 `Accepted`（需 funnyddq 批准），卡随之转 `Confirmed`。在此之前
> 不写任何实现代码（`AGENTS.md` §2.1）。

## 目标

`bits 16` 下支持三类 8086 写法，字节与 NASM 3.02 逐字节一致：

1. 段超越前缀：`es:[bx]`、`cs:[si]`、`ss:[bp]`、`ds:[di]`
   → 指令最前发 `26`/`2E`/`36`/`3E`。
2. 远指针立即跳转：`jmp 0x1234:0x5678`、`call 0x1234:0x5678`
   → `EA`/`9A` + off16 + seg16。
3. 远间接跳转与远指针装载：`jmp far [bx]`（`FF /5`）、
   `call far [bx]`（`FF /3`）、`les r16, mem`（`C4 /r`）、
   `lds r16, mem`（`C5 /r`）。

可判定标准：`docs/adr/0009-...` §6 的 17 行 NASM 对拍表逐行有对应
单元断言或 Golden；`syntax-v0.1.md` §9.7 中「段超越前缀 / 远指针」
两条缺口被删除或改写为本批的 Non-goals。

## 依据

- ADR-0009（**Proposed**，§2 决策、§3 六个备选方案与否决理由、
  §6 NASM 3.02 实测字节表）。
- FR-65（`bits 16` 与 8086 支持）：16 位寻址按 SDM 表 2-2 的 8 种 rm
  形态、近分支 rel16；本卡补其未覆盖的段超越与远指针。
- 上游计划：`docs/plan/roadmap.md` §8 G2。
- 不变量：INV-01（规范/实现/测试一致）、INV-03（数据驱动，不硬编码）、
  INV-04（首匹配，行序即语义）。
- 待新增 FR-67 记录本批范围（见「需要同步的文档」）。

## 变更级别与理由

**L2**：新增语言可见语法（操作数内的 `:`、`far` 修饰符）与第 8 类编码
规格，属 `change-control.md` §1 的「语言可见行为 + 新编码种类」，需
ADR。判定依据：改动前 `jmp 0x1234:0x5678` 是语法错误，改动后是可执行
指令——这必然改变用户可见行为，不是内部重构。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `src/lang_asm.h`：`Operand` 增 `int seg;`（-1 无）与
     `bool far_ptr;` + 两个 `LangExpr *`（`fp_seg`/`fp_off`）；
     若 `Operand` 在 `.c` 内部则改 `.c` 并保持 `.h` 不变（实现时确认）。
   - `src/lang_asm.c`：
     - `parse_operand`：ident 命中段寄存器且下一记号是 `:` → 记 `seg`、
       要求随后 `[`；`far` 修饰符与 `strict`/宽度前缀同级解析；
       顶层含 `:` 且两侧均为常量 → `OP_FARPTR`。
     - 前缀发射：在 GPR、legacy（`emit_legacy_modrm`）、BR 三条路径的
       指令最前插段前缀字节；顺序为 `rep/lock` 之后、`66`/`F2`/`F3`
       之前（与 NASM 实测一致）。
     - 新发射函数 `emit_far_form`：`FAR` 规格，发 opcode + off16 + seg16。
   - `tools/insns.dat`：新增 6 条数据行（`jmp`/`call` 远立即、`jmp`/`call`
     far 间接、`les`、`lds`），门控 `i8086`，行序紧邻既有 `jmp`/`call`。
   - `tools/gen_insn_tables.py`：`TYPE_WORDS` 加 `ptr1616`、`mfar`；
     编码规格解析加 `FAR.<opc>`（第 8 类）。
   - `src/lang_insn_tables.h`：重新生成（生成物，不手改）。
   - `docs/syntax-v0.1.md`：§9 覆盖表 + §9.7 缺口改写；新增语法说明
     （段超越位置、远指针写法、三类刻意偏离）。
   - `docs/design-insn-tables.md`：§2 编码规格由 7 类改 8 类、类型词表
     增两行、§5 追加 G2 批次记录。
   - `tests/check_insn_tables.py`：合法规则的自检样例补 `FAR` 行。
2. **取向**
   - 段前缀**不进** `MemEnc`：`mem_analyze` 的 mod/rm 计算一行不改，
     前缀只在发射层插入。这样 16 位寻址的 8 种形态与 `[bp]` 特例零风险。
   - 远指针不复用手写编码路径（违反 INV-03），也不塞进 GPR 的立即数
     后缀（表达不了两段值），而是新增窄规格 `FAR`，只服务 `jmp`/`call`。
   - `les`/`lds` 用既有 `GPR.NONE:C4/r` / `C5/r`，靠 GPR 路径按位宽
     决定是否发 `66`（16 位不发，将来 32 位自动发）。
   - 值域：`seg`/`off` 均 0..0xFFFF，越界报
     `far pointer segment/offset out of 16-bit range`；非常量报
     `far pointer operands must be constants`。
3. **兼容性与影响面**
   - 既有字节零变化：段前缀只在新语法下出现，`far` 是新关键字，
     `jmp`/`call` 的既有 `BR`/`rm64` 行序不变（新行追加在末尾，且类型词
     不同，首匹配不受影响）。
   - `far` 成为保留字：现有源码若把 `far` 当标签名会失效。实测仓库内
     无此用法（`grep -rn "\bfar\b" tests/ docs/` 需在实现前复核）。
   - `src/lang_insn_tables.h` 变化 → `check_insn_tables.py` 必须同步重生成。
4. **被否决的方案与理由**（详见 ADR-0009 §3）
   - `[es:bx]`：`:` 进入地址表达式词法域，与 VSIB/比例变址歧义面更大。
   - 前缀语句 `es mov ax,[bx]`：跨语句语义在宏展开后不可判定。
   - 远指针复用 GPR 立即数后缀：表达不了「两段 16 位值、先 off 后 seg」。
   - 手写 `les`/`lds`：违反 INV-03，且 E 批已证明手写路径宽度敏感
     （BUG-012）。
   - 远指针收符号/重定位：bin 无重定位，elf64 不接受 `EA`/`9A`。
5. **验证方式**
   - 期望值来源：ADR-0009 §6 的 NASM 3.02 实测表（17 行），外加 SDM
     表 2-2 与 `EA`/`9A`/`FF /3`/`FF /5`/`C4`/`C5` 的操作码表。
   - 单元：`tests/unit/test_lang_asm.c` 新增断言（正例 17 条 + 负例 6 条）。
   - Golden：`tests/golden/cases/lang_seg_override.tasm`（`HEX` 比较）、
     `lang_far_ptr.tasm`；错误用例 `lang_seg_no_mem`、
     `lang_far_ptr_range`、`lang_seg_64bit`。
   - `tests/test-cases.cmake` 登记 + `python tests/gen_test_docs.py` 重生成
     `docs/test-cases.md`；`check_insn_tables.py` 通过。
   - 完整 Debug/Release ctest（`testing.md` §1.1「编码器核心代码」行）。

## 允许改动的文件（白名单）

- `src/lang_asm.c`、`src/lang_asm.h`、`src/lang_insn_tables.h`（生成）
- `tools/insns.dat`、`tools/gen_insn_tables.py`
- `tests/unit/test_lang_asm.c`
- `tests/golden/cases/lang_seg_override.tasm`、`lang_far_ptr.tasm`
- `tests/golden/expected/lang_seg_override.asm`、`lang_far_ptr.asm`
- `tests/golden/fail_cases/lang_seg_no_mem.tasm`、`lang_far_ptr_range.tasm`、
  `lang_seg_64bit.tasm`
- `tests/golden/CMakeLists.txt`、`tests/test-cases.cmake`
- `tests/check_insn_tables.py`
- `docs/syntax-v0.1.md`、`docs/design-insn-tables.md`、
  `docs/03-requirements.md`（新增 FR-67）、`docs/07-traceability.md`、
  `docs/plan/roadmap.md`、`docs/test-cases.md`（生成）
- `docs/development-log.md`、`docs/development-status.md`、`.ai/sessions/`

## 明确禁止

- 不改 `mem_analyze` 的 16 位 mod/rm 计算（段前缀不进 `MemEnc`）。
- 不给 `fs`/`gs` 加段寄存器定义（本批 Non-goal）。
- 不支持远指针的符号/表达式（本批 Non-goal）。
- 不改既有 `jmp`/`call` 的 `BR`/`rm64` 数据行与行序（INV-04）。
- 不手改 `src/lang_insn_tables.h`（INV-02）。
- 不动 `bits 32`（G4）与 `moffs`（G3）。
- 不提交（未获授权）。

## 测试计划（先于实现填写）

- 新增/修改的测试：`tests/unit/test_lang_asm.c`（约 23 条断言）、
  2 条正常 Golden、3 条错误 Golden。
- 红阶段命令与预期失败：
  `python -m pytest` 不适用；实际为 CTest
  `ctest --test-dir <build> -C Debug -R unit_lang_asm --output-on-failure`，
  预期 23 条断言失败，失败原因必须是
  `unexpected token after register operand`（段超越）与
  `syntax error`（远指针），不是断言写错。
- 期望值来源：NASM 3.02 + `ndisasm -b16` 实测（ADR-0009 §6）。
- 负例：段超越无内存操作数、重复段前缀、`bits 64` 下段超越、
  `far` 修饰非内存操作数、段/偏移越界、远指针含符号。

## 验收

- [ ] 红阶段：先加断言并看到 23 条失败（记录命令 + 失败数）
- [ ] 绿阶段：`ctest -R unit_lang_asm` 全绿（记录通过数）
- [ ] `python tests/check_insn_tables.py` 通过（8 类规格、新类型词）
- [ ] `python tests/gen_test_docs.py` 重生成后 `--check` 通过
- [ ] 完整 Debug 与 Release ctest 全绿（`testing.md` §1.1 核心代码行）
- [ ] `check_docs.py` / `doc_version.py --check` 通过；受控文档一轮 `+0.1`
- [ ] 既有字节零变化：`ctest -R lang_` 全绿，无 Golden 改动
- [ ] 提交信息含 type 前缀与编号锚点（`feat(lang-asm): TC-002 ...`）

## 需要同步的文档

- [ ] `docs/03-requirements.md`：新增 FR-67（本批范围与验收）
- [ ] `docs/07-traceability.md`：FR-67 行（设计 → ADR-0009 → 实现 → 测试）
- [ ] `docs/syntax-v0.1.md` §9 覆盖表、§9.7 缺口表
- [ ] `docs/design-insn-tables.md` §2（规格 8 类、类型词 +2）、§5 批次记录
- [ ] `docs/plan/roadmap.md` §8：G2 状态 → 已完成
- [ ] `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`
- [ ] ADR-0009 状态 `Proposed` → `Accepted`（开工前）

## 实际改动 / 偏离项（完成后填写）

<待填。>
