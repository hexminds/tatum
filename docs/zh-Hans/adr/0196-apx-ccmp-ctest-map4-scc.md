---
title: APX 条件比较与条件测试 ccmp/ctest（map4 SCC 编码）
adr_id: ADR-0196
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0196 APX 条件比较与条件测试 `ccmp`/`ctest`（map4 SCC 编码）

- **状态**：Accepted（2026-12-02 用户确认按本方案实现；初稿为 Proposed）
- **日期**：2026-12-02
- **影响范围（确认后）**：`tools/insns.dat`、`tools/gen_insn_tables.py`、
  `src/lang_insn_tables.h/.c`（重新生成）、`src/lang_asm.c`、
  `src/lang_disasm.c`、`tests/`、`docs/`
- **相关**：ADR-0001（数据驱动）、ADR-0002（行序语义）、ADR-0003（生成物）、
  ADR-0170/0172/0174/0175/0176（APX map4、EGPR、NF、ND、
  立即数）、ADR-0054（反汇编判据）、`docs/design-insn-tables.md`

## 1. 背景与问题

APX 条件族里，`ccmp<cc>`（条件比较）与 `ctest<cc>`（条件测试）
是尚未实现的一族。它们把 4 位的条件码（SCC）与 4 位的默认标志值（DFV）
都塞进 EVEX 前缀，字节布局与普通的 APX map4 形式不同：

- XED `apx-evex-enc.txt:66-69`：`APX_CC_EVEX_BYTE3_ENC()`，
  byte3 = `0b000 d ssss`，`d` 是 ND，`ssss` 是 SCC。
- XED `apx-evex-dec.txt:46-70`：
  `DFV_PARSER()` 把 `VEXDEST3/210` 直接映射为 DFV（0..15，位序 OF,SF,ZF,CF）；
  `EVAPX_SCC_DFV()` 清掉 aaa/V4/NF/BCRC 后按 SCC 解释 byte3。
- XED `apx-f-isa.xed.txt` 的 `CCMPB` / `CTESTNZ` 模式串是 `MAP4`、
  `SCC2`/`SCC5`、`VL128`、`mode64`。
- NASM 3.02 `x86/insns.dat:963-970` 同样用 `evex.scc.dfv.l0.m4`。

> **纠正一处既有记录**：`docs/comparison/intelxed-crosscheck-2026-12.md`
> §3.1 第 5 条写「map7 的 CCMP/CTEST 未实现」。
> 实测 XED 与 NASM 都是 **map4**；
> `apx-evex-maps.txt:20-21` 只是列出 APX 用到的 map4/map7 两个空间，
> map7 属于 MSR 立即数族。该条按本 ADR 更正，不据此实现 map7。

当前 `tools/insns.dat` 完全没有 `ccmp`/`ctest`，
反汇编也不认识 SCC 布局；输入会落到未知助记符或 `db`。

## 2. 决策

**D1 — 范围。** 本批实现 `ccmp<cc>` 与 `ctest<cc>` 的 8/16/32/64 位
GPR 形式：

| 助记符 | 形式 | 操作码 | 说明 |
| --- | --- | --- | --- |
| `ccmp` | `rm,reg` | `38 /r`（8 位）/ `39 /r`（16/32/64） | rm 在前，reg 在后 |
| `ccmp` | `reg,rm` | `3A /r`（8 位）/ `3B /r`（16/32/64） | reg 在前，rm 在后 |
| `ccmp` | `rm,sbyte` | `83 /7 ib,s` | 仅 16/32/64 |
| `ccmp` | `rm,imm` | `80 /7 ib`（8 位）/ `81 /7 iz` | 16/32/64 的 `iz` 为 16/32 位 |
| `ctest` | `rm,reg` | `84 /r`（8 位）/ `85 /r`（16/32/64） | rm 在前 |
| `ctest` | `rm,imm` | `F6 /0 ib`（8 位）/ `F7 /0 iz` | — |

全部为 EVEX map4、`VL128`（LL=00）、64 位模式、`apx` 能力。不在本批：
`cfcmovcc`、APX `cmovcc`、APX `setcc`、
NASM 的 `ctest` `/1` 立即数别名（XED 无此形式，NASM 默认也选 `/0`）、map7 的 MSR 立即数族。

**D2 — 表面语法。**

- 助记符是 `ccmp`/`ctest` 加 SCC 条件后缀。允许的后缀（NASM `x86/insns.pl` 的 scc 表）：
  `o,no,c,nc,z,nz,na,a,s,ns,t,f,l,nl,ng,g` 及别名
  `b,nae,ae,nb,e,ne,be,nbe,nge,ge,le,nle`；
  裸 `ccmp`/`ctest` 等同 `f`（SCC=0xB）。不接受 `p/np/pe/po`。
