---
card_id: TC-019
title: `enter` 指令的双立即数形式
level: L2
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0019]
related_task: [G1]
related_inv: [INV-01, INV-03, INV-06]
---

# TC-019 `enter` 指令的双立即数形式

> **状态说明**：本卡 `Confirmed`（2026-11-18 用户批准，范围 = ADR-0019
> 全量 D1–D6），同日实现完毕转 `Done`。定为 L2 的依据
> （`change-control.md` §1）：①「生成物契约」——新增编码正则会重写
> `src/lang_insn_tables.h`，形式数 2213 → 2214、助记符 1042 → 1043；
> ②「语言可见行为」——新增一条可用指令。不改语法结构，不改变任何
> 既有指令的字节。

## 目标

让 `enter` 可用，编码 `C8 iw ib`（帧大小 16 位 + 嵌套层数 8 位），
CPU 门控与 `leave` 同为 `i80186`。可判定标准：

1. `bits 16`：`enter 16, 0` = `C8 10 00 00`、`enter 0, 0` =
   `C8 00 00 00`、`enter 16, 4` = `C8 10 00 04`、
   `enter 0x1000, 1` = `C8 00 10 01`。
2. 负数按 16 位位模式写：`enter -16, 0` = `C8 F0 FF 00`。
3. `bits 64` 字节不变（`C8` 后恒 2 + 1 字节，不受 `66` 影响）：
   `enter 16, 0` = `C8 10 00 00`。
4. 符号：`enter frame, 4`（`frame` 是已定义标签）可编，两趟长度恒 3；
   8 位立即数沿用既有 `sse_imm8_operand` 判据（`-f bin` 下求值，
   `-f elf64` 下报 `symbol reference is not allowed in an 8-bit immediate`）。
5. CPU 门控：`cpu 8086` 下 `enter 16, 0` 报
   `instruction 'enter' requires 80186`；`cpu 80186` 下正常。
6. 负例：`enter 16`（少一个操作数）、`enter ax, 0`（类型错）、
   `enter 0x10000, 0` 与 `enter 16, 256`（值域错）都报错。

| 源码 | 期望字节 |
| --- | --- |
| `enter 16, 0` | `C8 10 00 00` |
| `enter 0, 0` | `C8 00 00 00` |
| `enter 16, 4` | `C8 10 00 04` |
| `enter 0x1000, 1` | `C8 00 10 01` |
| `enter -16, 0` | `C8 F0 FF 00` |

## 依据

- ADR-0019（本卡的设计依据，含 §1.1 NASM 实测表、§2 D1–D6、§5 否决方案）。
- NASM 3.02 实测：`enter 16, 0` = `C8 10 00 00`，`bits 16` 与 `bits 64`
  完全一致；`enter -16, 0` = `C8 F0 FF 00`；`enter 16, 256` 只 warning
  并截断（本项目改为报错）。
- `leave` 的既有实现是参照物：`FIXED.C9` + `i80186`，`cpu 8086` 下
  报 `instruction 'leave' requires 80186, which is not enabled`。
- `InsnForm.kind` 现有 9 类语义（0–8，见 `src/lang_insn_tables.h`
  `kind` 字段注释），新增 `9=ENTER.`（操作码 + imm16 + imm8）。

## 变更级别与理由

**L2**。改动面：`tools/insns.dat` 一行、`tools/gen_insn_tables.py`
（正则 + kind 分支 + 操作数校验）、`src/lang_asm.c`（`emit_enter_form`
与分发）、生成物重生成、单元测试、文档。**不改语法**，不改任何既有
指令的字节。

## 设计方案（编码前必填）

1. **`tools/insns.dat`**：在 `leave`（第 1828 行一带）之后加
   ```text
   enter       imm,imm8          ENTER.C8                 i80186
   ```
   并加注释：两个立即数宽度由 kind 隐含（第一 16 位、第二 8 位），
   签名不表达宽度。

