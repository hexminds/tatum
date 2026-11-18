---
card_id: TC-026
title: 短形式与立即数宽度择优
level: L2
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0025]
related_task: [P8]
related_inv: [INV-01, INV-03, INV-06]
---

# TC-026 短形式与立即数宽度择优

> **状态说明**：本卡 `Done`（用户 2026-11-18 在「下一步」卡片中
> 选「短形式择优（推荐）」授权开工，同日收口）。
> 定为 L2 的依据（`change-control.md` §1）：①「编码字节」——`bits 16`
> 的 `push 0xFFFF`、`add ax, 0xFFFF` 等按补码写的立即数改走 imm8 短
> 形式，`bits 32`/`bits 64` 的 12 类写法各少 1 字节；②「语言可见
> 行为」——`push 0x80000000` 在 `bits 64` 由报错变合法（NASM 同）；
> ③「生成物契约」——`push imm` 的 `68` 由三行模式旗标合并为一行 `iz`。

## 目标

让「更短且等价」的编码在正确的时候被选中，基准仍是 NASM 3.02
（`-f bin`）。三类根因见 ADR-0025 §1，目标写法与字节：

| 源码 | 模式 | 现状 | 目标字节 |
| --- | --- | --- | --- |
| `add al, 1` | `bits 32`/`64` | `80 C0 01` | `04 01` |
| `add ax, 0x1234` | `bits 32`/`64` | `66 81 C0 34 12` | `66 05 34 12` |
| `add ax, 0xFFFF` | 全三模式 | `05 FF FF` / `66 81 C0 …` | `83 C0 FF` / `66 83 C0 FF` |
| `test al, 1` | `bits 32`/`64` | `F6 C0 01` | `A8 01` |
| `test ax, 0x1234` | `bits 32`/`64` | `66 F7 C0 34 12` | `66 A9 34 12` |
| `inc ax` / `dec ax` | `bits 32` | `66 FF C0` / `66 FF C8` | `66 40` / `66 48` |
| `inc ax` / `dec ax` | `bits 64` | `66 FF C0` / `66 FF C8` | 不变（`40` 是 REX） |
| `shl al, 1` | `bits 32`/`64` | `C0 E0 01` | `D0 E0` |
| `shl ax, 1` | `bits 32`/`64` | `66 C1 E0 01` | `66 D1 E0` |
| `shl eax, 1` | `bits 32`/`64` | `C1 E0 01` | `D1 E0` |
| `shl rax, 1` | `bits 64` | `48 C1 E0 01` | `48 D1 E0` |
| `xchg ax, cx` | `bits 32`/`64` | `66 87 C8` | `66 91` |
| `xchg ax, ax` | `bits 32`/`64` | `66 87 C0` | `66 90` |
| `push 0xFFFF` | `bits 16` | `68 FF FF` | `6A FF` |
| `push 0xFF80` | `bits 16` | `68 80 FF` | `6A 80` |
| `push 0xFFFFFFFF` | `bits 32`/`64` | `68 FF FF FF FF` / 报错 | `6A FF` |
| `push 0x80000000` | `bits 64` | 报错 | `68 00 00 00 80` |
| `push 0x10000` | `bits 16` | 报错 | 报错（保持，不截断） |
| `push 0x12345678` | `bits 16` | 报错 | 报错（保持，不截断） |

## 不变式

1. **`bits 16` 的既有字节只在「按补码写的立即数」上变化**（ADR-0025
   D2 的后果）；其余写法必须逐一核对不变。`bits 16` 的短形式本来就
   可用，去 `B16` 不得改变它们的字节。
2. **超宽立即数仍报错**：`imm8_ext_fits()` 只是第二条判据，第一条
   `disp_fits(v, W'*8)` 保证 `push 0x10000`（`bits 16`）、
   `push 0x12345678`（`bits 32`）不被静默截断。
3. `inc`/`dec` 的 16 位形式在 `bits 64` **必须仍回落到 `FF /0`**
   （`40` 是 REX），改用 `N64` 而不是删掉旗标。
4. `n1` 的语义不变（末尾操作数须为常量 1、不发立即数字节），只是不再
   要求 `B16` 限定。
5. 同签名 + 同立即数码的行不得重复（生成器的重复行检查）；`D0` 与
   `C0` 靠立即数码（`n1` 秩 0）区分，`D1` 与 `C1` 同理。
6. `imm8_ext_fits()` 的 `width` 单位是**字节**（`gw`），内部取
   `min(width, 4)`；`gw == 0` 时退回 `value_fits(v, 8, true)`。
