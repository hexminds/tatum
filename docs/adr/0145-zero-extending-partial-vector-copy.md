---
title: "P20 第二十四批：零扩展部分向量拷贝"
adr_id: ADR-0145
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0145 P20 第二十四批：零扩展部分向量拷贝

- **状态**：Accepted（2026-12-01T01:44:48+08:00，用户确认「按方案开工」：
  四行数据 + 一条 xref，全部挂现有 `avx10-2`；掩码 VMOVW 另批）
- **日期**：2026-12-01
- **影响范围**：`tools/insns.dat`、`tools/xref_access.dat`、
  `src/lang_insn_tables.h`（重新生成）、`tests/unit/test_lang_asm.c`、
  `tests/unit/test_lang_disasm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`、`docs/syntax-v0.1.md`、
  `docs/design-insn-tables.md`、`docs/plan/roadmap.md`、
  `docs/development-status.md`、`docs/development-log.md`、
  `docs/comparison/nasm-insn-coverage-audit-2026-11.md`、
  `docs/adr/README.md`、`.ai/sessions/`
- **相关**：INV-02 / INV-04（生成物与首匹配）、ADR-0002（行序即语义）、
  ADR-0054（取证层级）、ADR-0115 D5（候选不等于缺陷）、
  ADR-0133（EVEX M5/M6）、ADR-0136（AVX10 键分工）、ADR-0144（上一批）

## 1. 背景与问题

审计报告的 138 条候选里有两条属于同一族：`vmovd xmm0, xmm1`
（tatum `AS105`：第二操作数必须是 r32/m32）与 `vmovw xmm0, xmm1`
（tatum `AS121`：不支持该助记符）。NASM 3.02 手册 F.1.114
「AVX10.2 Zero-extending partial vector copy instructions」列出四个
形态：`VMOVD xmmreg,xmmrm32`、`VMOVD xmmrm32,xmmreg`、
`VMOVW xmmreg,xmmrm16`、`VMOVW xmmrm16,xmmreg`；其中向量目的形式
把源操作数的低 32/16 位写入目的向量寄存器并将高位清零。

现有 `insns.dat` 已有 `vmovd xmm,r32/m32` 与 `vmovd r32/m32,xmm`
的 VEX 与 EVEX(66) 行，但**没有**向量源到向量目的的形式；`vmovw`
则完全没有登记。`temp/nasmdoc.txt` 的 F.1.84（AVX-512）与
F.1.103（AVX512-FP16）还列了同字节的 66 形态，其中 VMOVW 向量
目的允许 `{k}/{z}`；本批只处理 F.1.114 的无装饰符四形态。

NASM 3.02 `-f bin`、`bits 64` 逐字节实测（本地 `temp/probe-zeroext.py`）：

| 源码 | NASM 字节 | 当前 tatum |
| --- | --- | --- |
| `vmovd xmm0, xmm1` | `62 f1 7e 08 7e c1` | `AS105` |
| `vmovw xmm0, xmm1` | `62 f5 7e 08 6e c1` | `AS121` |
| `vmovw xmm0, ax` | `62 f5 7d 08 6e c0` | `AS121` |
| `vmovw ax, xmm0` | `62 f5 7d 08 7e c0` | `AS121` |
| `vmovd xmm0, eax` | `c5 f9 6e c0`（VEX 短形） | 同字节 |
| `{evex} vmovd xmm0, eax` | `62 f1 7d 08 6e c0` | 已有 EVEX(66) 行覆盖 |
| `vmovd xmm16, xmm31` | `62 81 7e 08 7e c7` | `AS105` |
| `vmovw xmm16, xmm31` | `62 85 7e 08 6e c7` | `AS121` |

前缀解读：`62 f1` 是 EVEX map 0F，`62 f5` 是 EVEX MAP5（ADR-0133）；
P2 的 `7e`/`7d` 分别是 F3/66，W=0、vvvv 保留、P3=`08` 表示无
掩码/广播。即向量源形式与 r/m 源形式**靠 pp 区分**，opcode 分别是
`0F:7E` 与 `M5:6E`（装载）/ `M5:7E`（存储），不是新增映射。