2. **`tools/gen_insn_tables.py`**：
   - 新增 `ENC_ENTER_RE = re.compile(r"^ENTER\.([0-9A-Fa-f]{2})$")`；
   - `kind = 9`，`opc = int(m.group(1), 16)`，其余字段清零
     （`store = nomodrm = ib = False`，`ext = 0xFF`）；
   - 操作数校验：`if kind == 9: if ops != ["imm", "imm8"]: fail(...)`；
   - `kind not in (4, 8)` 的 d16/b16/b64 清零逻辑照旧（kind 9 自动清零）；
   - `InsnForm.kind` 注释加 `9=ENTER.`（在 `src/lang_insn_tables.h`
     的生成注释里同步）。

3. **`src/lang_asm.c`**：
   ```c
   /* 双立即数形式（ENTER.<opc>）：opcode + imm16 + imm8。
    * 第一操作数是 16 位帧大小（允许符号，两趟定长 3 字节），
    * 第二操作数是 8 位嵌套层数（拒绝符号，复用 sse_imm8_operand）。 */
   static bool emit_enter_form(Asm *a, SBuf *b, const InsnForm *f,
                               const OperandList *ol) { ... }
   ```
   在 `emit_insn_form()` 里加 `if (f->kind == 9) return emit_enter_form(...);`
   （与 kind 7/8 相邻）。
   - imm16：`eval_maybe_symbol` → 值域 `-0x8000..0xFFFF` → `put_le(v, 2)`；
   - imm8：`sse_imm8_operand(a, &ol->ops[1], ...)` → `put8`；
   - `put8(b, f->opc)` 在最前。

4. **重生成** `src/lang_insn_tables.h`（形式 2214、助记符 1043）。

**已知风险**：
- `imm, imm8` 签名不带宽度信息，后来者容易按签名误判——注释与
  `syntax-v0.1.md` 必须写明宽度由 kind 决定。
- 若 `dispatch_insn` 的 CPU 检查与 `d->feat` 有交互（`i80186` 是
  INSNDEF 级 feature，与 `FIXED.n64` 的 FORM 级不同），需实测确认
  报错文案与 `leave` 完全一致。

## 允许改动的文件（白名单）

- `tools/insns.dat`、`tools/gen_insn_tables.py`
- `src/lang_asm.c`、`src/lang_insn_tables.h`（生成）
- `tests/unit/test_lang_asm.c`、`tests/compare_nasm/nasm_diff.py`
- `docs/syntax-v0.1.md` §9.6/§9.7、`docs/design-insn-tables.md` §5
- 文档收尾：`docs/adr/README.md`、`docs/adr/0012-8086-completeness.md` §4、
  `docs/development-status.md`、`docs/development-log.md`、
  `docs/plan/roadmap.md` §8、受控文档版本号

## 明确禁止

- 不支持单操作数简写（`enter 16`）——ADR-0019 D6。
- 不动 `leave`、不动 `FIXED` 的任何行为。
- 不给 `FIXED` 增加立即数能力。
- 不做 `esc`、不做 `bits 32`。
- 不按 NASM 口径 warning + 截断越界值。
- 不改 `imm`/`imm8` 两个类型词的定义（复用即可）。

## 测试计划（先于实现填写）

- 正例（`bits 16`）：目标 1 的四条 + `enter -16, 0`。
- 正例（`bits 64`）：`enter 16, 0` = `C8 10 00 00`、
  `enter 16, 4` = `C8 10 00 04`。
- 符号：`enter frame, 4` + `frame: resw 8`（标签偏移 4）两趟一致。
- 门控：`cpu 8086` + `enter 16, 0` 报错；`cpu 80186` + 同源可编。
- 负例：`enter 16`、`enter ax, 0`、`enter 0x10000, 0`、
  `enter 16, 256`、`enter 16, -129`（8 位口径 `-128..255`，`-1` 合法）。
- 既有字节零变化：`leave` = `C9`、`cpu 8086` 下 `leave` 仍报 80186。

## 验收

- [x] 红阶段：`enter 16, 0` 实测 `unsupported instruction 'enter'`
- [x] 绿阶段：上述正例全绿，`test_lang_asm` 7280 → **7312** 全过
- [x] 既有指令字节零变化（`leave`/`push`/`pop` 抽查；ctest 232/232）
- [x] `cpu 8086` 门控文案与 `leave` 一致（`requires 80186, which is not
      enabled`）
