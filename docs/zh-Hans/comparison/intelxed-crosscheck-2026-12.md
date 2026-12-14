---
title: Intel XED 作为交叉验证来源（2026-12）
doc_id: COMPARE-INTELXED
version: 0.4
status: Archived
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# Intel XED 作为交叉验证来源

> **本文件是对比与取证参考，不是行为事实的权威来源。
> ** 与 [`../design-insn-tables.md`](../design-insn-tables.md)、
> [`../syntax-v0.1.md`](../syntax-v0.1.md) 冲突时以那几份为准；
> 落地决策另立 ADR（ADR-0008）。
>
> **判据不变**：三判据（NASM 语法矩阵、宏矩阵、语料）仍是与 NASM 3.02 逐字节相同。
> XED **不进判据**，只作第三种旁证——当 NASM 的行为可疑、
> 或需要判断「这是 NASM 的怪癖还是 x86 的结构约束」时，用它裁决语义。

## 0. 结论

XED 对本项目的价值集中在三处，**都不涉及抄数据或改架构**：

1. **字段重解释的规则化表述**：APX 把 EVEX 的 b/aaa 位重新定义成 ND/NF，
   XED 用命名规则（`EVAPX()`、`APX_EVEX_BYTE3_ENC()`）+ 显式
   `error` 分支写清「旧语义 → 新语义 → 清理动作 → 拒绝条件」，可直接当核对清单。
2. **编码决策的边角规则**：ModRM/SIB 的补位移、必 SIB、
   r16–r31 的 REXB/REXB4 落点，XED 写成「匹配条件 → 动作」表，适合反查用例覆盖。
3. **失败时的全属性对照**：XED 测试在往返不一致时打印 EASZ/EOSZ/MAP/
   DISP_WIDTH/POS_* 等内部字段，可直接借来改造本项目的审计诊断。

不可借：数据分片、uISA 中间层、
ICLASS/IFORM/DISASM 三层命名（理由见 §4.3）。

## 1. 来源、版本与只读约定

| 项 | 值 |
| --- | --- |
| 本地检出 | `~/github/intelxed/xed`（只读参考，不构建、不改动） |
| 版本 | `VERSION` = `v2026.11.29` |
| HEAD | `65b44abb914477fa25fbe78f0dcc6abd4d6586f1`（2026-11-29） |
| 许可 | Apache-2.0（本项目为专有许可，见 §4.3 红线） |
| 上游 | <https://github.com/intelxed/xed> |

文中行号即该检出中的行号。上游会漂移，
§5 给了按内容 grep 的检索式，复查时以检索式为准。

## 2. 能提供什么、不能提供什么

| 维度 | XED | 本项目 | 可否借用 |
| --- | --- | --- | --- |
| 定位 | 编解码库（Pin / 性能工具），不做汇编语法解析 | 汇编器 + 反汇编 + obj/dbg，NASM 方言 | 只借结构 |
| 指令数据 | 按 ISA 分 100+ 目录，根表 `datafiles/xed-isa.txt` 448KB | 单表 `tools/insns.dat` 4307 行 | **不借** |
| 编码选择 | 自定策略，不追求与任何汇编器同字节 | 必须与 NASM 3.02 同字节 | **不借** |
| 操作数动作 | 七值 `R/W/RW/RCW/CW/CRW/CR` | 五值 `r/w/x/a/-`（清单标注用） | 暂不借（§4.2） |
| 标志语义 | `FLAGS: MUST [...]` + flag-action 枚举 | 不建模 | 不借 |
| APX/EVEX 字段重解释 | 命名规则 + 显式 error | C 分支 + 数据标志 | **借核对清单** |
| ModRM/SIB 边角 | `xed-modrm-encode.txt` 规则表 | `emit_modrm()` C 分支 | **借补测清单** |

## 3. APX 字段重解释核对（2026-12-02）

### 3.1 核对表

