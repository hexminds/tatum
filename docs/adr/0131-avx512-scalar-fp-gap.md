---
title: AVX-512 标量浮点补口（vfixupimmss/sd、vfpclassss/sd、vgetmantss/sd）与 vrcp28sd/vrsqrt28sd 元组修正
adr_id: ADR-0131
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# ADR-0131 AVX-512 标量浮点补口

- **状态**：Accepted（2026-11-30，用户在方案确认卡片上选定
  「确认并开始实现（含 BUG-037）」）
- **日期**：2026-11-30
- **影响范围**：`tools/insns.dat`（6 行新增 + 2 行元组修正）、
  `tools/xref_access.dat`（6 条访存分类）、`src/lang_insn_tables.h`
  （生成物）、`tests/compare_nasm/nasm_syntax_matrix.py`、
  `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
  `.ai/bug-log.md`、`docs/design-insn-tables.md`、审计报告（`--check`）
- **相关**：ADR-0130（上一批，AVX-512 浮点四组）、ADR-0129（整数补口）、
  ADR-0124（P20 补码分批）、ADR-0115 D5（补码须另开 ADR/TC）、
  ADR-0074 D3（NASM 省略中位操作数）、ADR-0053（汇编与反汇编共用数据表）

## 1. 背景与问题

P20 第十批（TC-186 / ADR-0130）之后，审计报告
`comparison/nasm-insn-coverage-audit-2026-11.md` 仍有 259 条候选、599 条
「未定」。按族归并后，三组打包 EVEX 指令在表内已有全向量形式，但**标量
对应形式全表零命中**：

| 已存在的打包族 | 缺失的标量助记符 |
| --- | --- |
| `vfixupimmps` / `vfixupimmpd` | `vfixupimmss` / `vfixupimmsd` |
| `vfpclassps` / `vfpclasspd` | `vfpclassss` / `vfpclasssd` |
| `vgetmantps` / `vgetmantpd` | `vgetmantss` / `vgetmantsd` |

ADR-0130 D6 已把 `vfixupimmss/sd` 明确留给本批。三族都是 SDM 独立指令，
与打包形式的操作数形状不同（标量第三源为 `xmm/m32`/`xmm/m64`、`LIG`、
元素字节元组），不是「把打包行写窄」。

NASM 3.02 与 iced-x86 的实测字节（`bits 64`）：

| 源码 | NASM 3.02 字节 | iced-x86 回读 |
| --- | --- | --- |
| `vfixupimmss xmm0, xmm1, xmm2, 3` | `62 F3 75 08 55 C2 03` | 同名回读 |
| `vfixupimmss xmm0, xmm1, [rax+4], 3` | `62 F3 75 08 55 40 01 03` | 同左 |
| `vfixupimmss xmm0, xmm1, [rax+64], 3` | `62 F3 75 08 55 40 10 03` | 同左 |
| `vfixupimmss xmm0{k3}{z}, xmm1, xmm2, 3` | `62 F3 75 8B 55 C2 03` | 同左 |
| `vfixupimmsd xmm0, xmm1, [rax+8], 3` | `62 F3 F5 08 55 40 01 03` | 同左 |
| `vfixupimmsd xmm0, xmm1, [rax+64], 3` | `62 F3 F5 08 55 40 08 03` | 同左 |
| `vfixupimmsd xmm0{k3}{z}, xmm1, xmm2, 3` | `62 F3 F5 8B 55 C2 03` | 同左 |
| `vfpclassss k1, xmm2, 3` | `62 F3 7D 08 67 CA 03` | 同左 |
| `vfpclassss k1, [rax+4], 3` | `62 F3 7D 08 67 48 01 03` | 同左 |
| `vfpclassss k1, [rax+64], 3` | `62 F3 7D 08 67 48 10 03` | 同左 |
| `vfpclasssd k1, xmm2, 3` | `62 F3 FD 08 67 CA 03` | 同左 |
| `vfpclasssd k1, [rax+8], 3` | `62 F3 FD 08 67 48 01 03` | 同左 |
| `vfpclasssd k1, [rax+64], 3` | `62 F3 FD 08 67 48 08 03` | 同左 |
| `vfpclassss k2{k1}, [rax+8], 3` | `62 F3 7D 09 67 50 01 03` | 同左 |
| `vgetmantss xmm0, xmm1, xmm2, 3` | `62 F3 75 08 27 C2 03` | 同左 |
| `vgetmantss xmm0, xmm1, [rax+4], 3` | `62 F3 75 08 27 40 01 03` | 同左 |
| `vgetmantss xmm0, xmm1, [rax+64], 3` | `62 F3 75 08 27 40 10 03` | 同左 |
| `vgetmantsd xmm0, xmm1, [rax+8], 3` | `62 F3 F5 08 27 40 01 03` | 同左 |
| `vgetmantsd xmm0, xmm1, [rax+64], 3` | `62 F3 F5 08 27 40 08 03` | 同左 |
| `vfixupimmss xmm16, xmm17, xmm18, 3` | `62 A3 75 00 55 C2 03` | 同左 |
| `vfpclassss k1, xmm18, 3` | `62 B3 7D 08 67 CA 03` | 同左 |
| `vgetmantsd xmm16, xmm17, xmm18, 3` | `62 A3 F5 00 27 C2 03` | 同左 |
| `vrcp28sd xmm0, xmm1, [rax+8]` | `62 F2 F5 08 CB 40 01` | 同左 |
| `vrcp28sd xmm0, xmm1, [rax+64]` | `62 F2 F5 08 CB 40 08` | 同左 |
| `vrsqrt28sd xmm0, xmm1, [rax+8]` | `62 F2 F5 08 CD 40 01` | 同左 |
| `vrsqrt28sd xmm0, xmm1, [rax+64]` | `62 F2 F5 08 CD 40 08` | 同左 |

四条必须钉死的口径：

1. **标量 `vgetmant` 的操作码是 `27`，不是打包的 `26`**：`vgetmantps/pd`
   用 `0F3A:26`，而 `vgetmantss/sd` 是 `0F3A:27`。照抄打包行会编出另一种
   指令，NASM 与 iced 双向都不认。
2. **元组按元素字节压缩**：`ss` 是 `T4`（`[rax+4]`→`01`、`[rax+64]`→`10`），
   `sd` 是 `T8`（`[rax+8]`→`01`、`[rax+64]`→`08`），与既有 `vaddss/sd`、
   `vrcp14ss/sd` 同口径。
3. **W 位按元素宽度分族**：`ss` 为 W0、`sd` 为 W1；六行都用 `LIG`
   （标量，LL 被硬件忽略，编码时 LL 恒为 0）。
4. **`vfpclass` 没有 NDS**：目的为 `k`，操作数是「k、源、imm8」三个；
   `vfixupimmss/sd` 与 `vgetmantss/sd` 是「目的、源 1、源 2/内存、imm8」
   四个操作数，第二源写 vvvv（`NDS`）。

**探测中发现既有缺陷（BUG-037）**：`tools/insns.dat` 的 `vrcp28sd` 与
`vrsqrt28sd` 两行把元组写成 `T4`，tatum 对 `[rax+8]` 发 `disp8=02`、
`[rax+64]` 发 `10`；NASM 与 iced 实测分别是 `01` 与 `08`（`T8`）。同族
`vrcp28ss`/`vrsqrt28ss` 的 `T4` 正确。这是字节级缺陷，不是口径分歧。

## 2. 决策

### D1 数据行（新增 6 行）

`tools/insns.dat` 末尾按 mnemonic 连续追加：

```
vfixupimmss xmm,xmm,xmm/m32,imm8  EVEX.NDS.LIG.66.0F3A:55/r+ib.T4    avx512f
vfixupimmsd xmm,xmm,xmm/m64,imm8  EVEX.NDS.W.LIG.66.0F3A:55/r+ib.T8  avx512f
vfpclassss  k,xmm/m32,imm8        EVEX.LIG.66.0F3A:67/r+ib.T4        avx512dq
vfpclasssd  k,xmm/m64,imm8        EVEX.W.LIG.66.0F3A:67/r+ib.T8      avx512dq
vgetmantss  xmm,xmm,xmm/m32,imm8  EVEX.NDS.LIG.66.0F3A:27/r+ib.T4    avx512f
vgetmantsd  xmm,xmm,xmm/m64,imm8  EVEX.NDS.W.LIG.66.0F3A:27/r+ib.T8  avx512f
```

- `vfixupimmss/sd`、`vgetmantss/sd` 门控 `avx512f`；`vfpclassss/sd`
  门控 `avx512dq`（与打包 `vfpclass` 一致）。
- 显式 `LIG` 与元组 `T4`/`T8`；不用 `vzx`（标量没有 128/256/512 载体
  之分），也不复用打包行。

### D2 访存分类

`tools/xref_access.dat` 追加 6 条（目的在前）：

```
vfixupimmss / vfixupimmsd  - - r -
vfpclassss  / vfpclasssd   - r -
vgetmantss  / vgetmantsd   - - r -
```

`vfixupimm`/`vgetmant` 的第三操作数可访存（读）；`vfpclass` 的第二操作数
可访存（读）；`k` 目的与 imm8 写 `-`。

### D3 生成器、编码器与反汇编器不改

- 元组 `T4`/`T8`、`LIG`、`NDS`、`/r`、`+ib`、类型词 `k`/`xmm/m32`/
  `xmm/m64` 全部已存在，`tools/gen_insn_tables.py` 一行不改。
- 反汇编器共用同一份数据表（ADR-0053），本批不改 `src/lang_disasm.c`。
- 只重新生成 `src/lang_insn_tables.h`（形式 2582 → **2588**、助记符
  1290 → **1296**）；`src/lang_cpu_tables.h` 不变。

### D4 NASM 省略中位操作数

- `vfixupimmss/sd` 的三操作数简写（`vfixupimmss xmm0, [rax+4], 3`）NASM
  3.02 接受，实测等价于把目的复制到 vvvv；tatum 的既有规则
  （ADR-0074 D3，`enc_insn_db` 的省略中位展开）自动接住，不需要改匹配器。
- `vgetmantss/sd` 的三操作数简写 NASM 3.02 **拒收**，但同一通用规则会让
  tatum 接受。这是既有规则的超集（对所有 `NDS` 四操作数形式一致），本批
  不特判、不收窄；只登记为已知差异，矩阵不把这种写法当 `same` 用例。

### D5 既有缺陷修正（BUG-037）

- `tools/insns.dat` 的 `vrcp28sd`、`vrsqrt28sd` 两行元组 `T4` → `T8`。
- `.ai/bug-log.md` 追加 BUG-037（现象 / 触发条件 / 根因 / 修复 / 验证 /
  教训）。
- 回归证据：矩阵新增 `vrcp28sd`/`vrsqrt28sd` 的 `[rax+8]`、`[rax+64]`
  四条 `same`；单测钉住 `disp8=01/08`。修正前这四条为红。

### D6 判据

- `nasm_syntax_matrix` 新增约 18 条（寄存器、`disp8×4/8`、掩码/零合并、
  高位寄存器、`vfixupimmss/sd` 三操作数简写、BUG-037 回归），可被 NASM
  接受的写法全部 `same`。
- 单测逐字节覆盖 D1 的 6 行与 §1 的四条口径；负例：缺 imm8、内存宽度
  与形式不符、`zmm` 载体用于标量、`vfpclassss` 目的写成 xmm。
- 反汇编单测：新增编码的渲染断言与整段往返。
- 审计重跑 `--check`：**计数不变**（两侧都成功 1019、候选 259、未定
  599）。原因：审计模板集是 `zmm0, [eax], 1` 一类，`vfpclassss/sd` 的
  `k` 目的与三组标量的 imm8 形态不在模板覆盖内，NASM 对所有模板都失败，
  无论 tatum 是否支持都记「未定」。本批证据由矩阵与单测提供。
- `check_insn_tables.py` 通过；Debug/Release CTest 全绿、构建零 warning。

### D7 本批不做

- `vroundss/sd`：SSE4.1 的 VEX（AVX1）形态，属另一编码种类批次。
- `vcvtsd2usi`/`vcvtss2usi` 及其截断/`{sae}` 变体：GPR 目的 + 舍入控制，
  操作数形状不同。
- FMA3 整族（`vfmadd*`/`vfmsub*`/`vfnmadd*`/`vfnmsub*` 及 `*sub` 变体）：
  独立大批次。
- AVX10.2 BF16/FP16、AMX、Key Locker、AMD XOP/TBM、APX。
- 审计模板扩展（须升 `TEMPLATE_VERSION`，属 ADR-0115 口径调整）。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| `vgetmantss/sd` 复用打包的 `0F3A:26` | NASM 与 iced 实测标量是 `27`；复用会编出另一指令（或被判未知），不是字节偏差而是错指令 |
| 六行统一用 `vzx` + `LIG` | 标量只有 `xmm` 载体；`vzx` 会把 SDM 不存在的 256/512 位形式接进来，且与 `xmm/m32`/`xmm/m64` 的宽度约束冲突 |
| 给 `vfpclassss/sd` 也加 `NDS` | SDM 该指令无 vvvv 源；加上会把 `k1, xmm2, 3` 的 vvvv 写成目的，字节与 NASM 不同 |
| 用 `T1`（TC-185 新词）统一所有标量 | NASM 实测按元素字节压缩（`T4`/`T8`），用 `T1` 会改 `disp8` |
| 把 `vrcp28sd`/`vrsqrt28sd` 的 `T4` 当既有行为保留 | NASM 与 iced 双向实测为 `T8`；保留就是已知字节差，违反「对拍必须逐字节相同」 |
| 同批补 `vroundss/sd` | 编码种类是 VEX（AVX1），判据与元组口径不同，混批会模糊边界 |
| 扩展审计模板以覆盖标量/k 目的形态 | 模板改动要升 `TEMPLATE_VERSION` 并重跑全量，属 ADR-0115 口径调整，另案处理 |
| 在匹配器里为 `vgetmantss` 拒收三操作数简写 | 违反 INV-03；该行为来自通用省略规则，特判会引入助记符级分支 |

## 4. 负面后果

- 审计报告的分组计数本批不变，`vfixupimmss/sd` 等 6 个助记符仍在「未定」；
  这一族的证据只存在于矩阵与单测，审计维度的说服力不完整。
- `vgetmantss/sd` 的三操作数简写在 tatum 下可用、NASM 3.02 拒收，属已知
  超集；用户在两种汇编器间迁移时可能遇到「tatum 能编、NASM 不能编」的
  源码。
- 修正 BUG-037 会改变 `vrcp28sd`/`vrsqrt28sd` 两条既有形式的字节（`disp8`
  比例由 4 改为 8）；对已用这两条形式生成过目标文件的用户是可见变化，
  但原字节与 NASM/硬件语义不符。

## 5. 复审触发条件

- NASM 或 iced-x86 升级后，§1 表中任一字节、元组或 W 位出现差异。
- 审计 `TEMPLATE_VERSION` 升版，新增能覆盖 `k` 目的或标量 imm8 形态的
  模板。
- SDM 修订改变 `vfixupimm`/`vfpclass`/`vgetmant` 的标量元组或门控扩展。
- AVX10/APX 批次引入 256 位 EVEX 的同类标量形式。
