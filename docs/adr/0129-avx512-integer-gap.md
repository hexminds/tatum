---
title: AVX-512 整数补口（VNNI、VBMI2、BITALG/VPOPCNTDQ、DQ 位逻辑与 vpermw）
adr_id: ADR-0129
version: 1.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# ADR-0129 AVX-512 整数补口

- **状态**：Accepted（2026-11-30，用户在方案确认卡片上选定
  「确认并开始实现」）
- **日期**：2026-11-30
- **影响范围**：`tools/insns.dat`（37 行数据）、`tools/gen_insn_tables.py`
  （`T1` 元组与注释）、`tools/cpus.dat`（4 个扩展键与 3 个型号行）、
  `tools/xref_access.dat`（29 条访存分类）、`src/lang_asm.c`
  （`disp8` 压缩哨兵语义）、`src/lang_cpu_tables.h` 与
  `src/lang_insn_tables.h`（生成物）、
  `tests/compare_nasm/nasm_syntax_matrix.py`、`tests/unit/test_lang_asm.c`、
  `tests/unit/test_lang_disasm.c`、`docs/syntax-v0.1.md`、
  `docs/design-insn-tables.md`、审计报告
- **相关**：ADR-0115（P19 审计与「候选不等于缺陷」）、ADR-0124（P20
  补码分批方式）、ADR-0125（掩码 128 位，4 个新键得以登记）、
  ADR-0126（上一批，同为纯数据行 + 少量机制扩展）

## 1. 背景与问题

P19 审计（`comparison/nasm-insn-coverage-audit-2026-11.md`）在 2026-11-30
的候选清单里剩 301 条「NASM 接受而 tatum 拒绝」。按族归并后，AVX-512
整数侧有五组缺失，共 **29 个助记符**：

| 族 | 助记符 | 扩展 |
| --- | --- | --- |
| DQ 位逻辑 | `vpandq`、`vpandnq`、`vporq`、`vpxorq` | `avx512f` |
| 字置换 | `vpermw` | `avx512bw` |
| VBMI2 压缩/展开 | `vpcompressb`、`vpcompressw`、`vpexpandb`、`vpexpandw` | `avx512vbmi2` |
| BITALG/VPOPCNTDQ | `vpopcntb`、`vpopcntw`、`vpopcntd`、`vpopcntq` | `avx512bitalg`（b/w）、`avx512vpopcntdq`（d/q） |
| VNNI | `vpdpbusd`、`vpdpbusds`、`vpdpwssd`、`vpdpwssds` | `avx512vnni` |
| VBMI2 双寄存器移位 | `vpshldw/d/q`、`vpshrdw/d/q`、`vpshldvw/d/q`、`vpshrdvw/d/q` | `avx512vbmi2` |

这些助记符在 `tools/insns.dat` 里**一行都没有**（全表 grep 为零），
不是「形式写窄了」而是缺族。NASM 3.02 与 iced-x86 的实测字节如下
（`bits 64`，完整探针覆盖 128/256/512、掩码、`disp8 × N` 与广播）：

