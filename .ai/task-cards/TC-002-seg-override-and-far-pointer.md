---
card_id: TC-002
title: 16 位段超越前缀与远指针（G2）
level: L2
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0009]
related_task: [G2]
related_inv: [INV-01, INV-03, INV-04]
---

# TC-002 16 位段超越前缀与远指针（G2）

> **状态说明**：本卡为 `Done`（2026-11-18）。ADR-0009 已于 2026-11-18
> 由 `Proposed` 转 `Accepted`；G2 三项（段前缀 / 远指针立即 / 远间接与
> `les`/`lds`）全部落地，`test_lang_asm` 6712 项全绿，两条 Golden 与
> NASM 3.02 逐字节一致。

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

- [x] 红阶段：新增断言先于实现写入并全部失败（失败现象为
      `unexpected token after register operand`（段超越）与 `syntax
      error`（远指针），非断言写错）
- [x] 绿阶段：`ctest -R test_lang_asm` 全绿（6712 项通过）
- [x] `python tests/check_insn_tables.py` 通过（8 类规格、新类型词）
- [x] `python tests/gen_test_docs.py` 重生成后 `--check` 通过
- [x] 完整 Debug 与 Release ctest（224/225，唯一失败为并行工作线的
      外部 `check_docs` 问题，与本批无关）
- [x] `check_docs.py` / `doc_version.py --check` 通过；受控文档一轮 `+0.1`
- [x] 既有字节零变化：`ctest -R lang_` 全绿，无既有 Golden 改动
- [ ] 提交信息含 type 前缀与编号锚点（`feat(lang-asm): TC-002 ...`）
      —— **未提交**，等用户授权

## 需要同步的文档

- [x] `docs/03-requirements.md`：新增 FR-67（本批范围与验收）
- [x] `docs/07-traceability.md`：FR-67 行（设计 → ADR-0009 → 实现 → 测试）
- [x] `docs/syntax-v0.1.md` §9 覆盖表、§9.6 新增说明、§9.7 缺口表
- [x] `docs/design-insn-tables.md` §2（规格 8 类、类型词 +3）、§5 批次记录
- [x] `docs/plan/roadmap.md` §8：G2 状态 → 已完成
- [x] `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`
- [x] ADR-0009 状态 `Proposed` → `Accepted`（开工前）

## 实际改动 / 偏离项（完成后填写）

- **实际改动**
  - `tools/gen_insn_tables.py`：`TYPE_WORDS` 新增 **3** 个词
    （`ptr1616`、`mfar`、`mfarld`，总 70 个）；新规格类 `FAR.<opc>`
    （`kind = 7`，`K_FARPTR = 10`、`E_FARPTR = 21`）；新标志
    `F_FAR = 512`（必须写 `far`）、`F_NOSHARE = 1024`（内存宽度不参与
    操作数宽度共享）；GPR 新标志 `D16`（默认 16 位宽度）。
  - `tools/insns.dat`：6 条新行（`jmp`/`call` 远立即 `FAR.EA`/`FAR.9A`、
    `jmp`/`call` 远间接 `FF /5`/`FF /3`、`les` `C4 /r`、`lds` `C5 /r`），
    门控 `i8086`，行序紧邻既有 `jmp`/`call`。总 `2506` 行 /
    `2175` 个形式 / `1039` 个助记符。
  - `src/lang_asm.c`：`OP_FARPTR`（`OPK_FARPTR = 10`）；`Operand`
    新增 `far`、`seg`、`fp_seg`、`fp_off`；`parse_operand` 改为
    「前置修饰符循环 + 段超越 + 顶层 `:` 远指针」三段式；
    `match_insn_op` / `match_vpath_desc` 支持 `OPF_FAR`、`OPF_NOSHARE`；
    新发射函数 `emit_far_form`（先 off16 后 seg16）与
    `emit_seg_prefix`（`0x26 + (code & 3) * 8`，重复即报错）；
    `emit_gpr_form` 认 `D16`；`encode_insn` 追加「每条指令至多一个段
    超越」检查；`report_match_error` 增 `OPE_FARPTR` 文案。
  - 测试：`tests/unit/test_lang_asm.c` 新增 29 条断言（19 正例 + 10 反例）；
    Golden `lang_seg_override`（21 字节）、`lang_far_ptr`（27 字节），
    期望值由 NASM 3.02 生成并用 iced-x86 16 位反汇编交叉验证
    （`len == code length`，无残留字节）。
  - 文档：`03-requirements.md`（FR-67）、`07-traceability.md`（FR-67）、
    `syntax-v0.1.md` §9.6/§9.7、`design-insn-tables.md` §2/§5、
    `plan/roadmap.md` §8、`development-status.md`、`adr/README.md`。