NASM 同时拒绝 `vmovd xmm0{k1},eax`、`vmovd dword [rax]{k1},xmm0`、
`vmovw xmm0{k1},xmm1` 与 `vmovw word [rax]{k1},xmm0`（`mask not
permitted on this operand`），但接受 `vmovw xmm0{k1},ax`
（`62 f5 7d 09 6e c0`）。本批不覆盖最后这一条，见 §3、§4。

## 2. 决策

### D1 复用现有 `avx10-2` 键，不新增能力键或型号预设

四个新形式统一挂 `tools/cpus.dat` 已有的 `avx10-2`（父 `avx10-1`，
`[isa]` 位序不变）；不改型号预设，不新增诊断码。`tools/cpus.dat`
与 `src/lang_cpu_tables.h` 本批**零改动**。

依据是 F.1.114 的特性标记 AVX10_2；VMOVW 在 F.1.103 也以
AVX512FP16 名义出现且字节相同，但同一操作数签名只允许一条 EVEX
行（生成器会拒绝同签名重复），故选一个门控，不写两条同签名键
不同的行。`cpu avx10-2` 可用全部四行；只写 `cpu avx512fp16`
（或型号预设 `sapphirerapids`）时这四行仍会被门控挡下，记为
§4 的已知代价。

### D2 新增四个数据行

`tools/insns.dat` 在既有 `vmovd` 的 EVEX(66) 行之后追加一行
`vmovd`，随后紧跟新助记符 `vmovw` 的三行（保持助记符连续）：

```
vmovd       xmm,xmm         EVEX.NM.F3.0F:7E/r.T4      avx10-2
vmovw       xmm,xmm         EVEX.NM.F3.M5:6E/r.T2      avx10-2
vmovw       xmm,r16/m16     EVEX.NM.66.M5:6E/r.T2      avx10-2
vmovw       r16/m16,xmm     EVEX.NM.66.M5:7E/s.T2      avx10-2
```

- `xmm` 固定 128 位目的决定 LL=0，不需要 `L0`/`LIG`；`T4`/`T2`
  分别对应 32/16 位标量元素；`NM` 表示不收 `{k}/{z}/{1toN}`。
- `vmovd` 的 r/m32 源继续由既有 `EVEX.NM.66.0F:6E/r.T4` 行承担
  （`{evex} vmovd xmm0,eax` = `62 f1 7d 08 6e c0`），新行只覆盖
  向量源；不引入能同时表达 xmm 与 r/m32 的新类型词。
- 既有 `vmovd` 字节、VEX/EVEX 行序与所有助记符保持原样；新行落在
  同助记符块内，`forms of '<mn>' must be consecutive` 与同签名
  歧义校验都要过。反汇编因唯一数据源自动获得四条解码。

### D3 访存分类只补 `vmovw`

`tools/xref_access.dat` 已有 `vmovd   w r`，新行沿用不改；新增
`vmovw   w r`（目的整值覆盖写、源只读）一行。若生成器因缺分类
拒绝，先核对拼写，不要登记重复的 `vmovd`。

### D4 验证判据

- **红→绿**：先加失败用例并记录红灯，再补数据行；绿阶段单测、
  矩阵、反汇编全过。
- `nasm_syntax_matrix`：新增 `tc202-*` 用例覆盖四条形式的
  寄存器/内存写法（含 `xmm16/xmm31` 高寄存器各一例），期望全部
  `same`；另加两条守卫用例确认 `vmovd xmm0,eax` 仍为 VEX
  `c5 f9 6e c0`、`{evex}` 仍为 `62 f1 7d 08 6e c0`。
- `test_lang_asm`：逐条断言 §1 的 NASM 字节；负例覆盖
  `cpu avx10-2` 之外的能力不足、`vmovd`/`vmovw` 的 zmm/掩码写法
  被拒、既有默认字节零变化。
- `test_lang_disasm`：四条新编码各一个 DecCase + 整段往返。
- 审计重生成并 `--check`：预期候选 138 → **136**（`vmovd
  xmm0,xmm1` 与 `vmovw xmm0,xmm1` 被覆盖），两侧成功与未定
  若因模板覆盖范围变化，按脚本权威数字回填，不手填。
