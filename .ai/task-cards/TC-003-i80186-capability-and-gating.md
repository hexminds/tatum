---
card_id: TC-003
title: i80186 能力档与 186 专有形式的门控
level: L2
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0010]
related_task: [G5]
related_inv: [INV-01, INV-02, INV-03]
---

# TC-003 i80186 能力档与 186 专有形式的门控

> **状态说明**：本卡为 `Confirmed`。ADR-0010 已于 2026-11-18 转
> `Accepted`，且**前置的 TC-004（`D0`/`D1`）已完成**，顺序满足。
>
> **实施顺序**：本卡必须晚于 TC-004（`D0`/`D1` 隐式 1 形式）——否则
> `cpu 8086` 下 `shl ax, 1` 会在中间态从「编成 186 编码」变成「报能力
> 缺口」，属可避免的回归。

## 目标

`bits 16` 下 `cpu 8086` 对 186 专有形式报能力缺口，`cpu 80186`/
`cpu 286` 正常编码；未出现 `cpu` 的源码字节零变化。可判定标准：

```text
bits 16 / cpu 8086 / pusha      → error: instruction 'pusha' requires 80186,
                                  which is not enabled by cpu '8086'
bits 16 / cpu 80186 / pusha     → 60
bits 16 / cpu 286  / push 0x10  → 6A 10
bits 16 / cpu 8086 / shl ax, cl → D3 E0（不受影响）
```

## 依据

- ADR-0010（**Proposed**，§2(1)(2)、§3 备选否决、§6 NASM 3.02 实测表）。
- FR-65（`bits 16` 与 8086 支持）：本卡修正其中 `pusha`/`popa`/
  `insb`/`insw`/`outsb`/`outsw` 的 ISA 归属（实为 80186），并新增一条
  需求记录「`cpu` 对 16 位整数指令的世代门控」。
- `docs/syntax-v0.1.md` §9.3（`cpu` 与 `[isa]` 键表）、§9.7（缺口表）。
- `docs/plan/roadmap.md` §8：G 组新增 G5「186 能力档与门控」。
- 不变量：INV-01（规范/实现/测试一致）、INV-02（生成物只重生成）、
  INV-03（行为由数据表驱动，不加助记符黑名单）。

## 变更级别与理由

