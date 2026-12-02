---
card_id: TC-241
title: P21 批次六：一元与移位整数提升的 EVEX 形式
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-02
related_adr: [ADR-0179, ADR-0174, ADR-0175, ADR-0176, ADR-0178]
related_task: [P21 批次六]
related_inv: [INV-01, INV-02, INV-03, INV-04]
---

# TC-241 P21 批次六：一元与移位整数提升的 EVEX 形式

## 状态

Confirmed（2026-12-02 用户确认开工；ADR-0179 已置 Accepted）。

## 目标

按 ADR-0179 D1–D9 为一元与移位族补齐 APX 支持：

- `inc`/`dec`/`neg`/`not` 各获得 4 个 EVEX 宽度形状；前三条带 `NFOK`，
  `not` 不带（`not {nf}` 报 `AS265`）。
- `shl`/`sal`/`shr`/`sar`/`rol`/`ror`/`rcl`/`rcr` 各获得 12 个 EVEX
  形状（`cl`、隐式 1、imm8 × 8/16/32/64 位），全部带 `NFOK`。
- `test` 没有 EVEX，`test {evex}` / `test {nf}` 继续报 `AS266`。
- 既有传统行、无装饰符源码字节零变化；`imul`/`mul`/`div`/`idiv` 与
  REX2 扩面均不在本批。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01–INV-04）
- 设计章节：`docs/design-insn-tables.md`（编码种类、行序、`NFOK`/`SEL`）、
  `docs/syntax-v0.1.md` §9（`{evex}`/`{nf}` 与偏离清单）
- ADR：ADR-0179（本批，须 Accepted）、ADR-0174（`NFOK`/`SEL`）、
  ADR-0175（EVEX role）、ADR-0176（`rN/mN!`）、ADR-0178（NF 分组）
- 取证：NASM 3.02 `-f bin` 实测（`temp/probe_b6*.asm`，不入库）

## 变更级别与理由

