---
id: TC-201
title: P20 第二十三批：AVX-VNNI VEX 族
status: Confirmed
level: L2
phase: P20
owner: funnyddq
created: 2026-12-01
adr: ADR-0144
---

# TC-201 AVX-VNNI VEX 族

## 状态

Confirmed（2026-12-01T00:56:20+08:00，用户确认「按方案开工」：
16 行 VEX 数据、3 键、4 个型号预设，EVEX 行保持在前）

## 目标

在 ADR-0143 的 `{vex}` 机制之上，补齐 NASM 手册 F.1.79～F.1.81
的 16 个 AVX-VNNI VEX 助记符（基础 VNNI 4、INT8 6、INT16 6）。
每个助记符一行 `vx,vx,vx/mvx`，共 **16 个新数据行**；手册的
32 个 xmm/ymm 形态由 `vx` + VEX.L 覆盖。默认 EVEX 字节零变化。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-02、INV-04、INV-06）
- 设计章节：`docs/design-insn-tables.md`（VEX/EVEX 生成物 `.kind`）
- ADR：ADR-0144（本批，Proposed）、ADR-0002、ADR-0054、
  ADR-0115 D5、ADR-0139、ADR-0143
- 上游事实：NASM 3.02 手册附录 F.1.79～F.1.81 + 逐字节实测
  （ADR-0144 §1）；CPUID 位见 ADR-0144 §1

## 变更级别与理由

L2：新增 3 个能力键、4 个型号预设特性、16 个助记符的 VEX 编码
路径，语言可见能力强于纯数据补行；但不动编码器/反汇编器源码、
不新增诊断码、不改既有指令字节。需 Accepted ADR 后才能落地。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/cpus.dat`： `[isa]` 末尾追加 `avxvnni` /
     `avxvnniint8` / `avxvnniint16`（父 `avx`）；
     `alderlake`/`raptorlake`/`sapphirerapids`/`zen4` 预设追加
     `avxvnni`。不为 INT8/INT16 改型号预设。
   - `src/lang_cpu_tables.h`：只跑 `tools/gen_cpu_tables.py`
     重新生成。
   - `tools/insns.dat`：按助记符分组，在每个助记符**既有 EVEX
     行之后**追加 16 行 `VEX.NDS.<pp>.0F38:<op>/r`，操作数
     `vx,vx,vx/mvx`，键见 ADR-0144 §2 D2 表。
   - `src/lang_insn_tables.h`：只跑 `tools/gen_insn_tables.py`
     重新生成。
   - `tools/xref_access.dat`：16 个助记符已有 `- - r`，**不改**。
   - `tests/unit/test_lang_asm.c`：16 行 × xmm/ymm 寄存器与内存
     期望字节；默认 EVEX 守卫；`cpu avxvnni*` 与门控负例。
   - `tests/unit/test_lang_disasm.c`：16 个 VEX DecCase + 往返。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：32 条
     `tc201-*` 全 `same` + 4 条无 `{vex}` 的 EVEX 守卫。
   - 文档：ADR-0144 转正与索引、`syntax-v0.1.md`、
     `design-insn-tables.md`、`plan/roadmap.md`、
     `development-status.md`、`development-log.md`、审计报告、
     `.ai/sessions/`。
2. **取向**：只加数据和键，不改源码。`vx` 一词覆盖 xmm/ymm；
   EVEX 行在前保证 INV-04 首匹配仍给 NASM 默认字节，`{vex}`
   过滤后取后置 VEX 行。反汇编靠 `insns.dat` 唯一源自动获得。
3. **兼容性与影响面**：`cpu all`、默认方言、既有矩阵条目、
   既有反汇编输出与诊断码全部不变；新增的是显式 `{vex}` 路径
   和三个可显式开启的能力键。16 个助记符已有 EVEX 行，故助记符
   仍 **1512**、形式 3118→**3134**；能力键 78→**81**；
   `xref_access.dat` 行数不变。
4. **被否决的方案与理由**：见 ADR-0144 §3——VEX 行前置、复用
   AVX-512/AVX10 键、固定 xmm/ymm 双写、全局 EVEX 优先、
   INT8/16 改型号预设、新建诊断码。
5. **验证方式**：红→绿 TDD；NASM 3.02 逐字节判据；矩阵
   `tc201-*` 全 `same`；`check_insn_tables.py` /
   `check_doc_cpu_names.py` / 审计 `--check` / 文档门禁；
   Debug/Release 全量构建与 CTest，0 warning。

## 允许改动的文件（白名单）

- `docs/adr/0144-avx-vnni-vex-family.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-201-avx-vnni-vex-family.md`
- `tools/cpus.dat`
- `src/lang_cpu_tables.h`（仅重新生成）
- `tools/insns.dat`
- `src/lang_insn_tables.h`（仅重新生成）
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/syntax-v0.1.md`
- `docs/design-insn-tables.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`
- `.ai/sessions/SESSION-20261201-02.md`

## 明确禁止

- 不得改 `src/lang_asm.c`、`src/lang_disasm.c` 或任何编码器/
  反汇编器源码；不得新增诊断码或改 `AS259` 文案。
- 不得把 VEX 行插到 EVEX 行之前，不得重排/改写既有数据行。
- 不得写 32 行固定宽度 VEX 数据；不得新增类型词或广播标记。
- 不得复用 `avx512vnni` / `avx10vnniint8` /
  `avx10vnniint16` 放行 VEX 形式。
- 不得在 `xref_access.dat` 增加已存在助记符的重复分类行。
- 不得实现 `{evex}` / `LATEVEX` / `NOEVEX`。

## 测试计划

### 红阶段（先失败）

- `test_lang_asm`：新增 16 助记符的 `{vex}` 正例，当前应因
  「无 VEX 形式」报 `AS259`；记录失败数。
- `test_lang_disasm`：新增 VEX 字节 DecCase，当前解码失败。
- `nasm_syntax_matrix --filter tc201`：32 条全不符（tatum 侧
  `AS259`）；记录红灯。

### 绿阶段

- 追加 3 键、4 预设、16 行数据并重生成两张表；新增用例全绿，
  既有单测计数只增不减。
- 审计重生成并 `--check`；本批三向量操作数超出当前模板集，
  候选 138 / 未定 599 不变，计数不作验收判据。

### 验证

- `diag_codes_check` / `gen_diag_codes.py --check`（码数不变）、
  `check_insn_tables.py`、`check_doc_cpu_names.py`、
  `check_docs.py`、`doc_version.py --check`、
  `gen_test_docs.py --check` 全绿。
- Debug/Release 构建 0 warning；CTest 各全绿；既有默认字节
  守卫用例无 `diff`。

## DoD

- [ ] ADR-0144 Accepted、本卡 Confirmed（用户确认后）
- [ ] 红阶段失败证据留存
- [ ] 3 键 + 4 预设 + 16 数据行 + 两张生成表落地
- [ ] 单测、矩阵、反汇编、审计与门禁全绿
- [ ] 数字同步（`development-status.md` 统一取数）
- [ ] 交接记录 + 提交（用户授权后）
