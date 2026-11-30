---
title: P20 第十二批补口：VEX 修约（vroundss/sd、vroundps/pd）与 EVEX 无符号转换（vcvt{t,}{ss,sd}2usi）
adr_id: ADR-0132
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# ADR-0132 VEX 修约与 EVEX 无符号转换补口

- **状态**：Accepted（2026-11-30，用户在方案确认卡片上选定
  「确认并开始实现」）
- **日期**：2026-11-30
- **影响范围**：`tools/insns.dat`（12 行新增）、`tools/xref_access.dat`
  （8 条访存分类）、`src/lang_insn_tables.h`（生成物）、
  `tests/compare_nasm/nasm_syntax_matrix.py`、`tests/unit/test_lang_asm.c`、
  `tests/unit/test_lang_disasm.c`、`.ai/bug-log.md`（BUG-038）、
  `docs/design-insn-tables.md`、审计报告（`--check`）
- **相关**：ADR-0131（上一批）、ADR-0129（整数补口）、ADR-0115 D5
  （补码须另开 ADR/TC）、ADR-0074 D3（省略中位操作数）、
  ADR-0053（汇编与反汇编共用数据表）

## 1. 背景与问题

P20 第十一批（TC-187 / ADR-0131）之后，审计报告
`comparison/nasm-insn-coverage-audit-2026-11.md` 仍是两侧成功 1019、
候选 259、「未定」599。本批处理两类**表内零命中**的标量浮点形态：

| 族 | 现状 | 缺口 |
| --- | --- | --- |
| SSE4.1 修约 `roundss/sd` | 仅有 `SSE.66.0F3A:0A/0B` 三操作数行 | VEX（AVX1）四操作数 `vroundss/sd` 全缺 |
| SSE4.1 修约 `roundps/pd` | 仅有 SSE 行 | VEX 的 `vroundps/pd`（xmm/ymm）全缺 |
| 有符号转换 `vcvt{,tt}{ss,sd}2si` | VEX + EVEX 已在表内 | **无符号**目的 `vcvt{,tt}{ss,sd}2usi` 全缺 |

`vround*` 不在审计候选里（模板 `xmm0, [eax], 1` 对四操作数/三操作数
+imm8 形态不成立，NASM 也拒收），属「未定」；`vcvt{ss,sd}2usi` 与截断
形式在候选里各有 1 条模板写法。ADR-0131 D7 已把这两族留给后续批次。

NASM 3.02 与 iced-x86 的实测字节（`bits 64`）：

| 源码 | NASM 3.02 字节 | iced-x86 回读 |
| --- | --- | --- |
| `vroundss xmm0, xmm1, xmm2, 3` | `C4 E3 71 0A C2 03` | 同名回读 |
| `vroundss xmm0, xmm1, [rax+4], 3` | `C4 E3 71 0A 40 04 03` | 同左 |
| `vroundss xmm0, xmm1, [rax+0x40], 3` | `C4 E3 71 0A 40 40 03` | 同左 |
| `vroundsd xmm0, xmm1, xmm2, 3` | `C4 E3 71 0B C2 03` | 同左 |
| `vroundsd xmm0, xmm1, [rax+8], 3` | `C4 E3 71 0B 40 08 03` | 同左 |
| `vroundps xmm0, xmm1, 3` | `C4 E3 79 08 C1 03` | 同左 |
| `vroundps ymm0, ymm1, 3` | `C4 E3 7D 08 C1 03` | 同左 |
| `vroundpd xmm0, xmm1, 3` | `C4 E3 79 09 C1 03` | 同左 |
| `vroundpd ymm0, ymm1, 3` | `C4 E3 7D 09 C1 03` | 同左 |
| `vroundss xmm15, xmm14, xmm13, 7` | `C4 43 09 0A FD 07` | 同左 |
| `vcvtss2usi eax, xmm0` | `62 F1 7E 08 79 C0` | 同左 |
| `vcvtss2usi rax, xmm0` | `62 F1 FE 08 79 C0` | 同左 |
| `vcvtss2usi eax, [rax+4]` | `62 F1 7E 08 79 40 01` | 同左 |
| `vcvtss2usi eax, [rax+0x40]` | `62 F1 7E 08 79 40 10` | 同左 |
| `vcvtsd2usi eax, xmm0` | `62 F1 7F 08 79 C0` | 同左 |
| `vcvtsd2usi rax, xmm0` | `62 F1 FF 08 79 C0` | 同左 |
| `vcvtsd2usi eax, [rax+8]` | `62 F1 7F 08 79 40 01` | 同左 |
| `vcvtsd2usi eax, [rax+0x40]` | `62 F1 7F 08 79 40 08` | 同左 |
| `vcvttss2usi eax, xmm0` | `62 F1 7E 08 78 C0` | 同左 |
| `vcvttss2usi rax, xmm0` | `62 F1 FE 08 78 C0` | 同左 |
| `vcvttsd2usi eax, xmm0` | `62 F1 7F 08 78 C0` | 同左 |
| `vcvttsd2usi rax, xmm0` | `62 F1 FF 08 78 C0` | 同左 |
| `vcvtsd2usi eax, xmm16` | `62 B1 7F 08 79 C0` | 同左 |
| `vcvttss2usi rax, xmm31` | `62 91 FE 08 78 C7` | 同左 |

