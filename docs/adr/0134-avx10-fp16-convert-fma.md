---
title: P20 第十四批：AVX512-FP16 向量转换与 FMA 族
adr_id: ADR-0134
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# ADR-0134 P20 第十四批：AVX512-FP16 向量转换与 FMA 族

- **状态**：Accepted（2026-11-30，用户确认「两张卡」方案：
  TC-190 向量转换、TC-191 FMA；标量转换本轮不做）
- **日期**：2026-11-30
- **影响范围**：`tools/insns.dat`（新增 180 个形式）、
  `tools/xref_access.dat`（52 条访存分类）、`src/lang_insn_tables.h`
  （重新生成）、`tests/unit/test_lang_asm.c`、
  `tests/unit/test_lang_disasm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`、
  `docs/design-insn-tables.md`、`docs/plan/roadmap.md`、
  `docs/development-status.md`、`docs/development-log.md`、
  `docs/reference/sources.md`、审计报告（`--check`）、
  `.ai/bug-log.md`（BUG-041）
- **相关**：ADR-0133（map 5/6、`m16bcst`、`avx512fp16` 地基）、
  ADR-0115 D5（候选补码须另开 ADR/TC）、ADR-0053（汇编与反汇编共用
  数据表）、ADR-0125（能力掩码 128 位）

## 1. 背景与问题

TC-189 / ADR-0133 已打通 EVEX map 5/6、2 字节广播类型词 `m16bcst`
和 `avx512fp16` 能力键，但只补了 FP16 的加/减/乘/除/最值/开方与 BF16
点积。审计报告里 FP16 的两大族仍未落地：

- **转换族**：`vcvtph2*`、`vcvt*2ph`、`vcvttph2*` 共 22 个向量助记符；
- **FMA 族**：`vfmadd/vfmsub/vfnmadd/vfnmsub` 的 `ph`/`sh` 与
  `vfmaddsub/vfmsubadd` 的 `ph`，共 30 个助记符。

两族的编码地基已经就绪，本批是**纯数据补码 + 测试**，不需要改
生成器、编码器或反汇编器的判定逻辑。但转换族的目的/源宽度不再
总是等于向量宽度（加宽/收窄），FMA 族的广播与 ER 权限也要逐条钉死，
不能按「同族同形」猜。

实测基线：NASM 3.02、iced-x86 1.22，`bits 64`。典型编码：

| 源码 | NASM 3.02 字节 | iced-x86 1.22 |
| --- | --- | --- |
| `vcvtph2psx zmm0, ymm1` | `62 F6 7D 48 13 C1` | `EVEX.512.66.MAP6.W0 13 /r` |
| `vcvtps2phx ymm0, zmm1` | `62 F5 7D 48 1D C1` | `EVEX.512.66.MAP5.W0 1D /r` |
| `vcvtph2dq zmm0, ymm1, {rn-sae}` | `62 F5 7D 18 5B C1` | `...MAP5.W0 5B /r`（ER） |
| `vcvttph2dq zmm0, ymm1, {sae}` | `62 F5 7E 18 5B C1` | `...F3.MAP5.W0 5B /r`（SAE） |
| `vcvtph2pd zmm0, xmm1` | `62 F5 7C 48 5A C1` | `EVEX.512.MAP5.W0 5A /r` |
| `vcvtdq2ph ymm0, zmm1` | `62 F5 7C 48 5B C1` | `EVEX.512.MAP5.W0 5B /r` |
| `vcvtqq2ph xmm0, zmm1` | `62 F5 FC 48 5B C1` | `EVEX.512.MAP5.W1 5B /r` |
| `vfmadd132ph zmm0, zmm1, zmm2` | `62 F6 75 48 98 C2` | `EVEX.512.66.MAP6.W0 98 /r` |
| `vfmadd132ph zmm0, zmm1, word [rax]{1to32}` | `62 F6 75 58 98 00` | 同上，广播 |
| `vfmadd132sh xmm0, xmm1, xmm2, {rn-sae}` | `62 F6 75 18 99 C2` | `EVEX.LIG.66.MAP6.W0 99 /r` |

四条必须先钉死的口径：

1. **转换的宽度组合分五种形状**（见 D1 表）：加宽时目的为全向量、
   源为 1/2 或 1/4 宽度；收窄时源为全向量、目的为 1/2 或 1/4 宽度。
   因此每个助记符需要 L0/L1/L2 三行，而不是 `vzx` 一行；元组按
   **内存一侧的实际宽度**取，广播行按元素宽度取。
