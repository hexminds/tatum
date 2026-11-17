---
card_id: TC-008
title: 描述符类指令 16 位操作数的 0x66 前缀（BUG-012）
level: L2
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0011]
related_task: [G2]
related_inv: [INV-01, INV-06]
---

# TC-008 描述符类指令 16 位操作数的 `0x66` 前缀（BUG-012）

> **状态说明**：本卡为 `Done`（2026-11-18）。修改点只有 `enc_desc_rm`
> 一个函数，但**改变 `bits 64` 下已产出的字节**，属 `change-control.md`
> §1 的「语言可见行为」，故按 L2 走：ADR-0011 与本卡先后经 funnyddq
> 确认。落地后 `bits 16` 与 `bits 64` 双向对拍 NASM，`smsw` 两行按
> ADR-0011 的刻意偏离处理。

## 目标

`sldt`/`str`/`smsw` 三者的**寄存器操作数宽度**必须由字节表达出来，
`bits 64` 与 `bits 16` 双向对拍 NASM 3.02：

1. `bits 64`：`sldt ax` → `66 0F 00 C0`，`str ax` → `66 0F 00 C8`，
   `smsw ax` → `66 0F 01 E0`（**刻意偏离 NASM**，见 ADR-0011 决策 3）
2. `bits 64`：`sldt eax`/`smsw eax`/`sldt rax`/`smsw rax` 与内存形式
   一律不变
3. `bits 16`：`sldt ax`/`str ax`/`smsw ax` 不变（`0F 00 C0` 一族），
   `sldt eax`/`str eax`/`smsw eax` 变为 `66 0F 00 C0` 一族
4. `bits 16` 下 `sldt rax`/`str rax`/`smsw rax` 报
   `64-bit operand is not available in 16-bit mode`（现状是静默编成
   16 位形式）
5. `lmsw`/`lldt`/`ltr`/`verr`/`verw`（`allow_wide = false`）四模式字节零变化

可判定标准：§目标字节表 22 行逐行有单元断言；§现状表里标「错」的
5 行全部改为目标字节或诊断；完整 ctest Debug/Release 全绿；BUG-012 转
`Fixed`。

## 依据

- SDM Vol.2：`SLDT/STR` = `0F 00 /0|/1`、`SMSW` = `0F 01 /4`，
  寄存器目的宽度随操作数大小前缀变化；`REX.W` 给出 r64。
- `.ai/bug-log.md` **BUG-012**；`docs/adr/0011-*.md`（决策与备选）。
- `docs/design-insn-tables.md` §E2 评估：`N66` 只能抑制、不能强制，
  故本族的宽度来源无法用数据行表达，留在手写第二层（ADR-0001）。
- INV-01（规范/实现/测试一致：§9.6 的宽度条款要写清本族）、
  INV-06（诊断带源位置——新增的 64 位守卫走既有 `diag_error_at`）。
- 现状实测（2026-11-18，commit `da336ce`，Debug `temp/build-v2`）：

  | 源码 | tatum 现产物 | NASM 3.02 | iced 解码 tatum 字节 |
  | --- | --- | --- | --- |
  | `bits 64` / `sldt ax` | `0F 00 C0` | `66 0F 00 C0` | `sldt eax`（**错**） |
  | `bits 64` / `str ax` | `0F 00 C8` | `66 0F 00 C8` | `str eax`（**错**） |
  | `bits 64` / `smsw ax` | `0F 01 E0` | `0F 01 E0` | `smsw eax`（**错**，NASM 同错） |
  | `bits 64` / `sldt eax` | `0F 00 C0` | `0F 00 C0` | `sldt eax` ✓ |
  | `bits 64` / `sldt rax` | `48 0F 00 C0` | `0F 00 C0` | `sldt rax` ✓（NASM 丢 REX.W） |
  | `bits 64` / `sldt word [rax]` | `0F 00 00` | `0F 00 00` | `sldt [rax]` ✓ |
  | `bits 16` / `sldt ax` | `0F 00 C0` | `0F 00 C0` | `sldt ax` ✓ |
  | `bits 16` / `sldt eax` | `0F 00 C0` | `66 0F 00 C0` | `sldt ax`（**错**） |
  | `bits 16` / `smsw rax` | `0F 01 E0` | 报错 | `smsw ax`（**错**，静默降级） |

