---
id: TC-194
title: P20 第十七批：AVX512-BF16 转换与 AVX-NE-CONVERT
status: Confirmed
level: L2
phase: P20
owner: funnyddq
created: 2026-11-30
adr: ADR-0137
---

# TC-194 AVX512-BF16 转换与 AVX-NE-CONVERT

## 状态

Confirmed（2026-11-30，用户确认「按方案开工」：8 助记符 / 18 形式）

## 目标

补齐审计候选中的 BF16 转换族，共 8 个助记符 / 18 个形式：

- AVX512-BF16（复用既有 `avx512bf16` 键）：
  `vcvtne2ps2bf16`（6 个形式）、`vcvtneps2bf16`（6 个形式）；
- AVX-NE-CONVERT（新增 `avxneconvert` 键）：
  `vcvtneebf162ps`、`vcvtneobf162ps`、`vcvtneeph2ps`、
  `vcvtneoph2ps`、`vbcstnebf162ps`、`vbcstnesh2ps`
  （各 1 行覆盖 128/256 位，共 6 个形式）。

同时新增能力键 `avxneconvert`（`[isa]` 73→74）并挂到
`sapphirerapids`。不新增类型词、`BC` 标记、诊断码或编码器/
反汇编器核心逻辑。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-02 生成物、INV-03 数据驱动、
  INV-04 行序、INV-08 跨平台同字节）
- 设计章节：`docs/design-insn-tables.md`（EVEX 广播与元组、VEX
  规格、能力键）、`docs/keywords.md` §7、`docs/syntax-v0.1.md` §9.7
- ADR：ADR-0137（本批）、ADR-0133（`avx512bf16` 键）、
  ADR-0136（同族转换的编码与门控先例）
- 上游计划项：`docs/plan/roadmap.md` §12「P20 补码」

## 变更级别与理由