2. **广播数量属于匹配条件**：收窄/加宽转换的同一操作数签名下，
   L0/L1/L2 广播行只差 `{1toN}`，必须用既有 `BC2/BC4/BC8/BC16`
   与新增的 `BC32` 标记区分，不能靠行序（INV-04）。`BC32` 只服务
   `m16bcst` 的 512 位打包形式（`vcvtph2w`/`vcvtph2uw`/`vcvtw2ph`/
   `vcvtuw2ph` 的 `{1to32}`），生成器与运行时字段都按整数保存，
   不需要改匹配算法。
3. **ER 与 SAE 分工**：可能丢精度的舍入转换（`vcvt*2*` 的非截断形、
   `vcvt*2ph`）用 `ER`，只截断的 `vcvttph2*` 与精确转换
   `vcvtph2psx`/`vcvtph2pd` 用裸 `SAE`；两者都只在 512 位形式上
   成立且要求寄存器源，沿用既有规则。
4. **FMA 族是 map 6 + 66 + W0**，操作码与 ps/pd 的 FMA3 相同
   （`98/9A/9C/9E/96/97` 等），打包 `ph` 带 `m16bcst`（`T2`）广播与
   `ER`，标量 `sh` 为 `LIG` + `m16` + `ER`；`addsub/subadd` 没有标量。

**NASM 3.02 的缺口（新记 BUG-041）**：`vcvtudq2ph ymm0, zmm1, {rn-sae}`
与 `vcvtuqq2ph xmm0, zmm1, {rn-sae}` 被 NASM 拒绝，而 iced 1.22 的
编码器给出 `62 F5 7F 18 7A C1` 与 `62 F5 FF 18 7A C1`，与 SDM 的
`EVEX.512.F2.MAP5.W0 7A /r` + ER 一致。按 BUG-038 的先例，tatum 按
SDM/iced 实现，矩阵对这两条只做单侧断言并登记缺陷，不改判据。

## 2. 决策

### D1 向量转换族（22 个助记符 / 132 个形式）

每种「形状」对应固定的操作数宽度与元组；每个助记符按形状展开为
3 条非广播行 + 3 条广播行，共 6 行。

| 形状 | L0 | L1 | L2 | 广播（元组/数量） |
| --- | --- | --- | --- | --- |
| A 加宽 1/2 源 | `xmm,xmm/m64` T8 | `ymm,xmm/m128` T16 | `zmm,ymm/m256` T32 | `m16bcst` T2：BC4/BC8/BC16 |
| B 加宽 1/4 源 | `xmm,xmm/m32` T4 | `ymm,xmm/m64` T8 | `zmm,xmm/m128` T16 | `m16bcst` T2：BC2/BC4/BC8 |
| C 同宽 | `xmm,xmm/m128` T16 | `ymm,ymm/m256` T32 | `zmm,zmm/m512` T64 | `m16bcst` T2：BC8/BC16/BC32 |
| D 收窄 1/2 目的 | `xmm,xmm/m128` T16 | `xmm,ymm/m256` T32 | `ymm,zmm/m512` T64 | `m32bcst` T4：BC4/BC8/BC16 |
| E 收窄 1/4 目的 | `xmm,xmm/m128` T16 | `xmm,ymm/m256` T32 | `xmm,zmm/m512` T64 | `m64bcst` T8：BC2/BC4/BC8 |

助记符、编码与装饰符：

| 助记符 | EVEX 编码 | 形状 | 512 位装饰符 |
| --- | --- | --- | --- |
| `vcvtph2psx` | `EVEX.66.M6.W0 13` | A | SAE |
| `vcvtph2dq` | `EVEX.66.M5.W0 5B` | A | ER |
| `vcvtph2udq` | `EVEX.NP.M5.W0 79` | A | ER |
| `vcvttph2dq` | `EVEX.F3.M5.W0 5B` | A | SAE |
| `vcvttph2udq` | `EVEX.NP.M5.W0 78` | A | SAE |
| `vcvtph2pd` | `EVEX.NP.M5.W0 5A` | B | SAE |
| `vcvtph2qq` | `EVEX.66.M5.W0 7B` | B | ER |
| `vcvtph2uqq` | `EVEX.66.M5.W0 79` | B | ER |
| `vcvttph2qq` | `EVEX.66.M5.W0 7A` | B | SAE |
| `vcvttph2uqq` | `EVEX.66.M5.W0 78` | B | SAE |
| `vcvtph2w` | `EVEX.66.M5.W0 7D` | C | ER |
| `vcvtph2uw` | `EVEX.NP.M5.W0 7D` | C | ER |
| `vcvtw2ph` | `EVEX.F3.M5.W0 7D` | C | ER |
| `vcvtuw2ph` | `EVEX.F2.M5.W0 7D` | C | ER |
| `vcvttph2w` | `EVEX.66.M5.W0 7C` | C | SAE |
| `vcvttph2uw` | `EVEX.NP.M5.W0 7C` | C | SAE |
| `vcvtps2phx` | `EVEX.66.M5.W0 1D` | D | ER |
| `vcvtdq2ph` | `EVEX.NP.M5.W0 5B` | D | ER |
| `vcvtudq2ph` | `EVEX.F2.M5.W0 7A` | D | ER |
| `vcvtpd2ph` | `EVEX.66.M5.W1 5A` | E | ER |
| `vcvtqq2ph` | `EVEX.NP.M5.W1 5B` | E | ER |
| `vcvtuqq2ph` | `EVEX.F2.M5.W1 7A` | E | ER |

