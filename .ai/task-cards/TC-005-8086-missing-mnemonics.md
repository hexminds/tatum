---
card_id: TC-005
title: 补齐 8086 缺失助记符与别名（rcl/rcr/sal/xlatb/repz/repnz）
level: L1
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0010]
related_task: [G5]
related_inv: [INV-01, INV-02, INV-03]
---

# TC-005 补齐 8086 缺失助记符与别名

> **状态说明**：本卡为 `Done`（2026-11-18 完成）。依据 ADR-0010 §2(5)
> 的 Non-goals 划定：本批只补数据行与别名，不新增编码语义，故定级 L1、
> 无需单独 ADR。前置的 TC-004 已完成，`rcl`/`rcr`/`sal` 的 `n1` 行与
> `D0`/`D1` 形式已一并写齐。

## 目标

8086 指令清单（128 项实测口径，见 ADR-0010 依据节的复现材料）里
剩余 5 项可编但缺助记符的写法可用：

```text
bits 16 / rcl ax, 1        → D1 D0      （TC-004 后）
bits 16 / rcr byte [bx], 1 → D0 1F
bits 16 / sal ax, 3        → C1 E0 03
bits 16 / xlatb            → D7
bits 16 / repz cmpsb       → F3 A6
bits 16 / repnz scasb      → F2 AE
```

## 依据

- ADR-0010 §2(5)：`rcl`/`rcr` 与别名（`sal`/`xlatb`/`repz`/`repnz`）
  属纯数据补行（别名另需 `prefix_kind` 三行），本批不做、另开 L1 卡。
- `docs/syntax-v0.1.md` §9.2（字符串指令与串前缀）、§9.6（移位与
  循环移位的既有形式）。
- `docs/plan/roadmap.md` §8 G3（短编码形式）之外的一类：这里补的是
  完全缺失的助记符，不是编码选择。
- 不变量：INV-01、INV-02（生成物）、INV-03（`repz`/`repnz` 走既有
  前缀机制，不新增编码路径）。

## 变更级别与理由

**L1**：只追加数据行（`insns.dat`）+ `lang_asm.c` 的
`prefix_kind` 增加两个别名分支；不改变任何既有助记符的语义或字节，
不新增编码种类、类型词或数据结构。按 `change-control.md` §1 属
「第一层纯数据行」，任务卡即可，无需 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：`$group rot` 增 `rcl:2`、`rcr:3` 两个成员
     （模板行已覆盖 `D2`/`D3`/`C0`/`C1`）；`$group shift4` 无法容纳
     `sal`（与 `shl` 同编码、不同助记符），单独追加 4 行
     `sal gprm8,cl → D2/4`、`gprmW,cl → D3/4`、
     `gprm8,imm → C0/4+ib`、`gprmW,imm → C1/4+ib` 与 2 条 `n1` 行
     （若 TC-004 已落地）；追加 `xlatb void → FIXED.D7`。
   - `src/lang_asm.c`：`prefix_kind` 增 `repz → PFX_REPE`、
     `repnz → PFX_REPNE` 两个分支（`prefix_name` 无需改：诊断里用
     规范名 `repe`/`repne` 更清楚，实现时在卡内记录该选择）。
   - `src/lang_insn_tables.h`：重新生成，不手改。
   - `tests/unit/test_lang_asm.c`：新增 6 条正例 + 1 条负例
     （`rcl ax, cl` 与 `sal` 在 `cpu 8086` 下 `,3` 必须报 80186 缺口，
     这条依赖 TC-003）。
   - `docs/syntax-v0.1.md`：§9.7 缺口表删掉 `rcl`/`rcr`/`lds`/`les`
     之外的助记符项（`lds`/`les` 归 TC-002）。
2. **取向**
   - `rcl`/`rcr` 直接进 `$group rot`：组宏按「每个成员 × 全部模板」
     展开，天然得到 4 个编码形式，且行序与 `rol`/`ror` 完全一致。
   - `sal` 不并进 `$group shift4`（组宏一键一值，`sal` 与 `shl` 同值
     会重复定义同一助记符），改为独立 4 行，位置紧邻 `shl` 之后；
     若考虑维护成本，也可在生成器里加「助记符别名」声明
     （`$alias sal shl`）——本卡选前者：数据文件里多 4 行比给生成器
     加一条新语法更划算（备选见下）。
   - `repz`/`repnz` 只在 `prefix_kind` 加分支，复用既有的前缀合法性
     校验与发射路径（`validate_prefix`/`prefix_byte`），不新增代码路径。
   - `xlatb` 走既有 `FIXED` 规格：`D7` 无操作数，零编码风险。
