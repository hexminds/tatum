---
title: APX 批次四：`{rex2}` 与 EGPR 自动选择（前缀模式与 R2OK 行标志）
adr_id: ADR-0177
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0177 APX 批次四：`{rex2}` 与 EGPR 自动选择

- **状态**：Accepted（2026-12-02 起草；同日用户经选项卡片确认「确认，
  开工」，授权范围 = 本 ADR D1–D8 与 TC-239 的设计方案）
- **日期**：2026-12-02
- **影响范围（确认后）**：`tools/insns.dat`、`tools/gen_insn_tables.py`、
  `src/lang_insn_tables.h`（重生成）、`src/lang_asm.c`、
  `src/lang_disasm.c`、`src/diag_codes.def`、`tests/`、`docs/`
- **相关**：ADR-0174（APX `add` 首批与批次划分 D7）、ADR-0175（批次二与 §6）、
  ADR-0176（批次三与 §6）、ADR-0172（EGPR 与 REX2 payload）、
  ADR-0171（REX2 kind=12）、ADR-0054（取证层级）、ADR-0002/0003（行序与生成物）

## 1. 背景与问题

ADR-0174 §6 / ADR-0175 §6 / ADR-0176 §6 把 `{rex2}`
与 EGPR 自动选择列为 **批次四**，并登记了一条独立缺陷：
`add rax, r16` 当前被静默截断成 `add rax, r8`。实测还发现同一缺陷不止 `add`：

| 源码（`bits 64`） | tatum 现状 | NASM 3.02 |
| --- | --- | --- |
| `add rax, r16` | `4C 01 C0`（=`add rax, r8`） | `D5 48 01 C0` |
| `add r16, rax` | `49 01 C0`（=`add r8, rax`） | `D5 18 01 C0` |
| `mov rax, r16` | `4C 89 C0` | `D5 48 89 C0` |
| `push r16` | `41 50` | `D5 10 50` |

根因是传统 GPR 路径只取 `code & 7` 发 ModRM、REX 只有一位扩展位；
EGPR 的 bit4 无处可放。ADR-0172 D7 只在**内存基址/变址**处拦下（`AS264`），
寄存器操作数仍会静默编成低 16 个寄存器。

`{rex2}` 目前完全未识别（报 `AS122`），`add {rex2} rax, rbx` 被拒。

## 2. 上游依据与实测字节

判据：NASM 3.02 `-f bin`（`bits 64`）
逐字节实测，探针 `temp/probe_rex2*.asm`（不入库）。
取证层级按 ADR-0054，无硬件实测，字节契约以 NASM 为准。

**REX2 前缀格式**（`D5 <payload> <opcode...>`）：
payload 位定义为 `M0(bit7) R4(6) X4(5) B4(4) W(3) R3(2) X3(1) B3(0)`，
与 REX 的 `W R X B` 在低 4 位对齐；`M0=1` 表示 0F 映射。66 前缀在 `D5` **之前**。

**`add` 的 REX2 形状**（全部与同一传统形式同操作码，只换前缀）：

| 源码 | NASM 3.02 | 说明 |
| --- | --- | --- |
| `add {rex2} rax, rbx` | `D5 08 01 D8` | 等价 `add rax, rbx` 的 `48 01 D8` |
| `{rex2} add rax, rbx` | `D5 08 01 D8` | 装饰符两种位置等价 |
| `add rax, r16` | `D5 48 01 C0` | EGPR 自动 REX2；R4=1 |
| `add r16, rax` | `D5 18 01 C0` | B4=1 |
| `add {rex2} r16, r17` | `D5 58 01 C8` | R4+B4+W |
| `add {rex2} ax, bx` | `66 D5 00 01 D8` | 66 在 D5 前，W=0 |
| `add {rex2} al, bl` | `D5 00 00 D8` | 8 位走 `00` |
| `add {rex2} ax, 0x1234` | `66 D5 00 05 34 12` | 累加器 `05/f+iw` |
| `add {rex2} eax, 0x12345678` | `D5 00 05 78 56 34 12` | 累加器 `05/f+id` |
| `add {rex2} rax, 0x1234` | `D5 08 05 34 12 00 00` | 累加器 `05/f+id` |
| `add {rex2} rcx, 0x7f` | `D5 08 83 C1 7F` | `83/ibs` 择优仍生效 |
| `add {rex2} rcx, 0x80` | `D5 08 81 C1 80 00 00 00` | 放不进 imm8 走 `81/iz` |
| `add {rex2} qword [rax], 1` | `D5 08 83 00 01` | 内存目的 |
| `add {rex2} rax, [rbx]` | `D5 08 03 03` | 寄存器目的 |
| `add {rex2} rax, [rbx+8]` | `D5 08 03 43 08` | disp8 不压缩 |
| `add {rex2} add 的 8 位内存` | `D5 00 80 00 01` | 裸内存按 NASM 方言缺省规则 |

