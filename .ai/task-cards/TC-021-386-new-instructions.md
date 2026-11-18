---
card_id: TC-021
title: 80386 阶段二：386 新增指令（S2）
level: L2
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0021]
related_task: [G4]
related_inv: [INV-01, INV-03, INV-06]
---

# TC-021 80386 阶段二：386 新增指令（S2）

> **状态说明**：本卡 `Done`（2026-11-18 用户「继续」指令后开工并收口）。
> 定为 L2 的依据（`change-control.md` §1）：①「语言可见行为」——
> 10 个此前 `unsupported instruction` 的助记符开始可编，`pushf` 在
> `bits 64` 的字节从 `66 9C` 变 `9C`（修既有 bug）；②「生成物契约」——
> `FIXED` 支持组合模式前缀会重写 `src/lang_insn_tables.h`
> （形式 2237 → 约 2250）。不改语法结构。

## 目标

补完 ADR-0020 §1.1 的 **S2**：386 引入、8086/80186/286 没有的助记符。
全部以 NASM 3.02 实测为基准（`bits 16` + `cpu 386`，另加 `bits 64`）：

| 源码 | 期望字节 |
| --- | --- |
| `shld ax, bx, 4` | `0F A4 D8 04` |
| `shld ax, bx, cl` | `0F A5 D8` |
| `shld eax, ebx, 4` | `66 0F A4 D8 04` |
| `shld eax, ebx, cl` | `66 0F A5 D8` |
| `shld word [bx], ax, 4` | `0F A4 07 04` |
| `shld dword [bx], eax, cl` | `66 0F A5 07` |
| `shrd ax, bx, 4` | `0F AC D8 04` |
| `shrd eax, ebx, cl` | `66 0F AD D8` |
| `shld ax, bx, 200` | `0F A4 D8 C8`（imm8 不受符号约束） |
| `pushad` / `popad` | `66 60` / `66 61` |
| `pushfd` / `popfd` | `66 9C` / `66 9D` |
| `pushfw` / `popfw` | `9C` / `9D` |
| `pusha` / `popa` / `pushf` / `popf` | `60` / `61` / `9C` / `9D`（不变） |
| `lfs ax, [bx]` / `lfs eax, [bx]` | `0F B4 07` / `66 0F B4 07` |
| `lgs ax, [bx]` / `lgs eax, [bx]` | `0F B5 07` / `66 0F B5 07` |
| `lss ax, [bx]` / `lss eax, [bx]` | `0F B2 07` / `66 0F B2 07` |
| `lfs ax, far [bx]` | `0F B4 07`（`far` 冗余，允许） |
| `insd` / `outsd` | `66 6D` / `66 6F` |
| `smsw eax` / `lmsw ax` | `66 0F 01 E0` / `0F 01 F0`（已可用，补断言） |

`bits 64`（无 `cpu` 限制）：

| 源码 | 期望 |
| --- | --- |
| `shld rax, rbx, 4` | `48 0F A4 D8 04` |
| `shrd rax, rbx, 8` | `48 0F AC D8 08` |
| `lfs rax, [rbx]` / `lgs eax, [rbx]` / `lss rax, [rbx]` | `48 0F B4 03` / `0F B5 03` / `48 0F B2 03` |
| `insd` / `outsd` | `6D` / `6F` |
| `pushf` / `popf` | `9C` / `9D`（**修既有 bug**，原为 `66 9C`） |
| `pushfw` / `popfw` | `66 9C` / `66 9D` |
| `pusha` / `popa` / `pushad` / `popad` / `pushfd` / `popfd` | 报错 `not available in 64-bit mode`（修既有 bug：`pusha` 原本静默发 `66 60`） |

## 不变式

1. `bits 16` 的既有 16 位字节零变化（除 `pushf` 系按上表**只在 64 位**
   变）。
2. `pusha`/`popa`/`pushf`/`popf`/`insw`/`outsw` 在 `bits 16` 下字节不变。
3. `nasm_diff_8086`（303 例）与 `iced_check_8086`（276 例）零 mismatch。
4. `cpu 8086` 下 `shld`/`shrd`/`lfs`/`lgs`/`lss`/`pushad`/`pushfd`/`insd`
   全部报 386 门控错，不静默发字节。
5. `0x66` 仍只有 `want_size_prefix()` 一个判据；32 位门控仍是
   `width_needs_i386()` 三处共用（ADR-0020 D1/D2 不退化）。
6. `cl` 尾操作数不进 ModRM，`shld` 的 reg 字段取中间那个 GPR。

## 改动清单

| 文件 | 改动 |
| --- | --- |
| `tools/gen_insn_tables.py` | `ENC_FIXED_RE` 前缀组改「零个或多个」+ 注释；`FIXED` 解析从集合取 |
| `tools/insns.dat` | `shld`/`shrd` 四行、`lfs`/`lgs`/`lss` 六行、`pushad` 族八行、`insd`/`outsd` 两行、`pusha`/`popa`/`pushf`/`popf` 四行修正 |
| `src/lang_insn_tables.h` | 重生成 |
| `src/lang_asm.c` | `emit_gpr_form` 的 `last` 跳过尾部 `cl` |
| `tests/unit/test_lang_asm.c` | S2 正例 / 负例 / 门控 / 不变式 |
| `tests/check_insn_tables.py` | 组合前缀的合法与非法行 |
| `docs/syntax-v0.1.md` §9.6/§9.7 | 386 新增指令小节的字节表；缺口收窄到 S3/S4/S5 |
| `docs/adr/README.md` | ADR-0021 索引行 |
| `docs/design-insn-tables.md` §5 | 实施记录（`FIXED` 组合前缀 + `cl` 尾操作数） |
| `docs/development-{status,log}.md`、`.ai/sessions/` | 状态与批次记录 |

