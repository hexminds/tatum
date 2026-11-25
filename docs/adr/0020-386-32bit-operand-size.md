---
title: 80386 指令集补完（阶段一：32 位操作数尺寸）
adr_id: ADR-0020
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: true
---

# ADR-0020 80386 指令集补完（阶段一：32 位操作数尺寸）

- **状态**：Accepted（2026-11-18 用户批准，TC-020 已按本 ADR 落地；实施
  偏离见 §7）
- **日期**：2026-11-18
- **影响范围**：`tools/insns.dat`（`push`/`pop`/`jmp`/`call` 的 r32 行、
  `mov` 的 `moffs32` 两行）、`tools/gen_insn_tables.py`（`N64` 旗标、
  `moffs32` 类型词、`MOFFS.o32`）、`src/lang_insn_tables.h`（生成物）、
  `src/lang_asm.c`（32 位门控、`0x66` 判据、`in`/`out` 累加器、
  `xchg` 短形式、`emit_moffs_form`）、`tests/unit/test_lang_asm.c`、
  `docs/syntax-v0.1.md`、`docs/design-insn-tables.md` §5
- **相关**：ADR-0012（8086 完整性，§4 把 `bits 32` 列为未覆盖）、
  ADR-0010（`FIXED` 的 `o16`/`o32`）、ADR-0011（`0F` 宽形式与
  `allow_wide`）、ADR-0018（`8C`/`8E` 的位宽语义，同属「32 位形式」缺口）

## 1. 背景与问题

用户要求「完成 80386 的全部指令」。这句话在实现上不是一个改动，而是
五个互相独立、规模差一个数量级的工程。本节先把边界钉死，再只决定第一段。

### 1.1 「80386 的全部指令」的五段

| 段 | 内容 | 当前状态 | 规模 |
| --- | --- | --- | --- |
| **S1 32 位操作数尺寸** | `bits 16` 下用 `0x66` 走 32 位操作数与 32 位立即数（`mov eax, ebx` = `66 89 D8`） | 全部报错 | 中 |
| **S2 386 新增指令** | `shld`/`shrd`、`pushad`/`popad`/`pushfd`/`popfd`、`lfs`/`lgs`/`lss`、`insd`/`outsd`、`smsw`/`lmsw` 的 32 位形式 | 除 `smsw` 外全部 `unsupported instruction` | 小–中 |
| **S3 控制/调试/测试寄存器** | `mov r32, cr0`/`mov cr0, r32`/`dr`/`tr` | 报错（且依赖 S1） | 中 |
| **S4 32 位地址尺寸** | `0x67` 前缀 + `[eax]`、`[eax+ebx*4+disp]`（SIB） | `address register must be bx, bp, si or di` | **大** |
| **S5 `bits 32` 模式** | 默认操作数/地址尺寸为 32、`0x66` 语义反转 | `32-bit output is not implemented yet` | **大** |

S5 是 roadmap 的 G4；S4 是 G4 的前置（`bits 32` 没有 32 位寻址就没有意义）。
S1 是 S3 的前置（`mov eax, cr0` 的寄存器是 r32）。S2 与 S1 独立，但
`shld eax, ebx, 4`、`lfs eax, [bx]` 这类「386 唯一有价值的写法」都要 S1。

### 1.2 当前实测（`temp/build-v2`，2026-11-18，`bits 16` + `cpu 386`）

| 源码 | Tatum（现在） | NASM 3.02 |
| --- | --- | --- |
| `mov eax, ebx` | `32-bit operand is not available in 16-bit mode` | `66 89 D8` |
| `add eax, 1` | 同上 | `66 83 C0 01` |
| `mov eax, 0x12345678` | 同上 | `66 B8 78 56 34 12` |
| `mov eax, [bx]` | 同上 | `66 8B 07` |
| `inc eax` | 同上 | `66 40` |
| `push eax` / `pop eax` | `operand 1 of 'push' must be a 16-bit general register` | `66 50` / `66 58` |
| `jmp eax` / `call eax` | `operand 1 of 'jmp' must be an immediate operand` | `66 FF E0` / `66 FF D0` |
| `mov dword [bx], 5` | `32-bit operand is not available…` | `66 C7 07 05 00 00 00` |
| `in eax, dx` / `out dx, eax` | `32-bit accumulator is not available in 16-bit mode` | `66 ED` / `66 EF` |
| `mov eax, [0x1234]` | 同上（落到 `moffs` 之外） | `66 A1 34 12` |
| `movsd` / `lodsd` / `rep movsd` | `66 A5` / `66 AD` / `66 F3 A5` ✅ | 同 |
| `cwde` / `cdq` | `66 98` / `66 99` ✅ | 同 |
| `mov eax, [eax]`（32 位**地址**） | `address register must be bx, bp, si or di` | `67 8B 00` |

