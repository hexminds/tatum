---
card_id: TC-232
title: P20 第四十七批（批次三）：APX EGPR R16–R31 接入
level: L3
status: Completed
owner: funnyddq
created: 2026-12-02
related_adr: [ADR-0172, ADR-0170, ADR-0171]
related_task: [P20 §12]
related_inv: [INV-01, INV-02, INV-03]
---

# TC-232 APX EGPR R16–R31：ADR-0170 批次三

## 状态

Draft（2026-12-02T01:51:08+08:00 用户经选项卡片选定「EGPR R16–R31」）
Confirmed（2026-12-02T02:23:34+08:00 用户确认「按方案开工」）
Completed（2026-12-02T03:05:00+08:00 红→绿与全量验证完成，文档已收口；
2026-12-02T02:53:19+08:00 经用户授权提交 `9cb4cf4` 并推送 origin/master）

## 目标

按 ADR-0172 D1–D5 在 `regs.dat` 增加 r16–r31（r64 名字，`apx` 门控），
打通 EVEX map4 四条与 REX2 两条指令的高位寄存器编码/解码；不新增
助记符、形式或能力键，审计候选预期保持 14 不变。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01、INV-02、INV-03）
- 设计章节：`docs/design-insn-tables.md`（编码种类、寄存器门控）、
  `docs/syntax-v0.1.md` §9
- ADR：ADR-0172（本批，须 Accepted）、ADR-0170（D6）、ADR-0171
  （REX2 两条）、ADR-0054（取证层级）、ADR-0003（生成物）
- 上游计划项：`docs/plan/roadmap.md` §12 P20
- 取证：NASM 3.02 `-f bin` 实测（`temp/probe_apx_egpr.py`、
  `temp/probe-apx-egpr/`）

## 变更级别与理由

L3：改 `regs.dat` 能力门控、EVEX 扩展位落点与反汇编 GPR 渲染，
涉及 `src/lang_asm.c`、`src/lang_disasm.c` 与生成物契约；按
`change-control.md` §1 必须有 Accepted 的 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/regs.dat`：新增 16 行 `r16`–`r31`（宽度 8、编码 16–31、
     第五列 `apx`），不加 r16d/r16w/r16b。
   - `src/lang_asm.c`：`emit_evex_prefix()` 的 P0 掩码 `0xF0`→`0xF8`；
     `emit_evex_modrm()` 在 `map == 4` 时把 rm bit4 写到 P0 bit3，
     向量路径保持 P0 bit6；`emit_rex2_form()` 去掉 `code < 16` 上限，
     payload 加 bit4。
   - `src/lang_disasm.c`：`parse_evex()` 在 map4 下还原 P0 bit3=rm bit4、
     P2 bit3=vvvv bit4；`parse_rex2()` 接受 payload 18/19。渲染侧**不**
     给 `RegRef` 加字段（`-Wall -Wextra` 下缺字段初始化会报警），改用
     `render_reg_apx()`：`kind=12` 与 `map == 4` 的 GPR 路径各调一次，
     `render_reg()` 的 0..15 口径与全部既有调用点不变。
   - 生成物：`src/lang_cpu_tables.h` 由生成器重写（寄存器数 +16）。
   - 测试：`tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
     `tests/compare_nasm/nasm_syntax_matrix.py` 新增 `tc232-*` 用例。
   - 文档：ADR-0172 / ADR 索引、`syntax-v0.1.md`、`design-insn-tables.md`、
     `plan/roadmap.md`、`development-status.md`、`development-log.md`、
     覆盖审计报告（数字不变，口径说明）与会话交接。
2. **取向**
   - 只接 r64 名字；EVEX map4 的 rm bit4 走 P0 bit3，v4 仍走 P2 bit3。
   - REX2 payload 扩成 `08|09|18|19`，操作码仍 `50|58 + reg[2:0]`。
   - 非 APX 上下文的 code>15 保持拒绝，避免污染既有指令。