- [x] `check_insn_tables.py` 通过（形式 2214、助记符 1043）
- [x] `nasm_diff_8086` 既有 `enter 4, 0` 仍为 `both_err`（矩阵 HEADER 固定
      `cpu 8086`；NASM 的 CPU 名是 `186`、不认 `80186`，同一份源码无法让
      两侧都进 80186 模式——`leave` 同此处置，186+ 正例不进矩阵）。
      **实测**：303 例、`same` 279 / `bytes` 1 / `tatum_err` 8 /
      `both_err` 15 / mismatch 0
- [x] `iced_check_8086` 276 例 0 mismatch；**一次性核对**：`C8 10 00 00`
      → `enter 10h,0`（`Code` 408/410）、`C8 00 10 01` → `enter 1000h,1`、
      `C8 F0 FF 00` → `enter 0FFF0h,0`
- [x] 完整 Debug 与 Release ctest 全通过（各 232/232）
- [x] 四道文档门禁通过；受控文档一轮 `+0.1`
- [x] ADR-0019 转 `Accepted`，`docs/adr/README.md` 索引行同步
- [x] 提交（`feat(lang-asm): TC-019 enter 指令的双立即数形式`）——`f27206c`

## 需要同步的文档

- `docs/syntax-v0.1.md` §9.6（新增 `enter` 条目，写明两个立即数的宽度与
  值域）、§9.7（缺口清单删 `enter`）
- `docs/design-insn-tables.md` §5（一条实施记录：新 kind=9 的形状与
  「为什么不能复用 FIXED / GPR 立即数」）
- `docs/adr/0012-8086-completeness.md` §4（「已知不覆盖」收窄到只剩
  `bits 32`）
- `docs/plan/roadmap.md` §8、`docs/development-status.md`（关键数字与
  未完成表）、`docs/development-log.md`
- `.ai/sessions/SESSION-20261118-20.md`

## 实际改动 / 偏离项

**改动文件**

| 文件 | 改动 |
| --- | --- |
| `tools/insns.dat` | +4 行：`enter imm,imm8 ENTER.C8 i80186` 与 3 行注释（宽度由 kind 隐含、改前读 ADR-0019 D2） |
| `tools/gen_insn_tables.py` | `ENC_ENTER_RE` + `kind=9` 解析分支 + 操作数校验（`ops != ["imm","imm8"]` 即拒）+ `InsnForm.kind` 注释加一项 |
| `src/lang_insn_tables.h` | 重生成：形式 2213 → 2214、助记符 1042 → 1043；diff 366/363 行是 `InsnDef.first_form` 全体 +1（form 表顺序即数据行序），不是手改 |
| `src/lang_asm.c` | `emit_enter_form()` + `emit_insn_form()` 的 `kind == 9` 分发（与 7/8 相邻） |
| `tests/unit/test_lang_asm.c` | 新增 `enter` 小节 16 条断言（正例 9、门控 2、负例 5），计 32 项 |
| 文档 | `syntax-v0.1.md` §9.6/§9.7、`design-insn-tables.md` §5、`adr/0012` §4、`roadmap` §8、`development-status.md`、`development-log.md`、`adr/README.md`、`SESSION-20261118-20.md` |

**偏离项（4 处，均为实测推翻初稿）**

1. **imm8 口径 `0..255` → `-128..255`**：`sse_imm8_operand` →
   `check_value(..., 8, false)` → `value_fits(v, 8, false)`，负数直接
   放行。`enter 16, -1` 实测 `C8 10 00 FF`，负例改 `-129`。
2. **「imm8 拒绝符号」只对 ELF64 成立**：`-f bin` 下第二趟求值照编
   （`enter 16, lbl` = `C8 10 00 04`）。ADR D4 改成「沿用既有 imm8
   判据，不新增口径」。
3. **`nasm_diff` 不新增正例**：NASM 的 CPU 名是 `186`（不认 `80186`），
   两侧无法跑同一份源码。`leave` 同此处置。ADR §5 与卡已写明理由。
4. **`iced_check` 不新增用例**（复用 `nasm_diff.CASES`，无产物可解），
   改为一次性手工核对，结果记在 `development-log.md`。

**顺手订正**：`docs/development-status.md` 的 `insns.dat` 行数原写 2561，
`git show HEAD:` 实测 2568（TC-016/017 加行时未同步），按当前实测
2572 填。