## 验收

- [x] §目标表 30 条字节全部与 NASM 3.02 一致
- [x] `bits 16` 既有 16 位字节零变化；`bits 64` 只有 `pushf`/`popf` 按表变化
- [x] `bits 64` 的 `pusha`/`popa`/`pushad`/`popad`/`pushfd`/`popfd` 报错
- [x] `cpu 8086` 下 S2 助记符全部报门控（8086 走映射级「`0F` 不存在」，286 走 `requires i386`）
- [x] `check_insn_tables.py` 通过（形式 2237 → **2252**、助记符 1043 → **1056**、类型词 76 不变）
- [x] `test_lang_asm` 全绿（7430 → **7538**）
- [x] `nasm_diff_8086` 303 例、`iced_check_8086` 276 例零 mismatch
- [x] 完整 Debug 与 Release ctest 各 232/232 通过
- [x] 四道文档门禁通过；受控文档一轮 `+0.1`
- [x] ADR-0021 转 `Accepted`，`docs/adr/README.md` 索引行同步
- [x] 提交（`feat(lang-asm): TC-021 80386 新增指令`）——`59e46f3`

## 推迟项

| 项 | 原因 |
| --- | --- |
| `push imm32` | 卡在「立即数宽度择优」（ADR-0020 §7） |
| `bits 32` 下的 `pusha` = `66 60` | S5（G4）落地时一起验证 |
| `mov cr/dr/tr` | S3，需新的操作数类别 |
| 32 位地址（`[eax]`、SIB） | S4 |

## 实际改动 / 偏离项

**实际改动**（相对本卡「改动清单」）：

| 文件 | 实际改动 |
| --- | --- |
| `tools/gen_insn_tables.py` | `ENC_FIXED_RE` 前缀组由单值改「零个或多个」；`FIXED` 解析改集合查找；注释补组合语义 |
| `tools/insns.dat` | `shld`/`shrd` 四行（`btc` 之后）、`lfs`/`lgs`/`lss` 三行（`les`/`lds` 之后）、`pushad` 族八行与 `pusha`/`popa`/`pushf`/`popf` 四行修正、`insd`/`outsd` 两行；区块头注释随之改写 |
| `src/lang_insn_tables.h` | 重生成：1056 助记符 / 2252 形式 |
| `src/lang_asm.c` | `emit_gpr_form` 的 `last` 跳过尾部 `cl`；`emit_insn_form` 的 `far` 循环补 `(unsigned)`（消 C4018 告警） |
| `tests/unit/test_lang_asm.c` | S2 正例 34、负例 11、门控 9（54 条断言，每条计 2 次检查：7430 → 7538） |
| `tests/check_insn_tables.py` | `o32.n64` 合法用例、`o32.m32` 非法用例（13 非法 / 8 合法 → 14 / 9） |

**偏离项（5 处）**：

1. **`lfs`/`lgs`/`lss` 各一行 `gprW,mfarld`（不是 6 行）**：`gprW` 带
   `F_NO_BYTE`，已覆盖 16/32/64 且排除 `al`。先按 6 行写完实测
   `lfs rax, [rbx]` 报 `operand 1 of 'lfs' must be a 16-bit general
   register`（缺 64 位段），改用 `gprW` 后一行即够（形式 2255 → 2252）。
2. **`bits 64` 的负例不写 `cpu 386`**：两者本身冲突，会先报
   「386 不能执行 64 位代码」，盖住 `n64` 的判定。
3. **顺手消掉一条 C4018 告警**：TC-020 引入的 `far` 循环
   `i < ol->n`，改 `(unsigned)ol->n`。
4. **`bits 64` 的 6 条拒绝文案与 NASM 不同但同为拒绝**：NASM 是
   `not supported in 64-bit mode` / `not valid with 32-bit operand
   size`，tatum 统一用 `is not available in 64-bit mode`（TC-014 的
   `n64` 口径）。
5. **`cpu 8086` 的文案沿用映射级口径**：`shld`/`lfs` 报「requires 80286
   or later (0F-prefixed opcodes do not exist on the 8086)」、`cpu 286`
   才报 `requires i386`。与 `bt` 等既有 386 指令一致，未改。

**验证**：30 条写法 × `bits 16`/`bits 64` 逐例独立目录与 NASM 3.02
对拍，字节零差；`nasm_diff_8086` 303 例（`same` 279 / `bytes` 1 /
`tatum_err` 8 / `both_err` 15 / mismatch 0）与 `iced_check_8086`
276 例（27 跳过）零 mismatch；Debug/Release ctest 各 232/232。