7. `iz` 的 `sgn` 改为 `false` 后，`mov gprW, imm` 的既有字节不得变化
   （负数与无符号高位写法原本就都放行，只有 `0x80000000..0xFFFFFFFF`
   这一段放宽）。

## 设计要点

| 项 | 落法 |
| --- | --- |
| 短形式去 `B16` | 11 条数据行（见 ADR-0025 D1 表），`$incdec gpr16` 用 `N64` |
| `ibs` 值域 | 新增 `imm8_ext_fits(v, width)`，`insn_imm_selectable` 与 `emit_insn_form` 两处同用 |
| `push` 的 `68` | 三行合一 `GPR.NONE:68/n+iz`，删 `B16`/`B32`/`B64` 三行 |
| `iz` 的符号性 | `sgn = (width == 8)` → `sgn = false` |
| `n1` 说明 | `insns.dat` 头部与生成器注释去掉「只能用 B16 限定」 |

## 改动清单

- `tools/insns.dat`：11 条短形式行的旗标、`push imm` 的 `68` 三行合一、
  头部注释。
- `tools/gen_insn_tables.py`：`n1` 的校验说明（若该限制写在校验里，
  改为只要求「常量 1」）。
- `src/lang_asm.c`：`imm8_ext_fits()`、`insn_imm_selectable()` 的
  `IBS` 分支、`emit_insn_form()` 的 `ibs` 分支与 `iz` 的 `sgn`。
- `src/lang_insn_tables.h`：重新生成（`first_form` 会整体位移）。
- `tests/unit/test_lang_asm.c`：新增三模式的短形式与 `push` 值域用例。
- `tests/compare_nasm/nasm_diff.py` 与 `iced_check.py`：核对受影响的
  既有用例标签（`push 0x1234`、`add ax, 0x1234` 等不受影响；若有
  `EXPECT` 需要改，必须写明理由）。
- 文档：`docs/syntax-v0.1.md`（§9.6 的短形式与立即数说明）、
  `docs/design-insn-tables.md`（`ibs`/`iz` 语义）、
  `docs/03-requirements.md`（若有 FR 措辞受影响）、
  `docs/07-traceability.md`、`docs/development-status.md`、
  `docs/development-log.md`、`docs/plan/roadmap.md`（P8 收口段）。

## 验收

- [x] `bits 32`/`bits 64` 的 12 类写法与 NASM 逐字节一致。
- [x] `bits 16` 的 `push 0xFFFF`/`0xFF80`、`add ax, 0xFFFF` 与 NASM
      一致；`push 0x10000`/`0x12345678` 仍报错。
- [x] `inc ax`/`dec ax` 在 `bits 64` 仍为 `66 FF C0`/`66 FF C8`。
- [x] `test_lang_asm` 全过，新增用例覆盖三模式（7810 → **7886**）。
- [x] `nasm_diff_8086` 与 `iced_check_8086` 零 mismatch（306 / 276 例，
      标签一个都没改——`bits 16` 的矩阵用例全部不受影响）。
- [x] Debug/Release `ctest` 全过（各 **232/232**）。
- [x] 四道文档门禁全绿。

## 实际改动

