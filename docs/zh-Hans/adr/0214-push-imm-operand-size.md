---
title: `push imm` 的显式操作数尺寸（word/dword/qword）
adr_id: ADR-0214
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: true
---

# ADR-0214 `push imm` 的显式操作数尺寸（word/dword/qword）

- **状态**：Accepted（2026-12-10 用户确认，开工 TC-302）
- **日期**：2026-12-10
- **影响范围**：`tools/insns.dat`（两条 `push imm` 行加 `STK`）、
  `tools/gen_insn_tables.py`（`STK` 旗标）、`src/lang_insn_tables.h`（重生成）、
  `src/lang_asm_encode.c`（`insn_imm_selectable()` 与 `emit_gpr_form()`）、
  `src/diag_codes.def`（新增 `AS281`）
  及生成的 `src/diag_codes_table.h` / `docs/diagnostics.md`、`tests/`、`docs/`
- **相关**：ADR-0025 D2/D3（`iz` 与 `ibs` 的既有口径）、
  ADR-0074 D3（`decl_w` 的语义）、ADR-0181 D6（本缺口的登记处）、
  ADR-0213 §6（`0x66` 缺口修掉后把 `bits 16`
  的 `push dword` 纳入矩阵）、INV-01/02/03/07

## 1. 背景与问题

`push imm` 当前只有两条立即数形式：

```
push imm  GPR.R2OK.NONE:6A/n+ibs  i80186
push imm  GPR.R2OK.NONE:68/n+iz   i80186
```

`iz` 的宽度由**模式默认**决定（bits 16 → 2 字节，bits 32/64 → 4 字节），
而 NASM 的宽度声明（`push word/dword/qword <imm>`，
解析为 `decl_w`）只被当成「立即数字段宽度」参与形式过滤。结果有三类偏差：

1. **该发 `0x66` 不发**：`bits 16` 的 `push dword 1` 应为 `66 6A 01`，
   当前是 `6A 01`；`bits 32`/`bits 64` 的
   `push word 1` 应为 `66 6A 01`，当前也是 `6A 01`。
2. **该收却拒**：`bits 16` 的 `push word 0x1234`（`iz` 字段宽 2 = 声明宽 2，
   本应命中）、`bits 32`/`bits 64` 的 `push word 0x1234`（应为
   `66 68 34 12`）都落成 `AS105`/`AS023`。
3. **该拒却收**：`bits 16`/`bits 32` 的 `push qword 1` 当前静默编成
   `6A 01`（长模式以外没有 64 位栈操作数）；`bits 64` 的 `push dword 5`
   当前静默编成 `6A 05`（长模式没有 32 位栈操作数，按 qword 推出去了）。

根因是同一个：**对 `push imm` 来说，宽度声明指的是操作数尺寸（栈槽大小），
不是立即数字段宽度**。`word` 的操作数是 2 字节、字段 `iw`；
`dword` 的操作数是 4 字节、字段 `id`；`qword` 的操作数是 8 字节，
但 `68` 只有 imm32 字段（按 32 位符号扩展写入）。

## 2. 取证（NASM 3.02，`-f bin`，2026-12-10）

探针 `temp/pushprobe/probe*.py`（stdlib，
直接对比 `nasm` 与 `build/bin/Debug/tatum.exe --syntax nasm` 的 hex）。
下表左列是 NASM，右列是本 ADR 之前 tatum 的行为。

### 2.1 `bits 16`

| 源码 | NASM | tatum（现状） |
| --- | --- | --- |
| `push word 0x1234` | `68 34 12` | `AS105` |
| `push word 0x8000` | `68 00 80` | `AS105` |
| `push dword 1` | `66 6A 01` | `6A 01`（缺 `66`） |
| `push dword -1` | `66 6A FF` | `6A FF`（缺 `66`） |
| `push dword 0xFFFFFFFF` | `66 6A FF` | `AS023` |
| `push dword 0x12345678` | `66 68 78 56 34 12` | `AS023` |
| `push dword 0x80000000` | `66 68 00 00 00 80` | `AS023` |
| `push qword 1` | 报错（16 位模式不支持） | `6A 01`（静默接受） |

### 2.2 `bits 32`

| 源码 | NASM | tatum（现状） |
| --- | --- | --- |
| `push word 1` / `push word -1` | `66 6A 01` / `66 6A FF` | `6A 01` / `6A FF`（缺 `66`） |
| `push word 0x1234` | `66 68 34 12` | `AS105` |
| `push word 0xFFFF` | `66 6A FF` | `AS105` |
| `push word 0x8000` | `66 68 00 80` | `AS105` |
| `push word 0x12345678` | `66 68 78 56`（截断） | `AS105` |
| `push qword 1` | 报错（32 位模式不支持） | `6A 01`（静默接受） |

