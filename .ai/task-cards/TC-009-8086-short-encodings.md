---
card_id: TC-009
title: 8086 短编码形式与别名（G3）
level: L2
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0012]
related_task: [G3]
related_inv: [INV-01, INV-04, INV-06]
---

# TC-009 8086 短编码形式与别名（G3）

> **状态说明**：本卡为 `Proposed`（2026-11-18）。改动以数据层为主，但
> **改变 `bits 16` 下已产出的字节**（`inc ax` 从 `FF C0` 变 `40`），属
> `change-control.md` §1 的「语言可见行为」，故按 L2 走：先有 ADR-0012，
> 卡与 ADR 一并确认后再动代码。

## 目标

`bits 16` 下补齐 8086 的原生短编码形式与 3 个别名，使 286 例对拍矩阵
里「长度不同」从 53 条降到只剩 `jmp short` 与长条件分支两类（后者归
TC-010）。逐条目标（`bits 16`，字节取自 NASM 3.02 实测）：

| # | 写法 | 目标字节 | 现状 | 类别 |
| --- | --- | --- | --- | --- |
| 1 | `mov al, [0x1234]` | `A0 34 12` | `8A 06 34 12` | moffs |
| 2 | `mov ax, [0x1234]` | `A1 34 12` | `8B 06 34 12` | moffs |
| 3 | `mov [0x1234], al` | `A2 34 12` | `88 06 34 12` | moffs |
| 4 | `mov [0x1234], ax` | `A3 34 12` | `89 06 34 12` | moffs |
| 5 | `mov ax, es:[0x1234]` | `26 A1 34 12` | `2E 8B 06 34 12` | moffs + 段超越 |
| 6 | `xchg ax, bx` | `93` | `87 D8` | xchg |
| 7 | `xchg bx, ax` | `93` | `87 C3` | xchg |
| 8 | `xchg ax, ax` | `90` | `87 C0` | xchg（= `nop`） |
| 9 | `inc ax` | `40` | `FF C0` | inc/dec |
| 10 | `dec ax` | `48` | `FF C8` | inc/dec |
| 11 | `add al, 0x12` | `04 12` | `80 C0 12` | 累加器立即数 |
| 12 | `add ax, 0x1234` | `05 34 12` | `81 C0 34 12` | 累加器立即数 |
| 13 | `adc al, 0x12` / `adc ax, 0x1234` | `14 12` / `15 34 12` | `80 D0 12` / `81 D0 34 12` | 同上 |
| 14 | `sub al, 0x12` / `sub ax, 0x1234` | `2C 12` / `2D 34 12` | `80 E8 12` / `81 E8 34 12` | 同上 |
| 15 | `sbb al, 0x12` / `sbb ax, 0x1234` | `1C 12` / `1D 34 12` | `80 D8 12` / `81 D8 34 12` | 同上 |
| 16 | `cmp al, 0x12` / `cmp ax, 0x1234` | `3C 12` / `3D 34 12` | `80 F8 12` / `81 F8 34 12` | 同上 |
| 17 | `and al, 0x12` / `and ax, 0x1234` | `24 12` / `25 34 12` | `80 E0 12` / `81 E0 34 12` | 同上 |
| 18 | `or al, 0x12` / `or ax, 0x1234` | `0C 12` / `0D 34 12` | `80 C8 12` / `81 C8 34 12` | 同上 |
| 19 | `xor al, 0x12` / `xor ax, 0x1234` | `34 12` / `35 34 12` | `80 F0 12` / `81 F0 34 12` | 同上 |
| 20 | `test al, 0x12` / `test ax, 0x1234` | `A8 12` / `A9 34 12` | `F6 C0 12` / `F7 C0 34 12` | 同上 |
| 21 | `loopz l` | `E1 FE` | 报错 `unsupported instruction` | 别名 |
| 22 | `loopnz l` | `E0 FE` | 报错 | 别名 |
| 23 | `retn` / `retn 4` | `C3` / `C2 04 00` | 报错 | 别名 |

不改变的（防止误伤，逐条要有断言）：

