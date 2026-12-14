---
title: `push imm` 的操作数尺寸表达与反汇编往返
adr_id: ADR-0215
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: true
---

# ADR-0215 `push imm` 的操作数尺寸表达与反汇编往返

- **状态**：Accepted（2026-12-10 用户确认，开工 TC-303）
- **日期**：2026-12-10
- **影响范围**：`src/lang_asm_parse.c`（默认方言放行 `push imm` 的宽度前缀）、
  `src/lang_asm_internal.h`（`Asm` 的语句级标志）、
  `src/lang_asm_encode.c`（`insn_imm_selectable()` / `emit_gpr_form()`）、
  `src/lang_disasm_render.c`（`render_imm()`）、`tests/`、`docs/`
- **相关**：ADR-0214 D1/D5（本 ADR 关闭其 D5 留白）、
  ADR-0181 D6（同一缺口的登记处）、ADR-0025 D2/D3（`iz`/`strict` 的既有口径）、
  ADR-0054 D8（`imm_short` 与 `strict` 的渲染判据）、
  ADR-0074 D3（NASM 的立即数宽度声明）、INV-01/02/03/07

## 1. 背景与问题

TC-302 / ADR-0214 关闭了 `push imm` 的**汇编侧**：
NASM 方言下 `push word/dword/qword <imm>` 按操作数尺寸编码，
`bits 16` 的 `push dword` 与 `bits 32/64` 的 `push word` 发对 `0x66`。
之后 tatum 能产出此前产不出的字节，反汇编却仍无法表达它们，往返因此断裂：

| 字节 | 现有反汇编文本 | 重编结果 | 差异 |
| --- | --- | --- | --- |
| `66 6A 01`（bits 64） | `push 0x1` | `6A 01` | 丢 `66` |
| `66 68 34 12`（bits 64） | `push 0x1234` | `68 34 12 00 00` | 丢 `66`，字段变 4 字节 |
| `66 6A 01`（bits 16） | `push 0x1` | `6A 01` | 丢 `66` |

根因有两条：

1. **默认方言没有操作数尺寸的写法**：宽度前缀只接受内存操作数，
   `push word 1` 报 `AS055`；`strict word` 在 `push`
   上匹配不到任何形式（`iz` 的字段宽只有 2/4，`6A` 是 1），于是 `66 68 …` 无法表达。
2. **反汇编不渲染尺寸**：`66 6A/68` 的 `w = opsz/8` 已算出 2（bits 32/64）
   或 4（bits 16），但 `render_imm()` 只在 `imm_short`
   的值域条件成立时写 `strict <w>`，没有「操作数尺寸」这一层输出。

ADR-0214 D5 已把该缺口登记为「需先设计 tatum 语法的尺寸表达，
另开 ADR/TC」；本 ADR 就是那份设计。

## 2. 取证

### 2.1 NASM 3.02（`-f bin`，2026-12-10）

| 源码 | 字节 | 说明 |
| --- | --- | --- |
| `bits 64` `push word 1` | `66 6A 01` | 裸宽度=操作数尺寸，择优走 `6A` |
| `bits 64` `push strict word 1` | `66 68 01 00` | `strict` 钉住 `iw` 字段 |
| `bits 32` `push strict word 1` | `66 68 01 00` | 同上 |
| `bits 16` `push strict dword 1` | `66 68 01 00 00 00` | `strict` 钉住 `id` 字段 |
| `bits 64` `push strict dword 1` | `68 01 00 00 00` | 4 字节字段、无 `66`（NASM 不以操作数尺寸解释它） |

### 2.2 tatum 现状（`build/bin/Debug/tatum.exe`，2026-12-10）

| 源码 | 结果 |
| --- | --- |
| `bits 64` `push word 1` | `AS055`（宽度前缀只接受内存） |
| `bits 64` `push word 0x1234` | `AS055` |
| `bits 64` `push strict word 33` | `AS105`（`iz` 字段宽 4、`6A` 字段宽 1） |
| `bits 64` `push strict dword 33` | `68 21 00 00 00`（既有合法行为） |
| `bits 64` `push strict qword 33` | `AS105` |