### 2.3 `bits 64`

| 源码 | NASM | tatum（现状） |
| --- | --- | --- |
| `push word 1` | `66 6A 01` | `6A 01`（缺 `66`） |
| `push word 0x1234` | `66 68 34 12` | `AS105` |
| `push word 0x12345678` | `66 68 78 56`（截断） | `AS105` |
| `push dword 5` | 报错（32 位操作数尺寸非法） | `6A 05`（静默接受） |
| `push dword 0x7fffffff` | `68 FF FF FF 7F` | 同左 |
| `push dword 0x80000000` | `68 00 00 00 80`（带越界警告） | 同左 |
| `push qword 1` | `6A 01` | 同左 |
| `push qword 0x1234` | `68 34 12 00 00` | `AS105` |
| `push qword 0xFFFF` | `68 FF FF 00 00` | `AS105` |
| `push qword 0xFFFFFFFF` | `6A FF` | 同左 |
| `push qword 0xFFFFFF80` | `6A 80` | 同左 |
| `push qword 0x100000000` | `6A 00`（截断） | `AS023`（既有严格口径） |

**NASM 自身的矛盾**：`bits 64` 下 `push dword 5` 报「instruction
not valid with 32-bit operand size」，
但 `push dword 0x7fffffff` / `push dword sym` 却接受并编成
`68 id`（后者还带 `signed dword exceeds bounds` 警告）。同一声明在「值放得进 imm8」
时才报错，说明它把操作数尺寸检查挂在了短形式选择之后。这属于 NASM 的缺陷，本仓不复制（登记为 BUG-055）。

## 3. 决策

### D1 宽度声明对 `push imm` 是**操作数尺寸**

| 声明 | 操作数尺寸 | 立即数字段 | bits 16 | bits 32 | bits 64 |
| --- | --- | --- | --- | --- | --- |
| `byte` | 只允许 imm8 字段 | `ibs`（1 字节） | `6A ib` | `6A ib` | `6A ib` |
| `word` | 2 | `iw`（2 字节） | `68 iw`（无前缀） | `66 68 iw` | `66 68 iw` |
| `dword` | 4 | `id`（4 字节） | `66 68 id` | `68 id` | 报 `AS281` |
| `qword` | 8 | `id`（4 字节，符号扩展） | 报 `AS185` | 报 `AS185` | `68 id`（无前缀） |

`6A` 短形式在任何声明下都优先（值可由 imm8 符号扩展到操作数尺寸时），
`0x66` 仍由既有 `want_size_prefix()` 按最终操作数宽度发射。
`byte` 只看 `6A`，因为 `68` 没有 1 字节字段。

### D2 新增 GPR 数据旗标 `STK`

两条 `push imm` 行改为：

```
push imm  GPR.R2OK.STK.NONE:6A/n+ibs  i80186
push imm  GPR.R2OK.STK.NONE:68/n+iz   i80186
```

`STK` 的语义由数据行声明：**该形式的立即数宽度声明是操作数尺寸（栈槽），
按 D1 解析**。编码器只按 `f->stk` 分支，
不在 C 里判断助记符或操作码（INV-03）。形式数、助记符数、能力键数都不变。

### D3 编码器改动点

- `insn_imm_selectable()`：`f->stk` 且 `imm == iz` 时，
  `decl_w == 1` 直接挡掉（没有 1 字节的 `68`）；`decl_w == 2` 的候选字段宽为 2，
  `decl_w == 4/8` 为 4。`f->stk` 且 `imm == ibs` 时，
  值域判据的目标宽度取 `decl_w == 1 ? 1 : (decl_w == 2 ? 2 : 4)`（`qword` 也只按 imm32 判，
  与 NASM 的 `push qword 0xFFFFFFFF` = `6A FF` 一致）。
- `emit_gpr_form()`：`f->stk` 且给了 `decl_w` 时把
  `width` 设为声明值（`decl_w == 8` 设为 4，避免发 `REX.W`；
  `68` 的字段上限就是 32 位）。`decl_w == 8` 走非 64 位模式报 `AS185`；
  `bits 64` 且 `decl_w == 4` 报新增的 `AS281`。
  未给声明时保持现状（`iz` 取模式默认、`ibs` 的目标宽度取模式默认）。
- 值域仍走既有 `check_value`：`iz` 的 `bits` 按最终 `width` 推导（2 → 16，
  4/8 → 32），超宽常量报 `AS023`，不引入 NASM 的静默截断。

### D4 `bits 64` 的 `push dword` 一律拒收

不复制 NASM「短值报错、长值接受」的不一致行为：长模式没有 32 位栈操作数，
声明 `dword` 就报 `AS281`，与 SDM 一致。
`push dword 0x7fffffff` 这类写法在 NASM 能过，
本仓改为要求写 `push 0x7fffffff` 或 `push qword 0x7fffffff`；矩阵按 `gap:` 登记。