| 源码 | NASM 3.02 字节 | iced-x86 回读 |
| --- | --- | --- |
| `vpandq zmm0, zmm1, zmm2` | `62 F1 F5 48 DB C2` | `vpandq zmm0,zmm1,zmm2` |
| `vpandq zmm0{k3}{z}, zmm1, zmm2` | `62 F1 F5 CB DB C2` | `vpandq zmm0{k3}{z},zmm1,zmm2` |
| `vpandq zmm0, zmm1, [rax+0x40]` | `62 F1 F5 48 DB 40 01` | `vpandq zmm0,zmm1,[rax+40h]` |
| `vpandq zmm0, zmm1, [rax+8]{1to8}` | `62 F1 F5 58 DB 40 01` | `vpandq zmm0,zmm1,[rax+8]{1to8}` |
| `vpandnq/vporq/vpxorq`（同形） | `DF` / `EB` / `EF` | 同名回读 |
| `vpermw zmm0, zmm1, zmm2` | `62 F2 F5 48 8D C2` | `vpermw zmm0,zmm1,zmm2` |
| `vpermw xmm0, xmm1, [rax+0x10]` | `62 F2 F5 08 8D 40 01` | `vpermw xmm0,xmm1,[rax+10h]` |
| `vpcompressb [rax]{k1}, xmm0` | `62 F2 7D 09 63 00` | `vpcompressb [rax]{k1},xmm0` |
| `vpcompressb [rax+0x10]{k1}, xmm2` | `62 F2 7D 09 63 50 10` | `vpcompressb [rax+10h]{k1},xmm2` |
| `vpcompressb xmm0{k1}{z}, xmm1` | `62 F2 7D 89 63 C8` | `vpcompressb xmm0{k1}{z},xmm1` |
| `vpcompressw [rax+0x20]{k1}, xmm2` | `62 F2 FD 09 63 50 10` | `vpcompressw [rax+20h]{k1},xmm2` |
| `vpexpandb xmm0{k1}{z}, [rax+0x10]` | `62 F2 7D 89 62 40 10` | `vpexpandb xmm0{k1}{z},[rax+10h]` |
| `vpexpandw xmm0{k1}{z}, [rax+0x20]` | `62 F2 FD 89 62 40 10` | `vpexpandw xmm0{k1}{z},[rax+20h]` |
| `vpopcntb xmm0, xmm1` | `62 F2 7D 08 54 C1` | `vpopcntb xmm0,xmm1` |
| `vpopcntw zmm0, zmm1` | `62 F2 FD 48 54 C1` | `vpopcntw zmm0,zmm1` |
| `vpopcntd xmm0, xmm1` | `62 F2 7D 08 55 C1` | `vpopcntd xmm0,xmm1` |
| `vpopcntq zmm0, zmm1` | `62 F2 FD 48 55 C1` | `vpopcntq zmm0,zmm1` |
| `vpdpbusd xmm0, xmm1, xmm2` | `62 F2 75 08 50 C2` | `vpdpbusd xmm0,xmm1,xmm2` |
| `vpdpbusd zmm0, zmm1, [rax]{1to16}` | `62 F2 75 58 50 00` | `vpdpbusd zmm0,zmm1,[rax]{1to16}` |
| `vpdpbusds/vpdpwssd/vpdpwssds`（同形） | `51` / `52` / `53` | 同名回读 |
| `vpshldw xmm0, xmm1, xmm2, 3` | `62 F3 F5 08 70 C2 03` | `vpshldw xmm0,xmm1,xmm2,3` |
| `vpshldd xmm0, xmm1, xmm2, 3` | `62 F3 75 08 71 C2 03` | `vpshldd xmm0,xmm1,xmm2,3` |
| `vpshldq xmm0, xmm1, xmm2, 3` | `62 F3 F5 08 71 C2 03` | `vpshldq xmm0,xmm1,xmm2,3` |
| `vpshrdw/d/q`（同形） | `72`/`73`/`73` | 同名回读 |
| `vpshldvw xmm0, xmm1, xmm2` | `62 F2 F5 08 70 C2` | `vpshldvw xmm0,xmm1,xmm2` |
| `vpshldvd xmm0, xmm1, [rax+0x10]` | `62 F2 75 08 71 40 01` | `vpshldvd xmm0,xmm1,[rax+10h]` |
| `vpshrdvq xmm0, xmm1, xmm2` | `62 F2 F5 08 73 C2` | `vpshrdvq xmm0,xmm1,xmm2` |

三条必须钉死的口径：

1. **`8D` 的 W 位是 `vpermb`/`vpermw` 的分界**。实测 `62 F2 F5 ...` 是
   `vpermw`（W1），`62 F2 75 ...` 被 iced 解码为 `vpermb`（W0）。
   数据行必须写 `EVEX.NDS.W.…:8D`，漏写 `W` 会静默编成另一条指令的
   字节。
2. **compress/expand 的 `disp8 × N` 按元素字节数**：字节族 `N=1`、
   字族 `N=2`（实测 `[rax+0x10]` 压成 `10` 与 `[rax+0x20]` 压成 `10`）。
   现有生成器的元组词只有 `T2/T4/T8/T16/T32/T64`，**没有 `T1`**。
3. **`vpexpandb/w` 只有装载/寄存器形式**。`vpexpandb [rax]{k1}, xmm0`
   被 NASM 3.02 拒收，iced-x86 也把同字节解码成装载形式——SDM 没有
   存储形式，不是 NASM 缺陷。