L2：新增用户可见的 EVEX/`{nf}` 形式，改变 `inc`/`dec`/`neg`/`not` 与
八条移位助记符的可用语法与字节；按 `change-control.md` §1 必须有
Accepted 的 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：`$incdec` 追加 4 条 EVEX 模板；`$negnot` 拆成
     显式 `neg`/`not` 行并各加 4 条 EVEX；`$shift4` 与 `$rot` 各追加
     12 条 EVEX 模板；`sal` 追加 12 条 EVEX 行。
   - `tools/gen_insn_tables.py`：EVEX 校验的 `rm_idx` 跳过末尾 `cl`；
     EVEX 编码规格补 `+ibu`/`+n1` 后缀（rm 缺口的必要修正）。
   - `src/lang_asm.c`：`emit_evex` 用跳过 `cl` 的 `rm_last` 定位 rm；
     `emit_trailing_imm` 对 `IMM_N1` 不写字节。
   - `src/lang_disasm.c`：EVEX 解码同样用 `rm_last`；`n1` 不读字节、
     输出 `1`。
   - `src/lang_insn_tables.h`：由 `python tools/gen_insn_tables.py`
     重生成，不手改。
   - `tests/unit/test_lang_asm.c`：新增 TC-241 字节用例与负例。
   - `tests/unit/test_lang_disasm.c`：新增 EVEX 解码与整段往返。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc241-*`，含
     `test {evex}`/`not {nf}` 与 32/64 位 `{nf} shift, cl` 的标签。
   - 文档：ADR-0179 / ADR 索引、`syntax-v0.1.md`、`design-insn-tables.md`、
     `development-status.md`、`development-log.md`、审计报告（若数字变化）、
     本卡与会话交接。
2. **取向**
   - 只改数据行：EVEX 路径复用 `SEL`/`NFOK`、map4 与 `rN/mN!`；
     一元操作数走 `rm`，移位计数走 `imm`/`cl`。
   - 移位模板的 opcode 用 `{p:X}`（组号已是 `/N`），计数 1 用 `+n1`，
     imm8 用 `+ibu`；`D0/D1` 排在 `C0/C1` 之前。
   - 同一助记符的形式连续：传统行在前、EVEX 行在后；`sal` 与 `shl`
     行序一致。
   - 预计不改 `src/lang_asm.c` / `src/lang_disasm.c`、
     `tools/gen_insn_tables.py`、`tools/xref_access.dat`；不新增诊断码。
3. **兼容性与影响面**
   - 无装饰符源码字节零变化：`inc rax` 仍 `48 ff c0`、`shl rax, 1` 仍
     `48 d1 e0`、`not rax` 仍 `48 f7 d0`。
   - 形式数 3741 → 3853；生成表整体重写；助记符数与能力键数不变。
   - 审计模板若覆盖这些形状，统计会变化；报告须重生成并 `--check`。
   - 受影响旧路径：`insn_db_lookup()` 的表序、反汇编候选顺序；靠
     同助记符连续与逐字节对拍兜底。
4. **被否决的方案与理由**：见 ADR-0179 §4——`not` 标 `NFOK` 无语义；
   跟随 NASM 把 32/64 位 `{nf} shift, cl` 编成 VEX `shlx` 是跨指令
   替换；`test` 无 EVEX；与 REX2 合并影响面不同；拆组宏只是重复数据；
   一元不用 `rN/mN!` 会让裸内存静默落 8 位。
5. **验证方式（用例名 + 期望值来源）**
   - 逐字节来源：ADR-0179 §2 的 NASM 3.02 实测表：
     `tc241-inc-evex`（`62 f4 fc 08 ff c0`）、`tc241-inc-nf`、
     `tc241-dec-evex`、`tc241-neg-evex`、`tc241-neg-nf`、
     `tc241-not-evex`；`tc241-shl-evex-1`（`62 f4 fc 08 d1 e0`）、
     `tc241-shl-evex-cl`、`tc241-shl-evex-imm`、`tc241-shl-nf-1`、
     `tc241-shl-nf-cl-8`、`tc241-shl-nf-ax`、`tc241-shl-nf-eax`、
     `tc241-sal-evex`、`tc241-*-cl` 其余六条、`tc241-evex-egpr`。
   - 负例：`not {nf}`（`AS265`）、`test {evex}` / `test {nf}`（`AS266`）、
     `inc {evex} [rax]` / `shl {evex} [rax], 1`（`AS198`）、
     `shl al, -1`（`AS201`，不变）。
   - 偏离：`shl {nf} eax, cl` / `shl {nf} rax, cl` / `sal {nf} rax, cl`
     在 NASM 侧是 VEX `shlx`，登记 `gap`；`not {nf}` 登记 `gap:AS265`。
   - 往返：EVEX 文本重编字节不变（含 `{evex}`/`{nf}`、三档计数、
     显式宽度）；传统无装饰符字节不变。
   - 回归：完整 Debug/Release CTest、`nasm_syntax_matrix.py`、
     `iced_check.py`、审计 `--check`、`check_insn_tables.py`、
     `gen_insn_tables.py --check`、文档门禁、`git diff --check`。

## 白名单（允许改动的文件）

- `tools/insns.dat`
- `tools/gen_insn_tables.py`
- `src/lang_asm.c` / `src/lang_disasm.c`（仅 `cl`/`n1` 定位）
- `src/lang_insn_tables.h`（生成物，只重生成）
- `tests/unit/test_lang_asm.c` / `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/adr/0179-apx-unary-shift-batch6.md` / `docs/adr/README.md`
- `docs/syntax-v0.1.md` / `docs/design-insn-tables.md`
- `docs/development-status.md` / `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（仅数字变化时）
- `.ai/task-cards/TC-241-apx-unary-shift-batch6.md` / `.ai/sessions/`

## 明确禁止

- 不手改 `src/lang_insn_tables.h`，只重生成。
- 不改既有传统行的字节与行序；不给 `test` 增加 EVEX。
- 不新增诊断码；不改 `{evex}`/`{nf}` 的既有语义。
- 不跟随 NASM 把 `{nf} shift, cl` 的 32/64 位形式编成 VEX `shlx`。
- 不扩大范围到 `imul`/`mul`/`div`/`idiv`、`bt` 族或 REX2。
- 如需改 `src/lang_asm.c` / `src/lang_disasm.c`，先改本卡与 ADR 方案，
  不得直接写入。