- 非广播行只在 L2 行写 `.ER` 或 `.SAE`；L0/L1 行不带装饰符。
- 全部行为 `avx512fp16`；128/256 位由既有「EVEX 宽度额外要求
  `avx512vl`」逻辑门控，数据行不重复声明。
- 全部使用 `/r`（目的在 `ModRM.reg`、源在 `ModRM.rm`），没有 `/s`
  存储形式；`vcvtps2phx`/`vcvtpd2ph`/`vcvtdq2ph`/`vcvtqq2ph` 的收窄
  结果仍写回寄存器。
- **源码侧可达性限制**：tatum 的指令宽度前缀只到 `tword`
  （`byte/word/dword/qword/tword`），向量内存靠目的寄存器宽度反推。
  因此 D/E 形状里「目的始终是 `xmm`」的 L1/L2 非广播内存形式
  （如 `vcvtqq2ph xmm, [rax]`）无法用源码宽度词唯一选中，只能由
  反汇编与带 `BC` 的广播行触达；汇编测试覆盖的是目的宽度或广播
  数量能唯一确定的形式。这与既有 `vcvtpd2ps xmm, ymm/m256` 的
  先例一致，不是本批新增的方言缺口。

### D2 FMA 族（30 个助记符 / 48 个形式）

用 6 个 `$group` 压缩数据行（沿用 D1 FMA3 的写法）：

```
$group fma132ph {vfmadd132ph:98, vfmsub132ph:9A, vfnmadd132ph:9C, vfnmsub132ph:9E, vfmaddsub132ph:96, vfmsubadd132ph:97}
$fma132ph vzx,vzx,vzx/mvzx  EVEX.NDS.ER.66.M6:{p}/r.TFV avx512fp16
$fma132ph vzx,vzx,m16bcst   EVEX.NDS.66.M6:{p}/r.T2     avx512fp16
$group fma213ph {...A8/AA/AC/AE/A6/A7...}
$group fma231ph {...B8/BA/BC/BE/B6/B7...}
$group fma132sh {vfmadd132sh:99, vfmsub132sh:9B, vfnmadd132sh:9D, vfnmsub132sh:9F}
$fma132sh xmm,xmm,xmm/m16  EVEX.NDS.LIG.ER.66.M6:{p}/r.T2 avx512fp16
$group fma213sh {...A9/AB/AD/AF...}
$group fma231sh {...B9/BB/BD/BF...}
```

- `ph` 组 6 个成员 × 2 条模板 = 36 个形式；`sh` 组 4 个成员 × 1 条
  模板 = 12 个形式；合计 **48 个形式 / 30 个助记符**。
- `ph` 的广播是 `m16bcst` + `T2`，数量 `{1to8/16/32}`；`sh` 没有广播。
- `ER` 只在打包 512 位与标量 `LIG` 上成立，且要求寄存器源；
  裸 `{sae}` 一律拒绝，与既有 FMA3 同规则。
- 全部 `avx512fp16`（既有键）；不新增 CPUID 键、类型词或诊断码。

### D3 访存分类与生成物

`tools/xref_access.dat` 追加 52 条（22 个转换 + 30 个 FMA），
两操作数转换按 `- r`、三操作数 FMA 按 `- - r` 与既有向量族同形。
`tools/gen_insn_tables.py` 的 `BCST_FLAGS` 增加 `BC32`（值 32），
其余生成逻辑不变。数据行追加在 `tools/insns.dat` 末尾的 FP16
区块之后，按「转换族在前、FMA 族在后」连续排列。重新生成
`src/lang_insn_tables.h`，不手改生成物。

### D4 本批不做

- **FP16 标量转换**（`vcvtsh2ss`/`vcvtss2sh`/`vcvtsh2sd`/`vcvtsd2sh`、
  `vcvtsh2si`/`vcvtsh2usi`/`vcvttsh2si`/`vcvttsh2usi`、
  `vcvtsi2sh`/`vcvtusi2sh`）：编码与 `LIG`/`W` 组合独立，另开卡。
- **BF16 转换**（`vcvtneps2bf16`/`vcvtne2ps2bf16`）与 AVX-NE-CONVERT
  （`vcvtneebf162ps` 等）：属 `avx512bf16`/`avx-ne-convert`，且
  iced 1.22 对 NE-CONVERT 无完整覆盖，另案。
