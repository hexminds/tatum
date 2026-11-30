---
id: TC-186
title: AVX-512 浮点补口（vinsert/vextract 通道族、vfixupimmps/pd、标量 vrcp14/vrsqrt14）
status: Confirmed
level: L2
phase: P20
owner: funnyddq
created: 2026-11-30
adr: ADR-0130
---

# TC-186 AVX-512 浮点补口

## 状态

Confirmed（2026-11-30，用户在方案确认卡片上选定「确认并开始实现」）

## 目标

补 20 个助记符、24 条数据行，覆盖 AVX-512 浮点侧四组缺口：

- 插入通道：`vinsertf32x4`、`vinsertf32x8`、`vinsertf64x4`、
  `vinserti32x4`、`vinserti32x8`、`vinserti64x2`（L1/L2）、
  `vinserti64x4`，门控 `avx512f`（`i64x2` 为 `avx512dq`）；
- 抽取通道：`vextractf32x4`、`vextractf32x8`、`vextractf64x4`、
  `vextracti32x4`、`vextracti32x8`、`vextracti64x2`（L1/L2）、
  `vextracti64x4`，门控同上；
- 修约：`vfixupimmps`/`vfixupimmpd`（各 1 条全向量 + 1 条广播），
  `avx512f`；
- 标量近似倒数：`vrcp14ss`/`vrcp14sd`/`vrsqrt14ss`/`vrsqrt14sd`，
  `LIG`，`avx512f`。

编码机制零改动：只用既有 `EVEX.L1/L2`、`NDS`、`/s`、`+ib`、
`T16/T32/T4/T8/TFV` 与类型词。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-02 生成物、INV-03 数据驱动、
  INV-04 行序、INV-06 诊断带位置）
- 设计章节：`docs/design-insn-tables.md`（EVEX 规格、元组、`/s`、
  `L1/L2`、广播）、`docs/syntax-v0.1.md` §9（无需新增语法）
- ADR：ADR-0130（本批，Proposed）、ADR-0129（上一批）、ADR-0115
  （审计口径）、ADR-0124（P20 分批）、ADR-0074 D3（省略中位操作数）
- 上游计划项：`docs/plan/roadmap.md` §12「P20 补码」

## 变更级别与理由

L2：新增 20 个语言可见的助记符，改变生成物内容（指令表）；按
`change-control.md` §1 与 ADR-0115 D5「补码须另开 ADR/TC」，须有
Accepted ADR。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：按族追加 24 行（ADR-0130 D1）。
   - `tools/xref_access.dat`：20 条访存分类（ADR-0130 D2）。
   - `src/lang_insn_tables.h`：重新生成（形式 2558 → 2582、助记符
     1270 → 1290）；不手改。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：约 30 条 `same`。
   - `tests/unit/test_lang_asm.c`：逐字节、`disp8` 比例、广播、W 位、
     高位寄存器与失败路径。
   - `tests/unit/test_lang_disasm.c`：新增编码的渲染断言 + 整段往返。
   - 文档：ADR-0130 与索引、`design-insn-tables.md` 批次记录、审计
     报告、`development-status.md`、`development-log.md`、roadmap、
     本卡、交接记录。
2. **取向**：全部行为由数据行驱动，不在 C 代码里特判助记符；插入/抽取
   用显式 `zmm/ymm/xmm` 与 `L1/L2` 表达 SDM 的合法宽度，不用 `vzx`；
   广播只给打包 `vfixupimm`；标量用 `LIG` + 元素字节元组。复用既有
   `EVEX.L1/L2` 写法（`vinsertf64x2` 同族模板），生成器、编码器、
   反汇编器均不改。
3. **兼容性与影响面**：既有 2558 个形式的字节零变化；新增行只增长
   生成表；不新增扩展键，CPU 表与位序不变；不改诊断码、CLI 与语法。
   既有 `vinsertf64x2`/`vextractf64x2` 行不动。
4. **被否决的方案与理由**：见 ADR-0130 §3——`vzx`+`LIG` 单行、给
   512 位独有形式补 128/256 位行、标量用 `T1`、同批补
   `vfixupimmss/sd`、改审计模板、匹配器特判省略 imm8。
5. **验证方式**：NASM 3.02 与 iced-x86 实测字节（ADR-0130 §1 表）；
   矩阵约 30 条逐字节相同；单测覆盖 24 行与四条口径的负例；反汇编
   整段往返；审计重跑后候选 272 → 259、两侧都成功 1006 → 1019 且
   `--check` 复现；`check_insn_tables.py` 通过；Debug/Release CTest
   全绿、构建零 warning。

## 允许改动的文件（白名单）

- `docs/adr/0130-avx512-fp-gap.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-186-avx512-fp-gap.md`
- `tools/insns.dat`
- `tools/xref_access.dat`
- `src/lang_insn_tables.h`（仅重新生成）
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `docs/design-insn-tables.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/SESSION-20261130-26.md`

## 明确禁止

- 不得手改 `src/lang_insn_tables.h`；只能跑生成器。
- 不得改 `src/lang_asm.c`、`src/lang_disasm.c`、`tools/gen_insn_tables.py`、
  `tools/cpus.dat`、`src/lang_cpu_tables.h`。
- 不得改既有 `vinsertf64x2`/`vextractf64x2` 行的字节。
- 不得为通过测试更新 Golden、放宽判据、删用例或跳过测试。
- 未获提交授权不得提交；其余通用禁止项见 `AGENTS.md` §8。