**L2**：`cpu 8086` 下原本能编过的源码（`push 0x10`、`shl ax, 3`、
`pusha` 等）变为错误，属「语言可见行为」；`[isa]` 新增键并改变
`80186`/`80286` 及全部 32/64 位型号的能力掩码，属 CPU 表契约变化。
按 `change-control.md` §1 需 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/cpus.dat`：`[isa]` 末尾追加
     `i80186  80186  i8086  base  16`；`i286` 的 parent 改为 `i80186`；
     `80186`/`80188` 型号行的 isa 叶子改为 `i80186`。
   - `tools/insns.dat`：17 条 186 专有行末列 `-` 改为 `i80186`
     （清单见 ADR-0010 §2(2)）。
   - `src/lang_cpu_tables.h`、`src/lang_insn_tables.h`：重新生成，不手改。
   - `tests/unit/test_lang_asm.c`：cpu 段落新增门控正/反例断言。
   - `tests/check_insn_tables.py`：`BAD_ROWS` 增一条「未知 feat 键」用例
     （`GPR.NONE:90/n i80186x` 之类），确认拼错键不会被静默接受。
   - `docs/03-requirements.md`：修正 FR-65 的 ISA 归属；新增一条需求
     （编号取 FR-68，避开 TC-002 预留的 FR-67）。
   - `docs/syntax-v0.1.md`：§9.3 键表补 `i80186`，§9.7 缺口表改写。
   - `docs/07-traceability.md`：新 FR 行 + FR-65 的「实现/测试」列补本卡。
   - `docs/plan/roadmap.md`：§8 增 G5（本卡与 TC-004 同属 G5）。
2. **取向**
   - 门控**完全复用**既有逐形式路径 `enc_insn_db` 的
     `cpu_has(a, f->feat)` 与 `cpu_allows`，不新增判定函数、不改
     `lang_asm.c`——这是 INV-03 的直接应用，也是本卡零编码风险的来源。
   - `i80186` 追加在 `[isa]` 末尾：位序即声明顺序，插入会改变既有
     全部掩码；追加使 `CPU_FEAT_I80186` 落在空位上，既有宏值不变。
   - `i286.parent` 指向 `i80186` 而不是让 286 直接挂 `i8086`：硬件上
     286 包含 186 指令，闭包必须体现；`i386` 及其后不需要改（链式累积）。
   - 未出现 `cpu` 时 `cpu_restricted == false`，`cpu_has` 恒真，默认
     行为与本批之前完全一致。
3. **兼容性与影响面**
   - 64 位既有字节零变化：本卡不改任何编码形式，只加 `feat` 列；
     `cpu` 未设时不受限，既有 Golden 全部不动。
   - 受影响的既有断言：`tests/unit/test_lang_asm.c:433` 的
     `asm_fail("cpu 8086\n")` / `asm_fail("cpu 80286\n")` 是「64 位
     模式下型号超界」的负例，本卡不影响（`max_bits` 未改）。
   - `CPU_FEAT_NAMES` 的显示顺序改变（`80186` 出现在表尾），仅影响
     诊断文本的阅读顺序，不影响判定；`cpu_feat_name` 的多位拼接逻辑
     无需改动。
   - `check_doc_cpu_names.py` 会校验文档里出现的型号名与 `cpus.dat`
     一致；`80186` 已在型号表中，新增的是 `[isa]` 显示名「80186」，
     实现时需跑该脚本确认无冲突。
4. **被否决的方案与理由**（详见 ADR-0010 §3）
   - 186 形式标 `i286`：286 用户编不出 186 指令，且抹掉「186 有」这一档。
   - 新增 `i186` 但不动 `i286.parent`：闭包不含 186，与硬件事实相反。
   - `i80186` 插在 `[isa]` 中间：违反「只允许追加」约束，改变既有掩码。
   - 在 `lang_asm.c` 维护 186 助记符黑名单：违反 INV-03，与 `feat`
     门控形成两套判定。
   - 本批顺手做 386/586 边界：数百行逐条定级，评审面过大且与 BIOS
     目标无关（记入 ADR-0010 §2(5) Non-goals，另立 G6）。
5. **验证方式**
   - 期望值来源：ADR-0010 §6 的 NASM 3.02 实测表（12 行，`cpu 8086`
     与 `cpu 186` 两列）+ SDM Vol.2 附录 A 的操作码年代归属。
   - 单元：`tests/unit/test_lang_asm.c` 的 cpu 段落新增
     反例 8 条（`pusha`/`popa`/`insb`/`outsb`/`leave`/`push 0x10`/
     `imul bx, 3`/`shl ax, 3` 在 `cpu 8086` 下必须失败，且消息含
     `requires 80186`）+ 正例 5 条（`cpu 80186` 下同 8 条可编、
     `cpu 286` 下 `pusha` 可编、`cpu 8086` 下 `shl ax, cl` 可编）。
   - 数据：`python tools/gen_cpu_tables.py` 与
     `python tools/gen_insn_tables.py` 后 `python tests/check_insn_tables.py`
     通过；`cpu 8086` 掩码不含 `i80186`、`cpu 80186`/`286` 含，由
     单元断言覆盖（`asm_fail_msg`/`asm_ok`，不新增掩码常量断言）。
   - 完整 Debug/Release ctest（`testing.md` §1.1「指令数据行/编码表」行）。

## 允许改动的文件（白名单）

- `tools/cpus.dat`、`tools/insns.dat`
- `src/lang_cpu_tables.h`、`src/lang_insn_tables.h`（均为生成物）
- `tests/unit/test_lang_asm.c`、`tests/check_insn_tables.py`
- `docs/03-requirements.md`、`docs/07-traceability.md`、
  `docs/syntax-v0.1.md`、`docs/plan/roadmap.md`
- `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`

## 明确禁止

- 不改 `src/lang_asm.c` 的门控逻辑（`cpu_has`/`cpu_allows`/`enc_insn_db`）。
- 不给 286/386/586 指令（`movzx`/`cmovcc`/`cpuid` 等）登记 feat（Non-goal）。
- 不改任何编码形式的操作数表、操作码或行序（那属 TC-004）。
- 不手改两个生成头文件（INV-02）。
- 不改 `regs.dat`、不动 `bits 32`（G4）。
- 不提交（未获授权）。

## 测试计划（先于实现填写）

- 新增/修改的测试：`tests/unit/test_lang_asm.c` cpu 段落，约 13 条断言。
- 红阶段命令与预期失败：
  `ctest --test-dir temp/build-v2 -C Debug -R unit_lang_asm --output-on-failure`
  → 预期 8 条反例断言失败，失败原因是**源码被接受**（`asm_fail_msg`
  报「expected failure, got ok」），不是断言写错。实际条数在红阶段记录。
- 失败路径（负例清单）：`cpu 8086` 下 `pusha`、`popa`、`insb`、
  `outsb`、`leave`、`push 0x10`、`imul bx, 3`、`shl ax, 3`；
  另有 `cpu 8086` + `movzx ax, al` **仍应通过**（386 边界不在本批，
  用正例锁住「本批没有越权门控」）。

## 验收

- [x] 红阶段：先加断言，`ctest -C Debug -R test_lang_asm` → **16 条失败**
      （8 条反例 × 「`!ok` 失败 + 诊断不匹配」两条断言），失败原因是
      **源码被接受**（`unexpected success: bits 16 / cpu 8086 / shl ax, 3`）
- [x] 绿阶段：同上命令 → 通过（6620 项）
- [x] `gen_cpu_tables.py`（43 features / 61 cpus）与 `gen_insn_tables.py`
      （1033 助记符 / 2150 形式）后 `check_insn_tables.py` 通过
      （11 条非法行被拒、4 条合法行被接受）
- [x] `python tests/check_doc_cpu_names.py` 通过（43 isa keys / 61 cpus）
- [x] 完整 Debug 与 Release ctest 全绿（各 223/223）
- [x] NASM 3.02 对拍 12 例：`cpu 8086` 下 11 例拒绝、`shl ax, cl` 接受；
      `cpu 186` 下 12 例全部接受，与 tatum `cpu 80186` 一致
- [x] 既有字节零变化：`ctest -R lang_` 全绿、无 Golden 改动
- [x] `check_docs.py` / `doc_version.py --check` / `check_doc_cpu_names.py`
      / `gen_test_docs.py --check` 全部通过；受控文档一轮 `+0.1`
- [ ] 提交——未获授权，本批未提交

## 需要同步的文档

- [ ] `docs/03-requirements.md`：FR-65 修正 ISA 归属 + 新增一条需求
- [ ] `docs/07-traceability.md`：新需求行（ADR-0010 → 数据行 → 单元断言）
- [ ] `docs/syntax-v0.1.md`：§9.3 `[isa]` 键表、§9.7 缺口表
- [ ] `docs/design-insn-tables.md`：§5 追加 G5 批次记录（门控清单）
- [ ] `docs/plan/roadmap.md`：§8 新增 G5
- [ ] `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`
- [ ] ADR-0010 状态 `Proposed` → `Accepted`（开工前）

## 实际改动 / 偏离项（完成后填写）

- **实际改动**：`tools/cpus.dat`（`[isa]` 末尾追加 `i80186`、`i286.parent`
  改指它、`80186`/`80188` 叶子改 `i80186`）、`tools/insns.dat`（17 条
  186 专有行末列改 `i80186`，展开 23 个形式）、两个生成头文件重生成、
  `tests/unit/test_lang_asm.c`（13 条断言：8 反例 + 4 正例 + 1 条
  「反越权」的 `movzx`）、`tests/check_insn_tables.py`（拼错扩展键负例）。
  文档：`03-requirements.md`（FR-65 修正 ISA 归属 + 新增 FR-68）、
  `07-traceability.md`、`syntax-v0.1.md` §9.3/§9.7、
  `design-insn-tables.md` §5、`plan/roadmap.md` §8、`development-status.md`。
- **偏离项**：
  1. `src/lang_asm.c` **零改动**（与方案一致，门控全走既有 `f->feat`
     路径）。
  2. `docs/03-requirements.md` 与 `docs/design-insn-tables.md` 不在原
     白名单里，但卡内「需要同步的文档」明确要求改，按后者执行。
  3. `check_doc_cpu_names.py` 会把 §9.3 里所有反引号单词当作 cpu/isa
     名，因此 `i80186` 的说明文字改用「压入 8 位立即数、立即数移位」
     这类描述，不点名指令——点名清单放在 §9.7。
- **实测诊断**：`bits 16 / cpu 8086 / pusha` →
  `error: instruction 'pusha' requires 80186, which is not enabled by
  cpu '8086'`；`shl ax, 3` 同款（`instruction 'shl' requires 80186`）。