- **偏离项 / 与卡内方案的出入**
  1. **类型词是 3 个不是 2 个**：`les`/`lds` 的内存操作数由 `mfar`
     拆出 `mfarld`——前者强制写 `far`（`jmp`/`call`），后者允许省略
     （`les ax, [bx]` 是 NASM 的常用写法，强制 `far` 会毁掉兼容性）。
  2. **`F_FAR` / `F_NOSHARE` 是方案外新增**：远内存宽度 4 若参与既有
     「内存宽度与寄存器宽度共享」逻辑，`jmp far [bx]` 会被判成 64 位
     操作数错误、`les ax, [bx]` 会被要求「operand size required」。
     不用新标志就得在共用路径里加 `kind` 特判，更脏。
  3. **`D16` 是方案外新增**：`FF /5` 的 `/r` reg 字段在 16 位下不写
     `reg`，既有 GPR 路径要求 `reg` 宽度与操作数宽度一致（`gprmW`
     校验），靠 `B64` 表达不了「默认 16 位」。
  4. **失败 Golden 未建**：卡内计划 3 条失败 Golden
     （`lang_seg_no_mem`、`lang_far_ptr_range`、`lang_seg_64bit`），
     实际三条负例全部落在 `test_lang_asm` 的断言里（诊断文案要逐字
     校验，断言比 Golden 的「非零退出」更严）。失败 Golden 目录未动。
  5. **Golden 期望文件用 `.hex` 不是 `.asm`**：与既有 `lang_*` Golden
     一致（`-DHEX=1` 逐字节比较），`.asm` 是反汇编对拍的老格式。
  6. **段超越必须写在方括号外**（`es:[bx]`），`[es:bx]` 报明确诊断。
     这是对 NASM 的**刻意偏离**，理由见 ADR-0009 §3（`:` 进地址表达式
     会与 VSIB/比例变址的歧义面重叠）。另两条刻意偏离：每条指令至多
     一个段超越、远间接必须写 `far`（NASM 可省）。
- **实测诊断**
  - `[es:bx]` → `segment override must be written outside the brackets
    ('es:[...]')`
  - `es mov ax, bx` / `mov ax, es:0x10` → `segment override requires a
    memory operand`
  - `mov es:[bx], ds:[si]` → `at most one segment override is allowed per
    instruction`
  - `jmp 0x10000:0x0` → `far pointer segment out of 16-bit range
    (0..0xFFFF)`
  - `jmp far ax` / `les ax, bx` → `'far' requires a memory operand or a
    <segment>:<offset> pointer`
  - `jmp [bx]`（不写 `far`）→ **实际报的是**
    `64-bit operand is not available in 16-bit mode`，**不是**新加的
    `operand 1 of 'jmp' must be a '<segment>:<offset>' far pointer`。
    命中顺序上 `jmp rm64`（`-` 无门控）的 `MATCH_WIDTH` 排在 `mfar` 的
    `MATCH_KIND` 之前，`OPE_FARPTR` 因此当前不可达。诊断误导是 G2 之前
    就存在的近间接缺口症状（`jmp word [bx]` 报 `must be an immediate
    operand`，同样误导），已记为后续项，本批不修——修它要动
    `report_match_error` 的候选排序，超出 `FAR` 规格的范围。
