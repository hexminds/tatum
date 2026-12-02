---
card_id: TC-239
title: P21 批次四：APX `{rex2}` 与 EGPR 自动选择
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-02
related_adr: [ADR-0177, ADR-0174, ADR-0175, ADR-0176, ADR-0172]
related_task: [P21 §12]
related_inv: [INV-01, INV-02, INV-03, INV-04]
---

# TC-239 APX `{rex2}` 与 EGPR 自动选择

## 状态

Draft（2026-12-02 起草，取向经用户选项卡片确认：R2OK 行标志 + 前缀替换；
非 `add` 的 EGPR 统一报错）
Confirmed（2026-12-02 用户确认「确认，开工」，ADR-0177 同时置 Accepted）

## 目标

按 ADR-0177 D1–D8 为 `add` 打通 REX2 前缀与 EGPR 自动选择：

- 新增语句级 `{rex2}` 装饰符（两种位置、两种方言，与 `{evex}`/`{nf}` 互斥）；
- `add {rex2} rax, rbx` = `D5 08 01 D8`，全部传统形状（寄存器/内存/立即数、
  8/16/32/64 位、累加器与 `ibs`/`iz` 择优）自动复用既有形式选择；
- `add rax, r16` = `D5 48 01 C0`，修掉静默截断成 `r8` 的缺陷；
- 反汇编通用 REX2（仅 map0）并输出可重编文本；
- 未标 `R2OK` 的形式收到 EGPR 时报错，不再发 `r8` 的字节。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01–INV-04）
- 设计章节：`docs/design-insn-tables.md`（编码种类、行序、寄存器门控）、
  `docs/syntax-v0.1.md` §9（装饰符与偏离清单）
- ADR：ADR-0177（本批，须 Accepted）、ADR-0174 D7、ADR-0175 §6、
  ADR-0176 §6、ADR-0172（REX2 payload / EGPR）、ADR-0171（kind 12）
- 取证：NASM 3.02 `-f bin` 实测（`temp/probe_rex2*.asm`，不入库）

## 变更级别与理由

L2：新增用户可见装饰符 `{rex2}`、改变 EGPR 的编码结果（自动 REX2）并把
非 `add` 的 EGPR 从静默错码改为报错；按 `change-control.md` §1 必须有
Accepted 的 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：`add` 的 11 条传统 GPR 行加 `R2OK` 标志
     （`GPR.R2OK.NONE:...`），不新增形式。
   - `tools/gen_insn_tables.py`：`InsnForm` 增 `r2ok` 字段与初始化；
     GPR 旗标白名单加 `R2OK`；重生成 `src/lang_insn_tables.h`。
   - `src/lang_asm.c`：`Asm` 增 `enc_rex2`；`head_prefix_at()` 增位 8；
     `asm_body()` 与 `extract_tail_decorator()` 识别 `{rex2}`；匹配循环加
     `enc_rex2`/EGPR 过滤与专用诊断；`emit_gpr_form()` 在前缀阶段发
     `D5 + payload`；`dispatch_insn()` 的 `AS264` 检查保持。
   - `src/lang_disasm.c`：`parse_rex2()` 扩为通用 REX2（仅 `M0=0`），合成
     `rex` 与 `ext4_r/ext4_x`；候选分类与 `r2ok` 过滤；`render_kind4()`
     在 REX2 下加 `{rex2} ` 前缀；`render_kind12()` 校验 payload 形状。
   - `src/diag_codes.def`：新增 4 个诊断码（无形式、装饰符冲突、
     非 64 位、EGPR 无 REX2）；重生成 `docs/diagnostics.md` 与
     `src/diag_codes_table.h`。
   - 测试：`tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
     `tests/compare_nasm/nasm_syntax_matrix.py` 新增 `tc239-*`。
   - 文档：ADR-0177 / ADR 索引、`syntax-v0.1.md`、`design-insn-tables.md`、
     `plan/roadmap.md`、`development-status.md`、`development-log.md`、
     `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（数字口径）、
     `.ai/bug-log.md`（静默截断）与会话交接。
2. **取向**
   - REX2 视为前缀替换：同一传统形式，只换 `48/4C` 为 `D5 payload`；
     形式数、助记符数、能力键数均不变。
   - 能力声明由数据行 `R2OK` 决定；`{rex2}`/EGPR 只在 `r2ok` 形式上可达。
   - payload 位序 `M0 R4 X4 B4 W R3 X3 B3`；66 在 `D5` 之前。
   - 反汇编本批只解 map0；`D5` + 0F 映射、`D5 00 50` 一类继续退 `db`。