L2：新增 8 个语言可见助记符、18 个编码形式与 1 个 `cpu` 能力键，
改变 `insns.dat`/`cpus.dat` 与两份生成物；按 `change-control.md` §1
须有 Accepted ADR。既有 2901 个形式、73 个键值与全部既有字节不变。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/cpus.dat`：`[isa]` 末尾追加 `avxneconvert`（父 `avx`），
     `[cpu]` 的 `sapphirerapids` 行追加该键。
   - `src/lang_cpu_tables.h`：跑 `gen_cpu_tables.py` 重新生成。
   - `tools/insns.dat`：末尾按 ADR-0137 D2 追加 18 行。
   - `tools/xref_access.dat`：追加 8 条（`vcvtne2ps2bf16` 为
     `- - r`，其余 `- r`）。
   - `src/lang_insn_tables.h`：跑 `gen_insn_tables.py` 重新生成。
   - `tests/unit/test_lang_asm.c`：18 个形式的期望字节；掩码、
     广播 N 不符、VEX 源写寄存器、`{sae}` 负例；`avx512bf16` 与
     `avxneconvert` 的互斥门控；`sapphirerapids` 正例。
   - `tests/unit/test_lang_disasm.c`：8 个助记符 DecCase（含广播与
     掩码代表）+ 整段往返。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：约 18 条 `same`。
   - 文档：ADR-0137 与索引、`keywords.md` §7、`syntax-v0.1.md`、
     `design-insn-tables.md`、`roadmap.md`、`development-status.md`、
     `development-log.md`、审计报告、本卡、交接记录。
2. **取向**：数据侧补码 + 追加能力键，复用既有 EVEX 广播/元组与
   VEX 编码路径。EVEX 转换用 `NDS`（双源）或普通两操作数；广播
   用 `BC4/BC8/BC16` + `T4`；非广播用 `TFV`。NE-CONVERT 一律
   `vx,mvx`/`vx,m16`（源仅内存），VEX 无元组。不改 C 代码。
3. **兼容性与影响面**：既有键位序与掩码值不变（追加在末尾）；
   既有 2901 个形式与字节零变化；`--show-config` Golden 不变；
   新键只影响 `cpu avxneconvert` 的解析与新指令门控。
4. **被否决的方案与理由**：见 ADR-0137 §3——复用
   `avx512bf16`/`avx512fp16`/`avx2`、推测性挂到 `zen4`、登记 NASM
   专有拼写 `vbcstnebf16ps`、放开两操作数简写、允许寄存器源。
5. **验证方式**：NASM 3.02 实测字节 + SDM 字段表，并恢复
   **iced-x86 1.22 交叉核对**（本批字节 iced 可解码）；矩阵约
   18 条；单测覆盖 18 个形式与负例；反汇编 8 条 + 往返；
   `check_insn_tables.py`；审计刷新与 `--check`；Debug/Release
   CTest 全绿、构建零 warning。

## 允许改动的文件（白名单）

- `docs/adr/0137-avx512-bf16-convert-ne-convert.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-194-avx512-bf16-convert-ne-convert.md`
- `tools/cpus.dat`
- `src/lang_cpu_tables.h`（仅重新生成）
- `tools/insns.dat`
- `tools/xref_access.dat`
- `src/lang_insn_tables.h`（仅重新生成）
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）
- `docs/keywords.md`
- `docs/syntax-v0.1.md`
- `docs/design-insn-tables.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/SESSION-20261130-34.md`

## 明确禁止

- 不得手改 `src/lang_cpu_tables.h` 与 `src/lang_insn_tables.h`；
  只能跑生成器。
- 不得把 NE-CONVERT 挂到 `avx512bf16`/`avx512fp16`/`avx2`。
- 不得登记 `vbcstnebf16ps`（NASM 专有拼写，SDM 无此助记符）。
- 不得在 `[isa]` 中间插入新键（只能末尾追加）。
- 不新增 CPU 型号预设；不新增类型词或诊断码。
- 不修改既有 2901 个形式或任何既有字节。

## 测试计划

### 红阶段（先失败）

- `tests/unit/test_lang_asm.c`：18 个形式的表驱动用例（含掩码、
  广播、门控），预期先因 `AS121` 失败。
- `tests/unit/test_lang_disasm.c`：8 条 DecCase 与整段往返，
  预期解码失败。
- `tests/compare_nasm/nasm_syntax_matrix.py`：约 18 条，预期 tatum
  侧 `AS121`。
- 记录失败数。

### 绿阶段

- `tools/cpus.dat` 追加 `avxneconvert` 并挂 `sapphirerapids`，
  重生成 `src/lang_cpu_tables.h`。
- `tools/insns.dat` 追加 18 行、`tools/xref_access.dat` 追加 8 条，
  重生成 `src/lang_insn_tables.h`。
- `python tests/check_insn_tables.py` 通过。

### 验证

- `nasm_syntax_matrix.py` 全量，新增条目逐字节 `same`。
- iced-x86 1.22 解码代表字节，名称与操作数一致。
- 审计报告重新生成并 `--check`。
- Debug/Release `--clean-first` 重建零 warning，CTest 全绿。
- `check_docs.py`、`doc_version.py --check`、`gen_test_docs.py --check`。

## DoD

- [x] 红阶段：先写测试并看到失败（记录失败数）
- [x] 绿阶段：实现后相关测试全绿
- [x] 按 `AGENTS.md` §2.2「指令数据行/编码表」行执行：
      `gen_insn_tables.py` + `check_insn_tables.py` +
      `nasm_diff_8086`/`iced_check_8086` + NASM/iced/SDM 核对 +
      完整 Debug/Release CTest
- [x] `[isa]` 追加键后既有键位序不变，`gen_cpu_tables.py` 重生成
- [x] 生成物已重新生成并通过检查脚本
- [x] 受控文档已升版且本卡只做一轮 `+0.1`
- [x] 审计报告已刷新且 `--check` 逐字节一致
- [x] 无新增编译警告（Debug/Release `--clean-first` 各 0 条）
- [ ] 提交信息含 type 前缀与编号锚点（TC-194 / ADR-0137），待授权

## 实际改动 / 偏离项

### 实际改动

- `tools/cpus.dat`：`[isa]` 末尾追加 `avxneconvert`（父 `avx`，
  `ortho 32`），`[cpu]` 的 `sapphirerapids` 追加该键；`[isa]` 73→74。
- `tools/insns.dat`：末尾追加 18 个数据行（另 2 行注释），
  文件 3596→3616 行。
- `tools/xref_access.dat`：追加 8 条（`vcvtne2ps2bf16` 为 `- - r`，
  其余 `- r`）。
- 生成物：`python tools/gen_cpu_tables.py`、`python
  tools/gen_insn_tables.py` 重生成；`check_insn_tables.py` 2919 形式 /
  1415 助记符 / 74 键。
- 测试：`test_lang_asm` 新增 24 条期望字节 + 掩码/门控/负例，
  10688→**10780**；`test_lang_disasm` 新增 13 条 DecCase 与 1 段
  8 助记符往返，4429→**4535**；`nasm_syntax_matrix.py` 新增 16 条，
  708→**724**。
- 文档：ADR-0137（Accepted 0.2）与索引、`syntax-v0.1.md`、
  `design-insn-tables.md`、`roadmap.md`、`development-status.md`、
  `development-log.md`、审计报告（0.4→0.5，两侧成功 1090 / 候选 188 /
  未定 599）、交接记录 `SESSION-20261130-34.md`。

### 偏离项

1. **形式数 24 → 18**：AVX-NE-CONVERT 的六条用 `vx,mvx`/`vx,m16`
   各一行覆盖 128/256 位，不是每宽度一行；ADR-0137 与任务卡已同步。
2. **even/odd BF16 前缀写反**：初稿写 even=`F2`、odd=`F3`，红阶段
   8 条字节失败，按 NASM 实测改为 even=`F3`、odd=`F2`（`7A`/`7B`）；
   ADR 表格、基线字节表与三段文档同步修正。
3. **两操作数简写已由既有 NDS 路径支持**：初稿计划「不放开」，实测
   `vcvtne2ps2bf16 xmm0, xmm1` 已能编（`62 F2 7F 08 72 C1`），
   无需新增行；ADR §2 与备选方案措辞已改。
4. **审计候选只保留 `vbcstnebf16ps`**：其余 8 条清零（含两操作数
   简写），候选 196→188、两侧成功 1082→1090。
