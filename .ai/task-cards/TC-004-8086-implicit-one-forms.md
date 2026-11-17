---
card_id: TC-004
title: 8086 隐式 1 形式（D0/D1）与 n1 立即数后缀
level: L2
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0010]
related_task: [G5]
related_inv: [INV-01, INV-02, INV-03, INV-04]
---

# TC-004 8086 隐式 1 形式（D0/D1）与 n1 立即数后缀

> **状态说明**：本卡为 `Confirmed`。前置条件已满足：ADR-0010 于
> 2026-11-18 由 funnyddq 批准转 `Accepted`（用户选择「先做 P0」）。
>
> **实施顺序**：本卡**先于** TC-003 落地。反过来会让 `cpu 8086` 下的
> `shl ax, 1` 在中间态被拒（TC-003 给 `C1` 行加了 `i80186` 门控，而
> `D1` 形式还没就位）。

## 目标

`bits 16` 下移位/循环移位的计数为常量 1 时改用 8086 唯一的合法编码：

```text
bits 16 / cpu 8086 / shl ax, 1        → D1 E0      （现为 C1 E0 01）
bits 16 / cpu 8086 / shl byte [bx], 1 → D0 27      （现为 C0 27 01）
bits 16 / cpu 8086 / rol ax, 1        → D1 C0      （现为 C1 C0 01）
bits 16 / cpu 8086 / shl ax, cl       → D3 E0      （不变）
bits 64            / shl rax, 1       → 48 C1 E0 01（不变，Non-goal）
```

## 依据

- ADR-0010（**Proposed**，§2(3) `n1` 后缀与 `B16` 限定、§3 备选否决、
  §6 NASM 3.02 实测：`cpu 8086` 下 `shl ax, 1` = `D1 E0`）。
- `docs/syntax-v0.1.md` §9.6（立即数形式选择、`ibs` 值域回退规则）、
  §9.7（8086 短编码缺口的定性改写）。
- `docs/design-insn-tables.md` §2（GPR 立即数后缀表）、§5（批次记录）。
- `docs/plan/roadmap.md` §8 G3（`shl ax, 1` 的 `D1` 由「优化」改判为
  「8086 唯一合法形式」）。
- 不变量：INV-03（形式选择由数据行驱动）、INV-04（首匹配，行序即语义）。

## 变更级别与理由