| 文件 | 改了什么 |
| --- | --- |
| `tools/insns.dat` | 13 条短形式行去 `B16`（`$arith al/ax,imm`、`test al/ax,imm`、`xchg gpr16,ax` 两行、`$shift4`/`$rot`/`sal` 的 `D0`/`D1`）；`$incdec gpr16` 改 `N64`；`push imm` 的 `68` 三行合一为 `GPR.NONE:68/n+iz`；头部注释重写（`B16`/`B32`/`n1`/`ibs` 四段） |
| `tools/gen_insn_tables.py` | `B16`/`B32`/`B64` 说明改写（明确「不要用它们表达宽度随模式」）、`ibs`/`n1` 的值域与模式说明 |
| `src/lang_asm.c` | 新增 `imm8_ext_fits()` 与 `imm_target_width()`；`insn_imm_selectable()` 的 `IBS` 分支改用前者；`emit_insn_form()` 的 `ibs` 分支改为自判（新增 `skip_check` 跳过统一 `check_value`）；`iz` 的 `sgn` 改 `false`；宽度守卫前为 `iz` 补模式默认宽度 |
| `src/lang_insn_tables.h` | 重新生成：2265 → **2263** 形式 |
| `tests/unit/test_lang_asm.c` | 更新 5 条受影响的既有断言（`shl rax,1`/`rol al,1`/`bits 64` 的 `xchg`/`add al,1`/`test al,0x12`）；新增 TC-026 段 30 正例 + 2 负例（7810 → 7886） |
| `tests/golden/cases/lang_8086_short.tasm` | `bits 64` 段说明改写（不再是「B16 挡掉全部新行」） |
| `tests/golden/expected/lang_8086_short.hex` | 106 → **103** 字节（`66 93`/`04 01`/`A8 12` 替掉三处长形式） |
| `docs/adr/0025-short-form-selection.md` | 新建（Accepted） |
| `docs/adr/README.md` | 索引加 ADR-0025 |
| `docs/syntax-v0.1.md` | 立即数形式选择（符号扩展判据）、§9.6 短编码段开头、`D0`/`D1` 段、§9.7 的「只在 bits 16 生效」整条改写 |
| `docs/design-insn-tables.md` | 数据流行数、`ibs`/`iz` 语义、原「对 NASM 的两处差异」第 1 条标注已修、新增 §5 实施记录小节 |
| `docs/03-requirements.md` | FR-72 扩写（三模式 + 立即数择优）、FR-68/FR-75 的 `68 iz` 措辞 |
| `docs/07-traceability.md` | FR-72 行重写、FR-75 行的形式数改 2263 |
| `docs/development-status.md` | 当前阶段、最近完成第 1 条（原 61 条重编号为 2–62）、下一步第 1–2 条、未完成表两处、工作区状态、关键数字 |
| `docs/development-log.md` | 本任务组条目 |
| `docs/plan/roadmap.md` | P8 收口段、G4 行 |

## 偏离与实施中的发现

1. **`iz` 拿不到操作数宽度**：`push imm` 只有立即数一个操作数，`width`
   推导为 0，`iz` 的 `len`/`bits` 全错（首版 `push` 全线报错）。加
   `imm_target_width(a, gw)`：`gw == 0` 时按模式默认（`bits 16` 2 字节、
   其余 4 字节），并在宽度守卫之前对 `f->imm == 7` 补上。
2. **`ibs` 的宽度也必须用同一个来源**：匹配期 `gw` 与发射期 `width`
   都可能是 0，两处都走 `imm_target_width`，否则「匹配通过、发射报错」
   或反过来。
3. **`ibs` 的发射期不能复用 `check_value`**：`bits` 固定写 8 会把
   `0xFFFF` 判错，加 `skip_check` 局部变量跳过统一检查（`case 3` 自己
   判完再 `put_le`）。
4. **`iz` 的 `sgn` 必须改 `false`**：否则 `push 0x80000000` 在 `bits 64`
   仍被 `value_fits(..., 32, true)` 拒绝——原来的 `sgn = width == 8` 是
   「只有长模式才放宽」，正好反了。
5. **`n1` 的 `B16` 限制写在注释里、不在校验里**：生成器没有强制，只需
   改注释；但 `insns.dat` 头部与生成器两处注释都要改，否则后来者会
   照旧写法把 `D0` 限定回 16 位。
6. **golden `lang_8086_short` 必须改期望**：它的 `bits 64` 段原本就是
   用来锁「B16 挡掉全部新行」的，本卡把那个前提推翻了——注释里的理由
   也要改，否则用例名不副实。

## 验证

| 项 | 结果 |
| --- | --- |
| 三模式 sweep（`temp/sf/probe.py`，213 例） | 差异 61 → **13**，全是刻意偏离（超宽立即数 5、`shl rax` 非 64 位 4、`xchg al,bl` 3、`inc word [bx]` 长模式 1） |
| `test_lang_asm` | 7810 → **7886**，全过 |
| `nasm_diff_8086` | 306 例（same 279 / bytes 1 / tatum_err 10 / both_err 16），标签零改动 |
| `iced_check_8086` | 276 例核对 + 27 例 skip，零 mismatch |
| `golden_lang_8086_short` | 103 字节，通过 |
| ctest | Debug **232/232**、Release **232/232** |
| 文档门禁 | `check_docs` / `gen_test_docs --check` / `check_doc_cpu_names` / `doc_version --check` 全绿 |

## 推迟 / 不覆盖

- `xchg al, bl` 的 `86 /s` 取法（等价编码差异，矩阵已登记 `bytes`）。
- 三操作数立即数（`imul gprW,gprmW,imm`）的 `6B`/`69` 择优：`6B` 已是
  `ibs`，D2 自动放宽，不做额外择优。
- `les`/`lds` 的显式 `dword`、长模式 moffs（ADR-0024 §8.4）。