**其它族与边界**（用于界定留白，不在本批实现）：

| 源码 | NASM 3.02 | 本批口径 |
| --- | --- | --- |
| `{rex2} imul rax, rbx` | `D5 88 AF C3` | M0=1（0F 映射）→ 留白，解码退 `db` |
| `{rex2} mov rax, rbx` | `D5 08 89 D8` | 非 `add` 族 → 留白；`mov rax, r16` 报错 |
| `{rex2} push rax` | `D5 00 50` | 与 `pushp rax`（`D5 08 50`）靠 W 区分；本批不解码 |
| `add rax, [r16]` | `D5 18 03 00` | EGPR 内存仍按 ADR-0172 D7 报 `AS264` |
| `add {rex2} {evex} rax, rbx` | 拒绝 | 报新诊断（冲突装饰符） |
| `add {rex2} {nf} rax, rbx` | 拒绝 | `{nf}` 隐含 EVEX，同样冲突 |
| `bits 32` 下的 `{rex2}` | 拒绝 | 报新诊断（仅 64 位） |
| `add {rex2} ah, al` | 拒绝（high byte） | 沿既有 `AS166` |
| `add {rex2} spl, bpl` | `D5 00 00 EC` | REX2 本身即可用低 8 位新名字 |

**与 ADR-0175 §6 的字节口径冲突（记录，不径改旧 ADR）**：
ADR-0175 §6 把 `add rax, r16` 的目标写成 `D5 18 03 C0`（`03/r` 的读方向）。
但 tatum 的 `add rax, rbx` 既有首选是 `01/s`（`48 01 D8`），
NASM 对 `add rax, r16` 也给 `D5 48 01 C0`。按 ADR-0002（行序即语义）
与 ADR-0054（字节以 NASM 为准），本 ADR 采用 `D5 48 01 C0`；旧 ADR 冻结不改，差异在此登记。

## 3. 决策

**D1 — REX2 是前缀替换，不新增数据形式。** REX2 与 REX 同操作码、
同 ModRM、同立即数形状，只换前缀字节。故不复制 `add` 的 11 条传统行，
也不新增编码种类；`insns.dat` 的形式数保持 3561。
选择规则只决定「用哪种前缀」，不参与行序竞争。

**D2 — 新增行标志 `R2OK`，只标 `add` 的 11 条传统 GPR 行。
** `GPR.R2OK.NONE:...` 由生成器写入 `InsnForm.r2ok`。
`{rex2}` 或 EGPR 只在 `r2ok` 形式上可达；
未标记的形式一律不接受 REX2（D7 报错）。这与 INV-03 一致：哪些形式支持 REX2 仍由数据表声明。

**D3 — 新增语句级选择装饰符 `{rex2}`。
** 与 `{evex}`/`{nf}` 同一通道（`head_prefix_at` 新增位 8），
两种位置（语句头、紧邻助记符之后）与两种方言都接受，反汇编输出可被默认方言重编。与 `{evex}`（含 `{nf}`）
**互斥**；只在 `bits 64` 可用；显式 `{rex2}` 要求 `cpu apx` 能力。

