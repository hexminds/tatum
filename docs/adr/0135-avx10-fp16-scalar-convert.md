---
title: P20 第十五批：AVX512-FP16 标量转换
adr_id: ADR-0135
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# ADR-0135 P20 第十五批：AVX512-FP16 标量转换

- **状态**：Accepted（2026-11-30，用户确认「全部 10 个」范围）
- **日期**：2026-11-30
- **影响范围**：`tools/insns.dat`（新增 20 个形式）、
  `tools/xref_access.dat`（10 条）、`src/lang_insn_tables.h`
  （重新生成）、`tests/unit/test_lang_asm.c`、
  `tests/unit/test_lang_disasm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`、
  `docs/design-insn-tables.md`、`docs/plan/roadmap.md`、
  `docs/development-status.md`、`docs/development-log.md`、
  审计报告（`--check`）、`.ai/sessions/`
- **相关**：ADR-0133（map 5/6）、ADR-0134（FP16 向量转换与 FMA，
  本批的直接前序）、ADR-0115 D5（候选补码须另开 ADR/TC）

## 1. 背景与问题

TC-190/TC-191 已补 FP16 的 22 个向量转换与 30 个 FMA，但 AVX512-FP16
的**标量转换**仍未落地。它们是 10 个助记符 / 20 个形式：

- 半精度与其他浮点互转：`vcvtsh2ss`、`vcvtss2sh`、`vcvtsh2sd`、
  `vcvtsd2sh`；
- 半精度与通用寄存器互转：`vcvtsh2si`、`vcvtsh2usi`、
  `vcvttsh2si`、`vcvttsh2usi`、`vcvtsi2sh`、`vcvtusi2sh`。

这些形式都是 `EVEX.LIG`，没有 128/256/512 宽度之分；W 位选择
32/64 位整数；结果写回 `xmm` 低半或 GPR。编码地基（map 5/6）已在
TC-189 就位，本批仍是**纯数据补码 + 测试**，不改生成器、编码器与
反汇编器的判定逻辑。

实测基线：NASM 3.02、iced-x86 1.22，`bits 64`。典型字节：

| 源码 | 字节 | iced 编码 |
| --- | --- | --- |
| `vcvtsh2ss xmm0, xmm1, xmm2` | `62 F6 74 08 13 C2` | `EVEX.LIG.MAP6.W0 13 /r` |
| `vcvtss2sh xmm0, xmm1, xmm2, {rn-sae}` | `62 F5 74 18 1D C2` | `EVEX.LIG.MAP5.W0 1D /r` |
| `vcvtsh2sd xmm0, xmm1, xmm2, {sae}` | `62 F5 76 18 5A C2` | `EVEX.LIG.F3.MAP5.W0 5A /r` |
| `vcvtsd2sh xmm0, xmm1, xmm2, {rn-sae}` | `62 F5 F7 18 5A C2` | `EVEX.LIG.F2.MAP5.W1 5A /r` |
| `vcvtsh2si eax, xmm1, {rn-sae}` | `62 F5 7E 18 2D C1` | `EVEX.LIG.F3.MAP5.W0 2D /r` |
| `vcvtsh2usi rax, xmm1, {rn-sae}` | `62 F5 FE 18 79 C1` | `EVEX.LIG.F3.MAP5.W1 79 /r` |
| `vcvttsh2si eax, xmm1, {sae}` | `62 F5 7E 18 2C C1` | `EVEX.LIG.F3.MAP5.W0 2C /r` |
| `vcvttsh2usi rax, xmm1, {sae}` | `62 F5 FE 18 78 C1` | `EVEX.LIG.F3.MAP5.W1 78 /r` |
| `vcvtsi2sh xmm0, xmm1, eax` | `62 F5 76 08 2A C0` | `EVEX.NDS.LIG.F3.MAP5.W0 2A /r` |
| `vcvtusi2sh xmm0, xmm1, rax, {rn-sae}` | `62 F5 F6 18 7B C0` | `EVEX.NDS.LIG.F3.MAP5.W1 7B /r` |

三条口径：