## 变更级别与理由

**L2**：改动落在 `src/lang_asm.c` 的编码器核心（`change-control.md`
§2「编码器核心代码」行），且 `bits 64` 的产出字节发生变化
（§1「语言可见行为」）。故需 ADR-0011 + 本卡双重确认。

**不做的事**：不改 `insns.dat`、不改 `gen_insn_tables.py`、不改生成物、
不新增类型词、不新增编码规格类。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `src/lang_asm.c` `enc_desc_rm`（2714–2771）三处：
     - 寄存器分支之后计算 `bool size_pfx = op->kind == OP_REG &&
       ((w == 2 && a->bits != 16) || (w == 4 && a->bits == 16));`
     - 新增守卫：`if (w == 8 && a->bits != 64)` →
       `"%d-bit operand is not available in 16-bit mode"`（与
       `lang_asm.c:3508` 通用引擎同文案同参数）
     - 发射顺序改为 `0x66` → REX → `0F` → opcode → ModRM（`66` 是
       legacy 前缀，必须在 REX 之前）
   - `tests/unit/test_lang_asm.c`：改 3 条既有断言（`sldt ax`/`str ax`/
     `smsw ax` 的 `bits 64` 期望值），新增 16 位正例与负例（见测试计划）。
   - `tests/golden/cases/lang_desc_rm_prefix.tasm` +
     `expected/lang_desc_rm_prefix.hex`：新 Golden，文件内先 `bits 16`
     段、再 `bits 64` 段（伪指令可中途切换），覆盖两个方向的 `66`。
   - `tests/golden/CMakeLists.txt`、`tests/test-cases.cmake` 登记；
     `docs/test-cases.md` 重新生成。
   - 文档：`syntax-v0.1.md` §9.6/§9.7、`design-insn-tables.md` §5
     （BUG-012 段改为「已修」）、`03-requirements.md`（新增 FR-71）、
     `07-traceability.md`、`development-status.md`、`development-log.md`、
     `.ai/bug-log.md`（BUG-012 → Fixed）、`adr/README.md`（索引行）、
     `.ai/sessions/`。

2. **取向（为什么是「寄存器发、内存不发」）**
   - **`66` 的语义是「寄存器目的取 16 位」**：SDM 给的内存形式宽度
     由操作码固定（`r/m16`），`66` 对内存访问无影响；而寄存器目的是
     操作数大小敏感的（`0F 00 C0` 在 64 位模式解成 `sldt eax`）。
     故只在 `op->kind == OP_REG` 时发。
   - **用「默认宽度」而不是「硬编码 64 位模式」**：条件写成
     `w == 2 && a->bits != 16` 与 `w == 4 && a->bits == 16`，`bits 32`
     落地时（G4）无需再动这段——`bits 32` 下默认 32 位，`w == 2` 自然
     命中第一条。若写成 `a->bits == 64`，G4 时要回来改。
   - **`66` 必须在 REX 之前**：Intel 的前缀顺序是「legacy 前缀 → REX →
     操作码」，`48 66 0F …` 会被 CPU 当作 REX 后接非法字节。现有代码
     先 `build_rex` 再 `put8(0x0F)`，故 `66` 插在 `build_rex` 之前。
   - **`smsw ax` 为什么敢与 NASM 不同**：iced 对 `66 0F 01 E0` 解出
     `smsw ax`、对 `0F 01 E0` 解出 `smsw eax`，NASM 的 `smsw ax` 编成
     后者即「写的与编的不一致」。本项目已有同类先例（`smsw rax` 保留
     REX.W 而 NASM 丢掉），记为有意偏离。
   - **为什么在 `enc_desc_rm` 里修、不迁数据表**：见 ADR-0011 §3(A)，
     `N66` 无强制开关、寄存器/内存两条分支的宽度来源不一致。