- 第一个操作数是 DFV（默认标志值），两种写法等价：
  1. `{dfv=<flags>}`：`<flags>` 是 `cf,zf,sf,of` 的任意子集，
     可为空，顺序任意，重复按位或；`{dfv=}` 表示 0。
     花括号后逗号可写可不写（NASM 实测两种都收）。
  2. 常量表达式 `0..15`，后面**必须**有逗号。
     它表示同一 4 位值（位序 OF,SF,ZF,CF），与 `{dfv=...}` 等价。
- DFV 是**编码字段**，不是机器操作数：解析后从操作数表摘出，
  写进 EVEX.vvvv（P1 bit6:3，直接值，
  不取补）。数据行与形式匹配仍按 2 个机器操作数进行。
- `{evex}` 允许；`{nf}`、`{k}`、`{z}`、
  `{1toN}`、`{rn-sae}` 等一律拒绝（SCC 占用了这些位）。
- `{dfv=...}` 只允许出现在 `ccmp`/`ctest` 的第一操作数位置；
  未知标志（包括 NASM 会错映射到 CF 的 `pf`）报错。

**D3 — 数据与形式模型。**

- `tools/insns.dat` 用**基础助记符** `ccmp`/`ctest` 写 23 行形式（CCMP 15 行、
  CTEST 8 行），加新编码标志 `SCC`：
  `EVEX.SCC.LIG.NM.NOOPT.<pp>.M4:<opc>/<rm>...`。
- `SCC` 只允许与 map4 同用；与 `NFOK` 及 NDS/NDD 角色互斥（XED
  `$scc && $nf` 直接 die）。生成器新增 `InsnForm.scc`（0/1）。
- 新增固定宽度类型词 `gprm16/gprm32/gprm64`（寄存器或内存，
  「共享宽度」），使 `rm,reg` 方向既能收寄存器 rm，
  也能收省略宽度前缀的内存 rm。8 位复用既有 `gprm8`。
- 条件后缀不进数据行，而在 `lang_asm.c` 的助记符别名表里映射为「基础助记符 + SCC 值」。
  理由：16 个条件 × 23 行会让数据表膨胀到 368 行（含别名 644 行），
  而条件后缀只是拼写；编码仍由数据行的 map/opcode/pp/ext 决定，
  符合 ADR-0001。
  `jcc`/`cmp<token>` 的既有别名机制是同一口径。
- DFV 用语句级属性 `Asm.enc_dfv` / `enc_dfv_set` 承载，
  不新增 `InsnForm` 操作数种类。理由见 §3。

**D4 — 编码器。**

- `emit_evex_modrm()` 增加 `scc`（-1 表示普通 EVEX）
  与 `dfv` 参数；`scc >= 0` 时只替换前缀三个字节：
  - P1 = `W | 0x04 | (dfv << 3) | pp`
  - P2 = `scc & 0x0F`（bit7..4 全 0，ND=0）
  - P0 仍按 map4 的 R/X/B/R4/B4 规则由操作数计算。
- 操作码、ModRM/SIB/disp、尾随立即数继续复用现有路径；
  SCC 形式不参与掩码、零合并、广播、舍入、NF、LL 的逻辑。
- `enc_insn_db()` 只让带 SCC 后缀的助记符命中 `f->scc` 形式；
  普通助记符带 `{dfv=...}`、或 `ccmp`/`ctest` 缺 DFV，分别报新诊断。
- 诊断文案使用别名原文（`Asm.enc_mn`），不退回基础助记符。

**D5 — 反汇编器。**

- `parse_evex()` 额外记录 `dfv = (p1 >> 3) & 0xF`、`scc = p2 & 0xF`
  与 `scc_ok = (p2 & 0xF0) == 0`。
- `render_kind6()` 先处理 `f->scc`：要求 `scc_ok`，
  忽略常规 vvvv/aaa/z/b/LL 校验，
  输出 `ccmp`/`ctest` + 规范后缀 + `{dfv=...}` + 2 个操作数 + 尾随立即数。
- 规范后缀表按 16 个 SCC
  值：`o,no,c,nc,z,nz,na,a,s,ns,t,f,l,nl,ng,g`（SCC=0xA → `t`，
  0xB → `f`）。DFV 按 `cf,zf,sf,of` 顺序输出，0 输出 `{dfv=}`。
- `ctest` 的 `/1` 立即数字节不识别（保持 `db`）：重编会选 `/0`，
  无法往返；在 `design-disassembler.md` 登记为已知边界。