1. **整数目的/源无掩码**：`vcvtsh2si/usi`、`vcvttsh2si/usi`、
   `vcvtsi2sh`/`vcvtusi2sh` 的 iced 名字不带 `_K1Z`，数据行加 `.NM`；
   浮点目的四个转换允许掩码，不加 `.NM`。
2. **ER/SAE 按是否截断分**：舍入转换（`vcvtss2sh`、`vcvtsd2sh`、
   `vcvtsh2si/usi`、`vcvtsi2sh/usi2sh`）用 `ER`；精确或截断转换
   （`vcvtsh2ss`、`vcvtsh2sd`、`vcvttsh2si/usi`）用裸 `SAE`。
   两者都要求寄存器源，内存源一律拒绝（沿用既有规则）。
3. **整数源按既有 `vcvtsi2ss` 先例拆两行**：`vcvtsi2sh`/`vcvtusi2sh`
   的内存形式 `m32!`/`m64!` 与寄存器形式 `r32`/`r64` 分行，
   内存行带 `.T4`/`.T8`，寄存器行不带元组；这样 ER 只落在寄存器行。
   其余转换用 `xmm/m16`、`xmm/m32`、`xmm/m64` 合并寄存器与内存。

## 2. 决策

### D1 数据行（10 个助记符 / 20 个形式）

全部 `EVEX.LIG`，除注明外都带 `/r`：

| 助记符 | 操作数 | 编码 | 装饰符 | 元组 | 备注 |
| --- | --- | --- | --- | --- | --- |
| `vcvtsh2ss` | `xmm,xmm,xmm/m16` | `NDS.MAP6.W0 13` | SAE | T2 | 无 pp |
| `vcvtss2sh` | `xmm,xmm,xmm/m32` | `NDS.MAP5.W0 1D` | ER | T4 | 无 pp |
| `vcvtsh2sd` | `xmm,xmm,xmm/m16` | `NDS.F3.MAP5.W0 5A` | SAE | T2 | |
| `vcvtsd2sh` | `xmm,xmm,xmm/m64` | `NDS.F2.MAP5.W1 5A` | ER | T8 | |
| `vcvtsh2si` | `r32,xmm/m16` | `F3.MAP5.W0 2D` | ER | T2 | `NM` |
| `vcvtsh2si` | `r64,xmm/m16` | `F3.MAP5.W1 2D` | ER | T2 | `NM` |
| `vcvtsh2usi` | `r32,xmm/m16` | `F3.MAP5.W0 79` | ER | T2 | `NM` |
| `vcvtsh2usi` | `r64,xmm/m16` | `F3.MAP5.W1 79` | ER | T2 | `NM` |
| `vcvttsh2si` | `r32,xmm/m16` | `F3.MAP5.W0 2C` | SAE | T2 | `NM` |
| `vcvttsh2si` | `r64,xmm/m16` | `F3.MAP5.W1 2C` | SAE | T2 | `NM` |
| `vcvttsh2usi` | `r32,xmm/m16` | `F3.MAP5.W0 78` | SAE | T2 | `NM` |
| `vcvttsh2usi` | `r64,xmm/m16` | `F3.MAP5.W1 78` | SAE | T2 | `NM` |
| `vcvtsi2sh` | `xmm,xmm,m32!` | `NDS.F3.MAP5.W0 2A` | ER | T4 | `NM` |
| `vcvtsi2sh` | `xmm,xmm,r32` | `NDS.F3.MAP5.W0 2A` | ER | — | `NM` |
| `vcvtsi2sh` | `xmm,xmm,m64!` | `NDS.W.F3.MAP5.W1 2A` | ER | T8 | `NM` |
| `vcvtsi2sh` | `xmm,xmm,r64` | `NDS.W.F3.MAP5.W1 2A` | ER | — | `NM` |
| `vcvtusi2sh` | `xmm,xmm,m32!` | `NDS.F3.MAP5.W0 7B` | ER | T4 | `NM` |
| `vcvtusi2sh` | `xmm,xmm,r32` | `NDS.F3.MAP5.W0 7B` | ER | — | `NM` |
| `vcvtusi2sh` | `xmm,xmm,m64!` | `NDS.W.F3.MAP5.W1 7B` | ER | T8 | `NM` |
| `vcvtusi2sh` | `xmm,xmm,r64` | `NDS.W.F3.MAP5.W1 7B` | ER | — | `NM` |

