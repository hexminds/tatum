---
title: APX PUSH2/POP2 族前置方案与首批 EVEX map4 补码
adr_id: ADR-0170
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0170 APX PUSH2/POP2 族前置方案与首批 EVEX map4 补码

- **状态**：Accepted（2026-12-02T00:27:19+08:00
  用户经选项卡片选定「APX push2 前置方案」，2026-12-02T00:51:35+08:00 确认「按方案开工」；
  2026-12-02T01:04:33+08:00 首批 TC-230 实施完成，
  全量验证通过；本 ADR 定范围与批次，首批只做 EVEX map4 四条）
- **日期**：2026-12-02
- **影响范围（确认后）**：`tools/cpus.dat`、`tools/insns.dat`、
  `tools/xref_access.dat`、`tools/regs.dat`、两张生成表、`tools/gen_insn_tables.py`、
  `src/lang_asm.c`、`src/lang_disasm.c`、`tests/`、`docs/`
- **相关**：ADR-0115（审计 D5：候选不等于缺陷）、ADR-0054（取证层级）、
  ADR-0003（生成物）、ADR-0065（xref）、ADR-0133（EVEX map5/6）、
  ADR-0153（新编码 kind）、ADR-0143（NASM 显式前缀）

## 1. 背景与问题

覆盖审计剩余 20 条候选中，6 条是 APX 栈操作：
`push2` / `pop2` /`push2p` / `pop2p` / `pushp` / `popp`。
它们是唯一尚未实现的真实指令族；其余 14 条是 NASM 缺省宽度推断或已判读的怪例/有意偏离（另批处理或登记）。

2026-12-01 的取证已判定：这 6 条不是「纯数据行」
补码——它们跨两套编码（EVEX map4 与 REX2），并依赖 APX 的 EGPR R16–R31。
用户当时选择先做未来 ISA 三条；本轮重新选中 APX 族，但要求先出前置方案，
故本 ADR 先定边界与批次，首批只做风险最低的 EVEX map4 四条。

## 2. 上游依据与实测字节

判据：NASM 3.02 `-f bin`（`bits 64`）逐字节实测；
取证层级按 ADR-0054，无硬件实测，字节契约以 NASM 为准。
探针落在 `temp/probe_apx*.py`，原始产物在 `temp/probe-apx/`。

| 源码 | NASM 3.02 字节 | 编码归属 |
| --- | --- | --- |
| `push2 rax, rbx` | `62 f4 7c 18 ff f3` | EVEX map4，NP，W0，`FF /6` |
| `push2p rax, rbx` | `62 f4 fc 18 ff f3` | EVEX map4，NP，W1，`FF /6` |
| `pop2 rax, rbx` | `62 f4 7c 18 8f c3` | EVEX map4，NP，W0，`8F /0` |
| `pop2p rax, rbx` | `62 f4 fc 18 8f c3` | EVEX map4，NP，W1，`8F /0` |
| `pushp rax` | `d5 08 50` | REX2 前缀 `D5` + payload `08`，操作码 `50+reg` |
| `popp rax` | `d5 08 58` | REX2 前缀 `D5` + payload `08`，操作码 `58+reg` |

交叉验证（只变一个操作数）：

- `push2 rbx, rax` = `62 f4 64 18 ff f0`：P1 从 `7c` 变 `64`，
  说明**首操作数在 vvvv**（NDD），第二操作数在 ModRM.rm；
  `push2 rax, rbx` 的 P1=`7c`（vvvv 保留值 `1111` → rax），ModRM=`f3`（`/6`，rm=rbx）。
- `pop2 rbx, rax` = `62 f4 64 18 8f c0`：同构，`/0` 固定组。
- `push2p` / `pop2p` 相对 `push2` / `pop2`
  只把 P1 的 W 位从 0 置 1（`7c` → `fc`），
  map 仍是 4——**本族不需要 map12**，更正此前「map4/map12」的粗口径。
- `{evex} push2` 字节与默认一致；
  `{rex2} push2` 被 NASM 拒绝。`{rex2} pushp` 字节与默认一致；
  `{evex} pushp` 被拒绝。显式前缀是可选装饰，不纳入首批。
- EGPR 例子：`push2 r16, r17` = `62 fc 7c 10 ff f1`、
  `pushp r16` = `d5 18 50`、`popp r31` = `d5 19 5f`。
  现有 EVEX 前缀生成器已经能写 P0 高位与 P2.V' 的 bit4，
  **缺的是 regs.dat 里的 r16–r31 名字与门控**，不是 EVEX 字段本身。
- tatum 现状：六条均报 `AS121`；`r16`/`r17`/`r31`（含 `r16d`/`r16w`）
  词法层不收；`cpus.dat` 无 `apx` 键；生成器 `MAP` 与 `ENC_EVEX_RE` 无 `M4`；
  反汇编 `parse_evex()` 明确拒绝 `mm == 4`。

## 3. 设计决策

**D1 — 分三批，首批只做 EVEX map4 四条。** TC-230 补 `push2`
/ `pop2` / `push2p` / `pop2p` 的传统 64 位 GPR（R0–R15）
形式；`pushp` / `popp` 的 REX2 路径与 EGPR R16–R31 各另开 ADR/TC。
首批消化审计候选 4 条（20→16），不改 `pushp`/`popp` 的 `AS121`。

**D2 — 首批四行数据，角色是 NDD + 固定组。** 追加到 `tools/insns.dat`：