`vpcompressd`/`vpexpandd` 已在数据表内（`0F38 8B/89`），本批补的是
同族的字节/字两条，编码形状由既有 `/s` 与 `vzx/mvzx` 直接复用。

判定为**遗漏而非有意偏离**：29 条都是 SDM 定义的独立指令，字节与
NASM、iced-x86 三方一致（除上面第 3 条外没有反例）。

## 2. 决策

### D1 数据行（37 行）

`tools/insns.dat` 追加，按族连续书写：

```
vpandq      vzx,vzx,vzx/mvzx EVEX.NDS.W.66.0F:DB/r.TFV avx512f
vpandq      vzx,vzx,m64bcst  EVEX.NDS.W.66.0F:DB/r.T8  avx512f
vpandnq     vzx,vzx,vzx/mvzx EVEX.NDS.W.66.0F:DF/r.TFV avx512f
vpandnq     vzx,vzx,m64bcst  EVEX.NDS.W.66.0F:DF/r.T8  avx512f
vporq       vzx,vzx,vzx/mvzx EVEX.NDS.W.66.0F:EB/r.TFV avx512f
vporq       vzx,vzx,m64bcst  EVEX.NDS.W.66.0F:EB/r.T8  avx512f
vpxorq      vzx,vzx,vzx/mvzx EVEX.NDS.W.66.0F:EF/r.TFV avx512f
vpxorq      vzx,vzx,m64bcst  EVEX.NDS.W.66.0F:EF/r.T8  avx512f
vpermw      vzx,vzx,vzx/mvzx EVEX.NDS.W.66.0F38:8D/r.TFV avx512bw
vpcompressb vzx/mvzx,vzx     EVEX.66.0F38:63/s.T1        avx512vbmi2
vpcompressw vzx/mvzx,vzx     EVEX.W.66.0F38:63/s.T2      avx512vbmi2
vpexpandb   vzx,vzx/mvzx     EVEX.66.0F38:62/r.T1        avx512vbmi2
vpexpandw   vzx,vzx/mvzx     EVEX.W.66.0F38:62/r.T2      avx512vbmi2
vpopcntb    vzx,vzx/mvzx     EVEX.66.0F38:54/r.TFV       avx512bitalg
vpopcntw    vzx,vzx/mvzx     EVEX.W.66.0F38:54/r.TFV     avx512bitalg
vpopcntd    vzx,vzx/mvzx     EVEX.66.0F38:55/r.TFV       avx512vpopcntdq
vpopcntq    vzx,vzx/mvzx     EVEX.W.66.0F38:55/r.TFV     avx512vpopcntdq
vpdpbusd    vzx,vzx,vzx/mvzx EVEX.NDS.66.0F38:50/r.TFV    avx512vnni
vpdpbusd    vzx,vzx,m32bcst  EVEX.NDS.66.0F38:50/r.T4     avx512vnni
vpdpbusds   vzx,vzx,vzx/mvzx EVEX.NDS.66.0F38:51/r.TFV    avx512vnni
vpdpbusds   vzx,vzx,m32bcst  EVEX.NDS.66.0F38:51/r.T4     avx512vnni
vpdpwssd    vzx,vzx,vzx/mvzx EVEX.NDS.66.0F38:52/r.TFV    avx512vnni
vpdpwssd    vzx,vzx,m32bcst  EVEX.NDS.66.0F38:52/r.T4     avx512vnni
vpdpwssds   vzx,vzx,vzx/mvzx EVEX.NDS.66.0F38:53/r.TFV    avx512vnni
vpdpwssds   vzx,vzx,m32bcst  EVEX.NDS.66.0F38:53/r.T4     avx512vnni
vpshldw     vzx,vzx,vzx/mvzx,imm8 EVEX.NDS.W.66.0F3A:70/r+ib.TFV avx512vbmi2
vpshldd     vzx,vzx,vzx/mvzx,imm8 EVEX.NDS.66.0F3A:71/r+ib.TFV    avx512vbmi2
vpshldq     vzx,vzx,vzx/mvzx,imm8 EVEX.NDS.W.66.0F3A:71/r+ib.TFV avx512vbmi2
vpshrdw     vzx,vzx,vzx/mvzx,imm8 EVEX.NDS.W.66.0F3A:72/r+ib.TFV avx512vbmi2
vpshrdd     vzx,vzx,vzx/mvzx,imm8 EVEX.NDS.66.0F3A:73/r+ib.TFV    avx512vbmi2
vpshrdq     vzx,vzx,vzx/mvzx,imm8 EVEX.NDS.W.66.0F3A:73/r+ib.TFV avx512vbmi2
vpshldvw    vzx,vzx,vzx/mvzx EVEX.NDS.W.66.0F38:70/r.TFV avx512vbmi2
vpshldvd    vzx,vzx,vzx/mvzx EVEX.NDS.66.0F38:71/r.TFV    avx512vbmi2
vpshldvq    vzx,vzx,vzx/mvzx EVEX.NDS.W.66.0F38:71/r.TFV avx512vbmi2
vpshrdvw    vzx,vzx,vzx/mvzx EVEX.NDS.W.66.0F38:72/r.TFV avx512vbmi2
vpshrdvd    vzx,vzx,vzx/mvzx EVEX.NDS.66.0F38:73/r.TFV    avx512vbmi2
vpshrdvq    vzx,vzx,vzx/mvzx EVEX.NDS.W.66.0F38:73/r.TFV avx512vbmi2
```

