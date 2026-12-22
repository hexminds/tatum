---
title: "引入 `o64` 前缀语句并退役 `sysretq` 别名（L2）"
adr_id: ADR-0249
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-21
category: decision
source_of_truth: false
---

# ADR-0249 引入 `o64` 前缀语句并退役 `sysretq` 别名（L2）

- **状态**：Accepted（2026-12-18）
- **日期**：2026-12-18
- **范围**：`src/lang_asm.c`（`o64` 语句分支）、`src/lang_asm_internal.h`（`enc_o64` 字段）、`src/lang_asm_encode.c`（REX.W 注入路径）、`src/lang_disasm_render.c`（`o64` 往返发射）、`tools/insns.dat`（`O64OK` 资格标志 + 移除 `sysretq`）、`tools/gen_insn_tables.py`（`O64OK` 形式标志解析器）、`src/lang_insn_tables.{c,h}`（重新生成）、`tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、`tests/compare_nasm/nasm_syntax_matrix.py`、`docs/syntax-v0.1.md`、`docs/plan/roadmap.md`、`docs/development-status.md`、`docs/development-log.md`。
- **相关**：ADR-0168（独立 `o16`/`o32` 前缀）、ADR-0020 D1（`want_size_prefix` 单一入口）、ADR-0074（NASM 方言）、TC-390 / P28-M1（`sysretq` 临时例外）、路线图 §12（`o64` 独立前缀，记录于 2026-12-17，「需 L2 + ADR」）。

## 1. 背景与问题

P28-M1（TC-390）把 `sysretq`（`void FIXED.m64.480F07 x86-64`，`tools/insns.dat`）注册为**临时**非 SDM 助记符：SDM 只列 `SYSRET`（`0F 07`），其 64 位形式是同一操作码加 REX.W 前缀 `48`；OS Ring-0 → Ring-3 返回路径写 `sysretq`。insns.dat 注释把该行标记为 `TEMPORARY EXCEPTION`，并指引用 `o64` 独立前缀替换它（路线图 §12）。

NASM 家族规范拼写是 `o64 sysret` → `48 0F 07`（REX.W + `0F 07`），匹配 SDM 中 64 位操作数大小的 `REX.W + 0F 07`。今天 `o64` 报 `AS121`：它未被注册为前缀语句。独立 `o16`/`o32` 前缀行在 ADR-0168 D3 落地（当请求宽度与模式默认不同时发射 `66`，无跨语句状态），但 ADR-0168 §4 明确推迟了两件事，本 ADR 现在接手：

1. 「前缀修饰下一条指令」（`o16 nop` 仍报 `AS121`/`PA006`）；
2. `o64` 本身（ADR-0168 指出 NASM 的独立 `o64` 会 panic）。

NASM 3.02 测量（`-f bin`、`bits 64`）：`o64 sysret` 一行 → `48 0F 07`；NASM 的独立 `o64`（单独一行）以「instruction length changed during code generation (0 -> 1)」panic。`{vex}` / `{evex}` / `{rex2}` 无法向 `FIXED` 行注入 REX.W（`AS259`/`AS266`/`AS267`），故装饰器路径不可用。

## 2. 决策

**D1** 把 `o64` 注册为前缀语句，是 ADR-0168 D3 `o16`/`o32` 行的兄弟，有两种拼写。`o64` 映射到 REX.W，而 REX.W 只存在于长模式，因此**两种**拼写在 `bits 16`/`bits 32` 下都报 `AS185`（此模式下 64 位操作数大小不可用）：

- **独立行** `o64`（单独一行，无后续 token）：在 `bits 64` 下发射 `0x48`（REX.W）。
- **前缀 + 指令** `o64 <insn>` 一行：把 REX.W 注入紧接其后的指令，故 `bits 64` + `o64 sysret` → `48 0F 07`。这正是 ADR-0168 §4 推迟的「前缀修饰下一条指令」语义，也是主要交付物。

与 `o16`/`o32` 的不对称是有意的：`o16`/`o32` 映射到 `0x66`，在每种模式下都是合法操作数大小覆盖（ADR-0168 D3 每当请求宽度与模式默认不同就发射它，NASM 亦同意），而 `o64` 映射到 REX.W —— 在 16/32 位模式下 `48` 字节是 `dec ax`/`dec eax`，不是前缀，因此发射它会静默改变指令，而发射 0 字节会静默丢弃非法前缀。报错符合 `AS270`（`{rex2}` 需要 64 位模式）/ `AS185` 先例，并消除 NASM 独立 `o64` 的 panic 漏洞（tatum 在 NASM 崩溃处报清晰错误）。

**D2** 退役 `sysretq` 别名：移除 `tools/insns.dat` 中的 `sysretq void FIXED.m64.480F07 x86-64` 行，恢复仅 SDM 命名规则；`sysret` 保持 `FIXED.0F07`。此后规范 64 位拼写是 `o64 sysret`。

**D3** 界定 REX.W 注入范围：`o64 <insn>` 形式对 `sysret`（`FIXED` 行）及那些编码已由操作数宽度推导 REX.W 的指令是必需的；通用「`o64` 重写每个指令族」机制超出范围，仅在 P29-M3 接收协议下的 `matum` 请求时才开启。

## 3. 替代方案与拒绝理由

| 方案 | 拒绝理由 |
| --- | --- |
| 保留 `sysretq` 且不加 `o64` | 留下一个 insns.dat 注释已标记为 TEMPORARY 的非 SDM 助记符；路线图 §12 指引其替换；`o64` 仍报 `AS121` |
| 经 `{vex}` / `{evex}` / `{rex2}` 装饰器注入 REX.W | 已报 `AS259`/`AS266`/`AS267` —— 装饰器无法向 `FIXED` 行注入 REX.W |
| 只把 `o64` 实现为独立行，从不 `o64 <insn>` | 主要交付物是 SDM 规范的 `o64 sysret` = `48 0F 07`，它需要前缀在指令上的形式；仅独立的 `o64` 无法替换 `sysretq` |
| 扩展 `o64` 重写每个指令族 | 需要在所有族间改动 `enc_insn_db()` 形式匹配（正是 ADR-0168 §4 推迟的）；退役 `sysretq` 不需要，`matum` 也未请求 |
| 保持 `o64 <insn>` 报 `AS121`/`PA006`（现状） | 让 `sysretq` 成为唯一 64 位拼写，与临时例外注释矛盾 |

## 4. 影响

**正面**

- 通过移除临时 `sysretq` 例外恢复仅 SDM 助记符规则。
- `o64 sysret` 是 NASM/SDM 规范拼写，与 `sysretq` 的 `48 0F 07` 逐字节一致。
- 独立 `o64` 在 NASM 崩溃处字节确定：`bits 64` 下 `48`，`bits 16`/`32` 下清晰 `AS185` 错误。

**负面**

- `o64 <insn>` 形式需要经 `encode_insn` 的新前缀注入路径（把「强制 REX.W」请求穿入共享编码路径），触及核心模块及其测试 —— 这是本 ADR 授权的 L2 风险。
- 多一个与 `o16`/`o32` 并列维护的前缀关键字。
- 移除 `sysretq` 对使用临时助记符的任何源是破坏性变更（缓解：它是文档化的临时例外，非稳定契约）。

## 5. 复审触发条件

- 有 `matum` 请求需要把 `o64` 应用到 `sysret` 之外的指令族（重开 D3）。
- 矩阵行显示非 `sysret` 指令的 `o64 <insn>` 与 NASM 3.02 不一致（重新评估 D1 的注入范围）。

## 6. 依据

- `tools/insns.dat` 行 2622–2633（`sysret` / `sysretq` + `TEMPORARY EXCEPTION` 注释）。
- `docs/adr/0168-empty-data-and-standalone-oprefix.md` §3 D3 与 §4（独立 `o16`/`o32`；推迟的「前缀修饰指令」与 `o64`）。
- `docs/plan/roadmap.md` §12（`o64` 独立前缀，记录于 2026-12-17；「Needs L2 + ADR」）。
- NASM 3.02 测量：`o64 sysret` → `48 0F 07`；独立 `o64` panic。
- SDM：64 位模式下 `SYSRET` = `REX.W + 0F 07`。
- `src/diag_codes.def` `AS185`（此模式下 64 位操作数不可用）与 `AS270`（`{rex2}` 需要 64 位模式）—— 长模式外 REX.W 报错的先例。

## 7. 设计评审笔记（2026-12-18）

针对 ADR-0168 D3 `o16`/`o32` 前缀的 `o64` 交互式设计评审以如下结论收尾，记录于此作为推迟/限定范围的决策（本 ADR 不为其加代码）：

- **`o16`/`o32` 前缀修饰指令仍推迟（ADR-0168 §4）。** `o16 nop` 仍报 `AS121`/`PA006`。它可实现：编码路径已把装饰请求穿过 `enc_insn_db`（`force_vex`、`enc_evex`/`enc_nf`、`enc_rex2`），故「强制操作数大小」请求可同样穿过。代价是横切的，因为每个指令族以不同方式推导默认宽度（`emit_gpr_form` 从操作数共享、`FIXED` 行没有、远指针用 `OPF_MEM_MODE`）。仅在 NASM 奇偶对齐或 `matum` 请求要求时开专用 TC。

- **`o64` 泛化非必需。** 对操作数型指令，REX.W 已由操作数宽度推导（`add rax, rbx` 自然发射 REX.W），故显式 `o64` 前缀在那里冗余。`o64` 只对 `FIXED` 行 —— 无操作数，故无宽度可推导 REX.W —— 有独特价值，如 `sysret`。这确认 D3 的边界：除非经 §5 的两个复审触发条件，不把 `o64` 扩展到每个指令族。

- **`bits 64` 默认操作数宽度是 32 而非 64。** 这就是 `o32` 在 `bits 64` 下不发射字节的原因，也是需要 `o64`（REX.W）强制 64 位操作数的原因。`o16`/`o32` 是模式通用的，因为 `0x66` 在每种模式下都是合法操作数大小覆盖；`o64` 映射到 REX.W，只存在于长模式，故在 `bits 16`/`32` 下报 `AS185`（D1）。
- **反汇编器往返在范围内（范围修正）。** 移除 `sysretq` 使 `48 0F 07` 没有匹配的 `FIXED` 行：`render_kind2` 拒绝携带残余 REX.W 的 `FIXED` 行（`!prex && c->rex >= 0`），故 `48 0F 07` 会退化为 `db`。因此 `sysret` 上的 `o64` 资格标志有反汇编器对应物 —— 一个带残余 REX.W 恰为 `0x48` 的 `o64` 资格 `FIXED` 行渲染为 `o64 <mn>`。资格是数据驱动且默认关闭，因此注入不会遮蔽 GPR 形式：`48 90` 必须保持 `xchg rax,rax`，而非变成 `o64 nop`。
