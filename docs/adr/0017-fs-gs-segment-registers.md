---
title: `fs`/`gs` 段寄存器与「寄存器级 CPU 层级」
adr_id: ADR-0017
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-18
source_of_truth: true
---

# ADR-0017 `fs`/`gs` 段寄存器与「寄存器级 CPU 层级」

- **状态**：Accepted（2026-11-18 用户批准；同日按卡 TC-017 实施）
- **日期**：2026-11-18
- **影响范围**：`tools/regs.dat`（新增 `cpu` 列）、`tools/gen_cpu_tables.py`、
  `src/lang_cpu_tables.h`（生成物）、`src/lang_asm.c`（`prefix_kind` /
  `prefix_byte` / `emit_seg_prefix` / `enc_insn_db` 入口）、`tools/insns.dat`
  （四条 `push`/`pop`）、`tests/unit/test_lang_asm.c`、`docs/syntax-v0.1.md`
  §9.1 与 §9.7、`.ai/bug-log.md`（BUG-014 / BUG-018 遗留）
- **相关**：ADR-0014（`n64`，BUG-014 主体）、ADR-0015（标签名拒绝集合）、
  ADR-0010（`i80186` 能力档）、ADR-0012 D2（映射级门控）、INV-01 / INV-06

## 1. 背景与问题

`tools/regs.dat` 只登记了 `es`/`cs`/`ss`/`ds`（编码 0–3，`s` 标志）。
`fs`/`gs`（82386 引入，编码 4/5）完全缺失，实测（2026-11-18，
`bits 16` + `cpu 386`）：

| 源码 | 现状 |
| --- | --- |
| `mov ax, fs` | `undefined symbol 'fs'` |
| `push fs` / `push gs` | `undefined symbol 'fs'` |
| `pop gs` | `undefined symbol 'gs'` → 被当作 `pop` 的通用寄存器操作数 |
| `mov ax, fs:[bx]` | `expected expression` |
| `fs movsb` | `unsupported instruction 'fs'` |

这不是「8086 少一条指令」那么轻，有两个现实后果：

1. **`bits 64` 里 fs/gs 是仅存的两个段寄存器**。`push fs`/`pop fs`
   （`0F A0`/`0F A1`）是 64 位模式下唯一合法的段寄存器压栈，TLS
   （`fs:[0]`）与 `swapgs` 语境都离不开它。BUG-014 修完后，64 位侧
   会走到「`push es` 报错、`push fs` 报 `undefined symbol`」的状态——
   两道门都关着。
2. **16 位实模式也常用 `fs:`** 摸扩展内存（DOS 保护模式接口、
   HMA 访问）。`.COM`/引导扇区代码里 `fs` 与 `es` 一样常见。

还有一个结构性问题：**段寄存器没有「从哪一代 CPU 起可用」的表达**。
`regs.dat` 的 `s` 标志只说「这是段寄存器」，不说「它是 386 才有的」。
而 `mov r16/m16, sreg`（`8C /s`）是**一行数据覆盖全部段寄存器**，
行级 `feature` 是整行属性，标了 `i386` 会连 `mov ax, es` 一起禁掉。

## 2. 决策

**D1（`regs.dat` 新增可选的 `cpu` 列，数据驱动）**：格式变为

```
名称  宽度  编码  [标志]  [cpu]
fs 2 4 s i386
gs 2 5 s i386
```

第 5 列写 `cpus.dat` 的 isa key（这里是 `i386`），由
`tools/gen_cpu_tables.py` 转成 `RegDef.cpu` 字段（`CpuFeat`，
缺省为 `0` = 无要求）。`gen_cpu_tables.py` 已经同时解析 `cpus.dat`
与 `regs.dat`，isa key → `CPU_FEAT_*` 的映射在生成期完成，C 侧不需要
名字查找。

选数据列而不是硬编码 `code >= 4`：`code` 是**编码域**的编号，不是
「引入世代」的表达。将来补 `fs`/`gs` 之外的东西（例如 32 位模式下
`ss` 的 `mov ss, ax` 特殊约束）时，数据列能继续用，硬编码不能。