3. **兼容性与影响面**
   - `bits 64`：3 条字节变化（各 +1 字节 `66`）+ 1 条新增诊断路径
     （无：64 位模式下不会触发 `w == 8 && bits != 64`）。其余 8 条
     断言字节不变。
   - `bits 16`：`sldt ax`/`str ax`/`smsw ax`/`lmsw ax`/`lldt ax` 等
     **字节零变化**（`bits 16` 默认宽度就是 16）；`sldt eax`/`str eax`/
     `smsw eax` 从错编变正确（+1 字节）；`* rax` 从静默错编变报错。
   - `bits 32`：仍未实现，本卡不涉及。
   - 数据层：`insns.dat`/生成物/生成器零改动，`check_insn_tables.py`
     应继续通过（预期间接影响为零）。
   - 其他手写路径（`enc_desc_mem` 的 sgdt 族、`enc_in_out`、字符串指令）
     不受影响——本卡只碰 `enc_desc_rm`。

4. **被否决的方案与理由**
   - **(A) 迁移 E2 族到数据表**：`N66` 只能抑制不能强制，寄存器分支
     不置 `gw`、内存分支置 `gw=2`，迁移后语义正好相反；诊断文案退化。
     见 ADR-0011 §3(A)。
   - **(B) 跟 NASM 让 `smsw ax` 保持 `0F 01 E0`**：保留「写 16 位、
     编 32 位」的错误语义，与项目目标冲突。
   - **(C) 在 `emit_gpr_form` 统一实现「非默认宽度发 `66`」**：影响
     `push`/`pop`/`jmp`/`call`/`les` 全部走通用引擎的形式，属独立
     重构（L2）。本次不做。
   - **(D) 只发 `66` 不加 64 位守卫**：留下 `bits 16` 的 `smsw rax`
     静默降级路径。
   - **(E) `bits 16` 的 `sldt eax` 改为报错**：`66 0F 00 C0` 在 16 位
     模式下合法（NASM 照编），报错等于封掉正确形式。
   - **(F) 给 `66` 也覆盖内存形式**：与 NASM 产生无谓字节差，且不改变
     语义。

5. **验证方式**
   - 期望值来源：NASM 3.02 逐字节（§目标字节表），再用 iced-x86 1.22.0
     以对应位宽反汇编复核（`len` 之和 == 代码长度、无残留字节）。
   - 红阶段：先改 3 条既有断言 + 加 16 位正例，跑 `test_lang_asm`
     应得 **6 条失败**（3 条 `bits 64` 少 `66`、3 条 `bits 16` 多/少 `66`），
     失败现象必须是字节差，不是断言写错。
   - 绿阶段：`enc_desc_rm` 改动后 `ctest -C Debug -R test_lang_asm` 全绿。
   - Golden：`lang_desc_rm_prefix`（`-DHEX=1`）；`gen_test_docs.py`
     重生成后 `--check` 通过（227 → 228 用例）。
   - 完整 Debug 与 Release ctest。
   - 四道文档门禁：`check_docs.py`、`doc_version.py --check`、
     `check_doc_cpu_names.py`、受控文档版本一轮 `+0.1`。

## 目标字节（NASM 3.02 实测，2026-11-18）

`bits 64`：