3. **兼容性与影响面**
   - 助记符 1713、形式 3529、能力键 103 均不变；寄存器数 212→228。
   - 审计 1264 / 14 / 599 不变（模板只用 R0–R15）。
   - 既有 R0–R15 字节必须零变化；这是本卡最重要的回归判据。
4. **被否决的方案与理由**：见 ADR-0172 §4——加 r16d/w/b、沿用向量
   P0 bit6、全局放开 code>15、并入 TC-231。
5. **验证方式（实测后补 D7 一条）**
   - 逐字节期望：`push2 r16,r17` `62 fc 7c 10 ff f1`、
     `push2 r31,r31` `62 dc 04 10 ff f7`、`push2 rax,r16`
     `62 fc 7c 18 ff f0`、`pushp r16` `d5 18 50`、`popp r31` `d5 19 5f`。
   - 负例：r16d/w/b、`bits 32`、`cpu x86-64`、`push2 [r16]`、
     `pushp r16, r17`。
   - 红→绿、审计 `--check`、Debug/Release CTest 284/284、0 warning、
     三判据不退化、文档门禁与 `git diff --check` 全绿。

## 白名单（允许改动的文件）

- `tools/regs.dat`
- `src/lang_asm.c` / `src/lang_disasm.c`
- `src/lang_cpu_tables.h`（生成物；`lang_insn_tables.h` 预期不变）
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `tests/unit/test_lang_asm.c` / `tests/unit/test_lang_disasm.c`
- `docs/adr/0172-apx-egpr.md` / `docs/adr/README.md`
- `docs/syntax-v0.1.md` / `docs/design-insn-tables.md` / `docs/plan/roadmap.md`
- `docs/development-status.md` / `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`
- `.ai/task-cards/TC-232-apx-egpr.md` / `.ai/sessions/`

## 实际改动 / 偏离项（完成后填写）

- **数据**：`tools/regs.dat` 加 `r16`–`r31` 十六行（`8 16..31 - apx`）；
  为让「无标志但带 cpu 列」可写，`tools/gen_cpu_tables.py` 接受 `-` 作
  无标志占位。生成表 `src/lang_cpu_tables.h`：寄存器 212→**228**，能力键
  仍 103、型号仍 62。`tools/insns.dat` 零改动（助记符 1713 / 形式 3529
  不变）。
- **编码**：`emit_evex_prefix()` 的 P0 掩码按 `map == 4` 取 `0xF8`（其它
  映射仍 `0xF0`）；`emit_evex_modrm()` 在 map4 下把 rm bit4 写 P0 bit3 且
  **不取补**、X3 槽位置 1（NASM 实测 `62 fc 7c 10 ff f1` 的 P0=FC）；
  `emit_rex2_form()` 上限 15→31、payload 加 `(code >> 4) << 4`。
- **解码**：`parse_evex()` 只对 map4 放行 P0 bit3 并据此还原 rm bit4；
  `parse_rex2()` 收 `08/09/18/19`；新增 `render_reg_apx()`。
- **偏离/新增（实现期）**：ADR-0172 D7——EGPR 作内存基址/变址在
  `dispatch_insn()` 入口拒绝并报新诊断 **`AS264`**（只限宽度 1/2/4/8 的
  GPR，VSIB 向量变址不受影响）。动因是 `regs.dat` 是全局名字表，
  `mov rax, [r16]` 会落到 `emit_modrm()` 的 `code & 7` 上静默编错。
  该条已回写 ADR §3 D7 与 §7 验证节，不是未记录偏离。
- **验证**：红阶段 11 条矩阵不符、23 项汇编失败、8 项反汇编失败；绿阶段
  `test_lang_asm` 12911→**12949**、`test_lang_disasm` 7923→**8023**，
  矩阵 1319→**1330**（1306 `same`、不符 0）；审计 1264/14/599 与
  `--check` 一致；诊断码 504→**505**（覆盖 882/882）；Debug/Release 各
  **284/284**、0 warning。两次全量各出现一次 golden 写盘瞬态
  （`golden_define_param`、`golden_disasm_unknown_bytes`），单跑与整轮
  重跑均 284/284，判为 `-j 16` 并发写盘竞争。
