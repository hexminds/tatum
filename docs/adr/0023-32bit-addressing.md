---
title: 80386 指令集补完（阶段四：32 位地址）
adr_id: ADR-0023
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-18
source_of_truth: true
---

# ADR-0023 80386 指令集补完（阶段四：32 位地址）

- **状态**：Accepted（2026-11-18 批准并实施，卡 TC-023 已 Done；
  §7 记录实施中的 4 处偏离）
- **日期**：2026-11-18
- **影响范围**：`src/lang_asm.c`（解析层的地址寄存器校验、`mem_analyze`、
  语句级前缀发射）、`tests/unit/test_lang_asm.c`、
  `tests/compare_nasm/`（新增对拍用例）、`docs/syntax-v0.1.md`、
  `docs/design-insn-tables.md`、`docs/development-{status,log}.md`
- **前置**：ADR-0020（S1）已 Accepted；本段与 S2/S3 无耦合

## 1. 背景与问题

ADR-0020 §1.1 的 **S4**：`0x67` 地址尺寸前缀 + 32 位寻址（`[eax]`、
`[eax+ecx*4]`、SIB）。这是五段里唯一一段**不新增指令、只新增寻址方式**
的工作——数据行一行都不用改，改的是「操作数怎么变成 ModRM/SIB」。

现状是「地址尺寸 = 代码模式」：解析层在 `bits 16` 只认 `bx/bp/si/di`，
`mem_analyze` 用 `a->bits == 16` 二选一，全仓没有 `0x67` 这个字节。

### 1.1 当前实测（`temp/build-v2`，2026-11-18，`bits 16`）

| 源码 | tatum（现在） | NASM 3.02 |
| --- | --- | --- |
| `mov eax, [eax]` | `address register must be bx, bp, si or di in 16-bit mode` | `67 66 8B 00` |
| `mov eax, [eax+4]` | 同上 | `67 66 8B 40 04` |
| `mov eax, [eax+ecx]` | 同上 | `67 66 8B 04 08` |
| `mov eax, [eax+ecx*4]` | 同上 | `67 66 8B 04 88` |
| `mov eax, [ecx*4]` | 同上 | `67 66 8B 04 8D 00 00 00 00` |
| `mov eax, [esp]` | 同上 | `67 66 8B 04 24` |
| `mov eax, [ebp]` | 同上 | `67 66 8B 45 00` |
| `mov eax, [eax+0x1234]` | 同上 | `67 66 8B 80 34 12 00 00` |
| `mov ax, [eax]` | 同上 | `67 8B 00` |
| `mov byte [eax], 1` | 同上 | `67 C6 00 01` |
| `lea eax, [eax+ecx*2]` | 同上 | `67 66 8D 04 48` |
| `jmp [eax]` | 同上 | `67 FF 20` |
| `mov eax, es:[eax]` | 同上 | `26 67 66 8B 00` |
| `lock add dword [eax], 1` | 同上 | `67 F0 66 83 00 01` |
| `mov eax, [esp*2]` | 同上 | `error: invalid 32-bit effective address` |
| `mov eax, [bx+eax]` | 同上 | `error: impossible combination of address sizes` |
| `mov eax, [rax]`（`bits 16`） | 同上 | `error: invalid operands in 16-bit mode` |

`bits 64`：

| 源码 | tatum（现在） | NASM 3.02 |
| --- | --- | --- |
| `mov rax, [eax]` | `address register must be 64-bit` | `67 48 8B 00` |
| `mov eax, [ebx+ecx*4]` | 同上 | `67 8B 04 8B` |
| `mov rax, [eax+0x10]` | 同上 | `67 48 8B 40 10` |

### 1.2 三条顺带发现的既有缺陷（静默错码 / 误拒）

这三条都不属于「缺 32 位地址」，但它们就在这段要改的代码里，
不修就会被 32 位寻址的用例放大。

1. **`[rax+rsp]` 静默丢变址**：tatum 给 `48 8B 04 20`——SIB 的
   index 字段 = 4，而 4 在 SIB 里表示「无变址」，还原出来是 `[rax]`。
   NASM 给 `48 8B 04 04`（base=rsp、index=rax）。**同样的错码在
   `[eax+esp]` 上会一模一样**（32 位地址 SIB 同一张表）。
2. **`[rax+r12*2]` 被误拒**：tatum 报 `rsp/r12 cannot be an index
   register`。判据写的是 `(code & 7) == 4`，把 r12 与 rsp 混成一个。
   实际上 r12 作变址完全合法（`REX.X` 给出第 4 位，NASM 给
   `4a 8B 04 60`），只有 `code == 4`（esp/rsp）才是「无变址」。
