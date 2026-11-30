---
id: TC-187
title: AVX-512 标量浮点补口（vfixupimmss/sd、vfpclassss/sd、vgetmantss/sd）与 vrcp28sd/vrsqrt28sd 元组修正
status: Confirmed
level: L2
phase: P20
owner: funnyddq
created: 2026-11-30
adr: ADR-0131
---

# TC-187 AVX-512 标量浮点补口

## 状态

Confirmed（2026-11-30，用户在方案确认卡片上选定
「确认并开始实现（含 BUG-037）」）

## 目标

补 6 个助记符、6 条数据行，并修正两条既有形式的元组：

- 修约标量：`vfixupimmss`/`vfixupimmsd`（`NDS`、`LIG`、`T4`/`T8`），
  门控 `avx512f`；
- 分类标量：`vfpclassss`/`vfpclasssd`（`k` 目的、无 `NDS`、`LIG`、
  `T4`/`T8`），门控 `avx512dq`；
- 尾数标量：`vgetmantss`/`vgetmantsd`（`NDS`、`LIG`、`T4`/`T8`，
  操作码 `0F3A:27`），门控 `avx512f`；
- 缺陷修正 BUG-037：`vrcp28sd`/`vrsqrt28sd` 的元组 `T4` → `T8`。

编码机制零改动：只用既有 `EVEX.LIG`、`NDS`、`/r`、`+ib`、`T4/T8`
与类型词 `k`/`xmm/m32`/`xmm/m64`。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-02 生成物、INV-03 数据驱动、
  INV-04 行序、INV-06 诊断带位置）
- 设计章节：`docs/design-insn-tables.md`（EVEX 规格、元组、`LIG`、`NDS`）
- ADR：ADR-0131（本批，Proposed）、ADR-0130（上一批）、ADR-0115 D5
  （补码须另开 ADR/TC）、ADR-0074 D3（省略中位操作数）
- 上游计划项：`docs/plan/roadmap.md` §12「P20 补码」

## 变更级别与理由

L2：新增 6 个语言可见的助记符并改变生成物内容；按
`change-control.md` §1 与 ADR-0115 D5「补码须另开 ADR/TC」，须有
Accepted ADR。BUG-037 本身是 L0 修正，随本卡记录并按数据行验证矩阵执行。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：末尾按 mnemonic 连续追加 6 行；另把
     `vrcp28sd`/`vrsqrt28sd` 两行的 `.T4` 改为 `.T8`（ADR-0131 D1/D5）。
   - `tools/xref_access.dat`：6 条访存分类（ADR-0131 D2）。
   - `src/lang_insn_tables.h`：重新生成（形式 2582 → 2588、助记符
     1290 → 1296）；不手改。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：约 18 条 `same`。
   - `tests/unit/test_lang_asm.c`：六行逐字节、`disp8×4/8`、掩码/零合并、
     高位寄存器、失败路径与 BUG-037 回归。
   - `tests/unit/test_lang_disasm.c`：新增编码的渲染断言 + 整段往返。
   - `.ai/bug-log.md`：追加 BUG-037。
   - 文档：ADR-0131 与索引、`design-insn-tables.md` 批次记录、
     `development-status.md`、`development-log.md`、roadmap、本卡、
     交接记录。
2. **取向**：全部行为由数据行驱动，不在 C 代码里特判助记符；三组标量
   用显式 `xmm` + `xmm/m32|m64` + `LIG` + 元素字节元组；`vgetmant` 标量
   用 `0F3A:27`；`vfpclass` 用 `k` 目的且不加 `NDS`。生成器、编码器、
   反汇编器均不改。
3. **兼容性与影响面**：既有 2582 个形式的字节除 BUG-037 两条外零变化；
   新增行只增长生成表；不新增扩展键，CPU 表与位序不变；不改诊断码、
   CLI 与语法。BUG-037 修正使 `vrcp28sd`/`vrsqrt28sd` 的 `disp8` 比例由
   4 变 8，与 NASM/iced 一致。
4. **被否决的方案与理由**：见 ADR-0131 §3——`vgetmantss/sd` 复用 `26`、
   六行统一用 `vzx`、给 `vfpclassss/sd` 加 `NDS`、用 `T1`、保留
   `vrcp28sd` 的 `T4`、同批补 `vroundss/sd`、扩展审计模板、匹配器特判。
5. **验证方式**：NASM 3.02 与 iced-x86 实测字节（ADR-0131 §1 表）；
   矩阵约 18 条逐字节相同；单测覆盖 6 行与四条口径的负例；反汇编整段
   往返；BUG-037 的 `[rax+8]`→`01`、`[rax+64]`→`08`；审计 `--check`
   计数不变（1019/259/599）；`check_insn_tables.py` 通过；Debug/Release
   CTest 全绿、构建零 warning。

## 允许改动的文件（白名单）

- `docs/adr/0131-avx512-scalar-fp-gap.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-187-avx512-scalar-fp-gap.md`
- `tools/insns.dat`
- `tools/xref_access.dat`
- `src/lang_insn_tables.h`（仅重新生成）
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `.ai/bug-log.md`
- `docs/design-insn-tables.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/SESSION-20261130-27.md`

## 明确禁止

- 不得手改 `src/lang_insn_tables.h`；只能跑生成器。
- 不得改 `src/lang_asm.c`、`src/lang_disasm.c`、`tools/gen_insn_tables.py`、
  `tools/cpus.dat`、`src/lang_cpu_tables.h`。
- 不得改 `vrcp28sd`/`vrsqrt28sd` 两行以外的既有形式的字节。
- 不得为通过测试更新 Golden、放宽判据、删用例或跳过测试。
- 未获提交授权不得提交；其余通用禁止项见 `AGENTS.md` §8。