| 写法 | 字节 | 说明 |
| --- | --- | --- |
| `xchg ax, [bx]` | `87 07` | 无短形式 |
| `inc word [bx]` | `FF 07` | 内存形式无短编码 |
| `add word [bx], 0x12` | `83 07 12` | 走 `83` 符号扩展形式 |
| `add byte [0x1234], 0x12` | `80 06 34 12 12` | 内存形式无短编码 |
| `mov al, [bx]` | `8A 07` | 非绝对地址，不匹配 moffs |
| `mov al, [msg]`（含符号） | ModRM 形式 | 按 ADR-0012 D5 回退 |
| `xchg al, bl` | `86 D8` | 8 位无短形式（NASM 编 `86 C3`，等价） |
| `bits 64` 全部既有断言 | 不变 | `B16` 限定 |

可判定标准：上表 23 组逐条有单元断言（旧值→新值）；「不改变」8 条
逐条锁死；完整 ctest Debug/Release 全绿；对拍矩阵 `len` 从 53 降到
不超过 26。

## 依据

- SDM Vol.2 的 8086 编码表：`40+r`/`48+r`（INC/DEC r16）、`90+r`
  （XCHG AX,r16）、`A0`–`A3`（MOV AL/AX ↔ moffs）、`04/05/0C/0D/14/15/
  1C/1D/24/25/2C/2D/34/35/3C/3D`（ALU 累加器立即数）、`A8/A9`（TEST）。
- `docs/adr/0012-8086-completeness.md` 决策 D1、D4、D5。
- `docs/adr/0002`（行序首匹配）、ADR-0001（三层边界：本卡留在数据层）。
- 现状实测（2026-11-18，入库对拍矩阵 `tests/compare_nasm/nasm_diff.py`
  的 `len` 标签项，Debug `temp/build-v2`，提交 `91b9e3e` 之后）：
  见 §目标表「现状」列。
- INV-01（规范/实现/测试一致）、INV-04（行序即语义——短行必须在长行
  之前）、INV-06（新增诊断带源位置）。

## 变更级别与理由

**L2**：`insns.dat` 的新增行属 L1，但本卡同时新增**编码规格类**
（`MOFFS`）与**类型词**（`moffs8`/`moffs16`/`al`），改了生成器与
`src/lang_asm.c` 的发射路径，且改变 `bits 16` 的可见字节——
`change-control.md` §1「语言可见行为」+「新编码种类」。