五条必须钉死的口径：

1. **`vround*` 没有 EVEX 形态**：NASM 对 `vroundps zmm0, zmm1, 3` 报
   `invalid combination of opcode and operands`，iced 也不认。AVX-512 的
   对应指令是 `vrndscale*`（已在表内）。因此 `vroundps/pd` 用 `vx`
   （xmm/ymm），`vroundss/sd` 用显式 `xmm`，绝不能用 `vzx`。
2. **`vroundss/sd` 是四操作数 + `NDS`**：目的 `xmm`、第二源进 `vvvv`
   （`NDS`）、第三源 `xmm/m32|m64`、末位 `imm8`；`vroundps/pd` 是
   三操作数（目的、源、`imm8`），没有 `NDS`。
3. **`vcvt*2usi` 的目的只能是 GPR（r32/r64）**：SDM 无掩码/广播形式，
   故写 `NM`；源为 `xmm/m32`（`ss`）或 `xmm/m64`（`sd`），`LIG` 标量、
   元组按元素字节 `T4`/`T8`。门控 `avx512f`。
4. **截断形式用 `SAE`，非截断形式用 `ER`**：iced 对非截断的
   `vcvtsd2usi` 解码出 `{rne-sae}`（RC 位可改舍入），对 `vcvttsd2usi`
   解码出 `{sae}`；操作码分别是 `79` 与 `78`。
5. **W 位只区分目的宽度**：W0 = `r32`、W1 = `r64`；源元素宽度由助记符
   （`ss`/`sd`）决定，不受 W 影响。

**探测中发现 NASM 3.02 缺陷（BUG-038）**：上面 8 条 `vcvt*2usi` 的
`{er}`/`{sae}` 装饰符被 NASM 拒绝，报 `{{rn-sae}} is not an expected
decorator` / `{{sae}} is not an expected decorator`；把 EVEX 的 `b` 位
（P2 的 bit 4）置 1 后，iced-x86 明确解码出 `{rne-sae}` 与 `{sae}`。
也就是说字节层面装饰符合法，是 NASM 的装饰符表漏登记。按本项目口径，
判责以 SDM + iced 为准，NASM 只作字节基线；该缺陷记入 `.ai/bug-log.md`
的 BUG-038，矩阵不把装饰符写法当 `same` 用例。

## 2. 决策

### D1 数据行（新增 12 行）

`tools/insns.dat` 末尾按 mnemonic 连续追加：

