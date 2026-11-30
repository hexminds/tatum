---
id: TC-193
title: P20 第十六批：AVX10.1/10.2 FP16/FP8 转换扩展
status: Confirmed
level: L2
phase: P20
owner: funnyddq
created: 2026-11-30
adr: ADR-0136
---

# TC-193 AVX10.1/10.2 FP16/FP8 转换扩展

## 状态

Confirmed（2026-11-30，用户确认「按全量开工」：26 助记符 / 78 形式）

## 目标

补齐 AVX10.1/10.2 引入的 26 个转换助记符 / 78 个形式：

- AVX10.1：`vcvt2ps2phx`（3 个形式）；
- AVX10.2 FP8：`vcvthf82ph`、`vcvtph2hf8(s)`、`vcvtph2bf8(s)`、
  `vcvt2ph2hf8(s)`、`vcvt2ph2bf8(s)`、`vcvtbiasph2hf8(s)`、
  `vcvtbiasph2bf8(s)`（39 个形式）；
- AVX10.2 饱和转换：`vcvt[tt]ph2ibs/iubs`、`vcvt[tt]ps2ibs/iubs`、
  `vcvt[tt]bf162ibs/iubs`（36 个形式）。

同时新增两个版本化能力键 `avx10.1` / `avx10.2`（`[isa]` 71→73）。
不新增类型词、`BC` 标记、诊断码或编码器/反汇编器核心逻辑。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-02 生成物、INV-03 数据驱动、
  INV-04 行序、INV-08 跨平台同字节）
- 设计章节：`docs/design-insn-tables.md`（EVEX 元组、`NM`、ER/SAE、
  能力键）、`docs/keywords.md` §7、`docs/syntax-v0.1.md` §9.7
- ADR：ADR-0136（本批，Proposed）、ADR-0133（map 5/6 与能力键）、
  ADR-0134/0135（前序 FP16 转换）
- 上游计划项：`docs/plan/roadmap.md` §12「P20 补码」

## 变更级别与理由