3. **兼容性与影响面**
   - 纯增量：不新增形式到既有助记符（`sal`/`xlatb` 是新助记符），
     `$group rot` 增成员只影响 `rcl`/`rcr` 自身；既有字节零变化。
   - `sal` 与 `shl` 同编码：若将来给 `shl` 加 `n1` 行，`sal` 必须同步
     加，否则两者在 8086 下行为不一致——写进 `design-insn-tables.md`
     §5 的批次记录，防后续批次漏改。
   - 生成物形式数增加（`rot` 组 +8、`sal` +6、`xlatb` +1），
     `docs/development-status.md` 的形式数需重测更新。
4. **被否决的方案与理由**
   - 在生成器里加 `$alias` 语法（一行声明 `sal`=`shl`）：需要改
     `gen_insn_tables.py` 的组宏展开与排序校验，并为一条别名引入
     新数据语法；4 行重复数据更便宜，且排序契约零风险。
   - 把 `sal` 映射到 `shl` 的 `InsnDef`（运行期别名表）：`INSN_DEFS`
     是二分查找的生成表，加运行期别名会绕开 `check_insn_tables.py`
     的一致性校验（生成物与数据文件不再一一对应）。
   - `repz`/`repnz` 在汇编器的助记符表里各建一行：前缀不是指令形式，
     会与 `validate_prefix` 的既有校验脱钩。
   - 一并补 `movs`/`cmps`/`scas`/`lods`/`stos` 的显式操作数形式
     （`movs byte [di], byte [si]`）：需要在 `STR_INSNS` 路径上解析
     两个内存操作数并校验段归属，属独立一类改动，本卡不做。
5. **验证方式**
   - 期望值来源：NASM 3.02 `bits 16` 实测（`rcl ax, 1`=`D1 D0`、
     `rcr byte [bx], 1`=`D0 1F`、`sal ax, 3`=`C1 E0 03`、
     `xlatb`=`D7`、`repz cmpsb`=`F3 A6`、`repnz scasb`=`F2 AE`）。
   - 单元：6 条正例（含字节断言）+ 1 条负例（`cpu 8086` 下
     `rcr ax, 3` 报 80186 缺口，依赖 TC-003）。
   - 数据：`python tools/gen_insn_tables.py` 后
     `python tests/check_insn_tables.py` 通过。
   - 完整 Debug/Release ctest（`testing.md` §1.1「指令数据行」行）。

## 允许改动的文件（白名单）

- `tools/insns.dat`
- `src/lang_insn_tables.h`（生成物）
- `src/lang_asm.c`（仅 `prefix_kind` 的两个别名分支）
- `tests/unit/test_lang_asm.c`
- `docs/syntax-v0.1.md`、`docs/design-insn-tables.md`
- `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`

## 明确禁止

- 不改 `STR_INSNS` 表（通用 `movs`/`cmps` 系列不在本卡）。
- 不改移位/循环移位的既有行序（`n1` 行插入位置由 TC-004 的规则决定）。
- 不改 `prefix_kind` 之外的前缀逻辑（不加新前缀、不改合法性检查）。
- 不给新行登记 `feat`（`rcl`/`rcr`/`sal`/`xlatb` 是 8086 指令；
  `C0`/`C1` 行的门控由 TC-003 统一处理）。
- 不手改生成头文件（INV-02）。
- 不提交（未获授权）。

## 测试计划（先于实现填写）

- 新增/修改的测试：`tests/unit/test_lang_asm.c` 约 7 条断言。
- 红阶段命令与预期失败：
  `ctest --test-dir temp/build-v2 -C Debug -R unit_lang_asm --output-on-failure`
  → 预期 6 条正例失败，失败原因为
  `unsupported instruction 'rcl'` / `'sal'` / `'xlatb'` 与
  `unsupported instruction 'repz'`，不是断言写错。
