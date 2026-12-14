---
title: 补齐 AMD FMA4 无数字助记符（VEX /is4 四操作数）
adr_id: ADR-0197
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-03
source_of_truth: false
---

# ADR-0197 补齐 AMD FMA4 无数字助记符（VEX `/is4` 四操作数）

- **状态**：Accepted（2026-12-03 用户确认按本方案实施）
- **日期**：2026-12-03
- **影响范围**：`tools/insns.dat`、`tools/cpus.dat`、`tools/xref_access.dat`、
  `tools/gen_insn_tables.py`、`src/lang_insn_tables.h`（重新生成）、
  `src/lang_asm.c`、`src/lang_disasm.c`、`tests/`、`docs/`
- **相关**：ADR-0001（数据驱动）、ADR-0002（首匹配）、ADR-0003（生成物）、
  ADR-0074（NASM 语法）、INV-01/03/04、FR-20（三层边界）、
  FR-33（VEX 时代缺口）、FR-56（FMA3 全族）、TC-278（FMA 置换别名）、
  `docs/design-insn-tables.md` §2、`docs/syntax-v0.1.md` §9

## 1. 背景与问题

TC-278 把 FMA 的 `123/312/321` 置换名按纯改名收口后，
普查里仍有 20 个助记符是 `reject`：

```
vfmaddps  vfmaddpd  vfmaddss  vfmaddsd
vfmsubps  vfmsubpd  vfmsubss  vfmsubsd
vfnmaddps vfnmaddpd vfnmaddss vfnmaddsd
vfnmsubps vfnmsubpd vfnmsubss vfnmsubsd
vfmaddsubps vfmaddsubpd vfmsubaddps vfmsubaddpd
```

它们**不是** FMA3 的别名，而是 AMD FMA4：

- NASM 3.02 `x86/insns.dat:2521-2597` 定义为
  `vex.m3.{w0,w1}.nds.l{0,1}.p1 <op> /r /is4`，map 为 0F3A，
  强制前缀 66，`/is4` 把第 4 个源寄存器写进**尾随 imm8 的高 4 位**。
- 每个助记符有两种内存位置：W=0 时第 3 操作数可为内存（`rvms`），
  W=1 时第 4 操作数可为内存（`rvsm`）。
  这里的 W 不是操作数宽度，而是**内存位置选择位**。
- NASM 用 `xmmreg*` 标记第 2 操作数可省略：
  三操作数写法 `vfmaddps xmm0, xmm1, xmm2` 表示 `src1 = dst`，
  编码时 VEX.vvvv = dst（因此与四操作数形式 `xmm0,xmm0,xmm1,xmm2` 同字节）。

当前 tatum 的 VEX 编码只支持 `NDS/NDD/NDS3` 三种 vvvv 角色，
没有 `/is4`，也没有 4 操作数的 VEX 表单；`tools/cpus.dat` 只有 FMA3 的 `fma` 键，
没有 `fma4`。因此这 20 个助记符全部报 `AS121`。

## 2. 决策

新增一个**数据驱动的 VEX `/is4` 后缀**，
并用 80 行数据登记 20 个助记符的四操作数与三操作数形式。

### 2.1 `/is4` 的语义

- 只允许 VEX；必须与 `/r` 同时出现，不得与 `/s`、`/n`、`+ib` 组合。
- 形式的最后两个操作数中，**最后一个仅寄存器的操作数**是 is4 源；
  另一个是 ModRM.rm。
- 发射顺序：VEX → opcode → ModRM → SIB/disp → `is4.code << 4`。
  is4 字节低 4 位必须为 0。
- `W` 由数据行静态给出：W=0 时 is4 是最后一个操作数、
  rm 是它前一个；W=1 时 rm 是最后一个操作数、is4 是它前一个。
  两种行都在 `insns.dat` 里显式列出，编码器不需要运行时猜。
- is4 操作数必须是 `vx`/`xmm`（仅寄存器）；
  最后两个操作数不允许同时可访存；否则报既有操作数类型/宽度诊断。

### 2.2 数据行

每个助记符 4 行（4 操作数 × 2 个内存位置，3 操作数 × 2 个内存位置）：

| 形式 | 打包操作数表 | 编码规格 |
| --- | --- | --- |
| 4 操作数，内存在第 3 | `vx,vx,vx/mvx,vx` | `VEX.NDS.66.0F3A:<op>/r/is4` |
| 4 操作数，内存在第 4 | `vx,vx,vx,vx/mvx` | `VEX.NDS.W.66.0F3A:<op>/r/is4` |
| 3 操作数，内存在第 2 | `vx,vx/mvx,vx` | `VEX.NDD.66.0F3A:<op>/r/is4` |
| 3 操作数，内存在第 3 | `vx,vx,vx/mvx` | `VEX.NDD.W.66.0F3A:<op>/r/is4` |

标量 `ss`/`sd` 把 `vx` 换成 `xmm`，内存换成 `m32`/`m64`，
L 恒为 0。打包 `ps`/`pd` 的 L 由 `vx` 宽度决定（16→0，
32→1）。全部形式 W 之外不再有宽度位：FMA4 用独立操作码区分 ps/pd/ss/sd，
W 只选内存位置。NASM 实测 `bits 16`/`bits 32`/`bits 64` 均接受同一编码，
故不设 `B32`/`B64` 模式旗标。