| # | 写法 | 字节 | 相对现状 |
| --- | --- | --- | --- |
| 1 | `sldt ax` | `66 0F 00 C0` | **变**（+`66`） |
| 2 | `str ax` | `66 0F 00 C8` | **变**（+`66`） |
| 3 | `smsw ax` | `66 0F 01 E0` | **变**（+`66`，偏离 NASM） |
| 4 | `sldt eax` | `0F 00 C0` | 不变 |
| 5 | `str eax` | `0F 00 C8` | 不变 |
| 6 | `smsw eax` | `0F 01 E0` | 不变 |
| 7 | `sldt rax` | `48 0F 00 C0` | 不变 |
| 8 | `smsw rax` | `48 0F 01 E0` | 不变 |
| 9 | `sldt word [rax]` | `0F 00 00` | 不变 |
| 10 | `str word [rax]` | `0F 00 08` | 不变 |
| 11 | `smsw word [rax]` | `0F 01 20` | 不变 |
| 12 | `lldt ax` | `0F 00 D0` | 不变 |
| 13 | `lmsw ax` | `0F 01 F0` | 不变 |

`bits 16`：

| # | 写法 | 字节 | 相对现状 |
| --- | --- | --- | --- |
| 14 | `sldt ax` | `0F 00 C0` | 不变 |
| 15 | `str ax` | `0F 00 C8` | 不变 |
| 16 | `smsw ax` | `0F 01 E0` | 不变 |
| 17 | `sldt eax` | `66 0F 00 C0` | **变**（+`66`） |
| 18 | `str eax` | `66 0F 00 C8` | **变**（+`66`） |
| 19 | `smsw eax` | `66 0F 01 E0` | **变**（+`66`） |
| 20 | `sldt word [bx]` | `0F 00 07` | 不变 |
| 21 | `str word [bx]` | `0F 00 0F` | 不变 |
| 22 | `smsw word [bx]` | `0F 01 27` | 不变 |

负例（`bits 16`）：`sldt rax`/`str rax`/`smsw rax` 一律报
`64-bit operand is not available in 16-bit mode`（NASM 亦报错）。

## 允许改动的文件（白名单）

- `src/lang_asm.c`（仅 `enc_desc_rm`）
- `tests/unit/test_lang_asm.c`
- `tests/golden/cases/lang_desc_rm_prefix.tasm`、
  `tests/golden/expected/lang_desc_rm_prefix.hex`
- `tests/golden/CMakeLists.txt`、`tests/test-cases.cmake`
- `docs/test-cases.md`（生成）
- `docs/syntax-v0.1.md`、`docs/design-insn-tables.md`、
  `docs/03-requirements.md`（FR-71）、`docs/07-traceability.md`
- `docs/adr/0011-desc-insn-operand-size-prefix.md`、`docs/adr/README.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/bug-log.md`（BUG-012 → Fixed）、`.ai/sessions/`

## 明确禁止

- 不迁 E2 族到数据表、不改 `insns.dat`、不改生成器、不手改生成物。
- 不动 `enc_desc_mem`（sgdt 族）与 `enc_in_out`。
- 不给内存形式加 `66`。
- 不实现 `bits 32`（G4）、不修 BUG-014。
- 不顺手改 `sldt`/`str`/`smsw` 的操作数校验文案。
- 不提交、不推送（未获授权；`6c3d8ea` 的授权不延伸到本卡）。

## 测试计划（先于实现填写）

- 正例 `bits 64`：§目标字节 #1–#13 各一条（#1–#3 改造既有断言）。
- 正例 `bits 16`：§目标字节 #14–#22 各一条（新增）。
- 负例：`bits 16` / `sldt rax`、`str rax`、`smsw rax` 各一条（新增）；
  既有 `lldt eax`、`lmsw eax`、`smsw al`、`sldt dword [rax]` 保持失败。
- 回归：`bits 64` 的 `sgdt`/`sidt`/`lgdt`/`lidt`/`invlpg` 既有断言
  字节不变（防误伤 `enc_desc_mem`）。
- Golden：`lang_desc_rm_prefix`，期望字节由 NASM 生成后用 iced 复核。
- 红阶段预期失败 6 条，全部为字节差。

## 验收

- [x] 红阶段：新断言在改代码前失败 **12 项**（6 条 `got 3 bytes, want 4`
      的字节差 + 3 条 `bits 16` 的 `* rax` 本该报错却成功，各计 2 项）