反汇编：`66 6A 01` → `push 0x1`，`66 68 34 12` → `push 0x1234`
（bits 16/32/64 均如此）。

## 3. 决策

### D1 裸宽度前缀在 `push imm` 上是**操作数尺寸**（两方言统一）

默认方言与 NASM 方言一致：`push word/dword/qword <imm>` 的宽度词是栈槽大小，
不是立即数字段宽度。语义沿用 ADR-0214 D1 的尺寸表；
实现仍由数据行的 `STK` 旗标驱动（INV-03），不在 C 里按助记符特判。

| 声明 | bits 16 | bits 32 | bits 64 |
| --- | --- | --- | --- |
| `byte` | `6A ib` | `6A ib` | `6A ib` |
| `word` | `68 iw` | `66 6A/68 iw` | `66 6A/68 iw` |
| `dword` | `66 6A/68 id` | `68 id` | 报 `AS281` |
| `qword` | 报 `AS185` | 报 `AS185` | `6A/68 id`（无 `REX.W`） |

### D2 `strict <w>` 保持「立即数字段宽度」，在 STK 的 `iz` 形式放开

`strict` 的既有定义不变（钉住立即数字段宽度，ADR-0025 D3）。
对 `push imm` 的 `iz` 形式放开三个声明：

| `strict` 声明 | 含义 | 编码 |
| --- | --- | --- |
| `strict byte` | 1 字节字段 | `6A ib`（既有） |
| `strict word` | `iw` 字段 | `66 68 iw`（bits 16 无 `66`） |
| `strict dword` | `id` 字段 | `68 id`；bits 16 加 `66` |
| `strict qword` | 操作数 8、字段仍是 `id` | `68 id`（无 `REX.W`）；非 64 位报 `AS185` |

关键点：`strict dword` 在 `bits 64` **保持合法**（`68 id`
是 qword 栈操作上的 4 字节字段），不套用 D1 的 `AS281`；
`AS281` 只约束 **操作数尺寸声明**（裸宽度/NASM 的 `decl_w`）。

`strict word` 是 `66 68 iw` 的唯一写法：当值放得进 `int8` 时，
裸 `word` 会择优走 `6A`，字节与 `68 iw` 不同。

### D3 反汇编输出规则

`render_imm()` 对 `f->stk` 的形式：

1. 若有 `0x66`，先写操作数尺寸词（`n == 2` → `word`，
   `n == 4` → `dword`）；`0x66` 是「非模式默认尺寸」
   的唯一触发条件，因此 `bits 64` 的 `68 id`（操作数默认 4）
   与 `bits 16` 的 `68 iw`（默认 2）不会被写成 `dword`/`word`。
2. 既有 `imm_short` 判据（长立即数且值在 `int8`）
   仍输出 `strict <w>`；与第 1 条同时成立时只写一次 `strict word/dword`，
   不出现 `word strict word` 这种叠加。

例：`66 6A 01` → `push word 0x1`；`66 68 01 00` →
`push strict word 0x1`；`66 68 34 12` → `push word 0x1234`。

### D4 解析器放行条件按数据判定

默认方言下，立即数带宽度前缀只在**该助记符存在 STK 形式**时放行；
其余助记符（如 `add eax, word 1`）仍报 `AS055`。
判定用 `insn_db_lookup()` 扫描该助记符的形式表，不按字符串特判 `push`。
寄存器操作数带宽度前缀仍拒绝（既有 `AS055`/`AS059`）。

实现上由 `asm_body()` 在 `parse_operands()` 之前设置一个语句级标志（`Asm` 字段），
`parse_operand()` 读取它；标志不进入操作数模型，
也不改变 `Operand.decl_w` 的方言含义。

### D5 编码器只按 `f->stk` 分支

- `insn_imm_selectable()`：
  - `iz` + 操作数尺寸声明（`decl_w` 或默认方言的 `width`）：
    `byte` 挡掉，`word` 取字段宽 2，`dword`/`qword` 取 4；
  - `iz` + `strict`：字段宽 2/4 放行；8 只在 64 位放行；
  - `ibs` + 操作数尺寸声明：`imm8_ext_fits()` 的目标宽度取
    `1/2/4`（`qword` 仍按 4，`68` 的字段上限就是 32 位）。