```text
push2    r64,r64   EVEX.LIG.NDD.B1.NP.M4:FF/6    apx
push2p   r64,r64   EVEX.LIG.NDD.B1.W.NP.M4:FF/6  apx
pop2     r64,r64   EVEX.LIG.NDD.B1.NP.M4:8F/0    apx
pop2p    r64,r64   EVEX.LIG.NDD.B1.W.NP.M4:8F/0  apx
```

`NDD`（role=2）使 vvvv 取首操作数、ModRM.rm 取次操作数，与 §2 的交叉验证一致；
`/6` 与 `/0` 是固定组，不能写 `/r`。**实现期补出两个标志**：
`B1` 表示 EVEX.b 恒为 1（NASM 实测 P2=0x18），它不是广播/舍入，
故在 `InsnForm` 新增 `evexb` 字段，编码器强制 b=1、反汇编不渲染 `{sae}`；
`LIG` 让 GPR 操作数不推导向量宽度，避免 LL=0 被误判为需要 AVX-512VL。
`r64,r64` 是纯寄存器形式，`xref_access.dat` 按惯例自动填 `- -`，不需显式行。

**D3 — 生成器与反汇编的最小改动。** `tools/gen_insn_tables.py` 的 `MAP` 增加 `M4: 4`，
`ENC_EVEX_RE` 的映射 alternatives 增加 `M4`；
`src/lang_disasm.c` 的 `parse_evex()` 放行
`mm == 4`（`BUCKET_MAPS=11` 已覆盖 map4，无需扩容）。
`emit_evex_prefix()` 现已支持 map 低 4 位和 GPR 的 bit3/bit4 扩展位，首批不改编码器主体。

**D4 — 能力键 `apx` 追加 `[isa]` 末尾。
** `cpus.dat` 新增 `apx APX x86-64 ortho 64`，
不挂现有型号；位序即掩码位序，插中间会重排后续所有键、放大生成表 diff。
首批预期能力键 102→**103**、形式 3523→**3527**、助记符 1707→**1711**。

**D5 — REX2 批次另立编码 kind。** `pushp`/`popp` 的
`D5 <payload> <opc>` 不是现有 `FIXED`（操作码随寄存器变）也不是 VEX/EVEX/XOP；
需新增独立 kind（拟 `kind=12`）表达 payload 的 R'/B 位与 `50+reg`/`58+reg` 的寄存器编码，
并在反汇编识别长模式 `D5`。批次二只做 R0–R15，EGPR 留批次三。

**D6 — EGPR 批次用 `regs.dat` 第五列门控。
** `r16`–`r31` 及 `r16d`/`r16w`/`r16b` 等别名追加到 `tools/regs.dat`，
第五列写 `apx`；未开 `cpu apx` 时不得静默接受高位 GPR。
编码器 EVEX 路径已有 bit4 字段，REX2 路径按 D5 的新 kind 一并支持。

**D7 — 明确留白。** `push2 rax:rbx` 这类冒号写法虽被 NASM 接受，
但 `pop2 rax:rbx` = `62 f4 64 18 8f c0` 与逗号写法不同，
语义需单独取证，本批不做；`{evex}` / `{rex2}` 显式前缀与
imm/内存/三操作数负例同样留白（负例只断言拒绝）。不扩大到其它 APX 指令族。

## 4. 被否决的方案与理由

- **六条一次性补完**：REX2 新 kind、EGPR 词法与 EVEX map4 混在一卡，
  红/绿阶段无法定位失败层；按编码机制拆三批，首批可独立回退。
- **只改数据表**：生成器 `MAP` 与 `parse_evex()` 都硬编码了合法 map 集，
  仅加数据行会直接报「unknown map」或把字节退回 `db`，必须改这两处。
- **用 `FIXED` 前缀表达 REX2**：`pushp rax` 与 `pushp r17`
  的 payload 和操作码都随寄存器变，`FIXED` 只能发固定字节，会引出一堆特例。
- **给 EGPR 名字不挂能力键**：等于在无 APX 的 CPU 上谎报可编码能力，
  违反 INV-01；`regs.dat` 已有第五列可用，没有理由丢掉门控。

## 5. 验证方式（首批）

- 红阶段：先加 `tc230-*` 矩阵 4 条正例与负例，确认仍报 `AS121`。
- 绿阶段逐字节期望（§2 表）：`push2 rax,rbx`、`push2p rax,rbx`、
  `pop2 rax,rbx`、`pop2p rax,rbx` 及 `r8/r9`、`rbx/rax` 交叉。
- 负例：`push2 rax,[rbx]`、`push2 rax,1`、`push2 rax`、
  `push2 eax,ebx`、`push2 ax,bx`、`bits 32` 下的 `push2`；
  `pushp`/`popp` 仍报 `AS121`，不得误命中 EVEX 行。
- 生成物：`gen_insn_tables.py` 与 `gen_cpu_tables.py` 的 `--check`、
  `tests/check_insn_tables.py`；审计 20→16 且 `--check` 逐字节一致。
- 全量：Debug/Release 各 284/284、0 warning；
  三判据不退化；文档门禁与 `git diff --check` 全绿。

## 6. 后续批次（本 ADR 范围内，另开 TC）

1. **批次二**：REX2 kind 与 `pushp`/`popp`（R0–R15），候选 16→14。
2. **批次三**：EGPR R16–R31 的 `regs.dat` 名字、能力门控、
   EVEX/REX2 两路寄存器编码与反汇编渲染；候选计数不变（审计模板只用 R0–R15）。