**D4 — 形式选择规则。**
- `enc_rex2`：只允许 `r2ok` 且 `nops` 匹配的形式；无此类形式报新诊断。
- 出现 EGPR（GPR 操作数 `code >= 16`）且未显式 `{evex}`/`{nf}`：
  跳过所有「非 EVEX 且非 `r2ok`」的形式，让同签名的 `r2ok` 传统行接住；
  EVEX 三操作数形式仍可命中（EGPR 走 map4 的 P0/P2 扩展位）。
- 无装饰符、无 EGPR：行为与字节完全不变（`add rax, rbx` 仍 `48 01 D8`）。
- 装饰符过滤后若存在同个数但无可用形式，必须显式报错，
  不能落到 `expect_nops` 的静默零字节路径（BUG-021 同类）。

**D5 — 编码：REX 换成 D5 payload。** `emit_gpr_form()` 在
`enc_rex2 || 有 EGPR` 时：
1. 仍用 `build_rex()` 做 high-byte 校验与 W 判定，但不发 `0x40|…`；
2. 66 前缀照旧在 `D5` 之前发射；
3. payload 按 `W/R4/R3/X4/X3/B4/B3` 从 `reg_field`、`rm`、`MemEnc` 取位；
4. REX2 存在即等价于 REX「需要」，故 high-byte 操作数一律 `AS166`；
5. EGPR 只支持 `width == 8`（`regs.dat` 只注册 r16–r31 的 r64 名字）。

**D6 — 反汇编按通用 REX2 解码，且只认 `r2ok` 形式。**
- `parse_rex2()` 从「仅 08/09/18/19 + 50–5F」扩到通用 payload：
  合成 `c->rex = 0x40 | W/R3/X3/B3`，`c->ext4_r/ext4_x` 承载 R4/B4，
  沿用既有 `decode_modrm()`；本批只接受 `M0 == 0`（0F 映射留白）。
- 桶分类：通用 REX2 走 class 0（传统桶）；操作码 `50–5F` 且 payload `W=1`、
  其余扩展位为 0 时走 class 4（`pushp`/`popp` 的 kind 12）。
- 候选过滤：REX2 下只有 `r2ok` 形式与 kind 12 可参与；
  内存操作数若带 `B4/X4`（EGPR 基址/变址）直接退 `db`，不发不可重编文本。
- 渲染：`render_reg_or_mem()` 在 `c->rex2` 时走 `render_reg_apx()`；
  kind 4 的 REX2 文本**恒带 `{rex2} ` 前缀**（即使操作数全是 r0–r15），
  保证重编字节不变；kind 12 的 `pushp`/`popp` 不加装饰符（语义本身即 REX2）。
- `render_kind12()` 追加 payload 形状校验，
  避免把 `D5 00 50`（REX2 `push rax`）误渲染成 `pushp`。

**D7 — 非 `add` 的 EGPR 一律报错，不再静默截断。** `mov rax, r16`、
`push r16`、`jmp r16` 等未标 `R2OK` 的形式收到 GPR
`code >= 16` 时报新诊断（「需要 APX REX2 形式」），绝不发 `r8` 的字节。
这些指令族的 REX2 支持留待后续 ADR；本批不把它们加入 `R2OK`。
`add rax, r16` 自动走 REX2（D4/D5），是唯一新增的 EGPR 正例。

**D8 — 诊断与留白。**
- 新增 4 个诊断码：`{rex2}` 无对应形式、`{rex2}` 与 `{evex}`/`{nf}` 冲突、
  `{rex2}` 非 64 位模式、EGPR 无 REX2 形式（编号按 `AS267` 起顺延）。
- 留白：M0/0F 映射的 REX2、EGPR 作内存基址/变址（仍 `AS264`）、
  `mov`/`push`/`jmp` 等族的 REX2、`{rex2}` 与 `{vex}` 的组合语义。

## 4. 被否决的方案与理由

- **为 `add` 复制 11 条 REX2 数据行（新 kind）**：
  REX2 与 REX 只差前缀，复制行会让形式数、审计计数、生成物 diff 全部变化，
  且每种形状（累加器、`ibs`/`iz` 择优、内存）都要再对齐一次；前缀替换让这些规则自动复用。