| # | XED 的表述（文件:行） | 本项目的对应实现 | 结论 |
| --- | --- | --- | --- |
| 1 | `EVEX.B -> APX.ND`；byte3 = `0b0 ll_d 0b1 f 0b00`（`apx-evex-enc.txt:59-64`） | `InsnForm.evexb` 注释「EVEX.b 固定为 1」（`lang_insn_tables.h:69-72`）；四条 map4 行标 `B1`（`insns.dat:4302-4305`） | 行为一致，**语义命名有偏差**（见 3.3） |
| 2 | `EVEX.aaa[2] -> APX.NF`；`MASK=0` 或 `MASK=4`，default error（`apx-evex-dec.txt:36-44`） | 四条 map4 行**未标 `NM`**；`nomask` 校验只在标了 NM 的形式生效（`lang_disasm.c:1812`、`lang_asm.c:7742-7744`） | **不一致，真缺陷**（见 3.2） |
| 3 | `EVEXR4_ONE()`：非 APX 模式 R4=1 → error（`apx-evex-dec.txt:24-32`） | `parse_evex()` 对非 map4 的 `P0.bit3=1` 整条退回 db（`lang_disasm.c:1466-1471`） | 一致（本项目更严） |
| 4 | `EVEX_REXB4_MAP_ENC()`：MAP=4 时 P0 = `B4<<3 \| 0b100`（`apx-evex-enc.txt:72-77`） | map==4 时 P0 掩码放宽到 `0xF8`，rm 的 bit4 走 `0x08`（ADR-0172 D2） | 一致 |
| 5 | APX 用 map4 与 map7（`apx-evex-maps.txt:20-21`）；`CCMPB`/`CTESTNZ` 的模式串是 `MAP4`（`apx-f-isa.xed.txt`） | map4 已实现；map7 仍退回 db（`lang_disasm.c`） | 一致。**更正**：CCMP/CTEST 属 **map4**，不是 map7（ADR-0196）；map7 是 MSR 立即数族的留白 |
| 6 | `EVAPX_SCC_DFV()`：SCC 占 `EVEX.V4 + aaa`，byte3 = `0b000 d ssss`（`apx-evex-dec.txt:67-70`、`apx-evex-enc.txt:66-69`） | `InsnForm.scc` + `emit_evex_modrm()` 的 SCC 分支；反汇编 `parse_evex()` 记录 `dfv/scc`（ADR-0196） | 一致 |
| 7 | `ND` 是逐形式位：`ADC` 的 2 操作数形式 `ND=0`、NDD 形式 `ND=1`（`apx-f-isa.xed.txt:39,103`） | `evexb` 只在 NDD 形式上标 1 | 行为一致，命名待正（见 3.3） |

### 3.2 发现 A：map4 未禁掩码装饰符（真缺陷）

APX 的 `aaa` 低两位必须为 0，bit2 才是 NF；
因此 `{k1}`–`{k7}` 在 APX 指令上不成立。
XED 在 `EVAPX()` 里把这条写成硬拒绝（`MASK=0` / `MASK=4`，其余 `error`）。

本项目四条 map4 行没有 `NM`，于是：

```text
# 汇编接受
push2 rax{k5}, rbx        → 62 f4 7c 1d ff f3
# 反汇编也接受
62 f4 7c 1d ff f3         → push2 rax{k5}, rbx
```

NASM 3.02 对同一写法报 `error: mask not permitted on this operand`，
即本项目两侧都比判据宽松。同理 `aaa=4`（即 NF=1）被读成 `{k4}`：

```text
62 f4 7c 1c ff f3         → push2 rax{k4}, rbx
```

**成因**：`nomask` 的语义是「该形式不接受掩码与广播」，
注释见 `lang_asm.c:7742-7744`；四条 APX 行漏标。**修法**（不改代码，纯数据）：

```text
push2    r64,r64  EVEX.LIG.NDD.B1.NM.NP.M4:FF/6    apx
push2p   r64,r64  EVEX.LIG.NDD.B1.NM.W.NP.M4:FF/6  apx
pop2     r64,r64  EVEX.LIG.NDD.B1.NM.NP.M4:8F/0    apx
pop2p    r64,r64  EVEX.LIG.NDD.B1.NM.W.NP.M4:8F/0  apx
```

`NM` 同时会禁 `{z}` 与 `{1toN}`，这与 APX 的 byte3 规定（bit7 恒 0、
无广播）一致。副作用：`aaa=4` 的 NF=1 编码今后按不可解码退回 db——本项目尚未建模 NF，
拒绝比静默当成掩码正确；将来做 NF 时应改成「`aaa[2]` 允许、
低两位必须 0」的专门校验，不能再靠 `NM`。

### 3.3 发现 B：`evexb` 实为 ND，不是「b 恒 1」

XED 的 byte3 规则把 EVEX.b 解释成 **ND**（New-Data-Destination 指示位），
`apx-fields.txt:26-27` 的注释是「EVEX.ND bit (3 operands NDD)」，
且 ND 逐形式取值：`ADC` 的传统 2 操作数形式 `ND=0`（`apx-f-isa.xed.txt:39`），
NDD 形式 `ND=1`（同文件 `:103`）。

