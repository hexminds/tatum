---
card_id: TC-065
title: 反汇编器第二批之二：EVEX（62）
level: L2
status: Done
owner: funnyddq
created: 2026-11-20
related_adr: [ADR-0053]
related_task: [P12]
related_inv: [INV-01]
---

# TC-065 反汇编器第二批之二：EVEX（`62`）

> **L2**：只动 `src/lang_disasm.c` 与测试；不改 `insns.dat`、不改编码路径、
> 不动 Golden 期望字节。决策依据 `adr/0053-disassembler-shared-tables.md`
> D7，渲染契约见 `design-disassembler.md` §7.2。
>
> 本卡是 P12 的最后一块。VEX 已在 TC-064 落地，操作数位置（`role`/`store`）
> 与 `W` 校验可以直接复用；EVEX 的**新增成本全在四件事**：`62` 的 4 字节
> 前缀位域、`disp8 × N` 元组压缩、五号寄存器的第五位（`V'`/`R̄'`/`X̄'`/`B̄'`）、
> 以及装饰符（`{k}{z}`/`{1toN}`/`{rn-sae}`/`{sae}`）的渲染位置与权限判定。

## 目标

`kind = 6`（EVEX）全部可解：`62 P0 P1 P2` 前缀、32 个向量寄存器、
`disp8 × N` 压缩位移、掩码/零合并/广播/舍入/`sae` 装饰符，文本必须能被
tatum 重新汇编出相同字节（ADR-0053 D3）。

## 设计方案

1. **前缀解析**（新增 `parse_evex()`，在 `parse_vex()` 旁）：
   ```
   62： P0 = R̄X̄B̄R̄' 0 0 mm      mm 只 2 位（1=0F、2=0F38、3=0F3A）
        P1 = W vvvv 1 pp         bit2 是 AVX-512 固定位，必须为 1
        P2 = z L'L b V' aaa      L'L 在 bit6:5，b 在 bit4，V' 在 bit3
   ```
   `mm` 与 `InsnForm.map` 的取值域重合（1/2/3），直接当桶键；`mm == 0` 不是
   合法 EVEX，判失败退回 `db`。**`bits != 64` 时 `0x62` 不是 EVEX**（16/32 位
   模式它是 `BOUND`/非法），必须走传统映射。
2. **五号寄存器**：`reg = (ModRM.reg) | R̄<<3 | R̄'<<4`；rm 为寄存器时
   `rm = (ModRM.rm) | B̄<<3 | X̄<<4`；`vvvv = (~P1.vvvv & 0xF) | (~V' << 4)`。
   **VSIB 形式**（形式里有 `idx_w` 操作数，gather/scatter）例外：`V'` 借给
   索引寄存器的 bit4，此时 `vvvv` 的 4 位仍须全 1（保留值），索引寄存器取
   `V'` 当 bit4。
3. **保留值校验**：`role == 0` 要求 `vvvv == 0x1F`（4 位全 1 + `V' = 1`）；
   带 `nm` 的形式要求 `aaa == 0` 且没有广播（`b` 位的广播用途被禁用，
   舍入/SAE 仍可）。
4. **操作数位置**：与 VEX 同一套 `role`/`store` 反推，不另写。
5. **宽度**：`vzx` 一类类型词的 `reg_w` 是 0，宽度由 `LL` 给（0/1/2 →
   16/32/64）；新增 `zmm` 的寄存器渲染（`render_reg` 现有 cls 8 是 `st`，
   不能复用）。`lig`（标量但用 EVEX 编码）形式不校验 `LL`。
6. **`disp8 × N` 元组压缩**：`Ctx` 增 `disp8_scale`，`decode_modrm()` 读出
   disp8 后乘 `f->tuple`（0 = 不压缩，即 `N = 1`）。每次尝试候选前必须重置，
   否则上一个形式的 `N` 会漏到下一条。
7. **装饰符渲染**（位置必须与汇编器的接受面一一对应，错了就编不回去）：
   | 装饰符 | 位 | 渲染位置 |
   | --- | --- | --- |
   | `{k1}`–`{k7}` | `aaa != 0` | 紧跟**目的**操作数（`store ? rm : reg`） |
   | `{z}` | `P2.z` | 紧随掩码，仍在目的操作数上（目的必须是寄存器） |
   | `{1toN}` | `b` 且 rm 是**内存**且形式有 `bcst` | 紧跟内存操作数；`N = (16 << LL) / mem_w` |
   | `{rn-sae}`/`{rd-sae}`/`{ru-sae}`/`{rz-sae}` | `b` 且 rm 是**寄存器**且形式有 `er` | 紧跟被舍入的操作数（`reg` 位优先，否则目的）；舍入模式由 `LL` 反查 |
   | `{sae}` | `b` 且 rm 是寄存器且形式有 `sae`（无 `er`） | 同上 |
   | 无 | `b = 1` 但形式既无 `bcst`/`er`/`sae` | 本形式不匹配 |