- 失败路径：`rcl ax, 3` 在 `cpu 8086` 下报 80186 缺口（依赖 TC-003）；
  `repz` 后跟非字符串指令必须报既有的前缀搭配错误。

## 验收

- [x] 红阶段：先加断言，`ctest -C Debug -R test_lang_asm` → **12 条失败**
      （8 正例 + 2 条前缀反例 × 两条断言），失败文案为
      `unsupported instruction 'rcl'` / `'sal'` / `'xlatb'`，以及 `repz`
      被当成普通助记符（`unsupported instruction 'repz'`）
- [x] 绿阶段：同上命令 → 通过（6636 项）
- [x] `gen_insn_tables.py`（1037 助记符 / 2169 形式）后
      `check_insn_tables.py` 通过（11 条非法行被拒、4 条合法行被接受）
- [x] NASM 3.02 对拍 17 例字节一致（12 例新助记符 + `xlat`/`repe`/`repne`/
      `rep movsb` 回归），另 5 例 `cpu 8086`/`cpu 186` 门控行为一致
- [x] 完整 Debug 与 Release ctest：222/223——唯一失败是并行工作线的
      `docs/compatibility/x86-shift-count-one-encoding.md` 缺 frontmatter
      （`check_docs`），与本批无关
- [x] 既有字节零变化：`ctest -R lang_` 全绿、无 Golden 改动
- [x] `doc_version.py --check` / `check_doc_cpu_names.py` /
      `gen_test_docs.py --check` 通过；`check_docs.py` 仅报上述外部文件；
      受控文档一轮 `+0.1`
- [ ] 提交——未获授权，本批未提交

## 需要同步的文档

- [x] `docs/syntax-v0.1.md` §9.6/§9.7：补写 `rcl`/`rcr`/`sal`/`xlatb`/
      `repz`/`repnz`，§9.7 加收口结论
- [x] `docs/design-insn-tables.md` §5：批次记录（含 `sal`/`shl` 同步约定）
- [x] `docs/development-status.md`：形式数与缺口表更新
- [x] `docs/development-log.md`、`.ai/sessions/`

## 实际改动 / 偏离项（完成后填写）

- **实际改动**：`tools/insns.dat`（`$group rot` 加 `rcl:2, rcr:3`；`sal`
  独立 6 行；`xlatb` 一行）、`src/lang_asm.c`（`prefix_kind` 增
  `repz`/`repnz`，别名为同分支的 `||`，不新增前缀种类）、生成头文件
  重生成、`tests/unit/test_lang_asm.c`（16 条断言：8 正例 + 2 前缀反例
  + 2 条 `cpu 8086` 下的 186 门控反例）。
- **偏离项**：
  1. 卡内「不给新行登记 `feat`」与 TC-003 冲突：`sal` 的 `C0`/`C1` 行
     **必须**带 `i80186`，否则 `sal ax, 3` 在 `cpu 8086` 下会被放行而
     `shl ax, 3` 被拒——同一编码两种行为。按「与 `shl` 保持一致」执行，
     `D0`/`D1` 与 `...,cl` 行仍为 `-`（8086 指令）。
  2. 卡内说 §9.7「删掉已补齐的助记符缺口」：实测该节本就没列
     `rcl`/`rcr`/`sal`/`xlatb`/`repz`/`repnz`（只在别处泛称），故改为
    在 §9.6 的算术/无操作数/前缀三处**补写**这些写法；§9.7 只加了
    收口结论。
  3. `docs/plan/roadmap.md`、`docs/07-traceability.md`、
     `docs/adr/0010-*.md` 不在白名单，但 G5/FR-65 的「TC-005 待办」
     状态会与实现矛盾，按「不留过期状态」同步（同 TC-003 的处理）。
- **实测字节**：`rcl ax, 1`=`D1 D0`、`rcr byte [bx], 1`=`D0 1F`、
  `sal ax, 3`=`C1 E0 03`、`sal ax, 1`=`D1 E0`、`xlatb`=`D7`、
  `repz cmpsb`=`F3 A6`、`repnz scasb`=`F2 AE`（均与 NASM 3.02 同）。
