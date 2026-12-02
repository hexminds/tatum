---
card_id: TC-242
title: P21 批次七：APX `mov`/`jmp`/`call` 的 REX2 扩面
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-02
related_adr: [ADR-0180, ADR-0177, ADR-0178, ADR-0171, ADR-0172]
related_task: [P21 §12]
related_inv: [INV-01, INV-02, INV-03, INV-04]
---

# TC-242 APX `mov`/`jmp`/`call` 的 REX2 扩面

## 状态

Draft（2026-12-02 起草；范围经用户选项卡片选定「REX2 扩面：mov/jmp/call」）
Confirmed（2026-12-02 用户确认「确认开工」；ADR-0180 同时置 Accepted，可以写实现代码）

## 目标

按 ADR-0180 D1–D5 把 `R2OK` 扩到 `mov` 的 12 条传统 GPR 行与
`jmp`/`call` 的 `rm64` 两行，并补齐随之暴露的编码器/反汇编路径：

- `{rex2} mov rax, rbx` = `D5 08 89 D8`、`mov rax, r16` = `D5 48 89 C0`；
- `{rex2} jmp rax` = `D5 00 FF E0`、`jmp r16` = `D5 10 FF E0`、
  `{rex2} call rax` = `D5 00 FF D0`；
- `mov r16, 1` = `D5 10 B8 01 00 00 00`（`idz` 零扩展形状，W=0）；
- elf64 的 `mov r16, sym` = `D5 18 B8` + 8 字节字段 + `R_X86_64_64`；
- 反汇编 `D5 10 B8 …` 输出可重编文本，且 `D5` 前缀一律带 `{rex2}`。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01–INV-04）
- 设计章节：`docs/design-insn-tables.md`（`R2OK`、行序、生成物）、
  `docs/syntax-v0.1.md` §9.6/§9.7
- ADR：ADR-0180（本批，须 Accepted）、ADR-0177（REX2 机制与留白）、
  ADR-0178（`R2OK` 扩面先例）、ADR-0171/0172（payload 与 EGPR）、
  ADR-0032 D1（`mov r64, imm32` 零扩展短形式）
- 取证：NASM 3.02 `-f bin` / `-f elf64` 实测（`temp/probe_rex2_mov.py`、
  `temp/probe_rex2_mov2.py`、`temp/probe_rex2_mov_elf.py`，不入库）

## 变更级别与理由

L2：改变用户可见编码（`mov`/`jmp`/`call` 接受 `{rex2}` 与 EGPR），并
新增反汇编 `idz` 解码路径；按 `change-control.md` §1 必须有 Accepted 的
ADR。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `tools/insns.dat`：14 行加 `R2OK`（D1 表）；不新增形式。
- `src/lang_asm.c`：`emit_gpr_form()` 的 elf64 `mov r64, sym` 特例在
  `a->enc_rex2 || reg->code >= 16` 时发 `D5` + payload（W=1、B3/B4），
  其余路径不变。
- `src/lang_disasm.c`：`render_kind4()` 的 `/o` 寄存器号补 payload.B4；
  `imm_len()` 增加 `case 10 → 4`；`render_kind4()` 对
  `f->imm == 10 && c->rex2` 跳过 `width_ok(8)`，改判无 `0x66`、无 `REX.W`。
- `src/lang_insn_tables.h`：由 `tools/gen_insn_tables.py` 重生成，不手改。
- `tests/unit/test_lang_asm.c`：新增 `mov`/`jmp`/`call` 的 REX2 字节用例、
  EGPR 用例与负例。
- `tests/unit/test_lang_disasm.c`：新增 `D5` 解码与往返用例（含
  `D5 10 B8`、`D5 80 22 C0` 退 `db`、`D5 10 FF 20` 退 `db`）。
- `tests/unit/test_lang_obj.c`：elf64 `mov rax, sym` / `mov r16, sym` 的
  REX2 字节与 `R_X86_64_64` 重定位断言。
- `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc242-*`；`gap` 至少
  登记 `mov [r16], rax`（`AS264`）、`mov ds, r16`（`AS269`）、
  `{rex2} jmp rel`（诊断码见实测）。