L2：新增 26 个语言可见助记符、78 个编码形式与 2 个 `cpu` 能力键，
改变 `insns.dat`/`cpus.dat` 与两份生成物；按 `change-control.md` §1
须有 Accepted ADR。既有的 2823 个形式、71 个键值与全部既有字节不变。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/cpus.dat`：`[isa]` 末尾追加 `avx10.1`（父
     `avx512f,avx512vl`）与 `avx10.2`（父 `avx10.1`）。
   - `src/lang_cpu_tables.h`：跑 `gen_cpu_tables.py` 重新生成。
   - `tools/insns.dat`：末尾按 ADR-0136 D2 追加 78 行（26 助记符 ×
     L0/L1/L2）。
   - `tools/xref_access.dat`：追加 26 条（`vcvthf82ph` 为 `- r`，
     其余 `- - r`）。
   - `src/lang_insn_tables.h`：跑 `gen_insn_tables.py` 重新生成。
   - `tests/unit/test_lang_asm.c`：78 个形式的期望字节；掩码、
     L0/L1/L2、ER/SAE 正反例、内存源拒绝装饰符、`avx10.1` 无法
     编 AVX10.2、`avx10.2` 可编 AVX10.1、`avx512fp16` 与
     `sapphirerapids` 拒绝全部新指令。
   - `tests/unit/test_lang_disasm.c`：26 个助记符的 DecCase（覆盖
     收窄/加宽、双源、偏置、饱和、ER/SAE 代表）+ 整段往返。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：约 30 条 `same`。
   - 文档：ADR-0136 与索引、`keywords.md` §7、`syntax-v0.1.md`、
     `design-insn-tables.md`、`roadmap.md`、`development-status.md`、
     `development-log.md`、审计报告、本卡、交接记录。
2. **取向**：数据侧补码 + 追加能力键，复用既有 EVEX 编码路径；
   `dest,src/mem` 合并一行，双源加 `.NDS`；`vcvthf82ph` 的元组按
   窄源取 T8/T16/T32，其余按完整向量取 T16/T32/T64；ER/SAE 只写在
   L2 行，靠既有「装饰符只配寄存器源」规则拒绝内存。不改 C 代码。
3. **兼容性与影响面**：既有键的位序与掩码值不变（追加在末尾）；
   既有 2823 个形式与字节零变化；`--show-config` Golden 不变；
   新键只影响 `cpu avx10.1`/`avx10.2` 的解析与新指令门控。
4. **被否决的方案与理由**：见 ADR-0136 §3——复用
   `avx512fp16`/`avx512bf16`、只加一个 `avx10.2` 键、父级留空靠
   核心豁免、能力键三态、新增未核实型号、用 iced 1.22 作判据。
5. **验证方式**：NASM 3.02 实测字节 + SDM EVEX 字段表（ADR-0136
   §1）；**iced 1.22 对本批全部字节解为 `(bad)`，不作为判据**；
   矩阵约 30 条；单测覆盖 78 个形式与负例；反汇编 26 条 + 往返；
   `check_insn_tables.py`；审计刷新与 `--check`；Debug/Release
   CTest 全绿、构建零 warning。

## 允许改动的文件（白名单）

- `docs/adr/0136-avx10-fp8-saturating-convert.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-193-avx10-fp8-saturating-convert.md`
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
- `.ai/sessions/SESSION-20261130-33.md`

## 明确禁止

- 不得手改 `src/lang_cpu_tables.h` 与 `src/lang_insn_tables.h`；
  只能跑生成器。
- 不得复用 `avx512fp16`/`avx512bf16` 给 AVX10.2 指令开门。
- 不得把 iced 1.22 的 `(bad)` 当作「指令不存在」的证据。
- 不得在 `[isa]` 中间插入新键（只能末尾追加，否则改变既有掩码）。
- 不新增 CPU 型号预设；不新增类型词或诊断码。
- 不修改既有 2823 个形式或任何既有字节。

## 测试计划

### 红阶段（先失败）

- `tests/unit/test_lang_asm.c`：78 个形式的表驱动用例（含掩码、
  L0/L1/L2、ER/SAE、门控），预期新增用例先因 `AS121` 失败。
- `tests/unit/test_lang_disasm.c`：26 条 DecCase 与整段往返，
  预期解码失败。
- `tests/compare_nasm/nasm_syntax_matrix.py`：约 30 条，预期 tatum
  侧 `AS121`。
- 记录失败数。

### 绿阶段

- `tools/cpus.dat` 追加两键，重生成 `src/lang_cpu_tables.h`。
- `tools/insns.dat` 追加 78 行、`tools/xref_access.dat` 追加 26 条，
  重生成 `src/lang_insn_tables.h`。
- `python tests/check_insn_tables.py` 与
  `python tools/gen_cpu_tables.py` 后的一致性检查通过。

### 验证

- `nasm_syntax_matrix.py` 全量，新增条目逐字节 `same`。
- 审计报告重新生成并 `--check`。
- Debug/Release `--clean-first` 重建零 warning，CTest 全绿。
- `check_docs.py`、`doc_version.py --check`、`gen_test_docs.py --check`。
- 逐字节核对以 NASM 3.02 + SDM 为准；iced 限制写进日志与交接。

## DoD

- [x] 红阶段：先写测试并看到失败（记录失败数）
- [x] 绿阶段：实现后相关测试全绿
- [x] 按 `AGENTS.md` §2.2「指令数据行/编码表」行执行：
      `gen_insn_tables.py` + `check_insn_tables.py` +
      `nasm_diff_8086`/`iced_check_8086` + NASM/SDM 逐字节核对 +
      完整 Debug/Release CTest
- [x] `[isa]` 追加两键后既有键位序不变，`gen_cpu_tables.py` 重生成
- [x] 生成物已重新生成并通过检查脚本
- [x] 受控文档已升版且本卡只做一轮 `+0.1`
- [x] 审计报告已刷新且 `--check` 逐字节一致
- [x] 无新增编译警告（Debug/Release `--clean-first` 各 0 条）
- [ ] 提交信息含 type 前缀与编号锚点（TC-193 / ADR-0136），待授权

## 实际改动 / 偏离项（完成后填写）

- 红阶段：`test_lang_asm` 162/10532 失败、`test_lang_disasm` 27/4244
  失败（新助记符报 `AS121`，反汇编无法解码）。
- 绿阶段：`tools/cpus.dat` 追加 `avx10-1`/`avx10-2`（`[isa]` 71→73），
  `tools/insns.dat` 追加 78 行、`tools/xref_access.dat` 追加 26 条；
  `gen_cpu_tables.py` 与 `gen_insn_tables.py` 重生成，得到 2901 形式 /
  1407 助记符；`check_insn_tables.py` OK。
- 偏离项 1：ADR-0136 初稿把 FP8 的 F2/F3 写反；按 NASM 实测字节
  修正为 `vcvthf82ph=F2.M5:1E`、`vcvtph2hf8(s)=F3.M5:18/1B`、
  `vcvt2ph2*=NDS.F2.*`、`bias*=NDS.NP.*`、BF16 饱和=`F2.M5`，ADR
  的 D2 表与样例行已同步。
- 偏离项 2：tatum **没有 `oword`/`yword`/`zword` 尺寸前缀**，内存
  用例改为裸 `[rax+0x40]`（`qword` 保留）。`vcvtph2hf8(s)`/
  `vcvtph2bf8(s)` 的 L1 形式（dest `xmm`、源 m256）在裸内存下与
  L0 歧义，删去这 4 条内存用例；L0/L2 与其余形状的元组仍由
  `[rax+0x40]` 的 disp8 覆盖。文档本来就写明无 128/256 尺寸前缀，
  故不改语言行为。
- 验证：矩阵 708 条（688 NASM 通过、684 `same`、0 不符）；
  `test_lang_asm` 10688、`test_lang_disasm` 4429；审计
  1082/196/599 且 `--check` 一致；Debug/Release CTest 各
  284/284、构建零 warning。
