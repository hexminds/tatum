---
title: `enter` 指令的双立即数形式（`imm16` + `imm8`）
adr_id: ADR-0019
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-18
source_of_truth: true
---

# ADR-0019 `enter` 指令的双立即数形式（`imm16` + `imm8`）

- **状态**：Accepted（2026-11-18 用户批准，同日按卡 TC-019 全量实施
  D1–D6）
- **日期**：2026-11-18
- **影响范围**：`tools/insns.dat`（新增 1 行）、
  `tools/gen_insn_tables.py`（新增 `ENTER.` 编码正则与 `kind=9`）、
  `src/lang_insn_tables.h`（生成物：形式 2213 → 2214、助记符 1042 → 1043）、
  `src/lang_asm.c`（`emit_enter_form` 与 `emit_insn_form` 分发）、
  `tests/unit/test_lang_asm.c`、`tests/compare_nasm/nasm_diff.py`、
  `docs/syntax-v0.1.md` §9.6/§9.7、`docs/design-insn-tables.md` §5
- **相关**：ADR-0012（8086 完整性，§4 把 `enter` 列为未覆盖）、
  ADR-0010（`FIXED` 与 `o16`/`o32`）、ADR-0016（`moffs` 的两趟定长，
  本 ADR 复用同一口径）

## 1. 背景与问题

ADR-0012 §4「已知不覆盖」在本轮收尾时只剩两项：`bits 32`（大规模，
单独排期）与 `enter`。`esc`（8087 转义）也缺，但 NASM 同样不接受裸
`esc` 写法，价值最低，不在本 ADR 范围。

当前行为（实测 `temp/build-v2`，2026-11-18）：

```
$ tatum --no-config --frontend lang -f bin -o t.bin t.asm
t.asm:2:1: error: unsupported instruction 'enter'
```

`enter` 是 80186 引入的过程帧建立指令，编码为 `C8 iw ib`——**一个 16 位
立即数（帧大小）加一个 8 位立即数（嵌套层数）**。这与本项目已有的
立即数形式都不同：

| 现有形式 | 立即数形态 |
| --- | --- |
| `GPR...:+ib` | 末尾一个 imm8（`ib2` 是两个 imm8，SSE4a 的 EXTRQ/INSERTQ） |
| `FIXED.C9`（`leave`） | 无操作数，纯固定字节 |
| `FAR.<opc>` | 一个 `ptr1616` 操作数的两段拆分 |
| `MOFFS.<opc>` | 一个 `moffs` 操作数的 16 位偏移 |

### 1.1 NASM 3.02 实测（每例独立目录）

| 源码 | `bits 16` | `bits 64` |
| --- | --- | --- |
| `enter 16, 0` | `C8 10 00 00` | `C8 10 00 00` |
| `enter 0, 0` | `C8 00 00 00` | 同 |
| `enter 16, 4` | `C8 10 00 04` | 同 |
| `enter 0x1000, 1` | `C8 00 10 01` | 同 |
| `enter -16, 0` | `C8 F0 FF 00` | — |
| `enter 16`（单操作数） | `C8 10 00 00`（默认第二操作数为 0） | 同 |
| `enter 16, 256` | `C8 10 00 00` + `warning: unsigned byte exceeds bounds` | — |
| `enter ax, 0` | 报错 | — |

两条事实决定了本 ADR 的形状：

1. **编码与模式无关**：`bits 16` 与 `bits 64` 产出完全相同，`C8` 后面
   恒为 2 + 1 字节，不受 `0x66` 影响。因此不需要 `B16`/`B64` 之类的模式
   限定，也不需要 `o16`/`o32`。
2. **越界 NASM 只 warning 并截断**。本项目既有口径是**报错**（`moffs` 的
   disp16、`FAR.` 的 off16/seg16 都报错），本 ADR 沿用报错。

### 1.2 `leave` 的既有处置可作参照

```text
leave       void              FIXED.C9                 i80186
```

- `FIXED` 是纯固定字节，`void` 操作数——**它无法表达 `enter` 的两个立即数**：
  生成器对 `FIXED` 行显式校验「操作数最多一个，且只能是
  `ax`/`es`/`cs`/`ss`/`ds`/`fs`/`gs`」（`gen_insn_tables.py` 的
  `fail(lineno, "FIXED forms accept only ...")`）。
- `i80186` 的 CPU 门控已被验证有效：`cpu 8086` 下 `leave` 报
  `instruction 'leave' requires 80186, which is not enabled`。`enter`
  同属 80186 引入，必须同口径。

## 2. 决策

### D1 新增编码 kind=9：`ENTER.<opc>`