3. **手写编码路径丢段前缀**：`bits 16` / `cpu 386` /
   `sgdt fs:[bx]` 给 `0F 01 07`，NASM 给 `64 0F 01 07`。
   原因是 `emit_seg_prefix` 只在 `enc_insn_db`（数据表路径）里被调用，
   手写路径（`enc_desc_mem`/`enc_desc_rm`/`enc_moffs` 等）从不看
   `op->seg`。**`0x67` 如果照同样方式插，会重演这个缺陷。**

## 2. 决定

### D1 地址尺寸由操作数决定，模式只提供「默认值」

三种地址尺寸：16（只有 `bits 16` 可写）、32（任何模式）、64（只有
`bits 64`）。规则：

| 来源 | 地址尺寸 |
| --- | --- |
| 有 base | `base->width * 8` |
| 无 base、有非 VSIB index | `index->width * 8` |
| 都没有（纯位移 / moffs / RIP 相对） | 模式默认：`bits 16` → 16、`bits 32` → 32、`bits 64` → 64 |

`0x67` 的判据只有一句：**地址尺寸 ≠ 模式默认地址尺寸**。这与
`want_size_prefix` 同构但默认值不同——**操作数尺寸在 64 位模式默认
32，地址尺寸在 64 位模式默认 64**，所以 `0x67` 只由 32 位地址触发，
写成 `want_addr_prefix(a, abits)`，S5（`bits 32`）落地时这一处不用
再改。

### D2 `0x67` 在语句级发射，顺序 seg → 67 → rep/lock → 66

前缀字节是「整条指令」的属性，不是某个编码器的属性。既有结构恰好
在语句级已经有一个前缀汇合点（`rep`/`lock` 就在那里写），但
`emit_seg_prefix` 被放在 `enc_insn_db` 里面，导致手写路径拿不到
（§1.2 缺陷 3）。

改法：把 `emit_seg_prefix` 从 `enc_insn_db` 提到语句级，紧跟
`prefix_byte` 之后；`0x67` 排在 seg 之后、`0x66` 之前：

```
[rep/lock] [段前缀] [0x67] [0x66] [REX] [opcode] [ModRM/SIB/disp] [imm]
```

与 NASM 的实测对照（`bits 16`）：

| 源码 | NASM | 本 ADR |
| --- | --- | --- |
| `mov eax, es:[eax]` | `26 67 66 8B 00` | 同 |
| `es mov eax, [eax]` | `26 67 66 8B 00` | 同 |
| `lock add dword [eax], 1` | `67 F0 66 83 00 01` | `F0 67 66 83 00 01`（**不同**） |

`lock`/`rep` 与 `0x67` 的先后在架构上无意义（legacy 前缀组无序），
本仓的既有口径是把语句级前缀放在最前（与 `cs movsd` → `2E 66 A5`
一致），故保持 `rep/lock` 第一，只记录这处字节差异，不改。

代价与收益：`emit_seg_prefix` 上提后**既有输出零变化**——段前缀本来
就在 `rep/lock` 之后、`0x66` 之前，换的只是「在哪个函数里写」；
顺带把 §1.2 缺陷 3 修掉。

落点：语句发射函数里 `put8(b, prefix_byte(pfx))` 之后，重定位偏移与
`resolve_rip_fixes` 的调整量从「有前缀 +1」改成「实际发射的前缀字节
数」。这段已有 `reloc_base` 与 `pfx != PFX_NONE ? 1 : 0` 两处，改成
一个 `shift` 变量即可。

### D3 `mem_analyze` 按地址尺寸分支，不按代码模式

`mem_analyze` 现在用 `a->bits == 16` 二选一。改为先算 `abits`，
`abits == 16` 走 16 位表（不碰现有代码），否则走 32/64 位表（同样
不碰）。**16 位 mod/rm 计算一行都不改**（ADR-0017 的警告）。

32 位地址走的是既有 32/64 位代码，唯一的差别是 `rex_b`/`rex_x` 在
`bits 16` 下必须恒为 0——解析层已拒绝 `code >= 8` 的地址寄存器
（D5），所以不额外加判断。

### D4 esp/rsp 的位次校正，与 `r12` 判据收窄

SIB 的 index 字段是 3 位，`100` 表示「无变址」，因此 **esp/rsp 不能
作变址**。但 `[eax+esp]` 是用户自然写法（减法指针运算），必须能编：

- **解析层**：`[base+index]` 里若 index 是 esp/rsp 而 base 不是，
  交换两者（`[eax+esp]` → base=esp、index=eax）。两者都是 esp/rsp
  时报错（NASM 也拒）。
