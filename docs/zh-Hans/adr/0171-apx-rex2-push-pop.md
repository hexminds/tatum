---
title: APX REX2 PUSH/POP 两条补码（ADR-0170 批次二）
adr_id: ADR-0171
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0171 APX REX2 PUSH/POP 两条补码

- **状态**：Accepted（2026-12-02T01:30:17+08:00
  用户经选项卡片选定「REX2 pushp/popp」，
  2026-12-02T01:32:14+08:00 确认「按方案开工」；可以写实现代码）
- **日期**：2026-12-02
- **影响范围**：`tools/insns.dat`、`tools/gen_insn_tables.py`、
  `src/lang_asm.c`、`src/lang_disasm.c`、生成表、`tests/`、`docs/`
- **相关**：ADR-0170（三批边界与 D5 新 kind 的约定）、ADR-0054（取证层级）、
  ADR-0153（新编码 kind 的拆批先例）、ADR-0115（候选不等于缺陷）

## 1. 背景与问题

ADR-0170 首批（TC-230，`bfb642a`）已补 EVEX map4 四条，
审计候选 20→16。剩余两条 APX 候选是单操作数 `pushp r64` 与 `popp r64`，
走 REX2 `D5` 前缀，不能由 map4 的形式表达。本 ADR 只处理 R0–R15；
EGPR R16–R31 仍按 ADR-0170 D6 留批次三。

## 2. 取证（NASM 3.02，`-f bin`，`bits 64`）

探针 `temp/probe_rex2.py`，产物 `temp/probe-rex2/`。

| 源码 | 字节 | payload | 操作码 |
| --- | --- | --- | --- |
| `pushp rax` | `d5 08 50` | `08` | `50` |
| `pushp rbx` | `d5 08 53` | `08` | `53` |
| `pushp r8` | `d5 09 50` | `09` | `50` |
| `pushp r15` | `d5 09 57` | `09` | `57` |
| `popp rax` | `d5 08 58` | `08` | `58` |
| `popp r15` | `d5 09 5f` | `09` | `5f` |

由此得出两条编码公式：

- payload = `0x08 | R`，其中 `R = (reg & 8) >> 3`：bit3 是 W（64 位操作数恒 1），
  bit0 是 reg 的 bit3。**本批只接受 payload `08`/`09`**。
- 操作码 = `0x50 | (reg & 7)`（`pushp`）/ `0x58 | (reg & 7)`（`popp`）。

交叉证据（本批不实现，只用来确定字段含义，避免批次三返工）：`pushp r16`=`d5 18 50`、
`pushp r24`=`d5 19 50`、`popp r31`=`d5 19 5f`，
说明 payload bit4 是 reg 的 bit4（R'），bit3 恒为 1。
反解式为 `reg = (opc & 7) | ((payload & 1) << 3) | (((payload >> 4) & 1) << 4)`。

边界取证：`{rex2} pushp rax` 与默认字节相同；`{evex} pushp rax` 被拒。
`pushp eax` / `pushp ax` / `pushp [rax]` / `pushp 1` / `pushp` 均被拒。
`bits 32` 下 `pushp rax` 报「instruction not supported in 32-bit mode」。
`pushp rax, rbx` 被 NASM 编成 `62 f4 fc 18 ff f3`（即 `push2p` 的改名），
`popp rax, rbx` 同理；审计用例只含单操作数，本 ADR 不接这个别名。

## 3. 设计决策

**D1 — 新编码 kind=12（`REX2`），只做单操作数 R0–R15。
** 在 `tools/gen_insn_tables.py` 新增编码模板
`REX2.<base>/r`（如 `REX2.50/r`）与 `kind=12`；
`InsnForm.opc` 存基操作码 `0x50`/`0x58`，寄存器号由操作数提供。编码器分支只在 64 位模式生效，
并检查 `reg->code < 16`，防止批次三之前把 R16+ 静默截成 R0–R15。

**D2 — 两条数据行挂既有 `apx` 键。**

```text
pushp    r64     REX2.50/r   apx
popp     r64     REX2.58/r   apx
```

单操作数、纯寄存器，`xref_access.dat` 不需显式行。不新增能力键、
不改 `cpus.dat`；`cpu apx` 门控沿用 TC-230。

