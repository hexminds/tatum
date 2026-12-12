---
title: vcmp 谓词别名全族（解析式别名入口）
adr_id: ADR-0118
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0118 vcmp 谓词别名全族（解析式别名入口）

- **状态**：Accepted（2026-11-30T02:13:29+08:00，用户在选项卡片上选定「批准 ADR-0118 / TC-166」，即批准 D1–D5 与 TC-166 实施）
- **日期**：2026-11-30
- **影响范围**：`src/lang_asm.c`（别名解析与分派点、`lang_is_mnemonic()`）、`tests/compare_nasm/nasm_syntax_matrix.py`、`tests/unit/test_lang_asm.c`、`docs/syntax-v0.1.md` §9.6
- **相关**：ADR-0116（TC-164 的 20 条静态别名表，本 ADR 取代其表结构）、ADR-0115（审计候选来源）、ADR-0054（取证层级）、ADR-0074 §4.2（登记偏离的写法）

## 1. 背景与问题

TC-163 审计的候选里有 144 个 `vcmp*` 别名（`vcmpeqps`、`vcmplt_osps`、`vcmpnge_uqpd` …）与 12 个传统 SSE 别名（`cmpneq*`/`cmpnlt*`/`cmpnle*`）。TC-164（ADR-0116）只补了 20 个传统 SSE 别名，用的是 20 条静态表；再按同样写法补 192 个名字会让表膨胀到 212 行，且每个新谓词都要加 4 行。

只读探针（`temp/`，332 组「别名 vs 基础指令 + imm8」）给出三条事实：

1. **imm8 就是 SDM 的谓词编号**：`EQ_OQ=0 … TRUE_US=31`，四种类型（`ps`/`pd`/`ss`/`sd`）一致，短名（`eq`/`lt`/`le`/`unord`/`neq`/ `nlt`/`nle`/`ord`/`false`/`true`/`ge`/`gt`/`nge`/`ngt`）等价于对应的规范名（`eq`≡`EQ_OQ`、`lt`≡`LT_OS` …）。302 组逐字节相同。
2. **传统 SSE 别名只认 8 个短名**（imm 0–7）：`cmpgeps`/`cmptrueps`/ `cmpfalseps` 等 24 组被 NASM 3.02 拒绝（`invalid combination of
   opcode and operands`），说明传统 `cmpps` 的立即数只有 0–7 有效。
3. **`vcmpeq_oq*` 的 VEX 形式 NASM 3.02 本身拒绝**（6 组），但它接受 `vcmpeq_oqps k1, xmm0, xmm1` 这类 **k 目标（EVEX）** 写法；其余 45 个 token 的 VEX 形式全部接受并与基础指令逐字节相同。
4. **k 目标形式随基础指令自动可用**：注入 imm8 后由 `vcmpps k, vzx, vzx,
   imm8` 的 EVEX 形式编码，`vcmpeqps k1, xmm0, xmm1`=`62 F1 7C 08 C2 C9 00`
   与 NASM 一致（`vcmpnle_uqpd k2, ymm0, ymm1`、`vcmptrue_usss k3, xmm0,
   xmm1` 同样一致），不需要额外的操作数类别判断。

## 2. 决策

- **D1 范围**：传统 SSE 补 12 个（`neq`/`nlt`/`nle` × 4 类型），使 8 个短谓词在四种类型上全部可用（合计 32 个名字）；VEX 补 45 个 token × 4 类型，xmm/ymm 与 k 目标两种操作数形状都接受（后者由基础指令的 EVEX 形式自动编码，见 §1 事实 4）。
- **D2 用解析代替静态表**：把 TC-164 的 `CMP_PREDS` 静态表换成「前缀匹配 + 谓词表」：
  - 识别 `cmp` 或 `vcmp` 前缀，取尾部 `ps`/`pd`/`ss`/`sd` 作类型，中间部分作谓词 token（大小写不敏感）；
  - 谓词表 46 项（32 规范名 + 14 短名），值即 imm8；
  - 传统族只接受 8 个短名，VEX 族接受 46 项中的 45 项；
  - VEX 族在 NASM 方言下还接受省略中位的两操作数写法（`vcmpeqps xmm0,
    xmm1`），与基础 `vcmpps` 的既有口径一致；tatum 方言要求三操作数；
  - 解析成功后向操作数表注入 imm8，走基础 `cmpps/pd/ss/sd` 与 `vcmpps/pd/ss/sd` 的既有编码路径。`insns.dat`、生成器、反汇编零改动。
- **D3 接受面与 NASM 对齐**：`eq_oq` 的 VEX 形式（xmm/ymm 目标）NASM 3.02 拒绝，tatum 同样拒绝并落既有 `AS121`；它的 k 目标形式（`vcmpeq_oqps k1, xmm0, xmm1`）NASM 接受，曾登记为**已知接受缺口**，已由 ADR-0191 / TC-254 收口（只接受掩码目的，编码复用基础指令的 EVEX 形式）。其余 45 个 token 的两种形状均与 NASM 一致。
- **D4 判据沿用现行三套**：新增名字按「NASM 接受」的子集加入 `nasm_syntax_matrix.py` 的 `CASES`（探针 302 组已证可行）；单测加负例（传统族写 `_os` 后缀、未知 token、VEX 的 `EQ_OQ`、k 目标、拼错类型）。
- **D5 显示与诊断**：`lang_is_mnemonic()` 用同一解析判定，保证高亮与汇编接受口径一致；诊断仍用别名原文；反汇编只输出基础助记符 + imm8；CPU 门控完全沿用基础指令（`sse`/`sse2`/`avx`）。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 继续用静态表逐条列 212 个名字 | 每个谓词 × 类型一行，重复度高、易漏；新增谓词要改 4 行；表本身没有额外语义 |
| 只补审计候选的 144 个 vcmp 名字 | 其余规范名（如 `vcmpeq_uqps` 的 ss/sd 形式）没有别名入口，接受面参差；解析式一套覆盖全族 |
| 连 k 目标（EVEX）别名一起补 | 目标寄存器类别不同（k1 vs xmm/ymm），要判断操作数类别与掩码装饰符；判据与 VEX 形式不是一件事，混批会同时改两处（后来按 ADR-0191 / TC-254 单独一批实现） |
| 在 `insns.dat` 加「隐含立即数」规格 | 与 ADR-0116 同一否决理由：为别名扩编码规格会波及全部形式，且反汇编会多出二义 |

## 4. 后果

**正面**：一套解析覆盖 192 个新名字，判据是逐字节对拍（302 组已实测）；不动指令表与反汇编；传统 SSE 与传统 VEX 的语义差异（8 vs 45 谓词）由代码表达，不再靠表行数体现。

**负面**：`lang_is_mnemonic()` 从「查表」变成「解析」，显示路径的最坏情况多做一次字符串拆分，须保证不区分大小写且不分配内存；谓词表与 SDM 编号的对应关系成为第二处「必须与基础指令同步」的知识点（复审触发：基础 `cmpps`/`vcmpps` 的立即数语义或 CPU 门控改动时重验）。`eq_oq` 的 k 目标形式（4 个名字）已由 ADR-0191 / TC-254 补齐，其余接受面差异仍须与 NASM 的表结构差异一起复审。

**验收**：新增名字的矩阵用例逐字节一致、负例全部拒绝；现行三判据与 Debug/Release CTest 全绿、构建零 warning；`--check` 类门禁不变。
