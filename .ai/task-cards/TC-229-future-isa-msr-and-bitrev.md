---
card_id: TC-229
title: P20 第四十六批：URDMSR/UWRMSR 与 AVX512BMM VBITREV
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-01
related_adr: [ADR-0169]
related_task: [P20 §12]
related_inv: [INV-01, INV-02, INV-03]
---

# TC-229 未来 ISA 三条：URDMSR/UWRMSR/VBITREV

## 状态

Confirmed（2026-12-01T23:43:11+08:00 用户经选项卡片确认「按方案开工」；
ADR-0169 已置 Accepted，可以写实现代码。2026-12-02T00:01:24+08:00 实施
完成，全量验证通过；2026-12-02T00:09:20+08:00 已提交 `04549a3` 并推送
`origin/master`）

## 目标

消化审计剩余 23 条候选中的三条未来 ISA 指令：`urdmsr` / `uwrmsr`（SSE
0F38 F8，F2/F3 区分、`/s` 与 `/r` 方向相反）与 `vbitrev`（EVEX map6，
`vzx` 三档 + 掩码），补三条数据行并新增 `avx512bmm` 能力键。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01、INV-02、INV-03）
- 设计章节：`docs/design-insn-tables.md`（SSE/EVEX 形式、/s 方向、元组）、
  `docs/syntax-v0.1.md` §9
- ADR：ADR-0169（本批，须 Accepted）；ADR-0115（审计）、ADR-0054（取证层级）、
  ADR-0002（行序语义）、ADR-0003（生成物）、ADR-0065（xref）
- 上游计划项：`docs/plan/roadmap.md` §12 P20
- 取证：NASM 3.02 `-f bin` 实测（`temp/probe-apx/f*.asm`、`g*.asm`、`h*.asm`）

## 变更级别与理由

L2：新增三条语言可见指令与一个能力键、生成物契约变更（新 `[isa]` 键），
按 `change-control.md` §1 必须有 Accepted 的 ADR。编码方式均为既有 SSE/
EVEX 路径，编码器/反汇编器/词法层零改动。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/cpus.dat`：`[isa]` 末尾新增 `avx512bmm`（双父级
     `avx512f,avx512vl`、ortho、min_bits 64）；不挂任何现有 CPU 型号。
   - `tools/insns.dat`：新增三行——`urdmsr r64,r64 SSE.F2.NP.0F38:F8/s`、
     `uwrmsr r64,r64 SSE.F3.NP.0F38:F8/r`（均挂 `x86-64`），
     `vbitrev vzx,vzx/mvzx EVEX.NP.M6:81/r.TFV`（挂 `avx512bmm`）。
   - `tools/xref_access.dat`：为 `vbitrev` 加 `w r`；`urdmsr`/`uwrmsr`
     视生成器校验结果决定是否补分类行。
   - 生成物：`src/lang_insn_tables.h`、`src/lang_cpu_tables.h` 由生成器重写。
   - `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`：新增正负例。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc229-*` 用例。
   - 文档：本 ADR、ADR 索引、`syntax-v0.1.md`、`design-insn-tables.md`、
     `plan/roadmap.md`、`development-status.md`、`development-log.md`、
     审计报告、交接记录。
2. **取向**
   - `urdmsr` 用 `/s`（首操作数在 ModRM.rm），`uwrmsr` 用 `/r`（首操作数在
     ModRM.reg），靠 F2/F3 前缀区分，不新增编码种类。
   - `vbitrev` 一条 `vzx` 形式覆盖 xmm/ymm/zmm（LL=0/1/2），`TFV` 决定
     disp8 元组缩放；`EVEX` 默认允许 `{k}{z}`，不加 `NM`。
   - 新增能力键追加 `[isa]` 末尾，避免改变既有键的位序与掩码值。
3. **兼容性与影响面**
   - 纯增量：三条由 `AS121` 转为可编；既有形式与字节零变化（三条新助记符
     不与既有行冲突）。实测生成物形式 3520→**3523**、助记符
     1704→**1707**、能力键 101→**102**，`insns.dat` 4287→**4292** 行。
   - 审计：候选 23→**20**、两侧成功 1255→**1258**、未定 599 不变（实测）。
   - `uwrmsr imm32,reg64` 与 `urdmsr reg64,imm32` 不覆盖，维持 `AS121`。