### D5 反汇编与往返不在本批

`66 6A 01` / `66 68 id` 的反汇编仍输出 `push 0x1`（`66`
由 `width_free` 路径解析成操作数尺寸，但 tatum 语法没有表达 `push imm` 操作数尺寸的写法：
`strict word` 只约束字段宽度，而 `iz` 在长模式字段恒为 4）。
该往返缺口由 ADR-0181 D6 登记，修它需要先设计 tatum 语法的尺寸表达，
另开 ADR/TC。本批只把**汇编字节**与 NASM 对齐。

**2026-12-10 补**：往返缺口已由 ADR-0215 / TC-303
关闭——默认方言的裸宽度前缀对 `push imm` 也是操作数尺寸，`strict word/qword` 在 `iz` 上放开；
反汇编对带 `0x66` 的 `6A/68` 输出尺寸词（必要时叠加 `strict`），
`66 6A/68` 可逐字节重编。D5 的「不在本批」结论仅适用于 TC-302。

### D6 诊断只新增 `AS281`

`AS281`：「该指令在 64 位模式下不支持 32 位操作数尺寸」。
其余沿用 `AS185`（该模式下不能用 64 位操作数）、`AS023`（值域）、
`AS232`（没有与该位宽匹配的立即数形式，如 `push byte 0x1234`）。

## 4. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 在 C 里按 `strcasecmp(d->mn, "push")` 特判 | 违反 INV-03；把指令语义写死在编码器里，后续同类形式无法复用。 |
| 恢复 `B16`/`B32`/`B64` 三行 `iw`/`id`/`is` | ADR-0025 D3 已否决：同签名同操作数的多行被判歧义；且 `is` 是有符号 32 位，`push 0x80000000` 会错。 |
| `qword` 直接把 `width` 设成 8 | `build_rex()` 会为 `width == 8 && !d64` 发 `REX.W`，`push qword 1` 变成 `48 6A 01`，与 NASM/硬件都不符。 |
| 复制 NASM 的 `dword`-in-64 行为 | NASM 自身按值域在「报错/接受」间摇摆（BUG-055），不是可辩护的语义。 |
| 本批连同反汇编渲染一起做 | tatum 语法尚无 `push imm` 操作数尺寸写法，需要新的语法决策；混入会让汇编字节的失败层无法定位。 |
| 用 `strict word` 表达 `0x66` | `strict` 按契约只约束立即数字段宽度；`iz` 在 64 位字段恒 4，`strict word` 仍会落空。 |

## 5. 后果

**正面**

- `bits 16` 的 `push dword <imm>`、
  `bits 32`/`bits 64` 的 `push word <imm>` 三个模式的字节与 NASM 一致，`0x66` 缺口关闭。
- `push word 0x1234` 不再误报 `AS105`；
  `push qword` 在 16/32 位、`push dword` 在 64 位不再静默编成别的尺寸。
- `STK` 是数据旗标，两条数据行即可表达四种声明；生成表只多一个字段。

**负面**

- `push dword` 在 `bits 64` 从「静默接受」
  改为 `AS281`；依赖旧行为的源码会开始报错（这是修正，不是兼容性承诺）。
- 矩阵新增的 `push dword 0x7fffffff`（bits 64）
  等条目以 `gap:` 登记，与 NASM 的缺陷行为保持可见差异。
- `InsnForm` 增加 `stk` 字段，生成表 diff 扩大；反汇编不消费它。

## 6. 复审触发条件

- SDM 后续版本改变长模式 `PUSH imm`
  的操作数尺寸规则（届时应同时改 D1/D4 与 `AS281`）。
- NASM 修复 BUG-055 后按新行为重跑 `temp/pushprobe/probe*.py`，
  把矩阵里的 `gap:` 标签逐条重判。
- tatum 语法新增 `push imm` 操作数尺寸表达（届时按 D5 补反汇编与往返）。
- `STK` 被第二条指令复用时，重新审视「宽度声明 = 操作数尺寸」是否仍成立。

## 7. 依据

- 现状与数据行：`tools/insns.dat` 第 2510–2544 行、
  ADR-0025 D3、ADR-0184 D4（`R2OK` 的加挂方式）。
- `decl_w` 语义：`src/lang_asm_parse.c`（NASM 方言的宽度声明）、
  ADR-0074 D3。
- 取证：NASM 3.02 `-f bin` 实测，
  探针 `temp/pushprobe/probe*.py`；NASM 自身矛盾登记为 BUG-055。
- 既有登记：ADR-0181 D6、ADR-0213 §5/§6、ADR-0074 §4.2。