```
vroundss    xmm,xmm,xmm/m32,imm8   VEX.NDS.66.0F3A:0A/r+ib  avx
vroundsd    xmm,xmm,xmm/m64,imm8   VEX.NDS.66.0F3A:0B/r+ib  avx
vroundps    vx,vx/mvx,imm8         VEX.66.0F3A:08/r+ib      avx
vroundpd    vx,vx/mvx,imm8         VEX.66.0F3A:09/r+ib      avx
vcvtss2usi  r32,xmm/m32   EVEX.LIG.NM.ER.F3.0F:79/r.T4    avx512f
vcvtss2usi  r64,xmm/m32   EVEX.W.LIG.NM.ER.F3.0F:79/r.T4  avx512f
vcvtsd2usi  r32,xmm/m64   EVEX.LIG.NM.ER.F2.0F:79/r.T8    avx512f
vcvtsd2usi  r64,xmm/m64   EVEX.W.LIG.NM.ER.F2.0F:79/r.T8  avx512f
vcvttss2usi r32,xmm/m32   EVEX.LIG.NM.SAE.F3.0F:78/r.T4    avx512f
vcvttss2usi r64,xmm/m32   EVEX.W.LIG.NM.SAE.F3.0F:78/r.T4  avx512f
vcvttsd2usi r32,xmm/m64   EVEX.LIG.NM.SAE.F2.0F:78/r.T8    avx512f
vcvttsd2usi r64,xmm/m64   EVEX.W.LIG.NM.SAE.F2.0F:78/r.T8  avx512f
```

- `vround*` 门控 `avx`（AVX1）；`vcvt*2usi` 门控 `avx512f`（与同族
  有符号行一致）。
- `vroundps/pd` 用 `vx` 一行覆盖 128/256 位，`L_AUTO` 按操作数宽度定
  `L`；`vroundss/sd` 不写 `L` 限定符（只有 xmm 载体）。
- `vcvt*2usi` 显式 `LIG` + `NM` + `ER`/`SAE` + `T4`/`T8`；不复用
  `vcvt*2si` 的行（操作码与有无符号不同）。

### D2 访存分类

`tools/xref_access.dat` 追加 8 条（目的在前）：

```
vroundps    - r -
vroundpd    - r -
vroundss    - - r -
vroundsd    - - r -
vcvtss2usi  - r
vcvtsd2usi  - r
vcvttss2usi - r
vcvttsd2usi - r
```

### D3 生成器、编码器与反汇编器不改

- VEX 的 `NDS`、`/r`、`+ib`、`L_AUTO`，EVEX 的 `LIG`、`NM`、`ER`、`SAE`、
  `T4`/`T8`，以及类型词 `vx`/`vx/mvx`/`xmm/m32`/`xmm/m64`/`r32`/`r64`
  全部已存在，`tools/gen_insn_tables.py` 一行不改。
- 反汇编器共用同一份数据表（ADR-0053），本批不改 `src/lang_disasm.c`。
- 只重新生成 `src/lang_insn_tables.h`（形式 2588 → **2600**、助记符
  1296 → **1304**）；`src/lang_cpu_tables.h` 不变。

### D4 NASM 缺陷与判据口径（BUG-038）

- `vcvt*2usi` 的无装饰符写法可进 `nasm_syntax_matrix`（逐字节 `same`）。
- `{er}`/`{sae}` 写法 NASM 3.02 拒收，不进矩阵；由
  `test_lang_asm` 的单测钉住字节（`62 F1 FF 18 79 C0`、
  `62 F1 7F 18 78 C0` 等），并用 iced-x86 回读判责。
- `.ai/bug-log.md` 追加 BUG-038（现象 / 复现 / 根因 / 处置 / 教训），
  `docs/reference/sources.md` 的 NASM 条目补指针。

### D5 审计刷新

- 补码后 `vcvt{s,d}2usi`、`vcvtt{s,d}2usi` 的模板写法（`eax, [ebx]`）
  两侧都成功：两侧成功 1019 → **1023**、候选 259 → **255**、未定 599
  不变。
- `vround*` 仍在「未定」：模板 `xmm0, [eax], 1` 对四操作数（`ss/sd`）
  与三操作数 + `imm8`（`ps/pd`）都不成立，NASM 也拒收；证据由矩阵与
  单测提供。
- `audit_insn_coverage.py --check` 必须与刷新后的报告逐字节一致。

### D6 本批不做：AVX10.2 饱和转换（EVEX map 5）