- 128/256 位形式由 `vzx` + 既有 `avx512vl` 代码检查覆盖，不另出行。
- `vpermw` 不广播（SDM 无 `m16bcst`），故只有一行。
- 广播行只给 `vpandq` 族（`m64bcst`，`T8`）与 VNNI 族（`m32bcst`，
  `T4`）；其余族 SDM 无广播。
- 移位族的立即数形式与双寄存器形式都是 `NDS`（`vvvv` = 第二操作数），
  与实测 ModRM/vvvv 一致。

### D2 新增 4 个扩展键并挂到型号

`tools/cpus.dat` 的 `[isa]` 末尾追加（`[isa]` 65 → **69**，掩码 128 位
足够）：

```
avx512vbmi2    AVX-512VBMI2    avx512bw  ortho  64  ; CPUID.(EAX=7,ECX=0):ECX[6]
avx512bitalg   AVX-512BITALG   avx512bw  ortho  64  ; ECX[12]
avx512vpopcntdq AVX-512VPOPCNTDQ avx512f ortho  64  ; ECX[14]
avx512vnni     AVX-512VNNI     avx512f   ortho  64  ; ECX[11]
```

并把这 4 个键追加到 `icelake`、`sapphirerapids`、`zen4` 三个型号行的
`isa` 列表末尾，避免出现「键存在但没有任何型号能启用」的死键
（TC-050 对 `prefetchwt1` 的同一处理）。

### D3 元组新增 `T1`，把「不压缩」的哨兵从 1 改为 0

`vpcompressb`/`vpexpandb` 的 `disp8 × 1` 需要 `N=1`，而现有生成器
正则只认 `T2|T4|T8|T16|T32|T64|TFV`。

- `tools/gen_insn_tables.py`：`ENC_EVEX_RE` 的元组分支加入 `T1`；
  头部注释改为「T1/T2/T4/…，缺省表示不压缩」。
- `src/lang_asm.c` 的 `mem_analyze()`：`disp8_scale` 语义从
  「1 = 不压缩」改为「**0 = 不压缩，≥1 = 压缩**」；`q` 与 `fits8`
  按 `disp8_scale > 0` 分支计算。
- 现有 6 处 `mem_analyze(..., 1, ...)` 调用（传统/VEX/非元组路径）
  改成 0；EVEX 调用点传 `n`（`tuple_n == 0xFF ? 16 << ll : tuple_n`），
  不再把 0 替换成 1。
- `src/lang_disasm.c` 不改：反汇编侧 `disp8_scale` 的语义是
  「乘数」，`tuple == 0` 与 `T1` 都取 1，结果相同。

这次改动对既有行是**语义等价**的：所有既有行的 `tuple_n` 要么是 0、
要么 ≥2，改动前后走的分支与字节完全相同。

### D4 访存分类

`tools/xref_access.dat` 追加 29 条（目的在前）：

```
vpandq/vpandnq/vporq/vpxorq   - - r
vpermw                        - - r
vpcompressb/vpcompressw       w -
vpexpandb/vpexpandw           - r
vpopcntb/w/d/q                - r
vpdpbusd/ds/vpdpwssd/ds       - - r
vpshldw/d/q（4 操作数）        - - r -
vpshrdw/d/q（4 操作数）        - - r -
vpshldvw/d/q、vpshrdvw/d/q     - - r
```