数据行：

```text
enter       imm,imm8          ENTER.C8                 i80186
```

- `ENTER.<opc>` 的语义：发射 `<opc>` + 第一操作数（16 位小端）+
  第二操作数（8 位），共 3 字节。
- 为什么新增 kind 而不是复用：
  - **不能走 `FIXED`**：`FIXED` 按定义不接受立即数操作数（见 §1.2）。
  - **不能走 GPR 立即数路径**：GPR 形式的立即数是「**末尾一个**」，由
    `InsnForm.imm` 单个码描述，`insn_imm_selectable()` 也只检查
    `ol->ops[f->nops - 1]`；`enter` 是两个立即数、且第一个是 16 位宽，
    无法用单个码表达。要复用就得重写立即数选择与同签名排序两处，
    代价大于新增一个 kind。
  - `kind` 的分发点是 `emit_insn_form()`，新增一支与
    `FAR.`（kind=7）/`MOFFS.`（kind=8）同级，改动局部。
- **与 INV-03 的关系**：INV-03 要求「指令行为由数据表驱动，不硬编码在
  C 代码里」。`kind` 是**编码形状的类别**（「操作码 + 两个立即数」），
  不是逐指令硬编码——选哪个 shape 仍由数据行的编码字段决定，C 只实现
  shape 本身。`FAR.`/`MOFFS.` 已是同一处置并被接受（ADR-0012/ADR-0016）。

### D2 操作数顺序与宽度固定

- 第一操作数：帧大小，16 位（`imm` 类型词，宽度由 kind 决定）。
- 第二操作数：嵌套层数，8 位（`imm8` 类型词）。
- 发射顺序：`opc` → `le16(v1)` → `u8(v2)`。这与源码书写顺序一致，
  不像 `FAR.` 那样需要「源码 `seg:off`、编码 `off` 在前」的倒装。

### D3 值域：越界报错，不静默截断

| 操作数 | 值域 | 依据 |
| --- | --- | --- |
| 帧大小（imm16） | `-0x8000 .. 0xFFFF` | 与 `emit_moffs_form` 的 disp16 同口径 |
| 层数（imm8） | `-0x80 .. 0xFF` | 复用 `sse_imm8_operand` → `value_fits(v, 8, false)`，即 `-128..255` |

理由：`C8` 后的 imm16 是 16 位位模式，负数写法（`enter -16, 0`）在
NASM 上产出 `F0 FF`，语义上等价于 `0xFFF0`；允许 `-0x8000..0xFFFF`
既覆盖两种写法，又不放过真正越界的值。越界时**报错**而不是像 NASM
那样 warning + 截断——本项目所有位移/立即数字段都是这个口径。

### D4 符号引用：imm16 允许，imm8 沿用既有 imm8 判据

- **imm16 允许符号**：两趟长度恒为 3 字节（第一趟 `eval_maybe_symbol`
  取 0 定长，第二趟求真值并检查值域），与 ADR-0016 的 `moffs` 完全同构。
- **imm8 沿用 `sse_imm8_operand()` 的既有判据**：该函数在 ELF64 下拒绝
  符号引用（`symbol reference is not allowed in an 8-bit immediate`），
  在 `-f bin` 下第二趟求值并走 8 位值域检查。本 ADR **不新增口径**，
  与所有既有 imm8 形式完全一致。实测（实施时）：`bits 16` +
  `enter 16, lbl`（`lbl` 是偏移 4 的标签）= `C8 10 00 04`；
  同一源码在 `-f elf64` 下报上述符号错。

### D5 CPU 门控 `i80186`

数据行第 4 列写 `i80186`，与 `leave` 一致。`cpu 8086` 下报
`instruction 'enter' requires 80186, which is not enabled`，由
`d->feat` 的既有机制产生，不需要新代码。

### D6 必须写两个操作数

不支持 NASM 的单操作数简写（`enter 16` 等价于 `enter 16, 0`）。
lang 前端是自有语言、优先明确性，SDM 也定义两个操作数；匹配失败时
走既有的操作数个数诊断，用户能立刻看到该写两个。

## 3. 不做的事

- **不做单操作数简写**：见 D6。
- **不做 `esc`**：NASM 也不接受裸 `esc`（`esc` 是 8087 转义前缀，
  在 lang 前端没有自然写法），留待将来若要支持完整 8087 指令集时统一评估。
- **不动 `leave`**：已正确（`C9` + `i80186`）。
- **不做 `bits 32`**：独立议题，规模同 G1，另排期。
- **不给 `FIXED` 增加立即数能力**：`FIXED` 的价值就在于「最简、纯字节」，
  加立即数会把它变成第二个 GPR 路径。