- 文档：ADR-0180 与 ADR 索引、`syntax-v0.1.md` §9.6/§9.7、
  `design-insn-tables.md`、`development-status.md`、`development-log.md`、
  本卡与交接记录。

### 2. 取向

- 继续把 REX2 视为前缀替换：行序、立即数择优、`idz` 的 W=0 全部复用。
- `R2OK` 是唯一能力声明；未标行的 EGPR 仍走 `AS269`、`{rex2}` 仍走
  `AS267`（`jmp rel` 除外，见 D4）。
- 反汇编 `idz` 文本用 64 位寄存器名（EGPR 只注册 r64 名字），重编走
  同一条 `idz` 行；不新增 `r16b/w/d`。
- elf64 符号路径的 `movabs` 字节形态保持不变，只在 REX2 时换前缀。

### 3. 字节契约（NASM 3.02 实测，`bits 64`）

| 源码 | 字节 |
| --- | --- |
| `{rex2} mov rax, rbx` | `D5 08 89 D8` |
| `{rex2} mov ax, bx` | `66 D5 00 89 D8` |
| `{rex2} mov al, bl` | `D5 00 88 D8` |
| `{rex2} mov r8b, r9b` | `D5 05 88 C8` |
| `{rex2} mov r8w, r9w` | `66 D5 05 89 C8` |
| `mov rax, r16` | `D5 48 89 C0` |
| `mov r16, rax` | `D5 18 89 C0` |
| `{rex2} mov rax, [rbx]` | `D5 08 8B 03` |
| `{rex2} mov [rbx], rax` | `D5 08 89 03` |
| `{rex2} mov rax, [rbx+8]` | `D5 08 8B 43 08` |
| `{rex2} mov rax, [rbx+0x1000]` | `D5 08 8B 83 00 10 00 00` |
| `mov r16, [rbx]` | `D5 48 8B 03` |
| `{rex2} mov al, 1` | `D5 00 B0 01` |
| `{rex2} mov ax, 1` | `66 D5 00 B8 01 00` |
| `{rex2} mov eax, 1` | `D5 00 B8 01 00 00 00` |
| `{rex2} mov r8d, 1` | `D5 01 B8 01 00 00 00` |
| `{rex2} mov rax, 1` | `D5 00 B8 01 00 00 00` |
| `mov r16, 1` | `D5 10 B8 01 00 00 00` |
| `mov r16, 0xffffffff` | `D5 10 B8 FF FF FF FF` |
| `{rex2} mov rax, -1` | `D5 08 C7 C0 FF FF FF FF` |
| `mov r16, -1` | `D5 18 C7 C0 FF FF FF FF` |
| `{rex2} mov rax, 0x1122334455667788` | `D5 08 B8 88 77 66 55 44 33 22 11` |
| `mov r16, 0x1122334455667788` | `D5 18 B8 88 77 66 55 44 33 22 11` |
| `{rex2} mov qword [rax], 1` | `D5 08 C7 00 01 00 00 00` |
| `{rex2} mov byte [rax], 1` | `D5 00 C6 00 01` |
| `{rex2} jmp rax` | `D5 00 FF E0` |
| `jmp r16` | `D5 10 FF E0` |
| `{rex2} jmp [rax]` | `D5 00 FF 20` |
| `{rex2} call rax` | `D5 00 FF D0` |
| `call r16` | `D5 10 FF D0` |
| `{rex2} call [rax]` | `D5 00 FF 10` |

elf64（`-f elf64`）：`{rex2} mov rax, sym` = `D5 08 B8` + 8 字节字段，
`mov r16, sym` = `D5 18 B8` + 8 字节字段，重定位类型仍为
`R_X86_64_64`。

### 4. 被否决的方案与理由

- **复制 REX2 数据行**：见 ADR-0180 §3，形式数与审计口径会全部变化。
- **不补 `idz` 解码**：本仓自己会发 `D5 10 B8`，解不回可重编文本违反
  往返约束（ADR-0174 D6）。