`vpshld*`/`vpshrd*` 的立即数形式操作数是「目的、源 1、源 2、imm8」，
故第 4 位写 `-`。

### D5 反汇编与两个出口

反汇编器共用同一份数据表（ADR-0053），本批**不改
`src/lang_disasm.c`**：`/s` 的寄存器/内存裁决由既有 `form_rm_ok()` 处理，
`T1/T2` 的 `disp8` 缩放由既有乘法处理。判据仍是「反汇编文本能被
Tatum 重新汇编出相同字节」。

### D6 判据

- `nasm_syntax_matrix` 新增约 24 条（覆盖寄存器、`disp8`、广播、掩码、
  128/256/512 三档），全部 `same`。
- 单测逐字节覆盖 D1 表里的关键组合与三条口径（`8D` 的 W 位、
  compress/expand 的 `N=1/2`、expand 无存储形式时的诊断）。
- 反汇编单测覆盖新增编码的渲染与整段往返。
- 审计脚本重跑后，29 个助记符的全部模板候选转为「两侧都成功」；
  报告与 `--check` 逐字节复现。
- Debug/Release CTest 全绿、构建零 warning。

### D7 本批不做

- **VEX 编码的 AVX-VNNI 形式**（`vpdpbusd ymm, ymm, ymm/m256` 的 `C4`
  前缀）：NASM 在默认 CPU 下对同一条写法选 **EVEX**，同加两套会让
  Tatum 的「行序首匹配」与 NASM 的编码偏好不一致；只登记 EVEX 行
  即可逐字节相同。
- AVX10.2 的 BF16/FP16 转换族、`vinsert*`/`vextract*` 浮点族（属下一批
  浮点补口）、Key Locker、AMX、AMD XOP/TBM、APX。
- 型号行以外的 `cpu` 语义调整。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 在 `lang_asm.c` 里按助记符特判编码 | 违反 INV-03；同一行为会在汇编器与反汇编器各写一份 |
| 同时登记 VEX 与 EVEX 的 VNNI 形式 | NASM 默认选 EVEX，Tatum 首匹配会选先写的 VEX，字节与长度都不一致；要一致就得再加「按 CPU 择优」，超出本批 |
| 把 `vpcompressb` 写成 `T4`（复用既有词） | `disp8` 会按 4 字节缩放，`[rax+0x10]` 与 NASM 不同长 |
| 用 `m128`/`m256`/`m512` 分三行表达压缩/展开 | 现有 `vzx`/`mvzx` 已按向量宽度覆盖；拆行会让 `T1/T2` 仍缺 |
| 不改哨兵、新增一个 `T1` 专用分支 | 1 既表示「不压缩」又要是 `N=1` 的压缩，语义冲突；改哨兵是一次性的等价重构 |
| 只加键、不加型号行 | 会出现「键可达性为零」的死键，用户只能写 `cpu avx512vbmi2`；既有 `prefetchwt1` 已有反例 |
| 跟随 NASM 的 `vpexpandb [mem]` 写法 | NASM 与 iced 都不接受该形式，SDM 无存储形式；照抄会造出硬件不认的编码 |

## 4. 后果

**正面**：审计候选再减 29 条；AVX-512 整数侧常用族（VNNI/VBMI2/
BITALG/DQ 逻辑）补齐；`T1` 元组让「元素 1 字节的 `disp8` 压缩」成为
通用能力，后续字节类指令可直接复用；`mem_analyze` 的哨兵语义更清晰。

**负面**：`[isa]` 增 4 键、3 个型号行变长；`mem_analyze` 的调用约定
改变（8 处机械修改），需要单测与对拍守住等价性；`T1` 只用于
compress/expand 的字节形式，使用面窄。

**复审触发**：① 需要 VEX 编码的 AVX-VNNI 或 AVX10 形式时；② 出现
新的「元素小于 2 字节」的 `disp8` 元组时；③ NASM 修掉
`vpexpandb` 存储形式或改变 VNNI 编码偏好时。

**验收**：矩阵新增用例全部逐字节相同；单测正负例通过；反汇编往返
一致；审计候选数按预期下降且 `--check` 逐字节复现；Debug/Release
CTest 全绿、构建零 warning。