### 1.3 为什么先做 S1

- 它是「32 位」的**共同底座**：S3 的 `mov eax, cr0`、S2 的
  `shld eax, ebx, 4`、S4 的 `[eax]` 都要它先成立。
- 它的机制**大部分已经在位**：`gprW`/`gprmW` 类型词、`iz`/`io` 立即数、
  `emit_modrm` 的 16 位寻址都不区分 16/32；`FIXED.o32`（`cwde`/`cdq`）、
  `enc_string`（`movsd`）、`allow_wide`（`smsw`）三条路径已经各自实现了
  「32 位发 `66`」。缺的是一条**统一判据**与一道**人为闸门**。
- 风险可控：改动落在「宽度 → 前缀」的判据上，不触碰 ModRM 计算。

## 2. 决定

### D1 模式默认宽度只有一个来源

引入一处判据函数（内部辅助，不进公开头文件）：

```
/* 该宽度在本模式下是否需要 0x66 */
static bool want_size_prefix(const Asm *a, int width) {
    if (width == 1 || width == 8) { return false; }
    return (a->bits == 16) ? (width == 4) : (width == 2);
}
```

宽度 1（8 位操作数）与宽度 8（由 REX.W 表达）恒不发 `0x66`，直接短路，
不依赖 `bits` 的取值。
- `bits 16`：默认 16，宽度 4 才发 `66`（宽度 8 不可用，由守卫拦）。
- `bits 64`：默认 32，宽度 2 发 `66`；宽度 8 走 REX.W，不发 `66`。
- `bits 32`：默认 32，宽度 2 发 `66`——本轮不支持 `bits 32`，
  但写成上面的形式后 S5 落地时这一处**不需要再改**。

`f->no66`（描述符类指令：「宽度 2 也不发 `66`」）在判据之后单独生效，
语义不变（ADR-0018 已固定 `8C`/`8E` 两行的取值）。

### D2 移除 `emit_gpr_form` 的 32 位闸门，并给手写路径补门控

```c
    if (a->bits == 16 && (width == 4 || width == 8)) { ... }
```
改为只拦宽度 8（`64-bit operand is not available in 16-bit mode`，
与 `smsw`/`str` 那条既有文案同口径）。宽度 4 交给 D1 的前缀判据，另加
386 门控（判据收在一处）：

```c
static bool width_needs_i386(const Asm *a, int width) {
    return a->bits == 16 && width == 4 && !cpu_has(a, CPU_FEAT_I386);
}
```

**手写路径要各判一次**（实施中补上）：`in`/`out`（`enc_in_out`）与
描述符类（`enc_desc_rm`：`sldt`/`str`/`smsw`）不经过数据表的 feature
门控，删掉原来那句硬报错之后 `0x66` 会静默发到 8086/286 上。三处共用
上面同一个判据函数，文案统一为
`32-bit operand of '<mn>' requires 80386 or later`。

### D3 `push`/`pop`/`jmp`/`call` 的 r32 形式需要「非 64 位模式」旗标

这四个助记符现在是「一行 16 位 + 一行 64 位」，**32 位形式在 64 位模式下
不可编码**（`push eax` 在 64 位里不存在，`50` 是 `push rax`），
故不能直接换成 `gprW`。

`FIXED` 已有 `n64`（「非 64 位模式才可编码」，TC-014/ADR-0012）。
给 `GPR` 形式加同名旗标 `.N64`，语义与判据与 `FIXED` 完全一致，
发射阶段复用同一句守卫（在 `only64` 旁边）。新增数据行：

```
push        gpr32             GPR.N64.NONE:50/o         i386
pop         gpr32             GPR.N64.NONE:58/o         i386
jmp         gpr32             GPR.N64.NONE:FF/4         i386
call        gpr32             GPR.N64.NONE:FF/2         i386
```

行序：`push`/`pop` 的 r32 行放在 `gpr16` 之后、`gpr64` 之前（同宽度
互斥，行序不影响）；`jmp`/`call` 的 r32 行必须放在 `rm64` 之前
（既有注释已写「`mfar`/`m16` 必须在 `rm64` 之前」的理由：`rm64` 的
`D64` 会先匹配未写宽度的内存操作数）。

### D4 `moffs32`：32 位累加器的绝对地址形式

`mov eax, [0x1234]` = `66 A1 34 12`。新增类型词 `moffs32`（与
`moffs8`/`moffs16` 同一个匹配器，只用于让 `gpr32` 行有对称的操作数类型），
并给 `MOFFS` 编码串加可选 `o32`（复用 `FIXED` 的 `o32` 语义：
`bits == 16` 时先发 `0x66`）：

```
mov         gpr32,moffs32     MOFFS.o32.B16.A1          i386
mov         moffs32,gpr32     MOFFS.o32.B16.A3          i386
```