- **判据收窄**：`rsp/r12 cannot be an index register` 的判据由
  `(code & 7) == 4` 改为 `code == 4`。r12 作变址合法（`REX.X`），
  这是 §1.2 缺陷 2。
- `r12` 作基址不受影响（`49 8B 04 24` 已经是正确的）。

### D5 能力门控只在 `bits 16` 的 32 位地址上

- `bits 16` + 地址尺寸 32 → 复用 `width_needs_i386(a, 4)`：`cpu 8086`/
  `286` 报错，`386` 起放行。文案与既有「32 位操作数」区分：
  `32-bit addressing requires 80386 or later`。
- `bits 16` + 地址尺寸 64 → 解析层直接拒（`64-bit address register is
  not available in 16-bit mode`）。
- `bits 64` + 地址尺寸 32 → **无额外门控**（`0x67` 在长模式是基础
  能力，NASM 同样无条件支持），只要能编出 64 位代码就已经有其前提。

### D6 三条诊断文案

| 场景 | 文案 |
| --- | --- |
| `bits 16` 写 `[rax]` | `64-bit address register is not available in 16-bit mode` |
| `bits 16` 写 `[ax]`（非 bx/bp/si/di） | `address register must be bx, bp, si or di in 16-bit mode`（沿用） |
| `bits 16` 写 `[al]` | `address register must be a 16- or 32-bit general register in 16-bit mode` |
| `bits 16` 写 `[r8d]` | `register 'r8d' is not available in 16-bit mode` |
| `bits 16` 写 `[es]` | `segment registers cannot be used as address registers` |
| 16 位与 32 位地址寄存器混用（`[bx+eax]`） | `address registers in a memory operand must have the same size` |
| `bits 64` 写 `[bx]` | `16-bit addressing is not available in 64-bit mode` |
| `bits 64` 写 `[al]` | `address register must be a 32- or 64-bit general register` |
| `bits 16` 写 `[esp*2]`（比例变址） | 沿用既有 `rsp/r12 cannot be an index register`（判据收窄后只对 esp/rsp 触发） |
| `[esp+esp]` | `esp/rsp cannot appear twice in a memory operand` |

## 3. 不做的事

1. **不做 `bits 32`**（S5 / roadmap G4）。本段写的 `want_addr_prefix`
   留好了位置，但 `bits 32` 的默认尺寸、段默认宽度等不碰。
2. **不做 moffs 的 32 位地址**：`bits 16` 的 `mov eax, [0x12345678]`
   走 `A1` moffs16，现在报「out of range」。要支持得先有「强制 32 位
   绝对地址」的写法（`[dword 0x...]` 之类），本仓没有这个语法。
   NASM 在这条上是**静默截断**（给 `66 A1 78 56`），不跟。
3. **不复刻 NASM 的「无基址变址」分解优化**：`[eax*2]` NASM 编成
   `[eax+eax*1]`（8 字节），本仓按 SDM 的 SIB base=101 + disp32 编
   （9 字节）。两者语义相同，按「与 SDM 一致」的口径保留后者。
4. **不加 16 位地址在 `bits 64`**：长模式没有 16 位寻址，
   解析层直接拒。
5. **不动远指针（`ptr1616`）与 `far` 的段选择子**：那是立即数语义，
   与地址尺寸无关。

## 4. 替代方案与否决

| 方案 | 否决理由 |
| --- | --- |
| 在每个编码器里各自插 `0x67` | 就是 §1.2 缺陷 3 的成因：手写路径漏一个就是静默错码，且 VEX/EVEX 路径还要再来一遍 |
| 用「`bits` 指令之外的新伪指令」控制地址尺寸（如 `a32`） | 语法层新增单位，且与 NASM 源码不可互编；地址尺寸本来就由操作数决定 |
| 让 `[eax+esp]` 直接报错（像现在的静默错码改成显式拒绝） | 这是用户自然写法，NASM 支持；交换 base/index 只需两行 |
| 保留 `(code & 7) == 4` 的宽松判据、只拒绝不交换 | 会把 `[rax+rsp]` 从「静默错码」变成「误拒」，仍然不对 |
| 把 `emit_seg_prefix` 留在 `enc_insn_db`、另在手写路径各补一次 | 五处以上重复，正是本轮要消灭的形态 |

## 5. 验证计划

1. **逐例对拍**（每例独立目录）：§1.1 两张表的全部正例 + `[esp*2]`/
   `[esp+esp]`/`[bx+eax]`/`[rax]` 等负例，与 NASM 3.02 对照。
   负例按「两侧都拒」判，不要求文案一致。
2. **既有字节零变化**：`bits 16` 的 16 位寻址全部用例、`bits 64` 的
   64 位寻址全部用例、段前缀现有用例。