操作码：

| ps | pd | ss | sd |
| --- | --- | --- | --- |
| `68` vfmadd | `69` vfmadd | `6A` vfmadd | `6B` vfmadd |
| `6C` vfmsub | `6D` vfmsub | `6E` vfmsub | `6F` vfmsub |
| `78` vfnmadd | `79` vfnmadd | `7A` vfnmadd | `7B` vfnmadd |
| `7C` vfnmsub | `7D` vfnmsub | `7E` vfnmsub | `7F` vfnmsub |

`vfmaddsubps/pd` 为 `5C/5D`，`vfmsubaddps/pd` 为 `5E/5F`。

四操作数行排在前面，作为反汇编的规范形式；三操作数行是**仅汇编** 糖衣，
不进入反汇编反向索引，避免同一字节流出现两种文本。

### 2.3 CPU 能力

- `tools/cpus.dat` 的 `[isa]` 新增 `fma4  FMA4  avx  ext  32`。
- 只加到 AMD Bulldozer 家族：`bulldozer`、
  `piledriver`、`steamroller`、`excavator`。
  `zen` 及之后、全部 Intel 型号**不加**（Zen 起不再支持 FMA4）。
- `insns.dat` 的扩展字段写 `fma4`；
  未显式 `cpu` 时保持现有「不限制」行为，显式 `cpu` 时按能力掩码拒绝。

### 2.4 访存登记

- 4 操作数：`- - r r`（第 3/第 4 任一位置可能是内存，均只读）。
- 3 操作数：`- r r`。
- is4 位置是寄存器，不参与访存。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 只做四操作数，不做三操作数 | NASM 接受三操作数，普查模板也用它；只做四操作数会让 20 条继续 `reject`。 |
| 把无数字名当 FMA3 别名 | 编码不同（map 0F3A + `/is4` + 4 操作数）；TC-278 已用 NASM 字节证明。 |
| 在 `lang_asm.c` 里硬编码 20 个助记符 | 违反 INV-03/ADR-0001；40 行形状硬编码不可维护。 |
| 用 `+ib` 让用户写立即数代替 is4 | is4 是寄存器编码，不是立即数操作数；会暴露内部字节给源码。 |
| 只加 `/is4` 给 FMA4，不抽通用机制 | AVX 的 `vblendvps/vblendvpd/vpblendvb` 也用 `/is4`；通用后缀可直接复用。 |

## 4. 后果

**正面**

- 20 个 NASM 助记符从 `reject` 转为逐字节 `same`，FMA4 源码可直接迁移。
- `/is4` 成为通用 VEX 能力，后续 blends 族无需再改编码器。
- CPU 门控区分 `fma`（FMA3）与 `fma4`，不会把 FMA4 错误地开到 Intel/Zen。

**负面**

- 新增一个 VEX 后缀，生成器、编码器、反汇编器三处都要改；
  80 行数据需要 `$group` 或模板压缩，否则指令表继续膨胀。
- 三操作数形式与四操作数形式同字节，反汇编必须固定选四操作数文本；
  三操作数源码「解码后变成四操作数」属于可接受的文本差异（字节一致）。
- FMA4 是 AMD 专属且已被后续架构放弃，
  长期维护价值有限；但为了 NASM 兼容必须保留。
- is4 低 4 位必须为 0、最后两个操作数不能同时访存，解码器需要额外校验。

## 5. 复审触发条件

满足任一条件时重新评估本决策：

- NASM 或 SDM 修改 FMA4 的 `/is4` 语义、操作码或内存位置规则。
- 第二个 `/is4` 指令族落地时，发现当前后缀无法表达其操作数位置。
- 反汇编 → 重编不能回到原字节（任一 FMA4 形式）。
- `insns.dat` 中 FMA4 行超过 100 行且仍未用 `$group` 压缩。

## 6. 依据

- NASM 3.02 `x86/insns.dat:2521-2597` 的 FMA4 `rvms`/`rvsm` 行；
  `xmmreg*` 的可省略源语义。
- 逐字节实测（`nasm -f bin`，bits 16/32/64 同字节）：

| 源码 | 字节 | 说明 |
| --- | --- | --- |
| `vfmaddps xmm0, xmm1, xmm2, xmm3` | `C4 E3 71 68 C2 30` | 4 操作数，W=0，is4=第 4 |
| `vfmaddps xmm0, xmm1, xmm2, [eax]` | `67 C4 E3 F1 68 00 20` | 4 操作数，W=1，rm=第 4 |
| `vfmaddps xmm0, [eax], xmm2` | `67 C4 E3 79 68 00 20` | 3 操作数，W=0，vvvv=dst |
| `vfmaddps xmm0, xmm1, [eax]` | `67 C4 E3 F9 68 00 10` | 3 操作数，W=1，is4=第 2 |
| `vfmaddps ymm0, ymm1, ymm2, ymm3` | `C4 E3 75 68 C2 30` | 256 位，L=1 |

- `ndisasm -b64` 对上述字节统一输出四操作数文本（如
  `vfmaddps xmm0,xmm0,xmm1,xmm2`），支持「反汇编选四操作数」的决策。
- TC-278 卡「偏离项 3」：无数字名属 AMD FMA4，需另立 L2 ADR。
- `docs/comparison/insn-coverage-census-2026-12.md` §4 的 FMA 分类。
