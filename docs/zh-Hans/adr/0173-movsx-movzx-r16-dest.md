---
title: movsx / movzx 的 r16 目的形式
adr_id: ADR-0173
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0173 `movsx` / `movzx` 的 r16 目的形式

- **状态**：Accepted（2026-12-02T07:19:04+08:00 起草，
  2026-12-02T07:24:50+08:00 用户经选项卡片确认「按方案开工」；可以写实现代码）
- **日期**：2026-12-02
- **影响范围**：`tools/insns.dat`、`src/lang_asm.c`、生成表、`tests/`、`docs/`
- **相关**：ADR-0115（候选不等于缺陷）、ADR-0054（取证层级）、
  ADR-0003（生成物）、ADR-0122（x87 宽度词与缺省宽度偏离）、
  ADR-0167（`movsx` 宽度别名）

## 1. 背景与问题

TC-230/231/232 之后覆盖审计剩 14 条候选（NASM 接受、
tatum 拒绝），其中 4 条同源：

| 源码 | tatum 现状 |
| --- | --- |
| `movsx ax, bx` | `AS105`：operand 2 of 'movsx' must be a 8-bit general register |
| `movsxw ax, bx` | `AS105`：operand 1 of 'movsxw' must be a 32-bit or 64-bit general register |
| `movzx ax, bx` | `AS105`：operand 2 of 'movzx' must be a 8-bit general register |
| `movzxw ax, bx` | `AS105`：operand 1 of 'movzxw' must be a 32-bit or 64-bit general register |

根因有两处，都在数据/源码层，不是编码器能力不足：

1. `tools/insns.dat` 里 `movsx` 有 `gpr16,rm8`、`gpr32,rm16`、`gpr64,rm16`，
   但没有 **`gpr16,rm16`**；`movzx` 同形（`gpr16,rm8`、`gpr32,rm16`、
   `gpr64,rm16`，缺 `gpr16,rm16`）。
2. `src/lang_asm.c` 的宽度别名分支里有一段硬编码拒绝（约 8975 行），
   注释写「movsxw/movzxw 的 16 位目标：SDM 没有 r16,r/m16 形式」。
   这句断言**不成立**：SDM Vol.2B 的 MOVSX / MOVZX
   条目明确列出 `0F BF /r` = MOVSX r16, r/m16 与
   `0F B7 /r` = MOVZX r16, r/m16（16 位操作数尺寸，
   `66` 前缀选择）。NASM 手册附录 F 同样列出该形态，审计模板正是从那里生成的。

按 ADR-0054 的证据层级（硬件实测 > 手册 > 参考实现 > 解码器），
三方证据一致指向「这是真形式」，属 ADR-0115 意义上的真缺口。

## 2. 取证（NASM 3.02，`-f bin`）

探针 `temp/probe_movsx16.py`、`temp/probe_rest14.py`。

| 源码 | 字节 |
| --- | --- |
| `bits 64` `movsx ax, bx` | `66 0f bf c3` |
| `bits 64` `movzx ax, bx` | `66 0f b7 c3` |
| `bits 64` `movsxw ax, bx` | `66 0f bf c3` |
| `bits 64` `movzxw ax, bx` | `66 0f b7 c3` |
| `bits 64` `movsx ax, bl` | `66 0f be c3` |
| `bits 64` `movsx ax, word [rbx]` | `66 0f bf 03` |
| `bits 64` `movzx ax, word [rbx]` | `66 0f b7 03` |
| `bits 64` `movsx r8w, r9w` | `66 45 0f bf c1` |
| `bits 16` `movsx ax, bx` | `0f bf c3`（无 `66`） |
| `bits 32` `movsx ax, bx` | `66 0f bf c3` |
| `bits 64` `movsx ax, [rbx]` | 拒：invalid operand sizes |

要点：`66` 前缀随「模式默认操作数尺寸 ≠ 16」出现，
与既有 `gpr16` 形式（`movsx ax, bl` = `66 0f be c3`）
的规则完全一致；`movsxw`/`movzxw` 只是把**源**宽度固定成 2 的源码层别名，
字节与 `movsx ax, bx` 相同。裸内存 `movsx ax, [rbx]`
在 NASM 侧同样被拒（rm8 与 rm16 两种源都可能），说明本批不需要放宽宽度推断。

## 3. 设计决策

**D1 — 加两条数据行，位置紧贴同助记符现有形式。**

```text
movsx       gpr16,rm16        GPR.0F:BF/r              i386
movzx       gpr16,rm16        GPR.0F:B7/r              i386
```

生成器要求同一助记符的形式相邻：`movsx` 插在 `gpr16,rm8` 之后、
`gpr32,rm16` 之前；`movzx` 同位置。三档目的宽度（16/32/64）
因此按「8 位源块 + 16 位源块」两段排列，行序语义不变（INV-04）。

**D2 — 删掉 `lang_asm.c` 里的硬编码拒绝。** 那段代码的前提（SDM 无该形式）
已被 §2 推翻；保留它会让「数据表有形式、汇编器却拒」自相矛盾，
也会让 `movsxw`/`movzxw` 这两个别名继续报错。
删除后 `movsxw ax, bx` 走别名改写（源宽固定 2）→ 落到新行 `gpr16,rm16` → 与 NASM 同字节。
别名分支里其余校验（内存源宽度改写、`AS120` 尺寸不匹配）保持不动。

**D3 — 反汇编预期自动修复，但要单列往返用例。
** 现状 `66 0f bf c3` 在第一趟（按 `width_ok` 严格比对）
没有 `gpr16,rm16` 行可命中，落到第二趟（把 `66` 当纯前缀）匹配 `gpr32,rm16`，
输出 `movsx eax, bx`——重编得到 `0f bf c3`，**往返断裂**。
新行补上后第一趟即以 `width_ok(2)` 命中，输出 `movsx ax, bx`。
这是本批顺带修掉的缺陷，必须进往返用例（`66 0F BF C3` 与 `0F BF C3` 两向都要测）。

