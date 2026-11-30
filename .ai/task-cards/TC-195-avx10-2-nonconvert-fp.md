---
id: TC-195
title: P20 第十八批：AVX10.2 浮点非转换专用项
status: Confirmed
level: L2
phase: P20
owner: funnyddq
created: 2026-11-30
adr: ADR-0138
---

# TC-195 AVX10.2 浮点非转换专用项

## 状态

Confirmed（2026-11-30，用户确认「按方案开工」：42 助记符 / 76 形式）

## 目标

补齐 AVX10.2 的浮点非转换族，共 42 个助记符 / 76 个形式：

- **BF16（30 个助记符 / 61 个形式）**：
  `vaddbf16`、`vsubbf16`、`vmulbf16`、`vdivbf16`、`vmaxbf16`、
  `vminbf16`、`vminmaxbf16`、`vsqrtbf16`、`vscalefbf16`、
  `vgetexpbf16`、`vgetmantbf16`、`vrcpbf16`、`vrsqrtbf16`、
  `vreducebf16`、`vrndscalebf16`、`vfpclassbf16`、`vcmpbf16`、
  `vcomisbf16`，以及 `vfmadd{132,213,231}bf16`、
  `vfmsub{132,213,231}bf16`、`vfnmadd{132,213,231}bf16`、
  `vfnmsub{132,213,231}bf16`。
- **VMINMAX（6 个助记符 / 9 个形式）**：
  `vminmaxps`、`vminmaxpd`、`vminmaxph`、`vminmaxss`、`vminmaxsd`、
  `vminmaxsh`。
- **VCOMX/VUCOMX（6 个助记符 / 6 个形式）**：
  `vcomxss`、`vcomxsd`、`vcomxsh`、`vucomxss`、`vucomxsd`、
  `vucomxsh`。

全部挂既有 `avx10-2` 能力键。不新增能力键、CPU 型号预设、类型词、
`BC` 标记或诊断码，不改编码器/反汇编器核心逻辑。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01、INV-02、INV-03、INV-04、
  INV-08）
- 设计章节：`docs/design-insn-tables.md`（EVEX map 5/6、广播与元组、
  `BC` 标记）、`docs/syntax-v0.1.md` §9.7
- ADR：ADR-0138（本批）、ADR-0133（map 5/6 与 `m16bcst`）、
  ADR-0134（`BC32` 与 FMA `$group`）、ADR-0136（`avx10-1`/`avx10-2`、
  AVX10.2 无 iced 基线）、ADR-0137（BF16 转换）
- 上游计划项：`docs/plan/roadmap.md` §12「P20 补码」；审计报告候选
  与 NASM 3.02 手册 Appendix F.1.108/109/112

## 变更级别与理由

L2：新增 42 个语言可见助记符与 76 个编码形式，改变 `insns.dat` 与
生成物；按 `change-control.md` §1 须有 Accepted ADR。既有 2919 个
形式、74 个能力键与全部既有字节不变。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：末尾按 ADR-0138 D2 追加 76 行；FMA 的 12 个
     助记符用 6 个 `$group` 压缩（与 FP16 FMA 同法）。
   - `tools/xref_access.dat`：追加 42 条访存分类。
   - `src/lang_insn_tables.h`：跑 `gen_insn_tables.py` 重新生成。
   - `tests/unit/test_lang_asm.c`：76 个形式的期望字节；掩码、三档
     广播、`{sae}` 正反例、`NM`、门控与负例。
   - `tests/unit/test_lang_disasm.c`：42 个助记符 DecCase + 整段往返。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：约 42 条 `same`，
     广播只用零位移。
   - 文档：ADR-0138 与索引、`syntax-v0.1.md`、`design-insn-tables.md`、
     `roadmap.md`、`development-status.md`、`development-log.md`、
     `.ai/bug-log.md`（BUG-042）、审计报告、本卡、交接记录。
2. **取向**：纯数据补码。复用 EVEX 现有 map 1/3/5/6、`vzx`、`m16bcst`
   /`m32bcst`/`m64bcst`、`TFV`/`T2`/`T4`/`T8`、`BC8/16/32`、`NDS`、
   `NM`、`SAE` 与 `+ib`。BF16 无 ER/SAE；VMINMAX 只收裸 `{sae}`；
   VCOMX 是 `NM.SAE` 两操作数。FMA 用 `$group` 压缩。
3. **兼容性与影响面**：只在 `insns.dat` 末尾追加，行序不影响既有
   形式；既有字节、`--show-config` Golden、能力键位序不变。新增
   `NM` 行只影响本批助记符的装饰符校验。
4. **被否决的方案与理由**：见 ADR-0138 §3——挂
   `avx512bf16`/`avx512fp16`、新增 BF16 专用键、跟随 NASM 的 4 字节
   disp8 刻度、给 BF16 加 SAE、混入整数 VNNI/媒体与零扩展拷贝。
5. **验证方式**：NASM 3.02 实测字节 + SDM 字段/元组规则（iced-x86
   1.22 对本批全部 `(bad)`，ADR-0136 先例）；矩阵约 42 条；单测覆盖
   76 个形式与负例；反汇编 42 条 + 往返；`check_insn_tables.py`；
   审计重生成与 `--check`；Debug/Release CTest 全绿、构建零 warning。

## 允许改动的文件（白名单）

