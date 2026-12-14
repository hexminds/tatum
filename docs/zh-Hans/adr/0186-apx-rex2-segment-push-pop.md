---
title: APX 批次十三：push/pop 段寄存器（fs/gs）的 REX2 支持
adr_id: ADR-0186
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0186 APX 批次十三：`push`/`pop` 段寄存器（fs/gs）的 REX2 支持

- **状态**：Accepted（2026-12-02 用户要求「继续开发」；
  范围取 [`development-status.md`](../development-status.md)「下一步」
  第 1 项与 ADR-0185 D5 的既有留白 = 本 ADR D1–D4 与 TC-248）
- **日期**：2026-12-02
- **影响范围（确认后）**：`tools/insns.dat`、`tools/gen_insn_tables.py`、
  `src/lang_insn_tables.h`（重生成）、`src/lang_asm.c`、
  `src/lang_disasm.c`、`tests/`、`docs/`
- **相关**：ADR-0185 D5（留白清单）、ADR-0181（传统 push/pop 的 REX2）、
  ADR-0182 D2/D3（M0=1 的 0F 映射）、ADR-0177 D2/D4（`R2OK` 与匹配过滤）、
  ADR-0017（fs/gs 的 push/pop 编码）、ADR-0002（行序）

## 1. 背景与问题

ADR-0185 D5 把 `push`/`pop` 的段寄存器继续留白。当前表现：

- `{rex2} push fs` 报 `AS105`（`push` 的 R2OK 行只有
  gpr16/gpr64/m16/ m64，`FIXED` 段寄存器行没有 `r2ok`）；
- 反汇编 `D5 80 A0` 一类字节只能退 `db`。

NASM 3.02 全部接受 fs/gs 的 REX2 写法，
字节就是「同一传统形式换 REX2 前缀」。es/cs/ss/ds 在长模式本就不可编码，
NASM 在 64 位与 32 位都拒绝 `{rex2} push es`。

## 2. 取证（NASM 3.02，`-f bin`，`bits 64`）

payload 位序：
`M0=0x80 | R4=0x40 | X4=0x20 | B4=0x10 | W=0x08 | R3=0x04 | X3=0x02 | B3=0x01`。

| 源码 | 字节 | 说明 |
| --- | --- | --- |
| `{rex2} push fs` | `D5 80 A0` | M0=1，W=0 |
| `{rex2} pop fs` | `D5 80 A1` | M0=1，W=0 |
| `{rex2} push gs` | `D5 80 A8` | M0=1，W=0 |
| `{rex2} pop gs` | `D5 80 A9` | M0=1，W=0 |
| `{rex2} push es` | 拒绝 | 64 位与 32 位均拒绝 |

结论：FIXED 形式 `0F A0/A1/A8/A9` 只换前缀；
0F 映射由 payload 的 M0 位表达，固定字节流里不再出现 `0F`；W 恒 0，R/X/B 全 0。

## 3. 决策

**D1 — 四行加 `R2OK`。
** `push fs`/`push gs`/`pop fs`/`pop gs`
的编码规格改为 `FIXED.R2OK.0FA0/0FA8/0FA1/0FA9`。
es/cs/ss/ds 的七行保持原样（`n64`，长模式拒绝）。
`R2OK` 形式数 201→**205**，形式总数 3853 不变，助记符 1713 不变。

**D2 — 生成器把 `R2OK` 扩展为 FIXED 前缀旗标。
** `ENC_FIXED_RE` 的前缀组加入 `R2OK`；
FIXED 解析分支据此置 `InsnForm.r2ok`。校验：`R2OK` 的固定字节必须以操作码开头，
不能以 `0x66`/`0xF2`/`0xF3` 或 `0x40..0x4F`（REX）
开头——否则 payload 的 M0 与固定字节的「首个操作码」判定会错位。
`InsnForm.r2ok` 的注释由「kind=4」扩展为「kind=4/2」。

**D3 — 汇编器在 FIXED 发射路径加一个 REX2 分支。
** `{rex2}` 预检与匹配过滤已保证只有 `r2ok` 的 FIXED 形式能走到 `kind == 2`。
发射顺序保持「`66`（若有）→ `D5` → payload → 固定字节」：
payload = `0x80`（`fix[0] == 0x0F`）
或 `0x00`；固定字节跳过开头的 `0F`。两趟走同一段，长度一致。

**D4 — 反汇编器在 `render_kind2()` 接受 REX2。
** `parse_rex2()` 已解出 `c->rex2`/`c->rex2_payload`/`c->map`；
外层候选过滤只放行 `f->r2ok`。`render_kind2()` 需：
允许合成 REX（`c->rex2` 时不再因 `c->rex >= 0` 拒绝）、
按 `fixed_split()` 得到的 map 校验 payload 恰为 `0x80`/`0x00`、
文本前补 `{rex2} `。非 REX2 的 `0F A0` 路径字节与文本零变化。

## 4. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 给 es/cs/ss/ds 也标 `R2OK` | 这四行 `n64` 在长模式本就不可用，NASM 也拒绝；标了会制造不可达或非法接受面。 |
| 复制 REX2 专用数据行 | 同操作码、同操作数，只差前缀；复制会改形式数并失去行序复用（ADR-0177 D1 同理）。 |
| 手改 `src/lang_insn_tables.h` | 违反 INV-02，生成物只能重新生成。 |
| 反汇编继续对这批字节退 `db` | 汇编器已能发出这些字节，退 `db` 会破坏「产物可重编」的往返判据。 |
| 把 `R2OK` 只当 GPR 旗标、另造 FIXED 专用旗标 | 语义同为「该传统形式支持 REX2 前缀替换」，另造旗标只会扩大生成器与 C 侧的分支面。 |

## 5. 后果

**正面**

- `push`/`pop` 的 fs/gs 接受 `{rex2}`，NASM 写法可直接汇编；
- 反汇编把 `D5 80 A0/A1/A8/A9` 解成可重编文本；
- 段寄存器留白清空，
  REX2 的小形状只剩 32 位 EGPR 地址与 `bt` 族 APX EVEX/NF。

**负面**

- `R2OK` 从「仅 GPR」扩大到「GPR 或 FIXED」，生成器与注释需要同步口径；
  FIXED 的 `R2OK` 还有「必须以操作码开头」的额外校验；
- 反汇编原先按 `db` 输出的这批字节会变成指令文本，
  既有 Golden/测试若登记过需同步。

## 6. 复审触发条件

- SDM/NASM 后续版本改变段寄存器 push/pop 的
  REX2 编码或允许 es/cs/ ss/ds 的 REX2 形状；
- `0x67` 的 32 位 EGPR 地址或 `bt` 族 APX EVEX/NF 形状另开批次；
- 反汇编对 `D5 80 A0` 一类字节的候选过滤或渲染规则变化。

## 7. 依据

- 留白：ADR-0185 D5、ADR-0184 D6、ADR-0183 D5。
- 机制：`tools/insns.dat` 的 FIXED 规格与 `R2OK`；`tools/gen_insn_tables.py`
  的 `ENC_FIXED_RE`；`src/lang_asm.c` 的 `kind == 2` 发射；
  `src/lang_disasm.c` 的 `render_kind2()` / `fixed_split()` /
  `parse_rex2()`。
- 既有编码：ADR-0017（fs/gs 段寄存器与 `0F A0/A8`）；
  M0=1 的 0F 映射：ADR-0182 D2/D3。
- 取证：NASM 3.02 `-f bin` 实测（`temp/` 探针，不入库）。
