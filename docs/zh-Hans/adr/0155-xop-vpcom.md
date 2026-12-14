---
title: P20 第三十四批：XOP 比较族（VPCOM）
adr_id: ADR-0155
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0155 P20 第三十四批：XOP 比较族（VPCOM）

- **状态**：Accepted（2026-12-01 用户确认「按方案开工」）
- **日期**：2026-12-01
- **影响范围**：`tools/insns.dat`（8 个形式）、`tools/xref_access.dat`（8 条）、`src/lang_insn_tables.h`（重新生成）、`tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、`tests/compare_nasm/nasm_syntax_matrix.py`、`docs/design-insn-tables.md`、`docs/plan/roadmap.md`、`docs/development-status.md`、`docs/development-log.md`、`docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）、`.ai/sessions/`
- **相关**：ADR-0153（XOP 编码种类地基与 TBM/LWP）、ADR-0154（XOP 向量族）、ADR-0074 D3（NASM 可省略操作数简写）、ADR-0065 D3（访存分类）、ADR-0044（能力键按 CPUID 位）、ADR-0115 D5（候选补码须独立 ADR/TC）

## 1. 背景与问题

P19 覆盖审计里 XOP 候选只剩 20 个：本批收 `vpcom*` 比较族 8 个助记符，`/is4` 四操作数族 12 个（`vpcmov`、`vpperm`、`vpmacssww/sswd/sdwd/ssdwd/usww/uswd/udwd/usdwd`）另开一卡。

`vpcomb`/`vpcomw`/`vpcomd`/`vpcomq` 与无符号版 `vpcomub`/`vpcomuw`/`vpcomud`/`vpcomuq` 目前报 `AS121: unsupported instruction`，反汇编把 `8F E8 70 CC` 记为 `DS001: no instruction matches` 并按数据字节输出。

它们与 ADR-0154 的向量族共用 `0x8F` 前缀与 `kind=11`，但形状不同：三操作数 + `imm8` 谓词，且**没有** W=1 的源顺序变体、**没有** 256 位形式。这是 ADR-0154 §6 复审触发条件 2 之外、按「一族一卡」拆出的独立批次。

## 2. 上游依据与实测字节

**编码事实**（AMD SSE5/XOP，`XOP.NDS.NP.M8:<opc>/r ib`，`L=0`、`W=0`、`pp=NP`）：

| 助记符 | 操作码 | 助记符 | 操作码 |
| --- | --- | --- | --- |
| `vpcomb` | `CC` | `vpcomub` | `EC` |
| `vpcomw` | `CD` | `vpcomuw` | `ED` |
| `vpcomd` | `CE` | `vpcomud` | `EE` |
| `vpcomq` | `CF` | `vpcomuq` | `EF` |

操作数角色：目的进 ModRM.reg，第二源进 vvvv（NDS），第三源在 ModRM.rm，`imm8` 谓词尾随。

**NASM 3.02 实测**（`bits 64`、`-f bin`；`67` 是 `[eax]` 的地址尺寸前缀）：

| 源码 | 字节 |
| --- | --- |
| `vpcomb xmm0, xmm1, xmm2, 3` | `8F E8 70 CC C2 03` |
| `vpcomw xmm0, xmm1, xmm2, 3` | `8F E8 70 CD C2 03` |
| `vpcomd xmm0, xmm1, xmm2, 3` | `8F E8 70 CE C2 03` |
| `vpcomq xmm0, xmm1, xmm2, 3` | `8F E8 70 CF C2 03` |
| `vpcomub xmm0, xmm1, xmm2, 3` | `8F E8 70 EC C2 03` |
| `vpcomuw xmm0, xmm1, xmm2, 3` | `8F E8 70 ED C2 03` |
| `vpcomud xmm0, xmm1, xmm2, 3` | `8F E8 70 EE C2 03` |
| `vpcomuq xmm0, xmm1, xmm2, 3` | `8F E8 70 EF C2 03` |
| `vpcomb xmm0, xmm1, [eax], 3` | `67 8F E8 70 CC 00 03` |
| `vpcomb xmm0, xmm1, xmm2, 255` | `8F E8 70 CC C2 FF` |
| `vpcomb xmm0, xmm2, 3`（省略第二源） | `8F E8 78 CC C2 03` |
| `vpcomb xmm0, [eax], 3`（省略第二源） | `67 8F E8 78 CC 00 03` |
| `vpcomq xmm0, xmm5, 0x7F`（省略第二源） | `8F E8 78 CF C5 7F` |

**字段判读**：第三个前缀字节 `70` = `W=0`、vvvv 字段 `0xE` 取反得 `xmm1`、`L=0`、`pp=00`（NP）；省略第二源时 `78` 的 vvvv 为 `xmm0`（目的复制）。ModRM `C2` = reg `xmm0`、rm `xmm2`。

**模式与负例实测**：