**D4 — 裸内存仍要求显式宽度词。** `movsx ax, [rbx]` 继续报 `AS119`：
加了 `rm16` 之后目的 16 位有两种源宽可用，
必须显式 `byte`/`word`。与 NASM 的拒收口径一致（NASM 报
invalid operand sizes），不引入「按目的宽度猜源宽度」的推断。

**D5 — 审计预期 14→10。** 四条候选关闭；两侧成功 1264→1268。
不新增助记符、不新增能力键；形式数 3529→3531。

**D6 — 不动相邻三族。** 同批剩余候选分三类，本批不碰：
`cvtsi2s*`/`vcvtsi2s*` 的内存无宽度缺省（与 ADR-0122 D6 的「不跟随 NASM 的 32 位缺省」
是同一口径问题，须单独决策）；x87 `fiadd`/`ficom` 的缺省宽度（已登记偏离）；
`bswap ax` / `lea eax,1` /`movabs eax,1`
/ `jmpe` 四条 NASM 特例（逐条另案取证：前三条是 NASM 的放宽或改写，
`jmpe` 是真指令 `0F 00 /6`，需单独评估）。

## 4. 被否决的方案与理由

- **只加数据行、保留汇编器拒绝**：`movsx ax, bx` 会通过而
  `movsxw ax, bx` 仍被硬编码拦下，两者字节相同却一收一拒，自相矛盾。
- **只删硬编码、不加数据行**：
  `movsxw ax, bx` 会退化成「operand 2 must be 8-bit」的误导报错，问题没解决。
- **把 `movsx ax, bx` 改写成别的等价编码**（如经 `xchg` 或改用 32 位目的再截断）：
  字节与 NASM 不符，破坏逐字节对拍判据。
- **按目的宽度自动推断内存源宽度**（`movsx ax, [rbx]` 取 word）：
  NASM 本身也不这么做，且会与既有 `AS119` 的显式宽度约定冲突。
- **把四族并成一批**：`cvtsi2s*` 一族要改「缺省宽度」
  政策（与 ADR-0122 D6 正面冲突），混批会让红/绿阶段无法定位失败层。

## 5. 负面后果

- 形式数 +2，生成表 `lang_insn_tables.h` 的 `first_form` 之后整体位移，
  diff 规模由生成器决定，须以 `gen_insn_tables.py --check` 确认。
- `AS119` 的提示文案由「最佳候选」的 `size_hint` 单值给出，
  `movsx ax, [rbx]` 之后仍只提示 `add byte`，
  而 `word` 也可接受。文案改进属 L0，另案处理，不在本批改判据。
- `movsx`/`movzx` 的目的 16 位形式在 32/64 位模式下会发 `0x66`；
  若有既有 golden 用例覆盖这两个助记符的 66 形态，
  文本可能变化，须在实施时逐条核对而不是改 golden 迁就。

## 6. 复审触发条件

- 若以后发现 `movsxd r16, r/m16`（`63 /r` 的 16 位操作数形态）
  确有编码，需另开 ADR：
  `63 /r` 在传统模式下是 `ARPL r/m16, r16`，与本批不同族。
- 若 `AS119` 改为枚举全部可接受宽度词，§5 第二条的两个文档说明要同步。
- 若审计模板升级后 `movsx ax, bx` 不再出现（TEMPLATE_VERSION 变化），
  需重新确认候选集合再判断本批是否仍然成立。

## 7. 验证方式

- 红阶段：先加 `tc233-*` 矩阵正例与 `test_lang_asm.c`
  /`test_lang_disasm.c` 用例，确认四条仍失败、
  `66 0F BF C3` 仍解成 `movsx eax, bx`。
- 绿阶段逐字节期望：§2 表全部行；另加 `movsx ax, byte [rbx]` `66 0f be 03`、
  `movzxw ax, word [rbx]` `66 0f b7 03`。
- 负例：`movsx ax, [rbx]`（`AS119`）、`movsxw ax, bl`（`AS120`）、
  `movsx ax, eax`（宽度不符）、`bits 32` 下的 `r8w` 写法。
- 往返：`66 0F BF C3` ↔ `movsx ax, bx`、`0F BF C3` ↔
  `movsx eax, bx`、`66 0F B7 C3` ↔ `movzx ax, bx`。
- 门禁：生成物 `--check`、审计 `--check`（候选 14→10）、
  Debug/Release CTest 284/284 且 0 warning、
  三判据不退化、文档门禁与 `git diff --check`。
- 红阶段实测：8 项汇编失败、16 项反汇编失败（其中两条是 `66 0F BF C3`
  / `66 45 0F BF C1` 的往返断裂）、9 条矩阵不符。
- 绿阶段实测：`test_lang_asm` 12949→**12981**、
  `test_lang_disasm` 8023→**8090**；矩阵 1330→**1340**（1316 `same`、
  1320 条 NASM 通过、不符 0）；审计 1264/14/599→**1268/10/599** 且 `--check` 一致；
  形式 3529→**3531**、`insns.dat` 4302→**4307** 行、
  助记符 1713 与能力键 103 不变；
  诊断调用点 882→**881**（删掉一处 `AS105` 调用点，覆盖率仍 100%）、诊断码仍 505。
- 实施期一并翻转两条同源错误的旧断言：`movzx ax, ax`（NASM 编 `66 0F B7 C0`，
  同宽扩展无意义但编码合法）与 `movsxw`/`movzxw ax, bx`（正是本 ADR 要修的那条）。
  两处注释都引用了「SDM 无该形式」这一错误前提。