3. **兼容性与影响面**
   - 无装饰符、无 EGPR 的既有源码字节零变化（`add rax, rbx` = `48 01 D8`；
     传统 `mov`/`push` 等不变）。
   - `InsnForm` 增字段 → 生成表整体重写；`lang_cpu_tables.h` 不变。
   - 审计模板不含 EGPR/REX2，候选与形式数预期不变；`--check` 必须一致。
   - 受影响旧路径：`emit_gpr_form()`、`parse_rex2()`、`render_kind4()`、
     `render_reg_or_mem()`；以全量 CTest 与 fuzz/往返兜底。
4. **被否决的方案与理由**：见 ADR-0177 §4——复制 REX2 数据行、`R2OK`
   全局化、EGPR 继续传统编码、反汇编不输出 `{rex2}`。
5. **验证方式（用例名 + 期望值来源）**
   - 逐字节来源：NASM 3.02 实测表（ADR-0177 §2）：
     `tc239-rex2-basic`（`D5 08 01 D8`）、`tc239-rex2-egpr`（`D5 48 01 C0`）、
     `tc239-rex2-egpr-dst`（`D5 18 01 C0`）、`tc239-rex2-16`（`66 D5 00 …`）、
     `tc239-rex2-acc`（`D5 08 05 …`）、`tc239-rex2-ibs`/`iz`、
     `tc239-rex2-mem`、`tc239-rex2-mov-lohalf`（`D5 00 00 EC`）。
   - 负例：`{rex2}`+`{evex}`、`{rex2}`+`{nf}`、`bits 32` 的 `{rex2}`、
     `add {rex2} ah, al`（`AS166`）、`add rax, [r16]`（`AS264`）、
     `mov rax, r16` / `push r16`（新 EGPR 诊断）。
   - 往返：ADR-0177 §6 四条；`D5 00 50`、`D5 88 AF C3` 退 `db` 不变。
   - 回归：`add rax, rbx` 两种方言均为 `48 01 D8`；`push2`/`pop2`/`pushp`/
     `popp` 字节不变；完整 Debug/Release CTest、矩阵、审计 `--check`、
     `check_insn_tables.py`、宏矩阵与语料全绿。

## 白名单（允许改动的文件）

- `tools/insns.dat` / `tools/gen_insn_tables.py`
- `src/lang_insn_tables.h`（生成物）/ `src/diag_codes.def` /
  `src/diag_codes_table.h`（生成物）
- `src/lang_asm.c` / `src/lang_disasm.c`
- `tests/unit/test_lang_asm.c` / `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/adr/0177-apx-rex2-egpr-auto.md` / `docs/adr/README.md`
- `docs/syntax-v0.1.md` / `docs/design-insn-tables.md` /
  `docs/plan/roadmap.md` / `docs/diagnostics.md`（生成物）
- `docs/development-status.md` / `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`
- `.ai/task-cards/TC-239-apx-rex2-egpr-auto.md` / `.ai/bug-log.md` /
  `.ai/sessions/`

## 实际改动 / 偏离项（完成后填写）

- 实际改动与白名单一致；`add` 的 11 条传统行加 `R2OK`，形式数仍 3561。
- 新增 `AS267`–`AS270`，诊断码 507→511，覆盖率 892/892。
- 测试：`test_lang_asm` 13211、`test_lang_disasm` 8436；矩阵 1419（1368 `same`、不符 0）。
- 偏离：ADR-0175 §6 的 `add rax, r16` 目标字节 `D5 18 03 C0` 与 NASM 3.02 /
  tatum 的 `01/s` 行序不一致；按 ADR-0002 + ADR-0054 采用 `D5 48 01 C0`，
  旧 ADR 冻结不改，差异记入 ADR-0177 §2 与本卡此节（AGENTS §10）。
- 偏离：尾部 `{rex2}` 的诊断位置用助记符 `line/col`（INV-06 仍满足），
  未把装饰符 token 位置穿透到匹配函数。
- 留白：M0=1 的 0F 映射 REX2、`mov`/`push`/`jmp` 族 REX2、EGPR 内存基址/变址。
- 验证：Debug/Release CTest 各 284/284、0 warning；审计 1268/10/599 未变；
  `git diff --check` 干净。
- 交接：`.ai/sessions/SESSION-20261202-12.md`；缺陷记入 BUG-050。