8. **立即数**：与 VEX 相同（`+ib` 依次追加在末尾）。

## 改动清单（白名单）

- `src/lang_disasm.c`（`parse_evex()` + `render_kind6()` + zmm 渲染 +
  `disp8_scale` + 装饰符渲染）
- `tests/unit/test_lang_disasm.c`（EVEX 用例）
- `tests/unit_tests_disasm.py`（golden 往返会自动受益，无需改）
- 文档：`design-disassembler.md`（§7 批次表、§7.2 EVEX 落地语义）、
  `plan/roadmap`、`development-status`、`development-log`、
  `reference/tatum-dbg.md`、`09-operations`

## 测试计划

| 类别 | 用例 |
| --- | --- |
| 前缀 | `62` + `mm` 1/2/3 各一例；`mm == 0` 与 `P1.bit2 == 0` 判失败退化成 `db` |
| 模式 | `bits 32`/`bits 16` 下 `62` 不退化成 EVEX（走传统映射/`db`） |
| 第五位 | `zmm16`–`zmm31`（`R̄'`/`X̄'`/`B̄'`/`V'` 各一位）与 `xmm16`/`ymm16` |
| 宽度 | `LL = 0/1/2` → `xmm`/`ymm`/`zmm`；`lig` 标量形式不校验 `LL` |
| 元组 | `T1`/`T4`/`T8`/`T16`/`T32`/`T64`/`TFV` 各一例的 `disp8 × N`，以及 `disp32` 回退 |
| 掩码 | `{k1}`、`{k7}`、`{k1}{z}`、无掩码（`aaa == 0`） |
| 广播 | `{1to4}`/`{1to8}`/`{1to16}`/`{1to32}` 的 `N` 与 `mem_w` 匹配 |
| 舍入 | `{rn-sae}`/`{rd-sae}`/`{ru-sae}`/`{rz-sae}` 四档与 `{sae}`；`b` 位但形式无权限 → `db` |
| 保留值 | `role == 0` 的 `vvvv != 0x1F` → 不匹配；`NM` 形式带掩码 → 不匹配 |
| 往返 | 全量扫描 `test_lang_asm` 的 `asm_ok` 源码，`62` 开头的语句字节一致 |

## 验收

- [ ] `62` 前缀可解，`mm`/`pp`/`W`/`LL` 与形式声明一致时才命中
- [ ] 32 个向量寄存器名正确（`zmm0`–`zmm31`）
- [ ] `disp8 × N` 按元组还原成真实位移，重编后字节一致
- [ ] 五类装饰符的渲染位置正确，且 `b` 位无权限时退化成 `db`
- [ ] 往返：全量扫描里 `62` 开头的语句全部字节一致（允许登记的例外）
- [ ] 五道文档门禁全绿；Debug/Release 全量 ctest 全绿
- [ ] `tatum` 既有产物字节零变化

## 验收结果

- [x] `62` 前缀可解，`mm`/`pp`/`W`/`LL` 与形式声明一致时才命中：
      `parse_evex()` 拒绝 `mm == 0` 与 `P1.bit2 == 0`；`pp`/`W` 与 VEX 同口径严格比；
      `LL` 由 `form_l_expected()` 推（数据行写了 `L0`/`L1`/`L2` 用它，否则看被记
      宽度的操作数）；`LL = 11` 只在 `b = 1` 时合法
- [x] 32 个向量寄存器名正确：`zmm0`–`zmm31`（`render_reg` 加 cls 10；第五位来自
      `R̄'`（reg）、`X̄`（寄存器直连 rm）、`V'`（vvvv 与 VSIB 变址））
- [x] `disp8 × N` 按元组还原成真实位移，重编后字节一致：`T4`/`T8`/`T16`/`T32`/
      `T64` 按字节数放大，`255`（`.TFV`）按 `16 << LL` 放大；`disp8_scale` 在
      `decode_modrm()` **之前**设
- [x] 五类装饰符的渲染位置正确，且 `b` 位无权限时退化成 `db`：`{kN}`/`{z}` 挂目的、
      `{1toN}` 挂内存、`{rn-sae}`..`{rz-sae}`/`{sae}` 挂被舍入的操作数
- [x] 往返：全量扫描 `test_lang_asm` 的 3116 条源码，同一支脚本 **ok 1494 →
      2574**（分母 2806 不变）；修正字节字段截断后的口径为 **2609/4622**，
      `62` 开头的残余失败 **1 条**（`62 F2 6D 08 99 CB`，见偏离项 10）