**L2**：`bits 16` 下 `shl/shr/sar/rol/ror ...,1` 的产物字节改变
（3 字节 → 2 字节），属语言可见行为；同时新增第 9 个立即数后缀
（`design-insn-tables.md` 的数据格式契约）。按 `change-control.md` §1
需 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/gen_insn_tables.py`：`IMM_CODES` 增 `"n1": 9`；
     `ENC_GPR_RE` 的立即数后缀候选增 `n1`；新增 `IMM_RANK` 秩表
     （`n1` 秩 0，其余沿用 `IMM_CODES` 的值）并把「同签名形式排序」
     校验改为比较秩；`HEADER` 里 `imm` 字段的注释补 `9=隐式 1`。
   - `tools/insns.dat`：`$group shift4` / `$group rot` 各增两条模板行
     `gprm8,n1` → `GPR.B16.NONE:D0/{p:X}+n1`、
     `gprmW,n1` → `GPR.B16.NONE:D1/{p:X}+n1`，位置在 `cl` 行之后、
     `imm` 行之前。
   - `src/lang_insn_tables.h`：重新生成，不手改。
   - `src/lang_asm.c`：`imm_code_width` 增 `n1` 分支；`insn_imm_selectable`
     增 `n1` 可选性判定；`emit_gpr_form` 的立即数 `switch` 增 `n1`
     分支（不发字节）。
   - `tests/unit/test_lang_asm.c`：新增 `n1` 正/反例断言。
   - `tests/check_insn_tables.py`：`BAD_ROWS` 增一条「`n1` 行排在
     `ib` 行之后」的排序负例。
   - `docs/syntax-v0.1.md`：§9.6 增 `n1` 后缀与「无立即数字节」的说明，
     §9.7 改写短编码缺口的定性。
   - `docs/design-insn-tables.md`：§2 后缀表加 `n1`、§5 批次记录。
2. **取向**
   - **不新增编码种类，也不复用 GPR 立即数后缀以外的机制**：`n1` 仍是
     GPR 行的立即数后缀，只是「零字节」。`emit_gpr_form` 已经有
     `if (f->imm) { imm_idx = nops-1; last--; }` 的通用处理，`n1`
     只在最后的 `switch (f->imm)` 里少写一段字节，改动面约 20 行。
   - **不改 `IMM_CODES` 既有数值**：`InsnForm.imm` 会被 `emit` 侧按
     字面量分支（`case 3: /* ibs */` 等），重排数值等于让生成头文件的
     全表 `imm` 字段位移。排序契约改用独立的 `IMM_RANK` 秩表表达，
     数据文件语义（`n1` 最窄）与既有「值越小=越窄」的读法保持同构。
   - **`B16` 限定而不是全模式启用**：`bits 64` 继续走 `C1`，守
     「64 位字节零变化」；`bits 32`（G4）落地时把 `B16` 放宽即可，
     届时按 ADR-0010 §5 复审。
   - **可选性判定按 `ibs` 的既有模式写**：常量、无符号引用、值为 1
     才命中；否则跳过 `n1` 行落回 `C1`，两趟长度稳定。`strict` 出现
     在计数上时同样跳过（`strict` 约束的是编码宽度，`n1` 无宽度）。
   - **`n1` 行必须排在 `ib` 行之前**：同签名两行靠行序区分（INV-04），
     生成器的排序校验保证这条契约不被后续批次破坏。
3. **兼容性与影响面**
   - `bits 64` 与 `bits 32`（未实现）字节零变化；64 位既有 Golden 不动。
   - `bits 16` 下受影响的是 `shl`/`shr`/`sar`/`rol`/`ror` 的计数
     为常量 1 的写法（8 位与 16 位操作数）。计数为 `cl`、为常量
     `2..255`、为符号的写法不受影响。
   - 与 TC-003 的交互：`cpu 8086` 下 `shl ax, 3` 由 TC-003 报能力
     缺口；本卡落地后 `shl ax, 1` 命中 `n1` 行（`feat == 0`），不受
     门控影响，顺序正确。
   - `tests/unit/test_lang_asm.c` 中既有的 `bits 16` 移位断言若写的是
     `C1`，需按本卡的期望值更新——实现前先用
     `grep -n "shl\|shr\|sar\|rol\|ror" tests/unit/test_lang_asm.c`
     列出受影响断言并记录条数。
   - 生成物 `src/lang_insn_tables.h` 的形式总数增加 10 个，
     `docs/development-status.md` 里的形式数需重测后更新（不得凭记忆填）。
4. **被否决的方案与理由**（详见 ADR-0010 §3）
   - 继续编 `C1` 并在 `cpu 8086` 下对 `C1` 行报错：等于禁止 8086 上
     的 1 位移位，与 SDM/NASM 都相反。
   - `n1` 当作「值为 1 的 `ibs`」仍发 1 字节：`D0`/`D1` 没有立即数
     字节，会产出 `D1 E0 01` 这种非法长度。
   - 重排 `IMM_CODES` 数值把 `n1` 排最前：生成头文件全表位移，
     `emit` 侧字面量全改，风险与收益不成比例。
   - 用 `S1` 标志让 `C1` 行在值为 1 时改发 `D1` 操作码：一行承担两种
     编码，破坏「一行 = 一个编码形式」的表格契约（INV-03/ADR-0001）。
   - `n1` 在 `bits 64` 也启用：违反 64 位字节零变化，属 G3 范围。
5. **验证方式**
   - 期望值来源：ADR-0010 §6 的 NASM 3.02 实测表（`shl ax, 1`=`D1 E0`、
     `shl byte [bx], 1`=`D0 27`、`shr word [bx], 1`=`D1 2F`、
     `rol byte [bx], 1`=`D0 07`）+ SDM Vol.2 附录 A 的 `D0`/`D1` 编码。
   - 单元：正例 8 条（`shl`/`shr`/`sar` 的 8 位与 16 位 `,1`、
     `rol`/`ror` 的 16 位 `,1`）、反例 4 条（`shl ax, cl` 仍 `D3 E0`、
     `shl ax, 4` 仍 `C1`、`shl ax, 1` 在 `bits 64` 仍
     `48 C1 E0 01`、`#const ONE = 1` 符号计数落回 `C1`）。
   - 数据：`python tools/gen_insn_tables.py` 后
     `python tests/check_insn_tables.py` 通过（含新排序负例）。
   - NASM 3.02 对拍 10 例（§6 表 + `shr`/`sar`/`ror` 各 8/16 位）。
   - 完整 Debug/Release ctest（`testing.md` §1.1「编码器核心代码」行，
     因改 `lang_asm.c` 需先写失败测试）。

## 允许改动的文件（白名单）

- `tools/insns.dat`、`tools/gen_insn_tables.py`
- `src/lang_insn_tables.h`（生成物）
- `src/lang_asm.c`
- `tests/unit/test_lang_asm.c`、`tests/check_insn_tables.py`
- `docs/syntax-v0.1.md`、`docs/design-insn-tables.md`
- `docs/plan/roadmap.md`（G3 定性改写）、`docs/07-traceability.md`
- `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`

## 明确禁止

- 不改 `IMM_CODES` 的既有数值（`ib`..`io` 的 1..8 保持不动）。
- 不给 `n1` 行登记任何 `feat`（`D0`/`D1` 是 8086 指令，必须不受
  `cpu 8086` 限制）。
- 不改 `bits 64` 下的移位编码（Non-goal），不动 `moffs`/累加器短形式
  （G3 其余项）。