3. **前缀顺序**：`es:[eax]` → `26 67 66`；`lock add dword [eax], 1`
   → `F0 67 66`（与 NASM 的 `67 F0 66` 差在 lock 位次，记录不改）。
4. **单测**：正例（上述寻址形态 × `bits 16`/`bits 64`）、负例
   （尺寸混用、esp 作变址、`bits 64` 的 16 位地址）、门控
   （`cpu 8086`/`286` 的 32 位地址）、既有缺陷回归
   （`[rax+rsp]`、`[rax+r12*2]`、`sgdt fs:[bx]`）。
5. **回归**：`nasm_diff_8086`（303 例）与 `iced_check_8086`（276 例）
   零 mismatch——两者都在 `cpu 8086`，32 位地址会被门控拒绝。
6. **完整 ctest**：Debug 与 Release 各 232 用例全通过。
7. **四道文档门禁** + `doc_version --bump`。

## 6. 落地顺序

1. 解析层：地址寄存器校验放开 32 位（`bits 16`）与收窄（`bits 64`）、
   尺寸一致性、esp/rsp 交换、`code == 4` 判据。
2. `mem_analyze`：`abits` 分支 + `MemEnc.addr_pfx`（或直接由语句级算）。
3. 语句级：`emit_seg_prefix` 上提 + `emit_addr_prefix` +
   `shift` 归一化（重定位与 RIP 修正）。
4. 补单测 → 逐例对拍 → 四面验证 → 文档同步 → 提交。

## 7. 实施偏离（2026-11-18，TC-023）

四处。前两处是 ADR 写错/写漏（按实测修正），后两处是「顺带补的
一致性」，方向未变。

### 偏离 1：模式默认地址尺寸是「16/32/64」不是「16/32」

原案 D1 的表写「都没有 → 模式默认：`bits 16` → 16，否则 32」。
这在 `bits 64` 上是错的：**长模式的默认地址尺寸是 64**，32 位地址
才是要发 `0x67` 的那一侧。照原文实现会让 `mov rax, [rbx]` 发一个
多余的 `0x67`，而 `mov rax, [eax]` 反而不发。

实施时把默认值抽成 `mode_addr_bits(a)`（16/32/64），`0x67` 只在
`abits != mode_addr_bits(a)` 时发射。ADR D1 已按实测改正。

**这条同时是「`want_addr_prefix` 与 `want_size_prefix` 同构但不能
共用默认值」的注记**：前者按地址尺寸、后者按操作数尺寸，64 位模式
下两者默认值相差一档（64 vs 32）。

### 偏离 2：`[reg*1]` 按基址编（ADR 未提）

原案没提「无基址 + 比例 1」这种写法。实测发现它走无基址分支：
`[rax*1]` → `48 8B 04 45 00 00 00 00`（SIB base=101 + disp32，8 字节），
而它是 `[rax]` 的同义写法，NASM 给 `48 8B 00`。

解析层加一句：`scale == 1 && !op->base` 时把寄存器放到 base 位。
字节从 8 变成 3，且 `[rsp*1]` 之类的写法从「报错」变成正确编码
（它撞的是 `esp` 不能作变址那条，而按基址编就没有这个问题）。

`[reg*2]` 这类**真正的**无基址比例变址仍走 SDM 写法（SIB base=101 +
disp32，带 4 字节零位移），与 NASM 的「分解成 `[reg+reg*1]`」不同，
按 ADR §3 第 3 条的既定口径保留。

### 偏离 3：段寄存器作地址寄存器有了专属文案

原案 D6 只列了「16/32 位混用」等五条。实测 `[es]` 原来落在
`address register must be bx, bp, si or di in 16-bit mode` 这条——
它既没说「段寄存器不行」，又会在 32 位地址放开后变成误导。改为在
宽度判断之前单独拦：

```
segment registers cannot be used as address registers
```

`[es]` 与 `[fs]` 都走这条（`[fs:bx]` 是段超越、不是地址寄存器，
不受影响）。

### 偏离 4：`bits 64` 的两条地址寄存器文案拆开

原来只有一条 `address register must be 64-bit`，同时覆盖「写了
`[bx]`」与「写了 `[al]`」。放开 32 位地址后两者要分开：

| 源码 | 文案 |
| --- | --- |
| `bits 64` / `mov rax, [bx]` | `16-bit addressing is not available in 64-bit mode` |
| `bits 64` / `mov rax, [al]` | `address register must be a 32- or 64-bit general register` |

`bits 16` 侧同理拆成 `64-bit address register is not available in
16-bit mode` 与 `address register must be a 16- or 32-bit general
register in 16-bit mode`。ADR D6 已补齐这四条。
