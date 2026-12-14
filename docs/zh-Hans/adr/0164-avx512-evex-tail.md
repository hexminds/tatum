---
title: P20 第四十一批：AVX-512 EVEX 尾差（审计候选收口）
adr_id: ADR-0164
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0164 P20 第四十一批：AVX-512 EVEX 尾差

- **状态**：Accepted（2026-12-01 用户经选项卡片选定「AVX-512 EVEX 尾差」）
- **日期**：2026-12-01
- **影响范围**：`tools/insns.dat`（6 行扩宽 + 4 行新增）、`tools/xref_access.dat`（`vpsraq` 一条）、
  `src/lang_insn_tables.h`（重新生成）、`tests/unit/test_lang_asm.c`、
  `tests/unit/test_lang_disasm.c`、`tests/compare_nasm/nasm_syntax_matrix.py`、
  `docs/design-insn-tables.md`、`docs/plan/roadmap.md`、
  `docs/development-status.md`、`docs/development-log.md`、
  `docs/comparison/nasm-insn-coverage-audit-2026-11.md`、`.ai/sessions/`
- **相关**：ADR-0115（覆盖审计）、ADR-0002（行序首匹配）、
  ADR-0001（数据驱动）、ADR-0065 D3（访存分类）、ADR-0133（EVEX 口径）

## 1. 背景与问题

P20 覆盖审计（ADR-0115）剩余 47 条候选。逐条用 NASM 3.02 与本仓二进制复核后，
绝大多数是 NASM 语法糖、数据声明、前缀伪指令或怪例（APX 指令族、
`movsxb` 一类别名、`do/dy/dz`、`bswap ax`、`lea eax, 1`、
`jmpe` 等），不属于本项目的缺口口径。真正的架构缺口集中在 AVX-512 EVEX：

| 现象 | 现状 |
| --- | --- |
| `vmovdqa32/64`、`vmovdqu8/16/32/64` 的寄存器源 | 数据行写成 `mvzx`（仅内存），`xmm0, xmm1` 报 `AS103` |
| `vpalignr` 的 EVEX 形态 | 只有 VEX xmm/ymm；zmm 与 `{k}{z}` 报 `AS108`/`AS233` |
| `vpsllq`/`vpsrlq`/`vpsraq` 的可变计数 EVEX 形态 | 只有 imm8 形态；`zmm, zmm, xmm` 报 `AS096` |

三处都与 SDM 编码表一致地缺失，且 NASM 3.02 接受并给出明确字节。

## 2. 上游依据与实测字节

NASM 3.02 `-f bin`、`bits 64` 实测（与 SDM Vol.2 编码表逐字段一致）：

| 源码 | 字节 |
| --- | --- |
| `vmovdqa32 xmm0, xmm1` | `62 F1 7D 08 6F C1` |
| `vmovdqa64 ymm0, ymm1` | `62 F1 FD 28 6F C1` |
| `vmovdqu8 xmm0{k2}, xmm3` | `62 F1 7F 0A 6F C3` |
| `vmovdqu16 zmm0, zmm1` | `62 F1 FF 48 6F C1` |
| `vmovdqu32 ymm0, ymm1` | `62 F1 7E 28 6F C1` |
| `vmovdqu64 xmm0, xmm1` | `62 F1 FE 08 6F C1` |
| `vpalignr zmm0, zmm1, zmm2, 1` | `62 F3 75 48 0F C2 01` |
| `vpalignr zmm0{k1}{z}, zmm1, [eax], 1` | `67 62 F3 75 C9 0F 00 01` |
| `vpalignr xmm0{k1}{z}, xmm1, xmm2, 1` | `62 F3 75 89 0F C2 01` |
| `vpsllq zmm0, zmm1, xmm2` | `62 F1 F5 48 F3 C2` |
| `vpsrlq zmm0, zmm1, xmm4` | `62 F1 F5 48 D3 C4` |
| `vpsraq zmm0, zmm1, xmm3` | `62 F1 F5 48 E2 C3` |
| `vpsraq ymm0, ymm1, xmm2` | `62 F1 F5 28 E2 C2` |
| `vpsraq xmm0, xmm1`（NASM 两操作数简写） | `62 F1 FD 08 E2 C1` |
| `vpsllq zmm0, zmm1, [rax+16]` | `62 F1 F5 48 F3 40 01` |
| `vpsraq xmm0{k1}{z}, xmm1, xmm2` | `62 F1 F5 89 E2 C2` |

判读：

- 六个 move 的寄存器形态与既有内存形态**同操作码、同前缀**，
  只是 `ModRM.mod=11`；
  数据层把源操作数由 `mvzx` 放开为 `vzx/mvzx` 即可，不需要新行，也不需要编码器改动。
- `vpalignr` 的 EVEX 编码为 `EVEX.NDS.66.0F3A.W0 0F /r ib`，
  元组为全向量（`[rax+64]` → `disp8=1`），因此写 `.TFV`；`vzx` 自动接受 `{k}{z}`。
- 可变计数移位的计数源是 **`xmm/m128`**，不是与数据同宽：`[rax+16]` → `disp8=1`，
  即 16 字节刻度；因此写 `.T16`，不能写 `.TFV` 或 `m512bcst`。
