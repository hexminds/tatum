---
title: VEX 遗留移动与 MXCSR 状态族（vmovhlps 等 10 个助记符）
adr_id: ADR-0123
version: 1.0
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# ADR-0123 VEX 遗留移动与 MXCSR 状态族

- **状态**：Accepted（2026-11-30T10:44:50+08:00，用户在选项卡片上选定
  「VEX 遗留移动/MXCSR 族（推荐）」）
- **日期**：2026-11-30
- **影响范围**：`tools/insns.dat`（14 行数据）、`tools/xref_access.dat`
  （5 条访存分类）、`src/lang_insn_tables.h`（生成物）、
  `tests/compare_nasm/nasm_syntax_matrix.py`、
  `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
  `docs/syntax-v0.1.md`、`docs/comparison/nasm-insn-coverage-audit-2026-11.md`
- **相关**：ADR-0115（覆盖审计）、ADR-0117（纯数据行补码）、
  ADR-0074 D3（NASM 省略中位的两操作数写法）

## 1. 背景与问题

TC-163 审计报告把 10 个助记符列为候选。只读探针（`temp/probe171`）
确认**缺的只是名字与数据行**：编码全在既有 VEX 规格内，VEX 机制
（`NDS`/`vvvv`、`/s`、`L=0`、`NP`/`66` 前缀、`0F38` 映射）无需扩展。

| 源码（`bits 64`） | NASM 3.02 字节 |
| --- | --- |
| `vmovhlps xmm0, xmm1, xmm2` | `C5 F0 12 C2` |
| `vmovlhps xmm0, xmm1, xmm2` | `C5 F0 16 C2` |
| `vmovhpd xmm0, xmm1, [rax]` | `C5 F1 16 00` |
| `vmovhpd [rax], xmm0` | `C5 F9 17 00` |
| `vmovhps xmm0, xmm1, [rax]` | `C5 F0 16 00` |
| `vmovhps [rax], xmm0` | `C5 F8 17 00` |
| `vmovlpd xmm0, xmm1, [rax]` | `C5 F1 12 00` |
| `vmovlpd [rax], xmm0` | `C5 F9 13 00` |
| `vmovlps xmm0, xmm1, [rax]` | `C5 F0 12 00` |
| `vmovlps [rax], xmm0` | `C5 F8 13 00` |
| `vmovntdqa xmm0, [rax]` | `C4 E2 79 2A 00` |
| `vmaskmovdqu xmm0, xmm1` | `C5 F9 F7 C1` |
| `vldmxcsr [rax]` | `C5 F8 AE 10` |
| `vstmxcsr [rax]` | `C5 F8 AE 18` |

带 `0x67` 地址尺寸前缀时，NASM 把 `67` 放在 VEX 前缀之前
（`67 C5 F1 16 00` 等），与 tatum 现有的「语句级前缀先发」一致。

两处与本批口径直接相关：

- **省略中位**：审计模板写的是两操作数缩写（`vmovhlps xmm0, xmm1`、
  `vmovhpd xmm0, [eax]`）。NASM 把它展开为「目的兼作中位源」
  （`vmovhlps xmm0, xmm0, xmm1` = `C5 F8 12 C1`）。tatum 的
  `--syntax nasm` 已有同一条规则（ADR-0074 D3，`lang_asm.c` 的
  「可省略操作数」分支），只要数据表登记三操作数形式即可自动成立。
- **门控**：这 10 条都是 VEX 形式，按既有 AVX 行的口径登记 `avx`；
  `vmovntdqa` 的 SSE 版本虽是 SSE4.1，VEX 版本属 AVX。

判定为**遗漏而非有意偏离**：SDM 把这些定义为
`VMOVHLPS`/`VMOVLHPS`/`VMOVHPD`/`VMOVHPS`/`VMOVLPD`/`VMOVLPS`/
`VMOVNTDQA`/`VMASKMOVDQU`/`VLDMXCSR`/`VSTMXCSR` 的规则 VEX.128
形式，传统对应物（`movhlps`/`movlhps`/`movhpd`/`movhps`/`movlpd`/
`movlps`/`movntdqa`/`maskmovdqu`/`ldmxcsr`/`stmxcsr`）均已在表内，
缺的是同一族的 VEX 行。

## 2. 决策

- **D1 补 14 行数据**（`tools/insns.dat` 的 AVX 数据移动段）：

  ```
  vmovhlps    xmm,xmm,xmm   VEX.NDS.NP.0F:12/r      avx
  vmovlhps    xmm,xmm,xmm   VEX.NDS.NP.0F:16/r      avx
  vmovhpd     xmm,xmm,m64   VEX.NDS.66.0F:16/r      avx
  vmovhpd     m64,xmm       VEX.66.0F:17/s          avx
  vmovhps     xmm,xmm,m64   VEX.NDS.NP.0F:16/r      avx
  vmovhps     m64,xmm       VEX.NP.0F:17/s          avx
  vmovlpd     xmm,xmm,m64   VEX.NDS.66.0F:12/r      avx
  vmovlpd     m64,xmm       VEX.66.0F:13/s          avx
  vmovlps     xmm,xmm,m64   VEX.NDS.NP.0F:12/r      avx
  vmovlps     m64,xmm       VEX.NP.0F:13/s          avx
  vmovntdqa   xmm,m128      VEX.66.0F38:2A/r        avx
  vmaskmovdqu xmm,xmm       VEX.66.0F:F7/r          avx
  vldmxcsr    m             VEX.NP.0F:AE/2           avx
  vstmxcsr    m             VEX.NP.0F:AE/3           avx
  ```

  三个操作数的 `vmovhlps`/`vmovlhps` 用 `NDS`：第二位是 SSD 的
  中位源（进 `vvvv`），第三位是 ModRM 的 `rm`；两操作数缩写由
  既有的 `--syntax nasm` 展开规则补位，不在数据表里另立形式。
  `m64`/`m128`/`m` 都是既有类型词，宽度前缀可省略的语义与 `vmovsd`、
  `ldmxcsr` 一致。
- **D2 不新增类型词、不改生成器、不改编码器**：本批只加数据行与
  访存分类，`K_VPATH`、`NDS` 角色、`/s` 存储形式、`L_AUTO` 全部够用。
- **D3 访存分类**（`tools/xref_access.dat`）：
  `vmovhpd:3 - - r`、`vmovhpd:2 w -`、`vmovhps:3 - - r`、
  `vmovhps:2 w -`、`vmovlpd:3 - - r`、`vmovlpd:2 w -`、
  `vmovlps:3 - - r`、`vmovlps:2 w -`、`vmovntdqa - r`、
  `vldmxcsr r`、`vstmxcsr w`。`vmovhlps`/`vmovlhps`/`vmaskmovdqu`
  的操作数全是寄存器，不登记。
- **D4 判据**：矩阵加 18 条（14 条全形式 + 4 条省略中位缩写），
  单测逐字节断言三操作数、存储形式与 `0x67` 变体；反汇编往返
  覆盖 14 条；审计报告候选 323 → **313**。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 只登记审计模板的两操作数缩写 | 三操作数才是 SDM 的规范形式，反汇编输出也是三操作数；只登记缩写会让反汇编产物无法回编 |
| 为 `vldmxcsr`/`vstmxcsr` 新增 `m32` 类型词 | 既有 `ldmxcsr m`/`stmxcsr m` 就按不限宽度登记，新增类型词只会让同族两种口径 |
| 把 `vmovntdqa` 门控设为 `sse41` | VEX 形式属 AVX；`sse41` 会拒绝只有 AVX 的 CPU 配置 |
| 顺带补 `vmovd xmm0, xmm1` 之类 NASM 自收的畸形写法 | SDM 没有该形式，属 NASM 宽松匹配，不是本项目的覆盖缺口（审计口径见 ADR-0115 D5） |
| 同时补 AVX-512 的 EVEX 版 `vmovhpd`/`vmovlpd` 等 | 那属于 AVX-512 新扩展族，需另开 ADR 与门控核对，本批只收 VEX 遗留族 |

## 4. 后果

**正面**：补上 VEX 时代最常用的半/低 64 位移动与 MXCSR 状态指令，
审计候选一次性减 10；反汇编随唯一源自动获得解码，不需要另写分支。

**负面**：指令表助记符 1219 → **1229**、形式 2482 → **2496**；
矩阵 270 → **288**；`test_lang_asm` 与 `test_lang_disasm` 检查项同步增长。

**复审触发**：若将来补 AVX-512 的 EVEX 版同族，需重新核对
`m64` 的元组压缩（`.T8`/`.T4`）与掩码装饰符口径。

**验收**：18 条矩阵用例逐字节一致；单测正负例通过；反汇编往返一致；
审计报告候选 323 → 313 且 `--check` 逐字节复现；Debug/Release
CTest 全绿、构建零 warning。