- 通用禁止项引用 AGENTS.md §8。

## 测试计划（先于实现填写）

- 新增/修改的测试：`tests/unit/test_lang_asm.c` 的 TC-241 块、
  `tests/unit/test_lang_disasm.c` 的 TC-241 解码/往返块、
  `tests/compare_nasm/nasm_syntax_matrix.py` 的 `tc241-*`。
- 红阶段命令与预期失败：
  - `inc {evex} rax`、`neg {evex} rax`、`not {evex} rax`、
    `shl {evex} rax, 1`、`sal {evex} rax, 1` → `AS266`。
  - `inc {nf} rax`、`neg {nf} rax`、`shl {nf} rax, 1` → `AS266`。
  - 单元用例按上述现状断言失败，记录失败数。
- 失败路径：`not {nf}` → `AS265`；`test {evex}` / `test {nf}` →
  `AS266`；`inc {evex} [rax]` / `shl {evex} [rax], 1` → `AS198`；
  `shl al, -1` → `AS201`。

## 验收

- [x] 红阶段：先写测试并看到失败（记录命令 + 失败数）
- [x] 绿阶段：实现后相关测试全绿（记录命令 + 通过数）
- [x] 按 `AGENTS.md` §2.2「指令数据行/编码表」行执行完整验证：
      重生成 + `check_insn_tables.py` + NASM/iced 逐字节核对 +
      完整 Debug/Release ctest
- [x] 生成物已重新生成并通过检查脚本
- [x] 受控文档已升版且本卡只做一轮 `+0.1`
- [ ] 提交信息含 type 前缀与编号锚点（等提交授权）
- [x] 无新增编译警告

## 需要同步的文档

- [x] `docs/adr/README.md`（ADR-0179 行）
- [x] `docs/syntax-v0.1.md` §9（一元/移位 EVEX、`not`/`test` 留白）
- [x] `docs/design-insn-tables.md`（组拆分与行序记录）
- [x] `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（审计 `--check`
      一致，数字无变化，未改）
- [x] `docs/development-status.md`（快照）
- [x] `docs/development-log.md`（编年条目）
- [x] `.ai/sessions/`（交接）

## 实际改动 / 偏离项（完成后填写）

**红阶段**：`cmake --build build --config Debug` 后 `test_lang_asm` 51 项
失败、`test_lang_disasm` 28 项失败（全部为本卡新增用例）。

**绿阶段**：改 `tools/insns.dat` 并重生成（3741→**3853** 形式）后，
`test_lang_asm` **13423**、`test_lang_disasm` **8861** 全绿；矩阵
**1524** 条、与 EXPECT 不符 0；iced 276 例 0 mismatch；Debug/Release
各 **284/284**、0 warning。

**偏离项（方案变更）**：ADR-0179 D7 原写「编码器零改动」，实测
「rm 在前、`cl` 在后」的 EVEX 移位形式超出既有「末位是 rm」的假设，
必须补三处：生成器 `rm_idx` 跳过 `cl` 并支持 `+ibu`/`+n1`；
`emit_evex` 用 `rm_last`；`emit_trailing_imm` 对 `IMM_N1` 不写字节；
反汇编同样用 `rm_last` 并在 `n1` 时输出 `1`。三处均沿用 `modrm == 2`
与 legacy `n1` 的既有口径，既有字节零变化。已把
`tools/gen_insn_tables.py`、`src/lang_asm.c`、`src/lang_disasm.c`
补进白名单，并同步改写 ADR-0179 D7。

**矩阵偏离**：32/64 位 `{nf} shift, cl` 在 NASM 侧被换成 VEX `shlx`
（5 字节），本仓发 EVEX（6 字节），登记 `diff`；`not {nf}` 登记
`gap:AS265`；裸内存 `inc/shl {evex} [rax]` NASM 默认 byte、本仓
`AS119`，登记 `gap`。