4. **被否决的方案与理由**：见 ADR-0169 §4——APX push2 族、imm 在前形式、
   给 `vbitrev` 挂现有 CPU 型号、合并进既有 ADR。
5. **验证方式**
   - 期望字节来源：ADR-0169 §2（NASM 3.02 实测）。
   - 正例：`rax/rbx` 两方向、`vbitrev` xmm/ymm/zmm、`{k1}{z}`、
     `[rax+128]` 三档、`cpu avx512bmm` 显式门控。
   - 负例：内存操作数、错误宽度、立即数、未开 CPU 门控。
   - 反汇编：三条字节序列往返逐字节一致。
   - 对拍矩阵、审计 `--check`、Debug/Release CTest、文档门禁全绿。

## 白名单（允许改动的文件）

- `tools/cpus.dat` / `tools/insns.dat` / `tools/xref_access.dat`
- `src/lang_insn_tables.h` / `src/lang_cpu_tables.h`（生成物）
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `tests/unit/test_lang_asm.c` / `tests/unit/test_lang_disasm.c`
- `docs/adr/0169-future-isa-msr-and-bitrev.md` / `docs/adr/README.md`
- `docs/syntax-v0.1.md` / `docs/design-insn-tables.md` / `docs/plan/roadmap.md`
- `docs/development-status.md` / `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`
- `.ai/task-cards/TC-229-future-isa-msr-and-bitrev.md` / `.ai/sessions/`

## 实际改动 / 偏离项（完成后填写）

- 实际改动（2026-12-02T00:01:24+08:00）：
  - `tools/cpus.dat`：`[isa]` 末尾新增 `avx512bmm AVX512BMM avx512f,avx512vl ortho 64`，
    不挂现有 CPU 型号；插在 `rao-int` 之后避免重排既有掩码位。
  - `tools/insns.dat`：新增 3 行——`urdmsr r64,r64 SSE.F2.0F38:F8/s`、
    `uwrmsr r64,r64 SSE.F3.0F38:F8/r`（均挂 `x86-64`）与
    `vbitrev vzx,vzx/mvzx EVEX.NP.M6:81/r.TFV`（挂 `avx512bmm`）。
  - `tools/xref_access.dat`：新增 `vbitrev w r`；两条 MSR 纯寄存器形式无需补行。
  - 生成物：`src/lang_insn_tables.h`、`src/lang_cpu_tables.h` 由生成器重写；
    实测 1707 助记符 / 3523 形式 / 102 能力键，两个 `--check` 均通过。
  - 测试：`test_lang_asm` 新增 TC-229 区块并升至 12848 检查项；
    `test_lang_disasm` 新增 4 条 DecCase 与两段整段往返、升至 7816；
    对拍矩阵新增 11 条 `tc229-*` 用例，全量 1307 条（1283 `same`、不符 0）。
  - 文档：ADR-0169 / ADR 索引、`syntax-v0.1.md`、`design-insn-tables.md`、
    `roadmap.md`、`development-status.md`、`development-log.md`、
    覆盖审计报告与本卡、会话交接同步。
- 验证：红阶段 12 项汇编失败、11 条矩阵不符；绿阶段 Debug/Release 各
  **284/284**、0 warning；审计 1258 / 20 / 599 且 `--check` 一致；
  `check_docs.py` / `doc_version.py --check` / `gen_test_docs.py --check`
  与 `git diff --check` 全绿。
- 偏离项：ADR-0169 草案把 `avx512bmm` 父级写作 `avx512f`；实现期发现
  `vbitrev vzx` 含 xmm/ymm，单父级会在 `cpu avx512bmm` 下报需 AVX-512VL，
  故改为双父级 `avx512f,avx512vl`，与 `avx10-1` 同构，并已回写 ADR、
  任务卡、语法与路线图。`UWRMSR imm32,reg64` / `URDMSR reg64,imm32`
  因 imm 在前且本仓形式模型不能表达，维持留白（非本批缺陷）。