- [x] 五道文档门禁全绿；Debug ctest **245/245**、Release ctest **245/245**
- [x] `tatum` 既有产物字节零变化：本卡只动解码侧与测试，编码器、`insns.dat`、
      golden 期望字节均未改（ctest 的 golden 与对拍用例全绿即为证）

单测：`test_lang_disasm` **737 → 1019** 项断言（新增 43 条 EVEX 用例块 +
`vmovsd`/`vpmovdb` 两类二义形式）。

## 偏离项

1. **`LL = 11` 的判据挪到 `render_kind6()`**（卡里原写「在 `parse_evex` 判死」）：
   `P2.b = 1` 且 rm 是寄存器时 `LL` 被借去当舍入码，`11` 就是 `{rz-sae}`。前缀
   阶段解不出 rm 是内存还是寄存器，只能先收进 `Ctx.vl`，到 `render_kind6` 里
   按「`b = 0` → 直接失败」「`b = 1` 但 rm 是内存（广播）→ 也失败」两条判。
2. **保留值判据写的是「取反后的低 4 位为 0」**（卡里写 `vvvv == 0x1F`）：编码器
   对 `role 0` 传 `vvvv = 0`，存进前缀的是 `~0 = 0xF`，解码再取反回 `0`。VSIB
   形式的 `V'` 被借给变址 bit4，所以只校验低 4 位。
3. **`{1toN}` 的 `N` 不由 `(16 << LL) / mem_w` 算**：半宽转换的
   `vcvtdq2pd zmm, m32bcst` 是 `{1to8}`，按公式得 16。改为优先取数据行的
   `BC<N>`（编码器把它记在 `f->bcst` 上，生成器已保证同一操作数清单的广播行
   必标 `BC`），只有数据行没标 `BC` 时才回退公式（`vcvtqq2pd zmm, m64bcst`）。
4. **元组 `255` 是 `.TFV`**（卡里只写「0 = 不压缩」）：`255 → 16 << LL`，直接
   按 255 字节放大是错的（`vaddps zmm1, zmm2, [rax+0x80]` 会被解成 `+0xFF00`）。
5. **新增 `form_rm_ok()`：rm 操作数按描述符判「寄存器 / 内存」**。卡里没预见。
   数据表把同一编码的寄存器形式与内存形式写成两行（`vpmovdb xmm,zmm` 与
   `vpmovdb m128,zmm`、`vmovsd xmm,xmm,xmm` 与 `vmovsd xmm,m64`），操作数个数
   分不开，先匹配到的寄存器行会让元组取 0（`[rax+0x1]` 应为 `+0x10`）。判据：
   `flags & 4`（仅内存）要求内存；`reg_w != 0 && mem_w == 0`（仅寄存器）要求
   寄存器。**同一条判据也修好了 TC-064 遗留的 `vmovss xmm1, [rax]` 解成
   三操作数**（`C5 FA 10 08`）。
6. **`role 0` 且只有固定组号的形式，目的是 rm 自己**：`vgatherpf0dps vsibz`
   只有一个 VSIB 操作数，`reg_idx`/`vvvv_idx` 都不存在，`dest_idx` 加一级回退到
   `rm_idx`，否则整族（`avx512pf` 的 8 条）都是 `db`。
7. **`form_l_expected()` 由 VEX 与 EVEX 共用**：卡里只谈 EVEX，但「宽度由类型词
   给」的行（`vpermd ymm,ymm,ymm/m256`）VEX 也要用同一口径；把 TC-064 里内联的
   `f->l != 0xFF` 判定抽成函数，VEX 侧同时修掉了 `vpermd zmm` 解成 `ymm` 的缺陷。
8. **纯变址寻址不再写 `+0x0`**：`[zmm2]` 的 SIB 已强制 disp32，写成
   `[zmm2+0x0]` 字节一样但读着像有偏移；`bare_index` 只在「无基址 + 有变址 +
   位移 0」时省略。顺带覆盖传统的 `[rdx*4]`。
9. **非法 EVEX 不退游标**：卡里写「判失败退回 `db`」，实现是**不退回**——退回去
   只会把 `62` 一个字节按 `db` 输出，后面的前缀字节会被当成新指令再解一遍。留在
   前缀+操作码之后，让上层整体输出（`62 F0 6C 48 58` → 5 个 `db`）。
10. **登记一条不可往返的 EVEX 编码**：`62 F2 6D 08 99 CB` 的文本
    `vfmadd132ss xmm1, xmm2, xmm3` 与 VEX 版 `C4 E2 69 99 CB` 完全同形，tatum 的
    汇编器按声明顺序取 VEX 行；原始字节之所以是 EVEX，是因为源码在
    `cpu avx512f` 下 VEX 形式所需的 `fma` 不在闭包里。**文本无法携带这个信息**，
    反汇编器的输出重编回 VEX 是正确行为，不算缺陷（`design-disassembler.md` §8
    已登记）。