- **把 `R2OK` 做成全局（所有 GPR 形式）**：
  `mov`/`push`/`jmp` 的 REX2 形状需要额外的 opcode+rd 与分支处理，
  范围超出批次四；先用行标志把能力限定在 `add`，后续按族扩张。
- **EGPR 出现时继续传统编码（只报 warning）**：
  会发出 `r8` 的字节，属于 INV-01 明令禁止的静默错码。
- **反汇编不输出 `{rex2}`（跟随 ndisasm）**：
  `D5 08 01 D8` 重编会变成 `48 01 D8`，破坏 ADR-0174 D6 的往返约束。

## 5. 负面后果

- `InsnForm` 新增 `r2ok` 字段，生成表整体重写；所有形式的初始化行都会变化，
  生成物 diff 较大（但语义只有 `add` 11 行置 1）。
- `emit_gpr_form()` 是共用路径，前缀分支影响所有 kind 4
  形式的**判定**（实际发射只在 `enc_rex2`/EGPR 时变化）；需要全量回归确认既有字节零变化。
- 反汇编 `parse_rex2()` 放宽后，
  64 位模式下原本 `db` 的 `D5 xx yy` 会参与候选；
  靠 `r2ok` 过滤与 `M0=0` 限制控制影响面，但仍需 fuzz/往返用例确认不会误认。
- `{rex2}` 恒输出会让反汇编文本比 NASM 多一个装饰符；
  这是往返约束的必要代价，需在 `syntax-v0.1.md` §9.7 登记。

## 6. 验证方式

- **红阶段**：`add {rex2} rax, rbx`（`AS122`）、`add rax, r16`（静默错码 `4C 01 C0`）、
  `mov rax, r16` / `push r16`（静默错码）全部先固化现状。
- **绿阶段逐字节**：§2 表全部 `add` 行与 NASM 相同；另加 `add {rex2} r8, r9`、
  `add {rex2} [r8], rbx`、`add {rex2} rcx, strict ...` 的边界；
  `add rax, rbx` 仍 `48 01 D8`。
- **负例**：`{rex2}` + `{evex}`/`{nf}`、`bits 32` 的 `{rex2}`、
  `add {rex2} ah, al`（`AS166`）、`add rax, [r16]`（`AS264`）、
  `mov rax, r16` / `push r16`（新 EGPR 诊断）。
- **往返**：`D5 08 01 D8` ⇄ `{rex2} add rax, rbx`、
  `D5 48 01 C0` ⇄ `{rex2} add rax, r16`、
  `66 D5 00 05 34 12` ⇄ `{rex2} add ax, 0x1234`、
  `D5 08 83 C1 7F` ⇄ `{rex2} add rcx, 0x7f`，
  重编字节一致；`D5 00 50` / `D5 88 AF C3` 仍退 `db`。
- **门禁**：生成器 `--check`、`check_insn_tables.py`、
  审计 `--check`（形式数不变）、Debug/Release 全量 CTest、
  0 warning、三判据不退化、文档门禁与 `git diff --check`。
- **实测后回填**：`test_lang_asm`
  /`test_lang_disasm` / 矩阵用例数、诊断码总数与覆盖调用点。

## 7. 与既有 ADR 的关系

- **ADR-0174 §6 / ADR-0175 §6 / ADR-0176 §6**：本 ADR 落地其批次四；
  `{evex}`/`{nf}`/`NFOK`/`SEL`/`NOOPT` 语义不变。
- **ADR-0172**：REX2 payload 位定义与 EGPR 门控沿用；
  D7 的 `AS264` 继续拦住 EGPR 内存基址/变址。
- **ADR-0171**：kind 12（`pushp`/`popp`）保持原路径；
  本批只把解码入口从「固定 payload」放宽为「通用 REX2 + kind 12 形状校验」。
- **ADR-0002/0003**：不新增形式、不改行序；生成物一律重生成。
