---
card_id: TC-135
title: vpclmulqdq 的 EVEX 512 位形式补登
level: L1
status: Confirmed
owner: funnyddq
created: 2026-11-26
related_adr: []
related_task: [P16]
related_inv: [INV-01, INV-02, INV-06]
---

# TC-135 vpclmulqdq 的 EVEX 512 位形式补登

> **L1**：`insns.dat` 第一层纯数据行 + `cpus.dat` 的 `[isa]` 追加与型号
> 补键，编码器一行未改。承接 TC-045 的 PCLMULQDQ 族，补 syntax §9.x
> 已登记但未做的 `vpclmulqdq` EVEX 形式。不需要 ADR：编码种类
> `EVEX.NDS.NM.<pp>.0F3A:<opc>/r+ib.TFV` 已有 `vshufi32x4`（TC-048 之前）
> 与 VAES（TC-045）两处先例，无新种类、无新类型词、无契约变化。

## 目标与取证事实

NASM 3.02 实测（`BITS 64`，逐例独立目录）：

| 写法 | NASM 结果 | 字节 |
| --- | --- | --- |
| `vpclmulqdq xmm1,xmm2,xmm3,0x11` | 通过 | `c4 e3 69 44 cb 11`（VEX，已落地） |
| `vpclmulqdq ymm1,ymm2,ymm3,0x11` | 通过 | `c4 e3 6d 44 cb 11`（VEX，已落地） |
| `vpclmulqdq zmm1,zmm2,zmm3,0x11` | 通过 | `62 f3 6d 48 44 cb 11`（**EVEX，缺**） |
| `vpclmulqdq zmm1{k2}{z},zmm2,zmm3,0x11` | 拒绝 | `mask not permitted on this operand` |

字节解析：`62 f3 6d 48` → `mm=0F3A, W=0, pp=66, LL=512, aaa=000`；
opcode `44`，ModRM `cb`（reg=xmm3, rm=xmm1 的 EVEX 编码），imm8 `11`。
即 `EVEX.NDS.NM.66.0F3A:44/r+ib.TFV`：与 VAES 的 EVEX 行同构，
只把 map 从 `0F38` 换成 `0F3A`、加 `+ib`。

Tatum 现状：`vpclmulqdq zmm1,zmm2,zmm3,0x11` 报 `AS118`；带掩码报
`AS233`（无匹配 EVEX 形式）。

## 设计方案（五要素）

1. **改动点与文件**
   - `tools/insns.dat`：在 VEX 行之后追加 1 行 512 位 EVEX 数据行。
   - `tools/cpus.dat`：`[isa]` 段末追加 `vpclmulqdq` 键；给已含
     AVX-512-VPCLMULQDQ 的型号补键。
   - `src/lang_cpu_tables.h` / `src/insns_table.h`（生成物）：由生成器重生成，
     不手改。
   - `tests/unit_tests.py`：新增 `TestVpclmulqdqEvex`，覆盖正例与反例。
   - `docs/syntax-v0.1.md` §9.x：把「EVEX 形式未做」改为已落地并写清口径。
   - `docs/development-status.md` / `docs/development-log.md`：指标与编年。

2. **取向**
   - 数据行：`vpclmulqdq zmm,zmm,zmm/m512,imm8`
     `EVEX.NDS.NM.66.0F3A:44/r+ib.TFV` `vpclmulqdq+avx512f`。
   - 显式 `zmm` 操作数而非 `vzx`：VEX 行已覆盖 128/256 位，显式宽度避免
     128/256 位首匹配落到 EVEX 行、也避免 `avx512vl` 门控歧义。
   - `NM` 标记：NASM 实测拒绝掩码，且该指令无广播；与 VAES 的 EVEX 行同口径。
   - CPU 键 `vpclmulqdq`：父级 `avx,pclmul`（硬件蕴含两条正交分支，照抄
     VAES 的多父级闭包写法），`ext`、`min_bits 32`；数据行再叠加
     `avx512f` 要求 512 位模式。

3. **兼容性与影响面**
   - VEX/legacy 三行字节不变；默认 `--syntax=tatum` 行为不变。
   - 新 CPU 键只增不改，既有型号的指令集合在补键后扩大（新能力），不影响
     已有 Golden 的字节。
   - 生成物重生成后须逐字节一致（`check_insn_tables.py` /
     `check_cpu_tables.py`）。

4. **被否决的方案**
   - **用 `vzx` 写 EVEX 行**：会让 128/256 位也匹配到 EVEX 形式（需 `avx512vl`
     门控），与既有 VEX 行形成双解，首匹配语义下要靠行序遮掩，风险高。
   - **不标 `NM`**：会接受 NASM 拒绝的 `{k}{z}`，编出 NASM 编不出的字节，
     属静默 `diff`。
   - **新增 EVEX 编码种类**：`EVEX.NDS.NM.66.0F3A:+ib.TFV` 已存在，改
     `lang_asm.c` 属无必要扩张。

5. **验证方式**
   - NASM 3.02 逐字节对拍：`zmm` 512 位正例、内存源、imm8 边界（0/0xff）、
     `{k}`/`{z}` 反例（两侧都拒）、`cpu` 门控反例。
   - 生成物门禁：`check_insn_tables.py` / `check_cpu_tables.py` 重生成一致。
   - 完整 Debug/Release CTest、`unit_tests.py`、三判据、七道门禁。

## 验收

- [ ] 红阶段：新用例在改实现前按预期失败
- [ ] 绿阶段：`vpclmulqdq zmm` 与 NASM 逐字节相同；VEX/legacy 零变化
- [ ] 反例：`{k}`/`{z}` 被拒，缺 `vpclmulqdq`/`avx512f` 时按 CPU 门控拒绝
- [ ] 完整验证：Debug/Release CTest、`unit_tests.py`、三判据、七道门禁全绿
- [ ] `syntax-v0.1.md` 的「EVEX 未做」描述已更正
- [ ] 提交信息含 type 前缀与编号锚点（待用户授权）

## 实际改动 / 偏离项

- `insns.dat` 追加 1 行（`vpclmulqdq zmm`：EVEX.NDS.NM.66.0F3A:44/r+ib.TFV）。
- `cpus.dat` 追加 `vpclmulqdq` 键（`ortho`，父 `avx,pclmul`，min_bits 64），
  给 icelake / tigerlake / sapphirerapids / zen4 四个型号补键。
- 生成物重生成：57 特性（+1）、2465 形式（+1）；`check_insn_tables.py` 一致。
- 新用例 7 条入 `TestNasmSyntax`；红阶段 4 失败（3 正例 + CPU 门控），
  绿阶段 7/7。
- 偏离项 1：`--syntax=tatum` 下新指令也可用——ADR-0074 D3 的方言开关只切
  词法/伪指令，指令表本来就共享；已把「方言隔离」守卫例改为「两方言字节一致」。
- 偏离项 2：CPU 门控反例的实际诊断码是 `AS083`（能力缺口）而非 `AS118`
  （操作数宽度），按实现语义取 `AS083`。