## 4. 后果

**正面**

- ADR-0012 §4 的「已知不覆盖」从两项收窄到一项（只剩 `bits 32`），
  8086/80186 侧指令集基本补完。
- `enter`/`leave` 这对过程帧指令在同一个 CPU 门控（`i80186`）下成套。

**代价**

- 多一个 kind 分支与一条编码正则；`InsnForm.kind` 的语义注释加一项。
- 形式 2213 → 2214、助记符 1042 → 1043（`check_insn_tables.py`
  与 `docs/development-status.md` 的关键数字要同步）。

**风险**

- **误配风险低**：`enter` 是唯一助记符，没有同签名竞争形式，不存在
  「落到别的行」的路径（这正是 BUG-019 的成因，此处不适用）。
- **`imm, imm8` 的签名可读性**：两个都是立即数，签名不带宽度信息，
  宽度由 kind 隐含。已在数据行注释与语法文档里写明，避免后来者按签名
  误判宽度。

## 5. 验证口径

| 面 | 判据 |
| --- | --- |
| 单元测试 | `enter 16, 0` = `C8 10 00 00`、`enter 0, 0` = `C8 00 00 00`、`enter 16, 4` = `C8 10 00 04`、`enter 0x1000, 1` = `C8 00 10 01`、`enter -16, 0` = `C8 F0 FF 00`；`bits 64` 同样 4 条字节不变 |
| 负例 | `enter 16` 报操作数个数错；`enter ax, 0` 报类型错；`enter 0x10000, 0`（帧大小越界）、`enter 16, 256` 与 `enter 16, -129`（层数越界）报值域错；`enter frame, 4`（`frame` 是已定义标签）可编且两趟一致；`cpu 8086` + `enter 16, 0` 报 80186 门控 |
| `nasm_diff_8086` | **不新增正例**：矩阵的 HEADER 固定 `bits 16` + `cpu 8086`，而 NASM 的 CPU 名是 `186`（不认 `80186`），同一份源码无法让两侧都进 80186 模式。既有 `enter 4, 0` 仍为 `both_err`，验证的是 8086 门控两侧一致（`leave` 同此处置） |
| `iced_check_8086` | **不新增用例**（复用 `nasm_diff.CASES`，无产物可解）。一次性核对（实施时）：`C8 10 00 00` → `enter 10h,0`（`Code` 408/410）、`C8 00 10 01` → `enter 1000h,1`、`C8 F0 FF 00` → `enter 0FFF0h,0` |
| `check_insn_tables.py` | 过；形式 2214、助记符 1043 |
| ctest | Debug 与 Release 全通过 |
| 文档 | `syntax-v0.1.md` §9.6 补 `enter` 条目、§9.7 缺口删 `enter`；`design-insn-tables.md` §5 一条实施记录；ADR-0012 §4 收窄；`development-status.md` 关键数字与未完成表 |

## 6. 落地顺序

1. `tools/insns.dat`：加 `enter imm,imm8 ENTER.C8 i80186` 与注释；
2. `tools/gen_insn_tables.py`：`ENC_ENTER_RE` + `kind=9` + 操作数校验
   （`ops == ["imm", "imm8"]`）+ `InsnForm.kind` 注释；
3. 重新生成 `src/lang_insn_tables.h`；
4. `src/lang_asm.c`：`emit_enter_form()` + `emit_insn_form()` 分发；
5. 单元测试（正例 10 条 + 负例 6 条）；
6. 文档同步与四面验证后提交。

## 否决方案

| 方案 | 否决理由 |
| --- | --- |
| 扩展 `FIXED` 支持立即数 | `FIXED` 的语义是「按序发射固定字节序列」，加立即数会让它长出第二套操作数语义；且 `FIXED` 行数众多（`pushf`/`cbw`/`pause` 等），改动面被无谓放大 |
| 新增 `imm16`/`imm8` 两个类型词并复用 GPR 路径 | GPR 的立即数是末尾单个、由 `InsnForm.imm` 单码描述；两个立即数要重写 `insn_imm_selectable` 与同签名排序，代价大于新增一个 kind，且会让所有 GPR 形式都背上「可能有两个立即数」的分支 |
| 用两条 `FIXED` 行覆盖常见常量 | `enter` 的两个操作数由用户给，常量穷举不可能覆盖 |
| 支持单操作数简写 | 与 SDM 不一致，且引入隐式默认值；lang 前端优先明确性 |
| 越界按 NASM 口径 warning + 截断 | 与全仓所有字段的既有口径冲突（`moffs`/`FAR.` 都报错），截断属静默错码 |