本项目的四条形式都是 NDD，所以 ND 恰为 1，行为正确；
但字段名 `evexb` 与注释「EVEX.b 固定为 1」把「NDD 的后果」写成了「协议规定」。
风险在下一批：若补 NDS 形式（ND=0），`emit_evex_prefix()`
会强制 b=1（`lang_asm.c:7925` 的 `br` 计算），
反汇编的 `f->evexb && !c->evex_b`（`lang_disasm.c:1730`）也会误拒。

本轮**不改代码**，只登记：新增 APX 形式时先判它是 NDD 还是 NDS，
`B1` 只用于 NDD；NDS 形式需要新的 `ND` 标志，不能复用 `B1`。

### 3.4 已核对一致、不需要动手的项

- 非 APX 模式下 `P0.bit3` 置位：本项目整条退回 db，
  XED 报 error，两者都不把非法字节解成指令。
- APX 的 `EVEX.R4`（P0 bit4，reg 的 bit4）
  与 `EVEX.B4`（P0 bit3，rm 的 bit4）两个落点，
  与 `parse_evex()` 的 `r5`/`x5` 分工一致（`lang_disasm.c:1483-1485`）。
- `EVEX.W` 作 opcode 扩展（XED 的 `SKIP_OSZ`）
  在本项目由数据列 `.w=0/1` 表达，机制不同、字节一致。

## 4. 以后怎么用

### 4.1 引用格式

```text
xed@65b44ab datafiles/apx-f/apx-evex-dec.txt:36-44
```

即 `xed@<短 sha> <相对路径>:<行号>`。行号用于快速定位，
判断依据要写规则本身（「`MASK=0` 否则 error」），不要只写行号——上游一改行号就失效。

### 4.2 三类可用任务

1. **语义裁决**：NASM 的行为可疑时（例：`jmpe` 无 CPU 支持、
   `bswap ax` 被改写），查 XED 是否收录、
   标了什么 `ATTRIBUTES`（`UNDOCUMENTED` /`NOP` / `LOCKABLE`）。
   XED 收了 ≠ 本项目要收，但它能区分「结构上合法的编码」与「NASM 的私有改写」。
2. **边角补测**：`datafiles/xed-modrm-encode.txt` 的规则逐条对本项目现有用例，
   重点看 `RBP/R13/R21/R29` 无位移补 disp8=0、
   `RSP/R12/R20/R28` 必 SIB、baseless 必 SIB、r16–r31 作 base。
3. **诊断改造**：借 XED 测试打印内部属性的做法，
   给全量审计的差异条目补 `--dump-attrs`，减少 599 条「未定」的人工比对。

### 4.3 三条红线

1. **不搬数据行**。XED 是 Apache-2.0、
   本项目是专有许可；搬表会引入署名与 NOTICE 义务，
   且 XED 的编码选择不保证与 NASM 同字节，与三判据直接冲突。
2. **不学数据分片**。XED 每个 ISA 目录自带
   fields/regs/state-bits/ evex-dec/evex-enc/cpuid；
   本项目的不变量是「同一助记符的形式必须相邻」，跨文件无法保证，生成器校验会失效。
3. **不学中间层与三层命名**。`uisa-spine`/`uisa-splitter` 是为多套编码共享语义而设，
   本项目的「数据行 + kind」已覆盖；ICLASS/IFORM/DISASM
   是为反汇编库处理 `lock` 一类「另一个 iclass」而设，
   本项目的 `lock` 是前缀 token（`insns.dat` 零 lock 行），加这层会破坏匹配契约。

## 5. 复查检索式

上游行号漂移后，用内容定位：

```bash
cd ~/github/intelxed/xed
grep -n "APX_EVEX_BYTE3_ENC\|EVAPX()\|EVEXR4_ONE" datafiles/apx-f/apx-evex-*.txt
grep -n "^ND \|^NF \|^EVVSPACE" datafiles/apx-f/apx-fields.txt
grep -n "ND=0\|ND=1" datafiles/apx-f/apx-f-isa.xed.txt | head
```

本项目侧的对应位置：

```bash
grep -n "evexb" src/lang_insn_tables.h src/lang_asm.c src/lang_disasm.c
grep -n "^push2\|^pop2\|^pushp\|^popp" tools/insns.dat
```