| 源码 | NASM 结果 |
| --- | --- |
| `bits 32` + `vpcomb xmm0, xmm1, xmm2, 0` | 接受，字节与 64 位相同 |
| `vpcomb xmm0, xmm1, xmm2`（缺 imm8） | 拒绝 `invalid combination of opcode and operands` |
| `vpcomb ymm0, ymm1, ymm2, 3` | 拒绝（该族只有 128 位） |
| `vpcomb xmm0, xmm1, xmm2, 256` | 接受但告警 `byte exceeds bounds`（截断）；tatum 按既有 `imm8` 值域判据报错 |

**第三方复核**：iced-x86 1.22.0 把上表 `CC`–`CF`、`EC`–`EF` 全部解回 `vpcom*`（按 imm8 谓词显示别名，如 imm8=3 的 `vpcomge*`）；寄存器、内存与省略第二源三种写法操作数顺序一致。

**扩展要求**（CPUID `8000_0001H:ECX`）：`xop` = bit 11，由 ADR-0154 已建立的 `xop` 键承载，本批不新增键、不改型号。

## 3. 决策

**D1 数据 8 个助记符 / 8 个形式**，全部 `xmm,xmm,xmm/m128,imm8`、挂 `xop`：

```text
vpcomb    xmm,xmm,xmm/m128,imm8   XOP.NDS.NP.M8:CC/r+ib   xop
vpcomw    xmm,xmm,xmm/m128,imm8   XOP.NDS.NP.M8:CD/r+ib   xop
vpcomd    xmm,xmm,xmm/m128,imm8   XOP.NDS.NP.M8:CE/r+ib   xop
vpcomq    xmm,xmm,xmm/m128,imm8   XOP.NDS.NP.M8:CF/r+ib   xop
vpcomub   xmm,xmm,xmm/m128,imm8   XOP.NDS.NP.M8:EC/r+ib   xop
vpcomuw   xmm,xmm,xmm/m128,imm8   XOP.NDS.NP.M8:ED/r+ib   xop
vpcomud   xmm,xmm,xmm/m128,imm8   XOP.NDS.NP.M8:EE/r+ib   xop
vpcomuq   xmm,xmm,xmm/m128,imm8   XOP.NDS.NP.M8:EF/r+ib   xop
```

- 一行同时覆盖寄存器与内存第三源，不拆两条；`xmm/m128` 是既有类型词。
- 全部 `W=0`、`L=0`；不写 `W`/`L0` 旗标，L 由 `xmm` 宽度推出。虽然 x86-64 下 `xmm0`–`xmm15` 与 32 位模式字节相同，仍不写 `L0` 以保持与既有 `xmm` 行同口径。
- 不写 256 位行：硬件无此编码，NASM 与 iced 都拒绝。

**D2 编码器零改动**。`XOP.NDS` 的既有约定正是「第二操作数进 vvvv、末位非立即数进 ModRM.rm」；`last = nops-1-ib = 2` 使 rm 落在第三操作数，`reg_idx = 0` 落在目的，`emit_trailing_imm8()` 追加谓词。红阶段用 `test_lang_asm` 证明当前报 `AS121`，绿阶段应只加数据即通过。

**D3 省略第二源由既有 ADR-0074 D3 规则自动生效**。`vpcomb xmm0, xmm2, 3`（3 个操作数）命中「`f->nops == ol->n + 1` 且 `role != 0`」，把目的复制进第二操作数并编出 `8F E8 78 CC C2 03`，与 NASM 一致；`vpcomb xmm0, [eax], 3` 编出 `67 8F E8 78 CC 00 03`。该规则对四操作数形式同样成立，不需要新增标记或改匹配器。

**D4 反汇编无需结构改动**。ADR-0153 的 `parse_xop()` 已识别 map 8，`render_kind0()` 已按 `role` 与 `f->ib` 渲染；`f->w=0`、`f->l=0` 由形式过滤保证只命中本批行。红阶段用 `test_lang_disasm` 的 DecCase 证明当前解不出（实测 `DS001`），绿阶段预期零代码改动；若实测出现缺口，按 AGENTS §10 停下回写方案后再改 `lang_disasm.c`。

**D5 访存分类**：`vpcomb - - r -` 等 8 条。只有第三操作数可访存且只读；目的与第二源恒寄存器，`imm8` 恒立即数。键为裸助记符（每个助记符只有一种操作数个数）。

**D6 本批不做**：`/is4` 四操作数族（`vpcmov`/`vpperm`/`vpmac*`）、TBM `bextr`、KeyLocker、AMX。`/is4` 需要把 `imm8` 高 4 位解释为第四寄存器号，属新的编码角色，另开 ADR/TC。

## 4. 被否决的方案