- **注册 `r16b/w/d`**：`tools/regs.dat` 明确拒收，会污染其它形式匹配。
- **本批带段寄存器 / push-pop**：见 ADR-0180 §3，宽度与 `W` 口径不同。

### 5. 验证方式

- **红阶段**：`{rex2} mov rax, rbx`（`AS267`）、`mov rax, r16`（`AS269`）、
  `{rex2} jmp rax`（`AS267`）、`mov r16, 1`（`AS269`）、
  `D5 10 B8 01 00 00 00` 反汇编（`db`）先固化现状。
- **绿阶段逐字节**：§3 表全部与 NASM 相同；另覆盖 `strict` 与
  `mov r16, 0xffffffff`、elf64 两条符号用例。
- **负例**：`mov rax, [r16]` → `AS264`；`mov r16, ds` → `AS269`；
  `{rex2} add rax, rbx` 既有字节不变；`{rex2} jmp 0x10` 按实测诊断码
  登记矩阵 `gap`。
- **往返**：§3 每条文本 → 字节 → 文本 → 字节一致；`D5 80 22 C0`
  （M0=1）与 `D5 10 FF 20`（EGPR 内存）仍退 `db`。
- **门禁**：`gen_insn_tables.py --check`、`check_insn_tables.py`、
  审计 `--check`（形式数 3853 不变）、Debug/Release 全量 CTest、
  `nasm_syntax_matrix.py`、`iced_check.py`、文档门禁与
  `git diff --check`。

## 实际改动 / 偏离项

**红阶段**：`cmake --build build --config Debug` 后 `test_lang_asm` 5 项、
`test_lang_disasm` 32 项、`test_lang_obj` 首断言失败（全部为本卡新增
用例或旧留白负例被转正）。

**绿阶段**：`tools/insns.dat` 的 14 行加 `R2OK` 并重生成（形式
3853 不变、`r2ok` 形式 88→**102**）；`src/lang_asm.c` 的 movabs 特例、
`src/lang_disasm.c` 的三处解码改动落地。`test_lang_asm` **13505**、
`test_lang_disasm` **9090**、`test_lang_obj` **713** 全绿；矩阵
**1558**（1488 `same`、3 条 `gap`、不符 0）；iced 全绿；
Debug/Release 各 **284/284**、0 warning；审计 `--check` 一致。

**偏离项（实现补充）**：

1. 方案只列了三处 C 改动，实测 `D5 10 B8 FF FF FF FF` 还需要
   `render_imm()` 对 `f->imm == IMM_IDZ` 按**无符号**打印，否则输出
   `-0x1`、重编落到 `C7/0+iz`，字节不同（ADR-0180 D3 的往返要求）。
   该分支只在 idz 行生效。
2. `idz` 的解码门禁比方案更严：非 REX2 的 `REX.W B8` 必须继续走
   `io`，所以 `f->imm == 10` 只在 `c->rex2 && !rex2_w && !has66` 时
   成立；方案未写这一条，但不加会让 `48 B8` 的 imm64 被截成 4 字节。
3. 实测诊断码与方案预估不同：`mov r16, ds` 报 `AS106`、
   `{rex2} jmp rel` 报 `AS105`（方案写 AS269/AS101），矩阵标签按实测
   登记；两者都只要求「tatum 拒绝」，不影响判据。
4. `D5 80 22 C0`（M0=1）并未退 `db`，而是先被传统 `aad`
   （`D5 /n+ib`）接走（`D5 88 AF C3` 同理）。这是既有行为，本批不改；
   `syntax-v0.1.md` §9.7 的旧例子已更正，单元测试只保留 EGPR 内存
   基址的 db 用例。
5. 发现 `docs/diagnostics.md` 的调用点数滞后（892→893，码数 511
   未变），由 `gen_diag_codes.py` 重新生成；`development-status.md`
   的相应数字同步为 511 / 893。ADR-0180 的 `r2ok` 计数由「77→91」
   更正为「88→102」（原口径漏计 `add` 的 11 行）。
6. 构建期偶发 `LNK1235`（并行链接静态库的竞态），重试单个目标即恢复，
   与本卡改动无关。