## 测试计划（先于实现填写）

- 新增/修改的测试：
  - `tests/unit/test_lang_asm.c`：六行各至少一条寄存器 + 一条 `disp8`
    内存（`ss`：`[rax+4]`→`01`、`[rax+64]`→`10`；`sd`：`[rax+8]`→`01`、
    `[rax+64]`→`08`），`vfixupimmss`/`vgetmantsd` 的掩码/零合并，
    `vfpclassss k2{k1}` 的掩码，高位寄存器 `xmm16/17/18`；BUG-037 的
    `vrcp28sd`/`vrsqrt28sd` `disp8=01/08`。
  - `tests/unit/test_lang_disasm.c`：六行的 DecCase 渲染断言 + 一段
    整段往返。
  - `tests/compare_nasm/nasm_syntax_matrix.py`：约 18 条，默认 `same`；
    `vfixupimmss/sd` 的三操作数简写各一条；`vgetmantss/sd` 的三操作数
    简写**不入矩阵**（NASM 拒收，见 ADR-0131 D4）。
- 红阶段命令与预期失败：先加矩阵与单测用例，跑
  `ctest -C Release -R "nasm_syntax_matrix|test_lang_asm|test_lang_disasm"`
  预期新增助记符报 `AS121`、BUG-037 的回归用例字节不符而失败。
- 失败路径：
  - `vfixupimmss xmm0, xmm1, xmm2`（缺 imm8）；
  - `vfixupimmss xmm0, xmm1, qword [rax], 3`（内存宽度错）；
  - `vgetmantss zmm0, zmm1, zmm2, 3`（标量无 512 位载体）；
  - `vfpclassss xmm0, xmm1, 3`（目的须为 `k`）；
  - `vfpclasssd k1, xmm2`（缺 imm8）。

## 验收

- [ ] 红阶段：先写测试并看到失败（记录命令 + 失败数）
- [ ] 绿阶段：实现后相关测试全绿（记录命令 + 通过数）
- [ ] 按 `AGENTS.md` §2.2「指令数据行/编码表」行执行：
      `gen_insn_tables.py` 重生成 + `check_insn_tables.py` +
      `nasm_diff_8086`/`iced_check_8086` + NASM/iced 逐字节核对 +
      完整 Debug/Release CTest
- [ ] 生成物已重新生成并通过检查脚本
- [ ] 受控文档已升版且本卡只做一轮 `+0.1`：
      `docs/adr/README.md` 1.53→1.54、`docs/design-insn-tables.md`
      0.62→0.63、`docs/plan/roadmap.md` 0.116→0.117、
      `docs/development-status.md` 2.84→2.85、
      `docs/development-log.md` 0.266→0.267
- [ ] BUG-037 已记入 `.ai/bug-log.md`
- [ ] 提交信息含 type 前缀与编号锚点（TC-187 / ADR-0131 / BUG-037）
- [ ] 无新增编译警告

## 需要同步的文档

- [ ] `docs/development-status.md`（快照与关键数字）
- [ ] `docs/development-log.md`（编年条目）
- [ ] `docs/design-insn-tables.md`（批次记录与标量元组结论）
- [ ] `docs/adr/README.md`（索引加 0131）
- [ ] `docs/plan/roadmap.md`（P20 第十一批）
- [ ] `.ai/bug-log.md`（BUG-037）

## 实际改动 / 偏离项（完成后填写）

| 文件 | 改动 | 关联 |
| --- | --- | --- |
| `docs/adr/0131-avx512-scalar-fp-gap.md` | 新建 ADR（Accepted，0.2） | D1–D7 |
| `docs/adr/README.md` | 索引加 0131；1.53→1.54 | 流程 |
| `tools/insns.dat` | 末尾追加 6 行；`vrcp28sd`/`vrsqrt28sd` 元组 `T4`→`T8` | D1/D5 |
| `tools/xref_access.dat` | 追加 6 条访存分类 | D2 |
| `src/lang_insn_tables.h` | 重新生成：2582→2588 形式、1290→1296 助记符 | INV-02 |
| `tests/compare_nasm/nasm_syntax_matrix.py` | 新增 23 条，全部 `same`；391→414 | D6 |
| `tests/unit/test_lang_asm.c` | 六行逐字节、`disp8×4/8`、掩码、高位寄存器、门控/缺 imm8 负例、BUG-037 回归；9497→9567 | D6 |
| `tests/unit/test_lang_disasm.c` | 9 条 DecCase + 9 行整段往返；2319→2404 | D6 |
| `.ai/bug-log.md` | 追加 BUG-037 | D5 |
| `docs/design-insn-tables.md` | 批次记录与标量口径；0.62→0.63 | 流程 |
| `docs/plan/roadmap.md` / `docs/development-status.md` / `docs/development-log.md` | P20 第十一批、快照与编年；0.117 / 2.85 / 0.267 | 流程 |
| `.ai/sessions/SESSION-20261130-27.md` | 本轮交接记录 | 流程 |

**红/绿证据**：红阶段（数据行未加、元组未改）`test_lang_asm` 33 项、
`test_lang_disasm` 10 项、`nasm_syntax_matrix` 失败；实现后三项全绿，
单测 9567 / 2404 checks，矩阵 414 条（392 条逐字节相同、不符 0）。

**偏离项**：无。审计计数不变（1019/259/599）——模板集不含 `k` 目的与
标量 imm8 形态，NASM 对所有模板都失败，六个助记符仍记「未定」；已写入
ADR-0131 D6 与 §4。`vgetmantss/sd` 的三操作数简写在 tatum 下被通用省略
规则接受、NASM 3.02 拒收，登记为已知超集（ADR-0131 D4）。