**D6 — 文档更正。** 更正 `intelxed-crosscheck-2026-12.md`
§3.1 第 5 条：CCMP/CTEST 是 map4，
不是 map7；map7 仍属未实现留白。其余文档同步见 TC-259。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 按条件展开数据行（每条件 15/8 行） | 16 倍膨胀，且条件只是助记符拼写；`jcc`/`cmp` 已证明别名表可以保持编码数据驱动。 |
| 按 crosscheck 旧记录实现 map7 | XED/NASM 实测均为 map4；map7 是 MSR 立即数族。按错映射实现会产出实机非法字节。 |
| 把 `spec4` 当普通立即数操作数，数据行写 3 操作数 | 需要新增「不落尾随字节的 4 位立即数」操作数种类，并打乱 `/r`、`/s`、`/N` 的 ModRM 角色模型；收益只是少一层摘取。 |
| DFV 省略、默认 0 | NASM 明确要求第一个操作数；默认标志值语义不应隐式。 |
| 只收内存 `m*` 或只收寄存器 `r*` | `ccmp reg,reg` 在 NASM 走 `38`（rm=第一个），只有「rm 可为寄存器」的行才能逐字节一致；分成 `m*` + `r*` 两行会增加歧义与行序依赖。 |
| 手写 ccmp/ctest 编码器 | 违反 INV-03/ADR-0001；28 个助记符 × 23 形状硬编码在 C 里不可维护。 |
| 支持 `{dfv=pf}` 跟随 NASM | NASM 把 `pf` 错映射到 CF；APX 的 DFV 只有 OF/SF/ZF/CF，复制错误会产出错误标志语义。 |
| 实现 `ctest` `/1` | XED 未定义，NASM 默认选 `/0`；解码后无法重编回 `/1`，破坏往返判据。 |
| 本批一并做 `cfcmovcc`/APX `cmovcc`/APX `setcc` | 编码族不同（cmov 用 nd/nf 位，setcc 用 F2 map4），一次改动过大；分批复审更容易定位字节差。 |

## 4. 后果

**正面**

- APX 条件族从「完全未实现」变为可汇编、可反汇编、可往返；
- SCC/DFV 的布局由数据行 + 一个前缀分支表达，不引入新的编码种类；
- 反汇编能把 `ccmp`/`ctest` 字节还原成可重编文本；
- 纠正 crosscheck 的 map7 误记，后续 MSR 立即数族不会被它误导。

**负面 / 代价**

- 生成表新增 `scc` 字段与 3 个类型词，所有生成物需重新生成；
- 新增 3 个诊断码与若干反汇编文本；
- 数据表 +23 行，但这是最低可行量；
- `{dfv=...}` 是新的表面语法，
  需在 `syntax-v0.1.md` 与 `design-insn-tables.md` 写清；
- `ctest` `/1` 仍是反汇编盲区，登记为已知边界。

## 5. 复审触发条件

- APX 规范或 XED/NASM 对 CCMP/CTEST 的 map、SCC/DFV 布局有更新；
- 需要支持 `cfcmovcc`、APX `cmovcc`/`setcc` 或 `ctest` `/1`；
- `{dfv=...}` 的语法接受面改变（例如允许符号/宏表达式）；
- 反汇编往返判据改变；
- `gprm16/32/64` 类型词或 APX map4 前缀规则改变。

## 6. 依据

- XED：`apx-evex-enc.txt:53-69`、`apx-evex-dec.txt:46-70`、
  `apx-f-isa.xed.txt` 的 `CCMPB`/`CTESTNZ`（`MAP4`）。
- NASM 3.02：`x86/insns.dat:963-970`、`x86/insns.pl` 的 scc 表、
  `x86/insnsa.c` 的 `instrux_CCMP*`/`instrux_CTEST*`、
  `travis/test/apx-ccmpscc.asm` 的期望字节。
- 实测（2026-12-02，临时目录，不入库）：
  - `ccmpnz {dfv=} rax, rbx` → `62 F4 84 05 39 D8`
  - `ccmpnz {dfv=cf} rax, rbx` → `62 F4 8C 05 39 D8`
  - `ccmpnz {dfv=of,sf,cf,zf} rax, rbx` → `62 F4 FC 05 39 D8`
  - `ccmpb {dfv=} byte [rbx], al` → `62 F4 04 02 38 03`
  - `ccmpg {dfv=} word [rbx], 0x1234` → `62 F4 05 0F 81 3B 34 12`
  - `ccmpg {dfv=} dword [rbx], 0x7f` → `62 F4 04 0F 83 3B 7F`
  - `ctestnz {dfv=cf} [rbx], al` → `62 F4 0C 05 84 03`
  - `ctestz {dfv=} rax, 0x1234` → `62 F4 84 04 F7 C0 34 12 00 00`
  - `ccmpg {dfv=} r16, r31` → `62 6C 84 0F 39 F8`
- 反例：NASM 拒绝 `ccmpnz rax, rbx`（缺 spec4）、
  `ctest rax, rbx`（缺 spec4）；`ccmpp` 不是合法 SCC 后缀。