| 方案 | 否决理由 |
| --- | --- |
| 与 `/is4` 族合成一张卡 | `/is4` 的 `imm8` 高 4 位是第四寄存器（`vpcmov` 等），不是谓词；编码角色与判据都不同，违反「一族一卡」 |
| 每个助记符拆寄存器行与内存行 | `xmm/m128` 一行已同时接受寄存器与内存，NASM 也只登记一个形式；拆行会让首匹配依赖行序 |
| 用 `NDS3` 或 `NDS.W` | 硬件该族只有「第二源进 vvvv」的 W=0 形状；W=1 的 `CC`–`CF` 被 iced 解为同一指令的另一形态，NASM 不产出 |
| 把谓词写成命名别名（`eq`/`lt`…）或新类型词 | NASM 只接受数值 imm8，tatum 的 XOP 族也按数值渲染；新增谓词词表会扩大语言面，属另一层决策 |
| 复用 `sse5` 门控 | 实际 CPUID 位是 `xop`（bit 11），`sse5` 不是可用的能力键；复用会让门控与实际硬件能力脱节 |
| 补 256 位行或 `ymm` 形式 | NASM 3.02 拒绝，iced-x86 无对应解码；写入只会产出非法字节 |
| 给 `vpcom` 复用 ADR-0154 的 `- r r` 访存键 | 本族内存只可能在第三位；`- - r -` 更精确，且生成器只要求可访存位置非 `-` |

## 5. 验证与风险

- **红阶段**：`test_lang_asm` 对 8 个助记符报 `AS121`（已实测 `vpcomb`）；`test_lang_disasm` 对 `8F E8 70 CC C2 03` 报 `DS001` 并按数据输出（已实测）；矩阵 `tc213-*` 在 tatum 侧拒绝。
- **绿阶段**：8 行数据 + 8 条 xref；`gen_insn_tables.py` 重新生成，`check_insn_tables.py` 通过；`src/lang_asm.c`、`src/lang_disasm.c` 预期零改动。
- **单测**：8 个助记符各一个寄存器正例（字节取 §2 表）；内存第三源（`[rax]`；tatum 不支持 `oword` 等尺寸前缀，见 TC-193 偏离项）；省略第二源的寄存器与内存各一；`imm8` 边界 `0`/`255`；负例：缺 `imm8`、`vpcomb ymm0, ymm1, ymm2, 3`、`vpcomb eax, ebx, ecx, 0`、`cpu sse2` 下 `vpcomb xmm0, xmm1, xmm2, 3`（缺 `xop`）。
- **反汇编**：DecCase 覆盖 `8F E8 70 CC C2 03`、`8F E8 70 CD C2 03`、`8F E8 70 CE C2 03`、`8F E8 70 CF C2 03`、`8F E8 70 EC C2 03`、`8F E8 70 ED C2 03`、`8F E8 70 EE C2 03`、`8F E8 70 EF C2 03`、`67 8F E8 70 CC 00 03` 与整段往返；期望文本按既有渲染写作 `vpcomb xmm0, xmm1, xmm2, 0x3`。
- **矩阵**：`nasm_syntax_matrix.py` 新增 `tc213-*`（8 个寄存器形、2 个内存形、2 个省略第二源、1 个 `bits 32`），预期全 `same`。
- **生成物与数字**：助记符 1625→**1633**、形式 3422→**3430**、`insns.dat` 4138→**4149** 行（含新增空行与 2 行小节注释）、能力键 84 不变（以生成器实测为准）。
- **审计**：计数**不变**（1218/60/599）。覆盖审计的试探模板集（`TEMPLATE_VERSION=1`）只有零到三操作数形态，没有 `xmm,xmm,xmm/m128,imm8` 这种四操作数模板，`vpcom*` 在补码前后都落在「未定（模板未覆盖）」；`--check` 内容逐字节一致。本批不为了制造计数变化而改模板集（模板改动须升 `TEMPLATE_VERSION`，另属审计口径决策）。
- **回归**：`0x8F` 的 `pop r/m` 路径、ADR-0153 TBM/LWP 与 ADR-0154 向量族既有 DecCase 零变化。
- **风险**：省略第二源依赖匹配器「先插入目的再匹配」的既有实现；红/绿阶段用 NASM 字节逐条核对，若匹配器在多形式助记符上出现副作用，按 AGENTS §10 回写方案。
- **风险**：`imm8` 超界（`256`）NASM 只告警并截断，tatum 按既有 `check_value` 报错；矩阵不登记该例，差异口径与既有 imm8 家族一致。

## 6. 复审触发条件

1. 做 `/is4` 族（`vpcmov`/`vpperm`/`vpmac*`）时，复审 `imm8` 高 4 位作为第四寄存器的编码角色，以及它与本批谓词 `imm8` 的判别。
2. 若 NASM 后续版本为 `vpcom*` 增加 256 位或 W=1 形式，按新证据复审 D1。
3. 若引入谓词别名语法（`eq`/`lt` 等），复审 D1 与反汇编渲染，需独立 ADR。