- `emit_gpr_form()`：操作数尺寸声明决定 `width`（`qword` 内部记 4，
  避免 `REX.W`），非 64 位 `qword` 报 `AS185`，64 位 `dword` 报 `AS281`；
  `strict` 只决定字段宽（2/4/8→4），`strict qword` 非 64 位报 `AS185`。
  `0x66` 仍由 `want_size_prefix()` 按最终宽度发射。

### D6 诊断零新增

沿用 `AS055`（宽度前缀只接受内存/立即数）、`AS185`、
`AS281`、`AS023`、`AS105`。不新增诊断码，不改既有文案。

## 4. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 只用 `strict <w>` 表达尺寸，反汇编输出 `push strict word …` | 混淆 `strict` 的字段宽度语义：`strict dword` 在 64 位是 4 字节字段而不是 32 位栈操作数；ADR-0214 D5 已记录 `strict` 不产生 `0x66`，改口径会让同一词在 `push` 上换义。 |
| 反汇编输出 NASM 专用文本，靠 `--syntax nasm` 重编 | 默认方言的往返判据是「tatum 源码能重编回原字节」；输出依赖方言选项会破坏这条契约，也让 `tatum-dbg` 的 `U` 文本不可直接用。 |
| 默认方言全面放行立即数宽度前缀（NASM 式） | 会把 `add eax, word 1` 从 `AS055` 改成静默接受，改变与 `push` 无关的语言行为；本批只需要 STK 形式。 |
| 恢复 `B16`/`B32`/`B64` 三行 `iw`/`id`/`is` | ADR-0025 D3 已否决：同签名同操作数的多行被判歧义，`is` 对 `0x80000000` 还会错。 |
| 反汇编对 `66 68` 一律输出 `strict word`（不看值域） | 可行但与既有 `imm_short` 判据重复，且会给不需要 `strict` 的长立即数加噪音；保持「值域决定是否必须 `strict`」的既有口径。 |

## 5. 后果

**正面**

- `66 6A/68` 能被 tatum 默认方言表达，
  反汇编文本可逐字节重编；ADR-0214 D5 / ADR-0181 D6 的缺口收口，
  §8.1 的「4 条 rip-rel」边界不再扩大。
- 默认方言与 NASM 方言对 `push imm` 的尺寸语义一致，
  文档只需一套尺寸表。
- 解析器放行条件由数据表决定，新增同类形式无需改 C。

**负面**

- `Asm` 增加一个语句级标志；`insn_imm_selectable()`
  与 `emit_gpr_form()` 的 STK 分支各增加一层宽度来源判断。
- `push strict word` 从报 `AS105` 变为合法（新能力，非回退）。
- 反汇编输出在带 `0x66` 时多一个尺寸词，
  `--disasm` 的文本 Golden 与 `tatum-dbg` 的 `U` 输出需要同步。

## 6. 复审触发条件

- SDM / NASM 后续版本改变 `push imm` 的尺寸语义或 `0x66` 行为。
- `STK` 旗标被复用到 `push` 以外的助记符（届时重新审视
  D4 的放行范围与 D2 的 `strict` 映射）。
- 默认方言全面放行立即数宽度前缀（届时 D4 的局部放行被取代）。

## 7. 依据

- 缺口登记：ADR-0214 D5、ADR-0181 D6、
  `docs/development-status.md`「未完成事项」的 NASM 方言行。
- 既有机制：`tools/insns.dat` 的 `STK`、`src/lang_asm_encode.c` 的
  `insn_imm_selectable()` / `emit_gpr_form()`、
  `src/lang_disasm_render.c` 的 `render_imm()`、`src/lang_asm_parse.c` 的宽度前缀解析。
- 取证：NASM 3.02 `-f bin` 与
  `tatum --disasm` 实测（2026-12-10，临时探针不入库）。