`B16` 保留：`bits 64` 下 `moffs` 的 16 位绝对地址形式不成立（既有口径）。

### D5 `in`/`out` 的 32 位累加器

`enc_in_out` 里 `bits 16 && w == 4` 的错误删掉，`size_pfx` 改用 D1 判据
（`66 ED`/`66 EF`）。端口寄存器仍只允许 `dx`（不变）。

### D6 `xchg` 的短形式

`xchg eax, ebx` = `66 93`：既有「`90 + r`」特例路径要按 D1 补 `0x66`。

**实测修正**：该路径不是宽度无关的特例，而是两条数据行
（`xchg gpr16,ax` / `xchg ax,gpr16`），宽度写死在类型词里，`0x66`
由 D1 判据自动给出。故 32 位形式必须补两行数据（见 §7 偏离 3），
补后 `bits 64` 的 `xchg eax, r8d` 也从 `44 87 C0` 变成更短的 `41 90`。

### D7 32 位**地址**明确不支持

`[eax]`/`[eax+ebx*4]` 继续报 `address register must be bx, bp, si or di
in 16-bit mode`。S4 才做 `0x67` 与 SIB。本 ADR **不**动 `mem_analyze`
的 16 位 mod/rm 计算（ADR-0017 已警告不要碰）。

### D8 `bits 32` 明确不支持

`bits 32` 继续报 `32-bit output is not implemented yet; use bits 16 or
bits 64`，S5 处理。本 ADR 的所有改动都在 `bits 16` 与 `bits 64` 两个
既有模式下生效，`bits 32` 的报错文案不变。

## 3. 不做的事

| 项 | 理由 |
| --- | --- |
| S2 的 386 新指令（`shld`/`shrd`/`pushad`/…） | 独立一张卡，与 S1 无代码重叠（除 `pushad` 需要 `o32`，而 `o32` 已存在） |
| `mov cr`/`dr`/`tr` | 需要新的操作数类别（控制寄存器不是 GPR，编码在 ModRM.reg），S3 |
| 32 位地址（`67`/SIB） | S4，规模与 G1 相当 |
| `bits 32` | S5 = roadmap G4 |
| `esc`（8087 转义） | NASM 也不接受裸写，价值最低 |
| NASM 的 `dword` 无宽度裸内存推导差异 | `mov [bx], eax` 的宽度由寄存器给出，属既有机制，不新增语义 |

## 4. 替代方案与否决

| 方案 | 否决理由 |
| --- | --- |
| 一张卡做完 S1–S5 | 五段互相有前置关系（S3 依赖 S1、S4 是 S5 前置），一次性做完无法分段验证；`bits 32` 会重写模式守卫，与 S1 的判据改动混在一笔提交里无法判责 |
| 用 `B32` 新旗标而不是复用 `n64` | `n64` 已是「非 64 位模式才可编码」的既有谓词（`FIXED` 用它，TC-014 已冻结语义），同一谓词两个名字会让「`push fs` 在 64 位报错」与「`push eax` 在 64 位报错」走两条代码路径 |
| 把 `push gpr16`/`gpr64` 换成 `gprW` | `push eax` 在 64 位模式**不可编码**，`gprW` 会静默编成 `push rax`（`50`）——静默错码 |
| 在 `match` 阶段就拒绝宽度 4 | 32 位操作数是本轮要**支持**的形态，拒绝点必须只在「模式不支持」的语义处（D2/D8） |
| 拆 `B16`/`B64` 两行绕开宽度 4 | 生成器去重只看「操作数签名 + 立即数码」，同签名两行会被判重复行（ADR-0018 已记录） |

## 5. 验证计划

| 面 | 判据 |
| --- | --- |
| 单元测试 | 新增 ≥ 30 条：§1.2 表中每个 Tatum 报错的写法都要变正例，字节逐个对齐 NASM 3.02；`bits 16` 的既有 16 位断言**零变化**；`bits 64` 的既有断言**零变化**（`0x66` 判据对 width == 2 的结果不变） |
| 负例 | `bits 16` 下 `push rax`/`mov rax, rbx` 仍报 64 位不可用；`bits 64` 下 `push eax`/`jmp eax` 报「非 64 位模式」（新 `N64` 守卫）；`[eax]` 仍报地址寄存器错 |
| `nasm_diff_8086` | 现有 303 例零变化（矩阵 HEADER 固定 `cpu 8086`，而 32 位操作数要 `i386`，故不进矩阵）→ 新增用例需自带上调 CPU，与 `enter` 同处置：**不加进 CASES**，字节由单测 + 一次性 NASM 对拍钉住 |
| `iced_check_8086` | 复用 `nasm_diff.CASES`，故无新增；32 位操作数的字节用一次性 iced 核对（解出 `Code` 的 32 位变体） |
| `check_insn_tables.py` | 类型词 75 → **76**（`moffs32`），形式 2214 → **2218**；`N64` 与 `MOFFS.o32` 要有正反例 |
| ctest | Debug 与 Release 各 232 用例全过（用例数不新增 ctest 项） |
| 文档 | `syntax-v0.1.md` §9.6 补「32 位操作数（`0x66`）」小节 + §9.7 缺口收窄；`design-insn-tables.md` §5 一条实施记录；ADR-0012 §4 的 `bits 32` 条目不动（S5 才动） |

