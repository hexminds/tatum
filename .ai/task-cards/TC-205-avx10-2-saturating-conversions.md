---
id: TC-205
title: P20 第二十七批：AVX10.2 饱和转换与 AVX-512F 无符号转换补码
status: Done
level: L2
phase: P20
owner: funnyddq
created: 2026-12-01
completed: 2026-12-01
adr: ADR-0148
---

# TC-205 AVX10.2 饱和转换与 AVX-512F 无符号转换补码

## 状态

Confirmed（2026-12-01 用户确认「按方案开工」；ADR-0148 已置 Accepted）

## 目标

补 14 个助记符 / 44 个形式，清掉审计候选表中的全部 14 条转换类候选：

- AVX10.2 饱和截断（挂既有 `avx10-2`）：
  - `vcvttpd2dqs`/`vcvttpd2udqs` 与 `vcvttps2qqs`/`vcvttps2uqqs`：各 6 行（三宽度显式 `L` + 三档广播）。
  - `vcvttpd2qqs`/`vcvttpd2uqqs`/`vcvttps2dqs`/`vcvttps2udqs`：各 2 行（`TFV` 同宽 + 广播）。
  - `vcvttsd2sis`/`vcvttsd2usis`/`vcvttss2sis`/`vcvttss2usis`：各 2 行（`r32`/`r64` 两档 `W`）。
- AVX-512F（挂既有 `avx512f`）：`vcvtps2udq`（`ER`）、`vcvttps2udq`（`SAE`）各 2 行。

不新增能力键、CPU 预设、类型词、`BC` 标记或诊断码；不改编码器与反汇编器核心。不做 `vcvtps2ibs`/`vcvttps2ibs` 族、复数 FMA、掩码 VMOVW、TBM/XOP、KeyLocker、AMX。

## 依据

- 规范条款：`docs/charter.md` §5（INV-01–INV-04、INV-08）
- 设计章节：`docs/design-insn-tables.md`（EVEX 前缀、广播、元组与 `BC<N>`）
- ADR：ADR-0148（本批）、ADR-0115 D5、ADR-0133、ADR-0134/0140/0146/0147、ADR-0125
- 上游计划项：`docs/plan/roadmap.md` §12 P20 与 `docs/comparison/nasm-insn-coverage-audit-2026-11.md` 候选表

## 变更级别与理由

L2：新增 14 个语言可见助记符与 44 个编码形式，改变生成物；按 `change-control.md` §1 须有 Accepted ADR。既有 3164 个形式、81 个能力键与全部既有字节不变。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：末尾追加 44 行（新 TC-205 注释块，同助记符多行相邻）。
   - `tools/xref_access.dat`：追加 14 条 `- r`（目的寄存器 `-`、源 r/m 读）。
   - `src/lang_insn_tables.h`：跑 `gen_insn_tables.py` 重新生成。
   - `tests/unit/test_lang_asm.c`：正例覆盖三宽度、收窄/加宽、广播、`{sae}`/`{rn-sae}`、`{k}{z}`；负例覆盖门控、非 512 装饰符、广播计数、内存源加 `{sae}`。
   - `tests/unit/test_lang_disasm.c`：14 个 DecCase + 整段往返。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：30+ 条 `same`（全部用 NASM 3.02 实测通过的写法）。
   - 文档：ADR-0148 与索引、`syntax-v0.1.md`、`roadmap.md`、`development-status.md`、`development-log.md`、审计报告（重新生成与 `--check`）、本卡、交接记录。
2. **取向**：纯数据补码。复用 EVEX `W`/`L0`/`L1`/`L2`/`LIG`/`NM`/`ER`/`SAE`/`BC<N>`、MAP5（`M5`）、`TFV`/`T4`/`T8`/`T16`/`T32`/`T64`、`m32bcst`/`m64bcst`、`vzx` 与标量类型词。收窄/加宽显式 `L`，同宽用 `TFV`；广播行不标 `SAE`。
3. **兼容性与影响面**：只在 `insns.dat` 末尾追加，既有行序与字节不变；不触碰 Golden、`--show-config`、CLI 契约与诊断码。审计候选预计 136 → 122、两侧成功 1142 → 1156。
4. **被否决的方案与理由**：见 ADR-0148 §4——只补 12 条 AVX10.2、混入 `vcvtps2ibs` 族、全部用自动 LL、广播行标 `SAE`、两条 AVX-512F 行挂 `avx10-2`。
5. **验证方式**：NASM 3.02 实测字节（ADR-0148 §2 表）+ NASM 源码约束；AVX10.2 的 MAP5 由 iced-x86 1.22 不可解（登记边界），两条 AVX-512F 形式加 iced 复核；矩阵 `same`、单测正反例、反汇编 DecCase + 往返、`check_insn_tables.py`、审计重新生成 + `--check`、Debug/Release 全量 CTest 与文档门禁。