- `docs/adr/0138-avx10-2-nonconvert-fp.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-195-avx10-2-nonconvert-fp.md`
- `tools/insns.dat`
- `tools/xref_access.dat`
- `src/lang_insn_tables.h`（仅重新生成）
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与
  `--check`）
- `docs/syntax-v0.1.md`
- `docs/design-insn-tables.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/bug-log.md`
- `.ai/sessions/SESSION-20261130-35.md`

## 明确禁止

- 不得手改 `src/lang_insn_tables.h`；只能跑生成器。
- 不得新增或修改 `tools/cpus.dat`、`src/lang_cpu_tables.h`、能力键、
  类型词、`BC` 标记或诊断码。
- 不得把本批指令挂到 `avx512bf16`/`avx512fp16`/`avx10-1`。
- 不得给 BF16 形式加 `ER`/`SAE`；不得给 VCOMX 加掩码。
- 不得跟随 NASM 的 4 字节 disp8 刻度（BUG-040/BUG-042）；16 位广播
  统一 `.T2`。
- 不得在矩阵或单测里登记未经 SDM 依据的非零 16 位 disp8 字节。
- 不得修改既有 2919 个形式或任何既有字节。

## 测试计划

### 红阶段（先失败）

- `tests/unit/test_lang_asm.c`：76 个形式的表驱动用例与负例，预期
  先因 `AS121` 失败；记录失败数。
- `tests/unit/test_lang_disasm.c`：42 条 DecCase 与整段往返，预期
  解码失败。
- `tests/compare_nasm/nasm_syntax_matrix.py`：约 42 条，预期 tatum
  侧 `AS121`。

### 绿阶段

- `tools/insns.dat` 追加 76 行、`tools/xref_access.dat` 追加 42 条，
  重生成 `src/lang_insn_tables.h`。
- `python tests/check_insn_tables.py` 通过。

### 验证

- `nasm_syntax_matrix.py` 全量，新增条目逐字节 `same`。
- 审计报告重新生成并 `--check`。
- Debug/Release `--clean-first` 重建零 warning，CTest 全绿。
- `check_docs.py`、`doc_version.py --check`、`gen_test_docs.py --check`。

## DoD

- [x] 红阶段：先写测试并看到失败（记录失败数）
- [x] 绿阶段：实现后相关测试全绿
- [x] 按 `AGENTS.md` §2.2「指令数据行/编码表」行执行：
      `gen_insn_tables.py` + `check_insn_tables.py` + NASM 逐字节核对 +
      完整 Debug/Release CTest
- [x] 生成物已重新生成并通过检查脚本
- [x] 受控文档已升版且本卡只做一轮 `+0.1`
- [x] 审计报告已刷新且 `--check` 逐字节一致
- [x] BUG-042 已记录（NASM 3.02 的 AVX10.2 16 位 disp8 缺陷）
- [x] 无新增编译警告（Debug/Release `--clean-first` 各 0 条）
- [ ] 提交信息含 type 前缀与编号锚点（TC-195 / ADR-0138），待授权

## 实际改动 / 偏离项

### 实际改动

- `tools/insns.dat`：末尾追加 76 个数据行（另 6 个 `$group` 指令与
  4 行注释），文件 3616→3685 行。
- `tools/xref_access.dat`：追加 42 条访存分类。
- 生成物：`python tools/gen_insn_tables.py` 重生成；
  `check_insn_tables.py` 2995 形式 / 1457 助记符 / 74 键。
- 测试：`test_lang_asm` 10780→**11006**（76 个形式 + 掩码/广播/
  `{sae}`/门控/负例）；`test_lang_disasm` 4535→**4854**（42 条
  DecCase + 装饰符代表 + 整段往返）；`nasm_syntax_matrix.py`
  724→**774**（新增 50 条，0 条不符）。
- 文档：ADR-0138（Accepted 0.2）与索引、`syntax-v0.1.md`、
  `design-insn-tables.md`、`roadmap.md`、`development-status.md`、
  `development-log.md`、`.ai/bug-log.md`（BUG-042）、审计报告
  （0.5→0.6，两侧成功 1104 / 候选 174 / 未定 599）、交接记录
  `SESSION-20261130-35.md`。

### 偏离项

1. **助记符数 45 → 42**：原把 VMINMAX 的 6 个助记符 / 9 个形式误记为
   9 / 9；用户批准的是同一批指令与 76 个形式，指令集合未变。
   ADR-0138、本卡、ADR 索引与状态文档已按 42 修正。
2. **BF16 两操作数简写未登记**：NASM 不接受
   `vaddbf16 xmm0, xmm1`；tatum 的 NDS 既有「省略中位取目的」行为
   保留，不新增行、不改匹配逻辑。
3. **VMINMAX 的 SAE 宽度**：打包 128/256 位由既有 `AS224` 拒绝，
   内存源由 `AS225` 拒绝；数据行只在寄存器行声明 `SAE`。
4. **16 位 disp8 与 NASM 存在已知字节差**：tatum 按 SDM 用 `.T2`，
   NASM 3.02 用 4 字节刻度（BUG-042）；矩阵只登记零位移，单测
   显式断言 `T2` 字节。
5. **审计「未定」599 不变**：BF16 算术模板是两操作数写法，两侧都拒；
   候选只减 14（BF16 数学 8 + VCOMX 6）。