- `vpsraq` 没有 VEX 形态，三条 EVEX 行都挂既有 `avx512f`。
- `vpsraq xmm0, xmm1` 的两操作数简写由既有 NASM 方言「省略中位」
  规则（`lang_asm.c` 的 `ol->n + 1` 分支，ADR-0074 D3）自动覆盖，不新增代码。

## 3. 决策

**D1 六个 EVEX move 载入行放开寄存器源**（`mvzx` → `vzx/mvzx`）

```text
vmovdqa32   vzx,vzx/mvzx    EVEX.66.0F:6F/r.TFV      avx512f
vmovdqa64   vzx,vzx/mvzx    EVEX.W.66.0F:6F/r.TFV    avx512f
vmovdqu8    vzx,vzx/mvzx    EVEX.F2.0F:6F/r.TFV      avx512bw
vmovdqu16   vzx,vzx/mvzx    EVEX.W.F2.0F:6F/r.TFV    avx512bw
vmovdqu32   vzx,vzx/mvzx    EVEX.F3.0F:6F/r.TFV      avx512f
vmovdqu64   vzx,vzx/mvzx    EVEX.W.F3.0F:6F/r.TFV    avx512f
```

存储行（`mvzx,vzx`）保持内存目的不变；寄存器-寄存器由载入行承担，
与既有 `vmovaps`/`vmovups` 的行形态一致。

**D2 `vpalignr` 追加 EVEX 行**（挂在两条 VEX 行之后）

```text
vpalignr    vzx,vzx,vzx/mvzx,imm8  EVEX.NDS.66.0F3A:0F/r+ib.TFV  avx512f
```

**D3 可变计数移位追加三条 EVEX 行**（`xmm/m128` 计数源 + `.T16`）

```text
vpsllq      vzx,vzx,xmm/m128  EVEX.NDS.W.66.0F:F3/r.T16  avx512f
vpsrlq      vzx,vzx,xmm/m128  EVEX.NDS.W.66.0F:D3/r.T16  avx512f
vpsraq      vzx,vzx,xmm/m128  EVEX.NDS.W.66.0F:E2/r.T16  avx512f
```

行序放在既有 imm8 行之后：无装饰符的 xmm/ymm 三操作数仍先命中 VEX 行，
默认字节不变；带装饰符或 zmm 时落到 EVEX 行。

**D4 `vpsraq` 访存分类**：`xref_access.dat` 的
`vpsraq - r -` 改为 `- r r`（可变计数形式的第三操作数可访存）。

**D5 不新增**：编码种类、角色、类型词、能力键、诊断码与 C 代码均不变。

## 4. 被否决的方案

| 方案 | 否决理由 |
| --- | --- |
| 为六个 move 另加一行 `vzx,vzx` | 与放开 `mvzx` 等价，却多 6 行；既有 `vmovaps` 已用 `vzx/mvzx` 单行覆盖两种来源 |
| 把存储行也放开寄存器 | 存储方向的目的必须是内存；放开后 `vmovdqa32 xmm0, xmm1` 会命中存储行并改字节 |
| 把可变计数写成 `vzx/mvzx` 或 `.TFV` | 实测 `[rax+16]` → `disp8=1`，刻度是 16 字节；写全向量会编错位移 |
| 给可变计数加广播 | SDM 无广播形态，EVEX.b 在该编码上非法 |
| 本批顺带实现 APX（`push2`/`pop2`/`AADD` 等） | 需 REX2 前缀、EVEX map4、EGPR/NDD 等基础设施，属独立大型 L2/L3 工程 |
| 本批顺手做 `movsxb`/`movzxw`/`salx` 别名与 `do/dy/dz` | 属 NASM 语法糖，与 AVX-512 尾差不同类；混批会让判据不清 |
| 跟随 `bswap ax`、`lea eax, 1`、`jmpe` 等怪例 | NASM 自身接受的冗余/未文档化形态，无 SDM 依据 |

## 5. 验证与风险

- **红阶段**：上述三类形态在当前二进制分别报 `AS103`/`AS108`/`AS096`。
- **正例**：16 个实测字节各一条单测；覆盖三种宽度、`{k}{z}`、
  `disp8×16` 与 `disp8×64`、两操作数简写。
- **负例**：`vpsllq zmm0, zmm1, zmm2`（计数源非 xmm）、
  `vpalignr zmm0, zmm1, ymm2, 1`（宽度不一致）、
  `vmovdqa32 zmm0, xmm1`（宽度不一致）、CPU 能力缺失。
- **反汇编**：每个新形态至少一条 DecCase 与整段往返。
- **矩阵**：新增 `tc224-*`，全部 `same`；全量矩阵无新增不符。
- **审计**：重跑 `audit_insn_coverage.py`，候选 47→**44**、
  两侧成功 1231→**1234**；报告用 `--check` 复核。
- **生成物**：形式 3499→**3503**、助记符 1692、能力键 97、
  类型词 91 不变；`insns.dat` 4256→**4260** 行（含注释）。
- **风险**：放开 move 源只增加可接受输入，既有内存形态字节不变；
  新 EVEX 移位行的 `.T16` 是唯一易错点，用 `[rax+16]`/`[rax+64]` 边界钉住。

## 6. 复审触发条件

- SDM 为可变计数移位增加广播或改变元组时，另立批次。
- NASM 修正 `vpsraq` 或 `vpalignr` 的编码口径时，复核本批字节。
- 决定纳入 APX / 别名 / 数据声明语法糖时，各自另立 ADR。