**D2（寄存器级门控放在匹配之前，文案统一）**：`enc_insn_db` 入口遍历
操作数，命中 `op->kind == OP_REG && op->reg->cpu &&
!cpu_has(a, op->reg->cpu)` 即报

```
register '%s' requires 80386 or later
```

并返回 false。目前只有 `fs`/`gs` 带 `cpu`，所以只有它们触发。
`cpu 286` + `mov ax, fs` 与 `cpu 8086` + `push fs` 报的是同一句——
比「0F 指令不存在于 8086」更贴近源码意图（`fs` 本身是 386 的寄存器）。

同样三道判定要走同一 helper：
- `prefix_kind()` 命中段前缀后（`fs movsb` / `fs:` 词头写法的路径）；
- 操作数解析里 `seg:` 的段寄存器绑定（`mov ax, fs:[bx]`）；
- `enc_insn_db` 入口（寄存器操作数）。

**D3（`prefix_kind` 的 `default → PFX_DS` 改成穷举）**：现实现按
`sreg` 标志 + `switch (code)` 映射，`default` 分支把任何非 0/1/2 的
编码当作 `DS`——`fs`/`gs` 加进来会**静默变成 `3E`（DS）**。改为显式
`case 4 → PFX_FS`、`case 5 → PFX_GS`，并让未知编码走 `return false`
（`reg_lookup` 已保证只可能是 0–5，但保留防御）。

**D4（段前缀字节改显式表）**：`emit_seg_prefix` 现用
`0x26 + (code & 3) * 8` 算前缀，对 4/5 会算成 `26`/`2E`（与 `ES`/`CS`
撞车）。改成显式表 `{0x26, 0x2E, 0x36, 0x3E, 0x64, 0x65}`，按 `code`
索引；`prefix_byte()` 的穷举 switch 加 `PFX_FS → 0x64`、
`PFX_GS → 0x65`。两处必须同时改：前者管 `seg:` 操作数，后者管前缀词写法。

**D5（四条数据行）**：

```
push  fs  FIXED.0FA0  i386
pop   fs  FIXED.0FA1  i386
push  gs  FIXED.0FA8  i386
pop   gs  FIXED.0FA9  i386
```

标 `i386` 是为了让 `cpu 286` 报 `requires 80386`（`FIXED` 行没有 `map`
字段，映射级门控抓不到 286）。`bits 64` 下这四条合法（64 位模式就剩
fs/gs），因此**不加** `n64`。

**D6（标签名拒绝集合自动扩大，属破坏性变更）**：`fs`/`gs` 进入
`reg_lookup` 后，`fs:`/`gs:` 作顶层标签名会被 ADR-0015 的校验拒绝
（报 `label name 'fs' is a register`）。ADR-0015 §2 的 D5 早已预告这条
连带影响，BUG-018 的追记也记了「将来登记会自动落入拒绝集」。仓内自查
（2026-11-18）：`tests/**/*.tasm`、`temp/bios8086`、`tests/compare_nasm`
中**没有** `fs:`/`gs:` 的标签定义，既有 Golden 与对拍矩阵不受影响。
`.fs:` / `.gs:` 局部标签不受影响（ADR-0015 只判顶层裸名）。

## 3. 被否决的方案

| 方案 | 结论 | 理由 |
| --- | --- | --- |
| (A) 硬编码 `code >= 4` 表示「386 起」 | 否决 | 编码域不等于世代；且 `sign-extend`/编码复用一旦出现（`fs`/`gs` 之外的复用）就错 |
| (B) 给 `8C /s`、`8E /r` 行标 `i386` feature | 否决 | 整行属性，`mov ax, es` 会被一起禁掉；这是 ADR-0012 D2 已经踩过的同一类陷阱 |
| (C) 不做门控，`cpu 8086` 下照编 `mov ax, fs` | 否决 | G6 刚把 8086 的助记符级边界收紧，留一个反向破口会让「`cpu 8086` 能正确产码」失效 |
| (D) 只在 `bits 64` 放行 fs/gs，16/32 位仍拒 | 否决 | 16 位实模式的 `fs:` 是真实用法；`fs` 与 `es` 在 16 位下地位相同 |
| (E) 只加 `fs`、不加 `gs` | 否决 | 两者同代同编码域，拆开只会让 `gs:` 的报错更难解释 |
| (F) 段前缀复用 `0x26 + (code & 3) * 8` 的算式 | 否决 | `code 4` 会算成 `0x26`（ES），静默改变语义——正是 BUG-018 那类缺陷的翻版 |