## 测试计划（先于实现填写）

- 新增/修改的测试：
  - `tests/unit/test_lang_asm.c`：每族至少一条寄存器 + 一条 `disp8`
    内存 + 掩码/零合并，覆盖 `[rax+16]`→`01`（T16）、`[rax+32]`→`01`
    （T32）、`[rax+64]`→`04`/`02`、`{1to16}`→`10`、`{1to8}`→`08`、
    标量 `[rax+4]`→`01`/`[rax+64]`→`10`、`[rax+8]`→`01`/`[rax+64]`→`08`；
    高位寄存器 `zmm16/zmm17/xmm18`；负例见下。
  - `tests/unit/test_lang_disasm.c`：D1 每族的 DecCase 渲染断言 + 一段
    24 行的整段往返。
  - `tests/compare_nasm/nasm_syntax_matrix.py`：约 30 条，默认 `same`。
- 红阶段命令与预期失败：先加矩阵与单测用例，跑
  `ctest -C Release -R "nasm_syntax_matrix|test_lang_asm|test_lang_disasm"`
  预期在新增助记符上报 `AS121`（未实现）而失败。
- 失败路径：
  - `vinsertf32x4 ymm0, ymm1, xmm2, 1`（SDM 无 128/256 位载体）；
  - `vinsertf32x8 zmm0, zmm1, xmm2, 1`（源宽度错）；
  - `vinserti64x2 xmm0, xmm1, xmm2, 1`（无 128 位载体）；
  - `vfixupimmps zmm0, zmm1, zmm2`（缺 imm8）；
  - `vrcp14ss xmm0, xmm1, qword [rax]`（标量宽度错）；
  - 缺 `avx512vl` 时编 `vinsertf32x4` 以外的 L1 形式（`vinserti64x2
    ymm,...`）。

## 验收

- [ ] 红阶段：先写测试并看到失败（记录命令 + 失败数）
- [ ] 绿阶段：实现后相关测试全绿（记录命令 + 通过数）
- [ ] 按 `AGENTS.md` §2.2「指令数据行/编码表」行执行：
      `gen_insn_tables.py` 重生成 + `check_insn_tables.py` +
      `nasm_diff_8086`/`iced_check_8086` + NASM/iced 逐字节核对 +
      完整 Debug/Release CTest
- [ ] 生成物已重新生成并通过检查脚本
- [ ] 受控文档已升版且本卡只做一轮 `+0.1`：
      `docs/adr/README.md` 1.52→1.53、`docs/design-insn-tables.md`
      0.61→0.62、审计报告 1.0→1.1、`docs/plan/roadmap.md`
      0.115→0.116、`docs/development-status.md` 2.83→2.84、
      `docs/development-log.md` 0.265→0.266
- [ ] 提交信息含 type 前缀与编号锚点（TC-186 / ADR-0130）
- [ ] 无新增编译警告

## 需要同步的文档

- [ ] `docs/development-status.md`（快照与关键数字）
- [ ] `docs/development-log.md`（编年条目）
- [ ] `docs/design-insn-tables.md`（批次记录与元组结论）
- [ ] `docs/adr/README.md`（索引加 0130）
- [ ] `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重跑）
- [ ] `docs/plan/roadmap.md`（P20 第十批）

## 实际改动 / 偏离项（完成后填写）

| 文件 | 改动 | 关联 |
| --- | --- | --- |
| `docs/adr/0130-avx512-fp-gap.md` | 新建 ADR（Accepted，1.0） | D1–D7 |
| `docs/adr/README.md` | 索引加 0130；1.52→1.53 | 流程 |
| `tools/insns.dat` | 末尾追加 24 行（20 助记符，四组） | D1 |
| `tools/xref_access.dat` | 追加 20 条访存分类 | D2 |
| `src/lang_insn_tables.h` | 重新生成：2558→2582 形式、1270→1290 助记符 | INV-02 |
| `tests/compare_nasm/nasm_syntax_matrix.py` | 新增 31 条，全部 `same`；360→391 | D5 |
| `tests/unit/test_lang_asm.c` | 四组逐字节、`disp8×16/32`、广播、L1/L2、高位寄存器、门控与缺 imm8 负例；9416→9497 | D5 |
| `tests/unit/test_lang_disasm.c` | 15 条 DecCase + 25 行整段往返；2150→2319 | D5 |
| `docs/comparison/nasm-insn-coverage-audit-2026-11.md` | 重跑：两侧成功 1006→1019、候选 272→259、未定 599，`--check` 复现；1.0→1.1 | D5 |
| `docs/design-insn-tables.md` | 批次记录与四条口径；0.61→0.62 | 流程 |
| `docs/plan/roadmap.md` / `docs/development-status.md` / `docs/development-log.md` | P20 第十批、快照与编年；0.116 / 2.84 / 0.266 | 流程 |
| `.ai/sessions/SESSION-20261130-26.md` | 本轮交接记录 | 流程 |

**红/绿证据**：红阶段由改前审计报告（1.0）与 Release 二进制代偿——
20 个助记符在 `--syntax nasm` 下报 `AS121`，其中 13 条是候选、7 个
抽取助记符为「未定」；实现后矩阵 391 条全 `same`、单测与双配置 CTest
全绿。

**偏离项**：无。`vfixupimmss/sd` 按 D7 留待下一批；抽取族的审计
「未定」计数不变（模板不覆盖内存目的形态），已写入 ADR-0130 §3–§4。