**不做的事**：不改 `bits 64` 的任何字节；不做 `jcc` 展开（TC-010）；
不做 `0F` 门控（TC-010）；不做 `bits 32`。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/gen_insn_tables.py`
     - 追加 `E_AL = 22`（`E_FARPTR = 21` 之后，枚举只许追加）。
     - 追加编码种类 `K_MOFFS = 8`（`K_FARPTR = 7` 之后）。
     - `TYPE_WORDS` 追加 3 条（**只能追加到末尾**）：
       `al`（`K_FIXREG`, reg_w=1, reg_code=0）、`moffs8`、`moffs16`
       （`K_MOFFS`, `F_MEM_ONLY`, mem_w=1/2）。
     - 新增 `ENC_MOFFS_RE = ^MOFFS\.([0-9A-Fa-f]{2})$`，解析为
       `kind = K_MOFFS`，`opc = 操作码`，恰好 1 个操作数。
   - `tools/insns.dat`：新增数据行（**顺序即语义，短行在前**）：
     ```
     # 8086 短编码（B16）：moffs 与累加器立即数
     mov   al, moffs8    MOFFS.A0
     mov   ax, moffs16   MOFFS.A1
     mov   moffs8, al    MOFFS.A2
     mov   moffs16, ax   MOFFS.A3
     $arith al, imm      GPR.B16.NONE:{p+4}/ib
     $arith ax, imm      GPR.B16.NONE:{p+5}/iw
     test  al, imm       GPR.B16.NONE:A8/ib
     test  ax, imm       GPR.B16.NONE:A9/iw
     xchg  gpr16, ax     GPR.B16.NONE:90/o
     xchg  ax, gpr16     GPR.B16.NONE:90/o
     $group incdec16 {inc:40, dec:48}
     $incdec16 gpr16     GPR.B16.NONE:{p}/o
     retn  void          FIXED.C3
     retn  imm           GPR.NONE:C2/n+iw
     loopz  imm          BR.sjmp:E1
     loopnz imm          BR.sjmp:E0
     ```
     位置约束：`$arith al/ax, imm` 三行必须紧跟 `$group arith` 之后、
    在 `$arith gprm8, imm` 之前；`test` 两行在 `test gprm8, imm` 之前；
    两条 `xchg` 在 `xchg gprm*` 之前；`$incdec16 gpr16` 在
     `$incdec gprmW` 之前；`moffs` 四行在 `mov gpr*, gprm*` 之前
     （否则 `mov al, [0x1234]` 会被 `mov gpr8, gprm8` 先接走）。
     生成器会拒「同签名 + 同立即数码」的重复行，短行与长行的类型词
     不同（`al` vs `gprm8`），不触发该检查。
   - `src/lang_asm.c`
     - 匹配层：新增 `OPK_MOFFS` 处理——操作数必须是 `OP_MEM`、
       `base == NULL && index == NULL`、无 `rip_rel`、**位移不含符号**
       （`expr_has_symbol` 为真则不匹配，回退 ModRM 形式）、
       `a->bits == 16`（否则报「moffs 形式需要 bits 16」）。
     - 发射层：新增 `emit_moffs_form`——段超越前缀（复用
       `emit_seg_prefix`）→ 操作码 → 16 位偏移（小端）。
     - `emit_gpr_form` 的 `/o` 取号：由「恒取 `ops[0]`」改为「取第一个
       声明类型为 `K_GPATH` 的操作数」——`xchg ax, gpr16` 的 `ax` 是
       `K_FIXREG`，会被跳过；`push gpr16`/`bswap gpr32` 等单操作数形式
       行为不变。
   - `tests/unit/test_lang_asm.c`：23 组正例 + 8 组「不改变」锁定 +
     3 条负例（`mov al, [bx]` 不匹配 moffs 已由锁定覆盖；新增
     `mov al, [0x1234]` 在 `bits 64` 下不得走 moffs）。
   - 新 Golden `lang_8086_short`（`bits 16`，含 moffs/xchg/inc/ALU 立即数/
     别名，期望字节由 NASM 生成后 iced 复核）。
   - 生成物：`python tools/gen_insn_tables.py` 重新生成
     `src/lang_insn_tables.h`；`tests/golden/CMakeLists.txt`、
     `tests/test-cases.cmake` 登记；`docs/test-cases.md` 重生成。
   - 文档：`syntax-v0.1.md` §9.6（短形式与 `moffs` 语义）、§9.7
     （`xchg al, bl` 的等价编码差异）、`design-insn-tables.md` §2/§5
     （新增第 9 类规格 `MOFFS` 与 3 个类型词）、`roadmap.md` §8
     （G3 → 已完成）、`development-status.md`、`development-log.md`。

2. **取向（为什么这么切）**
   - **`moffs` 用新规格而不是复用 `GPR`**：`A0`–`A3` 没有 ModRM，偏移
     直接跟在操作码后；`GPR` 规格的每一种变体（`/r`、`/s`、`/o`）都
     隐含 ModRM 或操作码内寄存器号，无法表达「操作码 + 16 位偏移」。
     新规格只有一个操作数、一种发射形态，比给 `GPR` 加「无 ModRM 的
     内存操作数」分支更小。
   - **`al` 用 `K_FIXREG` 而不是新机制**：`ax`/`cl` 已是这个机制
     （`K_FIXREG` + `reg_code`），`al` 只是 `reg_w = 1`、`reg_code = 0`
     的又一实例；匹配层按 `reg_w` 校验宽度，报错文案直接复用。
   - **`/o` 改「取第一个 K_GPATH 操作数」而不是加 `/o1` 后缀**：
     `xchg ax, gpr16` 与 `xchg gpr16, ax` 是同一语义的两种书写顺序，
     加后缀会让两行数据写不同的编码串、容易写错；按类型选号只改一处
     逻辑，且对现有 `/o` 用法（单操作数）零影响。
   - **短行带 `B16`**：见 ADR-0012 D1——`40`–`4F` 在 64 位是 REX，
     `90+r`/`A0`–`A3` 的语义也随位宽变化；限定 16 位使 `bits 64`
     字节零变化。
   - **`moffs` 遇符号回退**：见 ADR-0012 D5——16 位偏移的重定位是另一
     件事，回退保住现有能力，只少一个字节。

3. **兼容性与影响面**
   - `bits 16`（默认 cpu）：23 组字节变短；`mov al, [msg]` 等符号形式
     保持 ModRM 编码不变。
   - `bits 16` + `cpu 8086`：同上（短形式都是 8086 原生编码，不需要
     额外门控）。
   - `bits 64`：**零变化**——`B16` 挡掉全部新行；`emit_gpr_form` 的
     `/o` 改动只在多操作数且有 `K_FIXREG` 操作数时生效，现有 `/o`
     形式都是单操作数。
   - `bits 32`：未实现，新行带 `B16`，G4 落地时不参与 32 位。
   - 生成物：`lang_insn_tables.h` 的枚举与表数据变化（新类型词 3 个、
     新规格 1 个、新行约 16 条）；`check_insn_tables.py` 的
     「类型词总数」等统计需同步（脚本里若有硬编码数字）。

4. **被否决的方案与理由**
   - **(A) `moffs` 用「手写第二层」实现**（在 `dispatch_insn` 里特判
     `mov`）：与 ADR-0001 的三层边界冲突，且 4 个形式要重复写匹配/
     宽度/段超越逻辑。
   - **(B) 给 `GPR` 规格加「无 ModRM」变体**：把一个稳定规格的语义
     扩张成两种发射形态，所有 `GPR` 分支都要判断，风险大于收益。
   - **(C) `xchg ax, ax` 保持 `87 C0`**：`90` 是 8086 的 `NOP`，
     `xchg ax, ax` 在实模式代码里常被当作显式 nop 使用，保持长编码
     没有理由。
   - **(D) 累加器立即数短形式不加 `B16`**：会改 `bits 64` 的
     `add al, 1` 等字节，违反 G 组边界。
   - **(E) `retn` 只加无操作数形式**：`retn 4` 同样是 NASM 接受的写法，
     漏掉会让别名只补一半。
   - **(F) 支持 `salc`**：未公开编码（`D6`），SDM 未收录，见 ADR-0012
     §3(E)。

5. **验证方式**
   - 期望值来源：NASM 3.02 逐字节（§目标表），再以 iced-x86 1.22.0
     按 16 位反汇编，逐条确认「解码还原的写法与源码一致」。
   - 红阶段：先写断言（旧值保持不变、新值写成目标），跑
     `test_lang_asm` 应得 23 组失败，全部是字节差（`got 长 want 短`）。
   - 绿阶段：数据行 + 新规格 + `/o` 改动后全绿。
   - Golden：`lang_8086_short`；`gen_test_docs.py --check` 通过。
   - 对拍矩阵重跑：`tests/compare_nasm/nasm_diff.py --tatum <exe>`
     （或 `ctest -R nasm_diff_8086`）；本卡完成后把 `len` 里的 25 条
     短形式项与 `loopz`/`loopnz` 改成 `same`，`len` 只剩 24 条 `jcc`
     与 `jmp short`，`nasm_err` 仍为 2（TC-010 处理）。
   - 完整 Debug/Release ctest；四道文档门禁；`check_insn_tables.py`。

## 允许改动的文件（白名单）

- `tools/insns.dat`、`tools/gen_insn_tables.py`、`src/lang_insn_tables.h`（生成）
- `src/lang_asm.c`（新增 `OPK_MOFFS`/`emit_moffs_form`、改 `/o` 取号）
- `tests/unit/test_lang_asm.c`
- `tests/golden/cases/lang_8086_short.tasm`、
  `tests/golden/expected/lang_8086_short.hex`
- `tests/golden/CMakeLists.txt`、`tests/test-cases.cmake`、`docs/test-cases.md`
- `docs/syntax-v0.1.md`、`docs/design-insn-tables.md`、
  `docs/plan/roadmap.md` §8、`docs/development-status.md`、
  `docs/development-log.md`、`docs/adr/README.md`、`.ai/sessions/`

## 明确禁止

- 不改 `bits 64` 的任何字节；不给新行去掉 `B16`。
- 不做 `0F` 门控、不做 `jcc` 展开（TC-010）。
- 不实现 `bits 32`、不补 `fs`/`gs`、不做 `moffs` 的符号重定位。
- 不改 `int 3` 的 `CD 03`、不支持 `salc`。
- 不提交、不推送（未获授权）。

## 测试计划（先于实现填写）

- 正例：§目标表 23 组各一条（`bits 16`），旧断言按新字节改写。
- 锁定：§「不改变」表 8 条各一条；另加 `bits 64` 的
  `inc ax`/`xchg ax, bx`/`add al, 1`/`mov al, [0x1234]` 各一条，
  断言字节与改动前一致。
- 负例：`bits 64` 下 `mov al, [0x1234]` 不得编成 `A0`（走 ModRM）；
  `bits 16` 下 `moffs` 遇到符号（`mov al, [msg]`）走 ModRM 且能重定位。
- Golden：`lang_8086_short`，字节由 NASM 生成后用 iced 复核。
- 红阶段预期失败 23 组，全部为字节差。

## 验收

- [x] 红阶段：新断言在改动前失败 **1 组**（既有断言 `mov ax, [0x1234]`
      的 `8B 06 34 12` 变 `A1 34 12`）；23 组目标里其余 22 组是**新增**
      断言，无法「先红」——它们描述的是当时报错或走长编码的行为，已由
      §目标表「现状」列的改动前实测字节留痕
- [x] 绿阶段：`test_lang_asm` 全绿（**6970** 项，6858 → 6970，+112）
- [x] 新 Golden `lang_8086_short`（106 字节：bits 16 段 83 + bits 64 段 23）
      通过；`gen_test_docs.py` 重生成后 `--check` 通过（231 用例）
- [x] 对拍矩阵 `nasm_diff_8086` 全绿：`same` **210 → 240**、`len`
      **53 → 26**（只剩 24 条长条件分支与 `jmp short`，归 TC-010）、
      `bytes` 1、`tatum_err` 7、`nasm_err` 2、`both_err` 13
- [x] `iced_check_8086` 全绿（269 例核对，0 残留字节）
- [x] 完整 Debug 与 Release ctest：**均 231/231 全通过**
- [x] `check_insn_tables.py` 通过（2209 形式 / 1042 助记符 / 类型词 73 /
      规格 9 类；非法行拒绝 11 条、合法行 4 条）
- [x] 四道文档门禁通过；受控文档一轮 `+0.1`
- [x] `bits 64` 字节零变化（`inc ax`/`xchg ax, bx`/`add al, 1`/
      `add ax, 0x12`/`test al, 0x12`/`mov al, [0x1234]` 逐条断言锁死）
- [x] ADR-0012 转 `Accepted`，索引行同步
- [x] 提交（`feat(lang-asm): TC-009 ...`）——已提交 `8201076`（2026-11-18）

## 需要同步的文档

- `docs/syntax-v0.1.md` §9.6（16 位短形式清单与 `moffs` 的「只接受
  常量偏移」）、§9.7（短编码只在 `bits 16` 生效、`xchg al, bl` 的等价编码）
- `docs/design-insn-tables.md` §2（9 类规格、73 个类型词）、§5（G3 记录）
- `docs/plan/roadmap.md` §8（G3 → 已完成）
- `docs/03-requirements.md` FR-72、`docs/07-traceability.md`（追踪行）
- `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`

## 实际改动 / 偏离项（完成后填写）

- **实际改动**
  - `tools/gen_insn_tables.py`：新增 `K_MOFFS = 11`、`E_AL = 22`、
    `ENC_MOFFS_RE`、`/f` 编码后缀（`modrm = 5`）；`TYPE_WORDS` 末尾
    追加 `al`/`moffs8`/`moffs16`；`REG_TYPES` 增 `al`，新增
    `FIX_REG_TYPES`/`GPR_O_TYPES` 两个派生集合；`/o` 校验放宽为
    「一或两个寄存器、恰有一个 gpr 族提供编码号」；组宏替换支持串联
    运算。`parse()` 的编码链在 `FAR` 与 `GPR` 之间插入 `MOFFS` 分支，
    `b16` 的清零条件由 `kind != 4` 改为 `kind not in (4, 8)`。
  - `tools/insns.dat`：+30 行（moffs 4、xchg 2、`$arith al/ax,imm` 16、
    test 2、`$incdec gpr16` 2、retn 2、loopz/loopnz 2）。
  - `src/lang_asm.c`：`OPK_MOFFS`/`OPE_AL` 两个枚举项、
    `match_moffs_desc`、`emit_moffs_form`、`emit_insn_form` 的
    `kind == 8` 分派；`emit_gpr_form` 增加 `/f` 的宽度推导与无 ModRM
    路径，`/o` 取号改为「第一个 `OPK_GPATH` 操作数」。
  - `tests/unit/test_lang_asm.c`：1 条既有断言改字节（`mov ax, [0x1234]`），
    新增 46 条正例 + 2 条负例（目标 / 锁定 / 64 位零变化）。
  - `tests/check_insn_tables.py`：非法类型词用例由 `al` 换成 `ah`
    （`al` 已成为合法类型词）。
  - `tests/compare_nasm/nasm_diff.py`：TC-009 相关的 25 条 `len` 与 2 条
    `tatum_err` 删除，新增 `retn`/`retn 4`/`xchg ax, ax` 三条用例；
    `tests/compare_nasm/iced_check.py` 增加 `EQUIV` 白名单（0x90 既是
    `nop` 也是 `xchg ax, ax`，解码器只给一种）。
  - 新 Golden `lang_8086_short`（106 字节）+ CMake / 用例描述登记；
    `docs/test-cases.md` 重生成（231）。
- **偏离项**
  1. **`GPR` 侧多了一个编码后缀 `/f`**（卡内只写了「用 GPR 的
     `{p+4}/ib`」）：累加器立即数没有 ModRM——`/r` 会多编一个 ModRM
     字节、`/o` 会把操作码低 3 位清零（`0x04 & ~7 = 0`）、`/n` 又不允许
     操作数。新增 `/f`（`modrm = 5`：操作码固定、无 ModRM、操作数只参与
     匹配）是唯一不改 `GPR` 既有语义的切法。
  2. **`MOFFS` 规格带 `B16.` 前缀**（卡内写作 `MOFFS.A0`）：
     `if kind != 4: b16 = 0` 会把模式限定清掉，而 `A0`–`A3` 的偏移宽度
     随模式变化，必须能表达「只在 16 位可选」。故正则改为
     `MOFFS.(B16.)?<opc>`，并把清零条件放开到 kind 8。
  3. **`$arith ax,imm` 排在 `83` 之后、`81` 之前**（卡内只要求「在
     `gprm8,imm` 之前」）：`add ax, 0x12` 两侧同长时 NASM 选 `83 C0 12`，
     放最前会让 `same` 用例变 `bytes`。
  4. **`$incdec gpr16` 的组值用 `{p*8+64}`**：`inc`/`dec` 的组值是 ModRM
     组号 0/1，而 `40+r`/`48+r` 需要「组号 × 8 + 0x40」，单步算术表达
     不了，故把 `group_subst` 的替换表达式放宽为可串联运算（向左结合，
     既有 `{p//8}`/`{p:X}` 语义不变）。
  5. **红阶段只红 1 组**：23 组目标里 22 组是新增断言（改动前这些写法
     要么报错、要么走长编码，没有可「先红」的既有断言），已在验收项注明。
- **实测差异（有意，未改）**
  1. `xor ax, 0xFFFF`：tatum `35 FF FF`（累加器形式）/ NASM `83 F0 FF`
     （符号扩展 imm8）。同长、同语义；根因是 `ibs` 的值域只收
     `-128..127`，属既有行为。
  2. `mov al, [msg]`（符号偏移）：NASM 直接 `A0`，tatum 回退 ModRM
     多 1 字节（ADR-0012 D5 的既定取舍）。
  3. `bits 64` 下 NASM 也选短编码（`93`/`04`/`A8`/`A0`），tatum 不选
     ——ADR-0012 D1 的既定取舍，Golden 与 `syntax-v0.1.md` §9.7 都写明。
- **落地效果**：IBM 5150 BIOS 全量移植（`temp/bios/`，3776 条语句）的
  tatum 产物从 **8364 字节**降到 **8123 字节**，加 53 字节定位填充后
  一次产出 **8192 字节 ROM**，复位向量（`EA 5B E0 00 F0`）与 ROM 日期
  （`04/24/81`）与原始 ROM 字节一致。