**D3 — 发射顺序固定为 `D5`, payload, 操作码。** payload 按 §2 公式生成；
`W` 恒 1，R 取 `reg->code` 的 bit3，X/B/R'/X'/B' 为 0。
不经过 `emit_legacy_modrm()`，不发 ModRM/SIB/disp，也不发 `0x66`。

**D4 — 反汇编识别 `D5` 并做严格 payload 校验。** 在 64 位模式把 `D5` 识别为 REX2 前缀；
只接受 payload `08`/`09`（bit4=0，保留位为 0），
按操作码高 5 位 `0x50`/`0x58` 分派 kind=12 形式，渲染 `pushp rN` /`popp rN`。
payload bit4=1 的 R16–R31 编码在批次三之前按不可解码退回 `db`，
不得渲染出不存在的寄存器名。新增 `render_kind12()` 并在 `render_form()` 的 switch 登记；
不复用 `render_kind4()`（后者走 ModRM）。

**D5 — 负例与诊断。** 32/16 位模式、`eax`/`ax`、内存、立即数、零操作数、
双操作数一律拒绝；已有助记符的 `push2p`/`pop2p` 双操作数形式不受影响。
`pushp`/`popp` 在 `cpu apx` 之外仍报 `AS083`（需要 APX），不是 `AS121`。

**D6 — 冒号别名与显式前缀留白。** `{rex2} pushp rax` 的字节与默认一致，
可作为后续前缀机制的用例，但本批不接；双操作数别名属 EVEX 族，
按 ADR-0170 D7 同一口径留白。

## 4. 被否决的方案与理由

- **复用 `FIXED`（kind=2）**：payload 与操作码都随寄存器变，
  `FIXED` 只能发固定字节，会退化成 16 条特例；且 `FIXED` 不接受真正的寄存器操作数。
- **把 REX2 塞进 EVEX map4**：`pushp` 是 3 字节 `D5 <payload> <opc>`，
  与 `62 ...` 的前缀结构完全不同，塞进 EVEX 会破坏生成表契约。
- **本批顺带做 R16–R31**：`regs.dat` 第五列门控与两路寄存器编码属于 ADR-0170 D6，
  混进来会让红/绿阶段无法定位失败层。
- **接受 NASM 的双操作数 `pushp` 别名**：
  它实际编码为 `push2p`，是改名而非 REX2 形式；
  接收它会让同一助记符跨两套编码，与「一条形式一个编码种类」的表契约冲突。

## 5. 负面后果

- 新增 kind 要同时改生成器、编码器、反汇编器三处；
  任一处漏改都会在生成物 `--check` 或往返测试里暴露，不能用「只加数据行」的快捷路径。
- `D5` 作为新前缀进入解码路径，payload 校验一旦放宽会把 R16–R31 的字节误解码为不存在的寄存器名；
  因此批次二必须显式拒 payload bit4。
- 与 NASM 的双操作数别名行为有意不一致（tatum 报操作数数目错误）；
  该写法不在审计用例内，但要登记为已知偏离。

## 6. 复审触发条件

- 审计报告中 `pushp rax` / `popp rax` 不再作为候选，且 `--check` 一致。
- 批次三引入 R16–R31 时，本节 D1 的 `< 16` 检查与 D4 的
  payload bit4 拒绝必须由新 ADR 明确替换，不得直接删掉而不留决策。
- 若发现 REX2 其它指令也需同类编码，重新评估是否把 kind=12 泛化。

## 7. 验证方式

- 红阶段：先加 `tc231-*` 矩阵正例与负例、
  `test_lang_asm.c` /`test_lang_disasm.c` 用例，确认 `pushp`/`popp` 仍失败。
- 绿阶段逐字节期望：`pushp rax`=`d5 08 50`、`pushp rbx`=`d5 08 53`、
  `pushp r8`=`d5 09 50`、`pushp r15`=`d5 09 57`、
  `popp rax`=`d5 08 58`、`popp r15`=`d5 09 5f`；反汇编与重编往返一致。
- 负例：`bits 32`、`eax`/`ax`、内存、立即数、零/双操作数；
  `cpu apx` 之外报 `AS083`；`d5 18 50`（R16）暂不解码。
- 门禁：`gen_insn_tables.py --check`、`gen_cpu_tables.py --check`、
  `check_insn_tables.py`、审计报告 `--check`、
  Debug/Release CTest 各 284/284 且 0 warning、三判据不退化、文档门禁与 `git diff --check`。