- **AVX10.2 专用项**（`vcvtph2bf8/hf8/ibs/iubs`、饱和截断）：
  iced 1.22 解码为 `(bad)`，第二基线缺失，另开 ADR。
- 比较、杂项（`vcmpph`、`vreduce*`、`vgetexp*`、`vrcp*` 等）：
  按族后续补。

### D5 判据

- `nasm_syntax_matrix`：转换约 60 条、FMA 约 45 条；NASM 接受者
  全部逐字节 `same`。仅 `vcvtudq2ph`/`vcvtuqq2ph` 的 512 位 `{rn-sae}`
  两条按 BUG-041 做「tatum 接受 + iced 字节」单侧断言，不写入
  `same`。
- `test_lang_asm`：D1 的 132 个形式与 D2 的 48 个形式各至少覆盖
  一次；另测高位寄存器（`xmm16`/`ymm31`/`zmm31`）、广播 disp8
  （`T2`：`[rax+2]`→`01`、`[rax+4]`→`02`；`T4`/`T8`/`T64` 各一例）、
  ER/SAE 正反例、宽度/广播数量/门控负例。
- `test_lang_disasm`：每个助记符至少一条 DecCase（含 L0/L1/L2 与
  广播代表），整段往返；收窄/加宽形式的内存尺寸词与寄存器宽度
  必须能重新汇编出相同字节。
- `check_insn_tables.py`、审计 `--check`、Debug/Release CTest 全绿、
  构建零 warning。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 转换族用 `vzx` 一行覆盖三宽度 | 加宽/收窄时源宽度 ≠ 目的宽度，`vzx` 只表达同宽；会匹配失败或编错元组 |
| 广播行不写 `BC2/BC4/BC8/BC16/BC32` | L0/L1/L2 广播行操作数签名相同，只差 `{1toN}`，行序无法区分 |
| 收窄转换复用 F16C 的「按窄侧取元组」 | `vcvtps2phx` 等内存始终在源侧且为全宽，按目的取会把 `T64` 错成 `T16/T32` |
| 转换也拆成 `$group` 压缩 | 同形状的助记符 pp/map/W 各不相同，`{p}` 只能替换操作码字节，压缩不了 |
| 把 FMA 与转换合成一张卡 | 180 个形式、52 个助记符，验证面过大；拆成转换与 FMA 两卡更易定位 |
| 按 NASM 拒绝就放弃两条无符号 ER 形式 | 与 SDM/iced 冲突；BUG-038 已确立「NASM 缺陷不改变本项目设计」 |
| 本批连带做标量转换与 BF16 | 编码组合与能力键不同，且 iced 1.22 覆盖不全；按族拆卡 |
| 为 `m16bcst` 再加一个「半宽源」类型词 | 现有 `xmm/m64` 等显式宽度已足够；新增类型词会动类型词枚举与生成物契约，收益不足 |

## 4. 负面后果

- `insns.dat` 增加 180 行，转换族每个助记符 6 行高度重复；行序或
  `BC` 标记写错时，症状是「某宽度编成另一宽度」或「广播数量不匹配」，
  需靠表驱动测试兜底。
- 转换族的 132 个形式全部依赖显式宽度写法，矩阵与用户源码比 NASM
  更啰嗦（如 `qword [rax]`），延续既有的「明确优先于隐式」偏离。
- 本批后 FP16 仍缺标量转换、BF16 转换与 AVX10.2 专用项，审计候选
  不会清零；文档需明确「FP16 向量转换 + FMA 已完成，不是全族完成」。
- NASM 3.02 对两条无符号 ER 形式的缺陷会让对拍矩阵出现两条例外，
  后续 NASM 修复时需要改标签，否则会多出「已知缺口」。
- 反汇编新增 52 个助记符的文本路径，若收窄/加宽渲染有缺口，
  往返测试会暴露，但首轮可能需要修 `lang_disasm.c` 的渲染细节
  （若发生，按偏离项记录并重跑全量验证）。

## 5. 复审触发条件

- NASM 3.02 后续版本开始接受 `vcvtudq2ph`/`vcvtuqq2ph` 的 `{rn-sae}`
  （BUG-041 关闭，矩阵两条单侧断言改为 `same`）。
- iced-x86 升级后覆盖 AVX-NE-CONVERT 或 AVX10.2 饱和转换
  （启动对应批次）。
- SDM 修订 FP16 转换的 ER/SAE 权限、广播元素宽度或 map 分配。
- 审计 `TEMPLATE_VERSION` 升版，新增覆盖收窄/加宽转换与 FP16 FMA
  的模板，届时重新评估候选计数。
- 新增支持 AVX512-FP16 的型号（Zen 5、Granite Rapids 等）时，
  只改 `cpus.dat` 型号行，不改本批数据行。