- `check_insn_tables.py`、`check_doc_cpu_names.py`、文档门禁、
  Debug/Release 构建与全量 CTest（0 warning）；形式 3134 →
  **3138**、助记符 1512 → **1513**、能力键仍 **81**、
  `xref_access.dat` 多一行。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| VMOVW 挂 `avx512fp16`，VMOVD 挂 `avx10-2` | 同一操作数签名的 EVEX 行只能有一条；两种门控写成两行会被生成器的同签名歧义校验直接拒绝，写一行则 `cpu avx10-2` 编不出 F.1.114 的 VMOVW |
| 接受 VMOVW 向量目的掩码（`vmovw xmm{k}{z},ax`） | 属 F.1.103 的 AVX512FP16 形态，需第二条同签名行或改键语义；审计候选未覆盖，另开 ADR/TC 更清楚 |
| 把 `avx10-2` 的父级补上 `avx512fp16` | 父级是整族能力闭包，会让**所有** AVX10.2 指令都要求 FP16，改变 42 个既有助记符的门控语义 |
| 新开 `zero-extend-copy` 能力键 | 这四个形态没有独立 CPUID 位，新键只能人为复制现有键，制造第二套门控名 |
| 新增 `xmm/r32/m32` 类型词，把 F3 行写成 `xmm,xmm/r32/m32` | NASM 的 EVEX r/m32 源用 66（`62 f1 7d 08 6e`），不是 F3；合并会编错 pp，既有 66 行也已经覆盖 |
| 改编码器普遍按 pp 选择 66/F3 | 影响全表所有 VMOVD/VMOVQ 形态，超出纯数据批次范围 |

## 4. 后果

**正面**

- 审计两条候选清零；NASM 手册 F.1.114 的四个形态全部可编可解，
  高寄存器与内存源与 NASM 3.02 逐字节一致。
- 不动能力键、型号预设、编码器/反汇编器源码与诊断码；既有字节
  与生成表结构零变化。

**负面**

- `cpu avx512fp16` / 型号 `sapphirerapids` 不能编这四行（门控只认
  `avx10-2`）；掩码 VMOVW（`vmovw xmm0{k1},ax`）也仍不可编。两者
  都是已知未覆盖形态，另开 ADR/TC 处理。
- `avx10-2` 键的语义被扩展为也承载 VMOVD/VMOVW 零扩展拷贝；
  未来若拆出独立 CPUID 键，需要迁移四条数据行。
- `NM` 是隐性契约：若后续有人去掉它以支持掩码，会让 F3 向量源
  和存储形式也错误放行掩码，必须成对复核 NASM 行为。

## 5. 复审触发条件

- NASM 新版本改变 F.1.114 的 pp/opcode 或默认编码选择；
- 需要覆盖 `vmovw xmm{k}{z},r/m16` 或任何 F.1.103 掩码形态；
- `avx10-2` 的父级/型号预设发生变化，使 `cpu avx10-2` 与
  `cpu avx512fp16` 的闭包不再等价地覆盖本批形态；
- 审计模板扩展后出现新的零扩展拷贝候选；
- SDM 对 VMOVW 的 MAP5/pp 字段与 NASM 3.02 实测不一致。

## 6. 依据

- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`：候选
  `vmovd xmm0,xmm1` / `vmovw xmm0,xmm1`（快照 138 条）。
- `temp/nasmdoc.txt` F.1.84、F.1.103、F.1.114（NASM 3.02
  手册附录）；`temp/probe-zeroext.py` / `temp/probe-zeroext.txt`
  的 `-f bin` 逐字节实测（NASM 3.02 compiled Jun 28 2026）。
- `tools/insns.dat` 头部规则、`tools/gen_insn_tables.py`
  （同签名/同助记符行序校验）、`tools/cpus.dat` 头部父级语义。
- `docs/01-charter.md` §5 INV-02 / INV-04 / INV-06；
  `docs/process/tdd-policy.md`（红→绿证据）。