- [x] 绿阶段：`test_lang_asm` 全绿（**6858** 项，6822 → 6858）
- [x] 新 Golden `lang_desc_rm_prefix`（62 字节）通过；
      `gen_test_docs.py` 重生成后 `--check` 通过（228 用例）
- [x] 完整 Debug 与 Release ctest：**均 228/228 全通过**
- [x] `check_insn_tables.py` 仍通过（数据层零改动）
- [x] 四道文档门禁通过；受控文档一轮 `+0.1`
- [x] `bits 16` 的 #14–#16/#20–#22 字节零变化（锁定不误伤）
- [x] BUG-012 状态转 `Fixed`，修复补记写清「`smsw ax` 刻意偏离 NASM」
- [x] ADR-0011 转 `Accepted`，索引行同步
- [ ] 提交（`fix(lang-asm): TC-008 ...`）——**未提交**（未获授权）

## 需要同步的文档

- [ ] `docs/syntax-v0.1.md` §9.6（描述符类指令的操作数宽度与前缀）、
      §9.7（新增「`smsw ax` 发 `66`，与 NASM 不同」这条偏离）
- [ ] `docs/design-insn-tables.md` §5（BUG-012 段改为已修，记录
      「寄存器发、内存不发」的理由）
- [ ] `docs/03-requirements.md`：新增 FR-71
- [ ] `docs/07-traceability.md`：FR-71 行
- [ ] `docs/development-status.md`（关键数字、缺口表、最近完成）、
      `docs/development-log.md`、`.ai/sessions/`

## 实际改动 / 偏离项（完成后填写）

- **实际改动**
  - `src/lang_asm.c` `enc_desc_rm`：新增 `bool size_pfx = allow_wide &&
    op->kind == OP_REG && ((w == 2 && a->bits != 16) || (w == 4 &&
    a->bits == 16));`，在 `build_rex` 之前 `put8(b, 0x66)`；寄存器分支
    新增 `w == 8 && a->bits == 16` 守卫（报
    `64-bit operand is not available in 16-bit mode`）。+15 行注释说明
    「寄存器发、内存不发」与「66 必须在 REX 前」。
  - `tests/unit/test_lang_asm.c`：3 条既有断言改字节，新增 12 条正例
    （`bits 16` 9 + `bits 64` 3）与 3 条负例。总数 6822 → **6858**。
  - 新 Golden `lang_desc_rm_prefix`（62 字节，bits 16 段 30 + bits 64 段
    32）+ CMake/用例描述登记；`docs/test-cases.md` 重生成（228）。
  - 文档：ADR-0011（新建，Accepted）、`adr/README.md` 索引、
    `syntax-v0.1.md` §9.6/§9.7、`design-insn-tables.md` §5、FR-71 与
    追踪行、`development-status.md`、`development-log.md`、
    `.ai/bug-log.md`（BUG-012 修复补记）、`.ai/sessions/SESSION-20261118-15.md`。
- **偏离项**
  1. **守卫条件写作 `a->bits == 16` 而非卡内的 `a->bits != 64`**：
     诊断文案固定说「in 16-bit mode」，用 `== 16` 才不会在 `bits 32`
     落地后出现「32 位模式下说 16-bit mode」的错句；现有两种位宽下
     行为等价。
  2. **Golden 为单文件两个位宽段**：iced 复核按 30/32 字节切分分别
     解码（与卡内「两段分别核对」等价）。
  3. ADR 原在「影响范围」引用 `FR-71`，因 FR 要等实现才登记、
     `check_docs.py` 会报「引用了未定义的 FR」，故先在 ADR 去掉该引用，
     实现阶段补 FR-71 与追踪行。
- **实测差异（有意）**：`bits 64` 的 `smsw ax` 与 NASM 不同
  （tatum `66 0F 01 E0`、NASM `0F 01 E0`），`smsw rax` 保留 REX.W 而
  NASM 丢弃——两条都记入 `syntax-v0.1.md` §9.7 的刻意偏离清单（ADR-0011
  决策 3）。