- 不新增编码种类、不改 `InsnForm` 的字段布局（只新增 `imm` 的取值）。
- 不手改生成头文件（INV-02）。
- 不提交（未获授权）。

## 测试计划（先于实现填写）

- 新增/修改的测试：`tests/unit/test_lang_asm.c` 约 12 条断言。
- 红阶段命令与预期失败：
  `ctest --test-dir temp/build-v2 -C Debug -R unit_lang_asm --output-on-failure`
  → 预期 8 条正例断言失败，失败原因是**字节不符**（实际
  `C1 E0 01`、期望 `D1 E0`），不是断言写错。
- 失败路径（负例清单）：`shl ax, cl` 仍 `D3 E0`；`shl ax, 4` 仍
  `C1 E0 04`；`bits 64` 下 `shl rax, 1` 仍 `48 C1 E0 01`；符号计数
  （`#const ONE = 1` + `shl ax, ONE`）落回 `C1` 且两趟长度一致；
  `n1` 行排在 `ib` 行之后时生成器必须报排序错误。

## 验收

- [x] 红阶段：先加断言并看到 8 条失败（`ctest -C Debug -R test_lang_asm`
      → 8 条字节不符：实际 `c1e001`/`c02f01`/`c0e001`…，期望
      `d1e0`/`d02f`/`d0e0`…）
- [x] 绿阶段：`ctest -R test_lang_asm` 全绿（6592 项，0 失败）
- [x] `python tools/gen_insn_tables.py` 后 `python tests/check_insn_tables.py`
      通过（1033 助记符 / 2150 形式；10 条非法行被拒、4 条合法行被接受）
- [x] NASM 3.02 对拍 14 例字节一致（8/16 位的 `shl`/`shr`/`sar`/`rol`/`ror`
      计数 1、`[bx]` 内存形式、`cl`、常量 4、常量 0）
- [x] 完整 Debug 与 Release ctest 全绿（各 223/223）
- [x] `bits 64` 字节零变化：全部 Golden 无改动（`ctest` 223 项含 64 位对拍）
- [ ] `check_docs.py` / `doc_version.py --check` 通过；受控文档一轮 `+0.1`
- [ ] 提交信息含 type 前缀与编号锚点（`feat(lang-asm): TC-004 ...`）——
      未获授权，本批未提交

## 需要同步的文档

- [ ] `docs/syntax-v0.1.md`：§9.6 立即数后缀与零字节语义、§9.7 定性改写
- [ ] `docs/design-insn-tables.md`：§2 后缀表 +`n1`、§5 批次记录
- [ ] `docs/plan/roadmap.md`：§8 G3 定性（含正确性，不再是「纯优化」）
- [ ] `docs/07-traceability.md`：G3/G5 行补实现与测试
- [ ] `docs/development-status.md`：形式数重测、缺口表改写
- [ ] `docs/development-log.md`、`.ai/sessions/`
- [ ] ADR-0010 状态 `Proposed` → `Accepted`（开工前）

## 实际改动 / 偏离项（完成后填写）

- **方案偏差**：
  1. 负例「`#const ONE = 1` 符号计数落回 `C1`」**不成立**：lang 前端的
     `#const` 在执行期替换为数值字面量，汇编期看不到符号，仍命中 `n1`。
     改用标签计数（`db 0` / `one:` / `shl ax, one`，`one == 1` 但含
     符号引用）表达「无法证明为 1」的路径，期望 `00 C1 E0 01`。
  2. 顺手修正生成头文件里 `imm` 字段注释的既有错位（原注释漏 `ibs`
     且 `iw..io` 整体偏移一位）。属 `tools/gen_insn_tables.py` 白名单内。
- **实际改动文件**：`tools/insns.dat`（+10 行 `n1` 形式、+4 行说明）、
  `tools/gen_insn_tables.py`（`n1=9`、`IMM_RANK`、正则、注释）、
  `src/lang_insn_tables.h`（重新生成，2150 形式）、`src/lang_asm.c`
  （`IMM_N1`、`imm_code_width`、`insn_imm_selectable`、`emit_gpr_form`）、
  `tests/unit/test_lang_asm.c`（13 条断言）、`tests/check_insn_tables.py`
  （1 负例 + 1 正例）、文档五份 + 状态/日志/追溯。
- **实测字节**（`bits 16`，与 NASM 3.02 全同）：`shl al,1`=`D0 E0`、
  `shl ax,1`=`D1 E0`、`shr byte [bx],1`=`D0 2F`、`shr word [bx],1`=`D1 2F`、
  `sar al,1`=`D0 F8`、`sar ax,1`=`D1 F8`、`rol ax,1`=`D1 C0`、
  `ror word [bx],1`=`D1 0F`；反例 `shl ax,cl`=`D3 E0`、
  `shl ax,4`=`C1 E0 04`、`shl al,0`=`C0 E0 00`、
  `shl ax, strict byte 1`=`C1 E0 01`。