审计候选中的 `vcvttsd2sis`/`vcvttss2sis`/`vcvttsd2usis`/`vcvttss2usis`
是 AVX10.2 的**饱和**转换，字节首字节 `62`、`P0=0xF5`，即 EVEX
**map 5**；现有编码器与反汇编器只有 map 1/2/3（`0F`/`0F38`/`0F3A`），
iced-x86 1.22 也解码为 `(bad)`。实现它们要新增 map 5/6 的收发与分派，
属新编码能力（L2），与 AVX10 FP16/BF16 是同一块地基，留给
AVX10 批次一起做。

### D7 判据

- `nasm_syntax_matrix` 新增约 20 条（寄存器、内存/`disp8×4/8`、双宽度、
  高位寄存器、无符号转换的 W0/W1），可被 NASM 接受的写法全部 `same`。
- 单测逐字节覆盖 D1 的 12 行与 §1 的五条口径；负例：`vroundss` 缺
  `imm8`、`vroundps zmm`、`vroundps` 混宽、`vcvtss2usi ax`（16 位目的）、
  `vcvtsd2usi eax, dword [rax]`（内存宽度不符）、`vcvtss2usi rax` 用
  `k1` 掩码、门控不足（`cpu sse41`/`cpu avx512f` 下分别报能力缺口）。
- 反汇编单测：12 条形式的渲染断言与整段往返。
- `check_insn_tables.py` 通过；审计 `--check` 复现 1023/255/599；
  Debug/Release CTest 全绿、构建零 warning。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 在既有 SSE `roundss/sd`/`roundps/pd` 行上加 VEX 规格 | 编码规格与操作数形状都不同（SSE 三操作数、无 `vvvv`）；同一行无法表达两种前缀 |
| `vroundps/pd` 用 `vzx` 一行覆盖到 512 位 | 该指令没有 EVEX 形态（NASM/iced 双拒），`vzx` 会把不存在的形式放进匹配器 |
| 给 `vcvt*2usi` 加 `k`/广播形式 | SDM 中目的为 GPR，没有掩码与广播；加了会编出硬件不认的字节 |
| 截断形式也用 `ER` | iced 对 `vcvtt*` 只解码 `{sae}`，RC 位无意义；用 `ER` 会把非法装饰符放进来 |
| 复用 `vcvt*2si` 的行、仅改助记符 | 操作码不同（`2C/2D` vs `78/79`）且符号语义不同；不是别名 |
| 同批实现 AVX10.2 饱和转换（map 5） | 需新增 EVEX map 5/6 编解码能力，属 L2 新编码能力，且与 FP16/BF16 共用地基 |
| 用 NASM 接受装饰符的结果做矩阵判据 | NASM 3.02 对这两族的装饰符漏登记（BUG-038），矩阵改用无装饰符写法 + 单测/iced 判责 |
| 扩展审计模板以覆盖四操作数修约 | 模板改动要升 `TEMPLATE_VERSION` 并重跑全量，属 ADR-0115 口径调整，另案处理 |

## 4. 负面后果

- 审计报告的分组计数只降 4 条候选；8 个助记符中的 4 个 `vround*`
  仍留在「未定」，该族在审计维度的说服力不完整。
- `vcvt*2usi` 的装饰符语法在 tatum 下可用、NASM 3.02 拒收，属外部工具
  缺陷造成的对齐差异（BUG-038）；用户在两种汇编器间迁移时会遇到
  「tatum 能编、NASM 不能编」的装饰符写法。
- 新增 12 行后指令表继续增长（2600 形式 / 1304 助记符），形式匹配的
  线性扫描成本随行数缓慢上升；F2 已判定不做，暂不处理。

## 5. 复审触发条件

- NASM 升级后开始接受这两族的 `{er}`/`{sae}` 装饰符（BUG-038 关闭，
  矩阵补装饰符用例）。
- iced-x86 升级后 `vcvtt{s,d}2si{s,usis}` 可解码（map 5 支持就绪，
  可启动 AVX10 批次）。
- SDM 修订改变 `vround*` 的存在性（新增 EVEX 形态）或 `vcvt*2usi`
  的元组/门控。
- 审计 `TEMPLATE_VERSION` 升版，新增能覆盖四操作数 + `imm8` 形态的模板。