- 四个浮点互转是 `NDS` 三操作数：第二个 `xmm` 源经 `vvvv` 传递，
  数据行必须写 `NDS`；漏写会把 `vvvv` 置成保留值，字节差在 P1 的 bit3。
  整数互转没有 `vvvv` 源。
- 全部 `avx512fp16`；`LIG` 表示无宽度位，不额外要求 `avx512vl`。
- 不新增类型词、CPUID 键、`BC` 标记或诊断码；`vcvtsh2ss` 用 map 6，
  其余用 map 5。
- 数据行追加在 FMA 族之后，按「浮点互转在前、整数互转在后」排列。

### D2 访存分类与生成物

`tools/xref_access.dat` 追加 10 条：两操作数的整数结果转换按
`- r`；`vcvtsi2sh`/`vcvtusi2sh` 与四个浮点互转按 `- - r`，
与既有 `vcvtss2si`/`vcvtsi2ss` 同形。重新生成
`src/lang_insn_tables.h`，不手改生成物。

### D3 本批不做

- BF16 转换与 AVX-NE-CONVERT（需 iced 覆盖确认）。
- AVX10.2 饱和转换与舍入/规约专用项（iced 1.22 解码为 bad）。
- FP16 比较、杂项族（`vcmpsh`、`vreduce*` 等）。

### D4 判据

- `nasm_syntax_matrix`：约 20 条，NASM 接受者全部逐字节 `same`；
  本批实测未发现 NASM 3.02 缺口。
- `test_lang_asm`：20 个形式各至少一条期望字节；W0/W1、`xmm/m16`
  /`m32`/`m64`、`m32!`/`m64!` 与 `r32`/`r64`、`NM`、ER/SAE 正反例、
  内存源拒绝 ER/SAE、能力门控与负例。
- `test_lang_disasm`：10 个助记符各至少一条 DecCase（覆盖 W0/W1、
  寄存器/内存、装饰符代表）+ 整段往返。
- `check_insn_tables.py`、审计 `--check`、Debug/Release CTest 全绿、
  构建零 warning。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| `vcvtsi2sh` 用 `r32/m32` 合并一行 | ER 只能配寄存器源；合并后无法把内存行与寄存器行的装饰符权限分开，既有 `vcvtsi2ss` 已用拆行先例 |
| 整数结果转换不加 `.NM` | 这些形式没有掩码位；不加会让 `k1` 掩码被错误接受 |
| 所有转换统一用 `SAE` | 舍入转换必须带舍入模式，SDM 为 ER；统一会丢失 `{rn-sae}` |
| 把标量转换并进 TC-190/TC-191 | 已完成批次应保持边界；本批独立 ADR/TC 便于定位与回滚 |
| 新增 `m16!` 之类的标量内存类型词 | 现有 `xmm/m16` 已够用；新增类型词会动生成物契约，收益不足 |

## 4. 负面后果

- 新增 20 行数据与 10 个助记符，指令表继续变长；标量转换的
  `r32`/`r64` 与 `m32!`/`m64!` 分行写法与向量族不同，读者需要
  参照 `vcvtsi2ss` 先例。
- 整数结果转写 GPR，反汇编文本不含掩码；若既有渲染对 GPR 目的
  有路径缺口，往返测试会暴露（若发生，按偏离项记录并重跑全量）。
- 本批后 FP16 仍缺 BF16、NE-CONVERT 与 AVX10.2 专用项；审计候选
  只减少本批覆盖的形态。
- 标量转换的 ER/SAE 只允许寄存器源，用户写 `word [rax], {rn-sae}`
  会得到诊断；这是规则而不是缺陷。

## 5. 复审触发条件

- NASM 3.02 后续版本对任一本批形式出现行为变化。
- iced-x86 升级后覆盖 BF16/NE-CONVERT/AVX10.2 专用项。
- SDM 修订标量 FP16 转换的 W/ER/SAE 权限或元组。
- 审计模板新增标量转换的覆盖形态，候选计数变化。