**实际结果**（2026-11-18）：形式 2214 → **2237**（计划 2218，多出的 19 条
是把累加器短形式一并补齐，见 §7 偏离 1–3）、助记符 1043（不变）、类型词
75 → **76**（计划里的 `moffs32` 之外另加 `eax`）；单测 7312 → **7430**；
`nasm_diff_8086` 303 例与 `iced_check_8086` 276 例**零变化**；
ctest 232/232（Debug 与 Release 均全过）。

## 6. 落地顺序

1. `src/lang_asm.c`：D1 判据函数 + D2 闸门 + D5 `in`/`out` + D6 `xchg`；
2. `tools/gen_insn_tables.py`：`N64` 旗标、`moffs32` 类型词、`MOFFS.o32`；
3. `tools/insns.dat`：D3 四行 + D4 两行；
4. 重新生成 `src/lang_insn_tables.h`，`check_insn_tables.py` 计数同步；
5. 单元测试：§1.2 全表正例 + 三类负例；
6. 文档同步（syntax / design / status / log / ADR 索引）；
7. 四面验证（`test_lang_asm` / `nasm_diff` / `iced_check` / ctest）后提交。

## 7. 实施偏离与新增（2026-11-18，TC-020）

| # | 项 | 计划 | 实际 | 原因 |
| --- | --- | --- | --- | --- |
| 1 | `$arith eax,imm` | 未列 | 新增 1 行（展开 8 条） | `add eax, 0x12345678` 修前 `66 81 C0 …`，NASM `66 05 …` |
| 2 | `$incdec gpr32` | 未列 | 新增 1 行（展开 2 条） | `inc eax` 修前 `66 FF C0`，NASM `66 40` |
| 3 | `xchg` 短形式 | D6 假定「既有特例路径补 `0x66` 即可」 | 必须新增 2 行数据 | 「`90 + r`」是两条数据行而非特例路径，宽度写死在类型词里 |
| 4 | 类型词 `eax` | 未列 | 新增（`K_FIXREG`，`reg_w = 4`） | 上述三条短形式写成 `gpr32,eax` / `eax,imm` 的定寄存器形式 |
| 5 | `far` 反向检查 | 未列 | 新增 `OPF_FAR_OK`（2048）+ `emit_insn_form` 入口统一判 | 加 `m32` 行后 `jmp far dword [bx]` 静默变近跳转 `66 FF 27`——既有缺口被暴露 |
| 6 | `N64` 判定阶段 | D3 说「发射阶段复用同一句守卫」 | 匹配阶段额外排除 GPR 的 `n64`（`f->kind == 4`） | 否则 `jmp m32` 先接走 `bits 64` 的 `jmp [rax]` |
| 7 | `report_match_error` 文案 | 未列 | `bd->reg_w` → `bd->reg_w * 8` | 既有 bug：`reg_w` 单位是字节，文案打印成「2-bit general register」 |
| 8 | 32 位闸门的位置 | D2 只写「改 `emit_insn_form` 那一句」 | 判据收成 `width_needs_i386()`，**三处共用**（`emit_gpr_form`/`enc_in_out`/`enc_desc_rm`） | 删掉 `enc_in_out` 的硬报错后 `cpu 80286` + `in eax, dx` 静默编出 `66 ED`（实测）；描述符类同样不经过数据表 feature 门控 |

**回滚项**：`push imm32`（`GPR.B16.NONE:68/n+id`）。加上之后 `push 0xFFFF`
从 `6A FF` 变 `68 FF FF`、`push 0x10000` 反而报错（NASM 分别 `6A FF` /
`6A 00`）——共享宽度的 `gw` 推导把立即数选宽了。**已回滚**，留到
「立即数宽度择优」解决后再做。

**顺带发现但未修的既有缺陷**（与 32 位操作数无关）：
- `rep` 前缀顺序：`rep movsd` 在 `bits 16` 得 `F3 66 A5`，NASM `66 F3 A5`；
  `rep movsw` 在 `bits 64` 同样。
- 段前缀词 `es mov eax, [bx]`：`bits 16` 被拒、`bits 64` 接受，行为不一致。

**本 ADR 只覆盖 §1.1 的 S1**。S2（386 新增指令）、S3（控制/调试/测试
寄存器）、S4（32 位地址）、S5（`bits 32`）各自需要独立 ADR。