## 允许改动的文件（白名单）

- `docs/adr/0148-avx10-2-saturating-conversions.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-205-avx10-2-saturating-conversions.md`
- `tools/insns.dat`
- `tools/xref_access.dat`
- `src/lang_insn_tables.h`（仅重新生成）
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）
- `docs/syntax-v0.1.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/SESSION-20261201-10.md`

## 明确禁止

- 不得手改 `src/lang_insn_tables.h`；只能跑生成器。
- 不得新增或修改 `tools/cpus.dat`、`src/lang_cpu_tables.h`、能力键、类型词、`BC` 标记或诊断码。
- 不得把两条 AVX-512F 形式挂 `avx10-2`，或把 12 条 AVX10.2 形式挂 `avx512f`。
- 不得给广播行登记 `SAE`/`ER`，或给非 512 打包形式放行 `{sae}`。
- 不得改动既有 `vcvtps2dq`/`vcvttps2dq`/`vcvtpd2udq`/`vcvttpd2udq`/`vcvtps2uqq`/`vcvttps2uqq` 的编码或字节。
- 不得登记未经 NASM/SDM 核对的 `BC<N>` 或元组。
- 不得把 `vcvtps2ibs`/`vcvttps2ibs` 族、复数 FMA 或掩码 VMOVW 混入本批。

## 测试计划

### 红阶段（先失败）

- `tests/unit/test_lang_asm.c`：正例 + 负例，预期先因 `AS121`/`AS224`/`AS225` 失败；记录失败数。
- `tests/unit/test_lang_disasm.c`：14 条 DecCase + 往返，预期解码失败。
- `tests/compare_nasm/nasm_syntax_matrix.py`：30+ 条，预期 tatum 侧 `AS121`。

### 绿阶段

- 追加 `insns.dat` 44 行与 `xref_access.dat` 14 条，重生成表。
- `python tests/check_insn_tables.py` 通过。

### 验证

- 矩阵新增条目全 `same`；单测绿；反汇编往返绿。
- 审计重新生成 + `--check` 逐字节复现；预计 1156 / 122 / 599。
- Debug/Release `--clean-first` 各 0 warning/0 error，CTest 全绿；文档门禁全绿。

## DoD

- [x] ADR-0148 Accepted、本卡 Confirmed（用户确认后）
- [x] 红阶段失败证据留存
- [x] 44 行数据 + 14 条 xref + 生成表（1542 助记符 / 3208 形式）
- [x] 单测/矩阵/反汇编/审计全绿
- [x] 文档与数字同步（`development-status.md` 统一取数）
- [x] 交接记录已写；提交待单独授权

## 实际改动 / 偏离项

- 实际追加 44 行：收窄 `vcvttpd2dqs`/`vcvttpd2udqs` 与加宽 `vcvttps2qqs`/`vcvttps2uqqs` 各 6 行（显式 `L0/L1/L2` + `BC2/4/8`）；同宽 `vcvttpd2qqs`/`vcvttpd2uqqs`/`vcvttps2dqs`/`vcvttps2udqs` 各 2 行（`TFV` + 广播）；标量 4 名各 2 行；AVX-512F 2 名各 2 行。与方案一致，无编码偏离。
- 测试计划微调：负例原写 `vcvttpd2dqs xmm0, [rax]{1to4}`，实测为合法的 L1 广播形式（NASM `62 F5 FC 38 6D 00`），改为 `{1to16}` 并补 `{1to4}` 正例与矩阵条目 `tc205-vcvttpd2dqs-bcst4`。
- 验证实测：红阶段 `test_lang_asm` 36/11710、`test_lang_disasm` 24/5820 失败；绿阶段 11746 / 5820；矩阵 979 条（959 NASM 通过、955 `same`、不符 0）；审计 1156 / 122 / 599，`--check` 逐字节一致；`check_insn_tables.py` 18 拒绝 / 12 接受；Debug/Release 各 284/284。
- 判据边界：iced-x86 1.22 对 MAP5 的 12 个 AVX10.2 助记符返回 `INVALID`，沿用 ADR-0133/0134/0146/0147 先例；两条 AVX-512F 形式经 iced 解码复核。