## 4. 影响面与兼容性

- **`bits 64`**：`push fs`/`pop fs`/`push gs`/`pop gs` 由报错变为
  `0F A0`/`0F A1`/`0F A8`/`0F A9`；`fs:`/`gs:` 操作数与前缀词变为可用。
  既有字节零变化（此前这些写法定然失败，不会产出字节）。
- **`bits 16`/`bits 32`**：`cpu 386` 及以上放行；`cpu 8086`/`286` 报
  `register 'fs' requires 80386 or later`。
- **`bits 16` + 默认 cpu（x86-64）**：放行（默认 cpu 含 i386）。
- **语言可见行为（破坏性）**：`fs:`/`gs:` 作顶层标签名由「可用」变为
  报错（D6）。仓内无实例，但对外部源码是行为变更，需在 `syntax-v0.1.md`
  §9.1 与 §9.7 写明。
- **数据层**：`regs.dat` +2 行（新增 1 列）、`insns.dat` +4 行；
  生成物 `lang_cpu_tables.h` 与 `lang_insn_tables.h` 重生成
  （助记符数 1042 → 1042 不变，形式数 2209 → 2213）。
- **诊断面**：新增 1 类文案 `register '%s' requires 80386 or later`。

## 5. 验证口径

1. **寄存器与板级**：`bits 16` + `cpu 386` 下 `mov ax, fs` = `8C E0`、
   `mov fs, ax` = `8E E0`、`mov ax, gs` = `8C E8`、`mov gs, ax` = `8E E8`；
   `mov word [bx], fs` = `8C 1F`。
2. **压栈**：`bits 16` + `cpu 386`：`push fs` = `0F A0`、`pop fs` = `0F A1`、
   `push gs` = `0F A8`、`pop gs` = `0F A9`；`bits 64` 同字节。
3. **段前缀**：`bits 16` + `cpu 386`：`mov ax, fs:[bx]` = `64 8B 07`、
   `mov ax, gs:[bx]` = `65 8B 07`；`fs movsb` = `64 A4`、`gs movsb` = `65 A4`
   （与 NASM 3.02 逐字节对照）。
4. **门控**：`cpu 8086`/`cpu 286` 下上述写法全部报
   `register 'fs' requires 80386 or later`；`cpu 386` 放行。
5. **标签名**：`fs: nop` / `gs: nop` 报 `label name 'fs' is a register`；
   `base: nop` + `.fs: nop` + `jmp .fs` = `90 90 EB FD`（局部豁免照旧）。
6. **回归**：`bits 64` 既有 Golden 零变化；`nasm_diff_8086`（299 例）
   与 `iced_check_8086`（276 例）不新增 mismatch；完整 ctest Debug/Release
   全通过。

## 6. 实施顺序

1. `tools/regs.dat` 与 `tools/gen_cpu_tables.py`（`cpu` 列与 `RegDef.cpu`），
   重生成 `lang_cpu_tables.h`。
2. `lang_asm.c`：`prefix_kind` 穷举 + `PFX_FS`/`PFX_GS`、`prefix_byte`
   两 case、`emit_seg_prefix` 显式表、`enc_insn_db` 入口的寄存器级检查。
3. `tools/insns.dat` 四条 `FIXED.0FA0/…` + `i386`，重生成
   `lang_insn_tables.h`。
4. 单测（寄存器/压栈/前缀/门控/标签名五组）；NASM 对拍逐字节核对。
5. 文档：`syntax-v0.1.md` §9.1（标签拒绝集合加 `fs`/`gs`）与 §9.7（段
   寄存器全集与 cpu 层级）、BUG-014 与 BUG-018 的遗留条目、受控文档 `+0.1`。
