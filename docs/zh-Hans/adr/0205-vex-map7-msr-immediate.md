---
adr_id: ADR-0205
title: VEX MAP7 与 MSR imm32 形式的编码支持
version: 1.0
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-03
source_of_truth: true
---

# ADR-0205 VEX MAP7 与 MSR imm32 形式的编码支持

## 状态

Accepted（2026-12-03，用户选定按 ADR-0204 的 7 条口径补码）。

## 背景

- NASM 3.02 的 `x86/insns.dat` 有三条 imm32 形式使用 VEX MAP7：
  `rdmsr r64,imm32`（`vex+.128.f2.m7.w0 f6 /0 id`，`LONG`）、
  `urdmsr r64,imm32`（`f2.m7.w0 f8 /0 id`）、
  `uwrmsr imm32,r64`（`f3.m7.w0 f8 /0 id`）。
- tatum 生成器只登记 VEX 映射 `0F/0F38/0F3A/M5/M6`，`+id` 只许 XOP；
  反汇编 `parse_vex()` 只收 map 1/2/3/5/6。三者均落 `AS081`/`AS105`。
- `uwrmsr` 的立即数写在**第一**操作数，
  而生成器和编码/反汇编一律假定立即数尾随（按 `nops - ib` 定位）。

## 决策

1. **MAP7 作为 VEX 的第六种映射**：`tools/gen_insn_tables.py` 的 `MAP` 增 `M7: 7`，
   `ENC_RE` 接受 `M7`；`parse_vex()` 接受 `map == 7`；
   生成表注释同步。编码器 `emit_vex_prefix()` 原样用 `map & 0x1F`，不改。
2. **VEX 开放 `+id`**：`ENC_RE` 的立即数后缀允许 `+id` 与 `+ib/+ib2` 并列；
   生成器校验由「仅 XOP」放宽为「XOP 或 VEX MAP7」，
   `ibw=4` 路径沿用 XOP 的 imm32 值域检查。
3. **新增 `imm_lead` 标志**：只用于 VEX MAP7 的 `+id` 且首个操作数为 `imm32` 的形式。
   生成器用它把 `ModRM.rm` 定位到最后的操作数；
   `emit_trailing_imm()` 从索引 0 取立即数；
   `render_vex()` 先输出立即数再输出寄存器，保证 `uwrmsr 0x12345678, rax` 可往返。
4. **APX ND 别名加数据行 + ASMONLY**：
   `push`/`pushp`/`pop`/`popp` 的 `reg64,reg64` 形式复用既有
   `push2`/`push2p`/`pop2`/`pop2p` 的 EVEX map4 `NDD` 编码，
   不改编码路径；因别名必须紧跟原助记符的其它形式、在表中早于 `push2` 族，故标 `ASMONLY` 不进反汇编索引，
   使同字节仍反汇编成规范的 `push2`/`push2p`/`pop2`/`pop2p`。
5. **能力键复用**：APX 别名挂 `apx`；
   MSR imm32 三条挂 `x86-64`（`rdmsr` 另加 `B64` 限定长模式），
   不新增 ISA 键——没有 CPUID 证据支持独立键，且新增键会让默认配置拒收这些形式。

## 备选方案与否决理由

- **用通用操作数交换机制处理 `uwrmsr`**：能覆盖更多未来形式，
  但要改匹配器、编码器与反汇编三处公共路径，影响面大于一条数据行。否决。
- **把 `uwrmsr imm32,r64` 记为 NASM 宽松、只补另两条**：
  ADR-0204 已把本轮范围定为 7 条，漏一条会让审计再次出现 reject。否决。
- **新增 `msrimm` 能力键**：语义更准，但没有型号实装证据；
  新增键必须追加在 `[isa]` 末尾且不挂型号，默认配置将看不到新形式。否决。

## 负面后果

- `InsnForm` 多两个字段（`imm_lead`、`no_disasm`）、
  `FLAGS` 多两个标志，生成器与 C 侧必须同步；
  漏改任一处会造成静默错位（因此生成物只用 C99 designated initializer 写出）。
- `ASMONLY` 只解决当前四行的表序问题；
  若将来别名需要参与反汇编，必须重新评审而不是直接去掉标志。
- `imm_lead` 目前只对 VEX MAP7 +id 有效；
  将来若 EVEX 也出现前置立即数，需重新评审而不是直接扩用。

## 复审触发条件

- 出现第二条使用 VEX MAP7 的指令族；
- EVEX 或传统 SSE 出现前置立即数需求；
- NASM 更新 `uwrmsr` 的操作数顺序或 `rdmsr` 的模式门控。

## 出处

- `~/github/netwide-assembler/nasm/x86/insns.dat` 第 459、467、470、
  916、918、925、927 行。
- `docs/comparison/insn-form-gap-audit-2026-12.md` §11 与 ADR-0204。
- `docs/design-insn-tables.md` §4.1（VEX 映射号）；
  `AGENTS.md` §2.1（先定设计方案再写代码）。
