---
card_id: TC-079
title: 诊断码推进第七批：AS 前缀清零（编码发射侧 105 处，覆盖率到 100%）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-21
related_adr: [ADR-0056]
related_task: [TC-073, TC-074, TC-075, TC-076, TC-077, TC-078 延续]
related_inv: [INV-06]
---

# TC-079 诊断码推进第七批：AS 前缀清零（编码发射侧）

## 目标

`lang_asm.c` 剩下的 **105 处**编码发射侧诊断一次收口，`AS` 前缀清零，
**全仓覆盖率到 586/586 = 100%**。

| 分组 | 函数（处数） | 小计 |
| --- | --- | --- |
| 形式选择与操作数尺寸 | `emit_insn_form`(19) `emit_gpr_form`(9) `emit_branch_form`(5) | 33 |
| ModRM 编码 | `emit_vex_modrm`(9) `emit_evex_modrm`(9) `emit_legacy_modrm`(6) `enc_desc_rm`(6) `enc_desc_mem`(2) | 32 |
| 前缀与门控 | `validate_prefix`(8) `emit_seg_prefix`(2) `emit_addr_prefix`(1) `build_rex`(1) | 12 |
| 指令族特例 | `enc_in_out`(5) `enc_insn_db`(8) `enc_string`(1) `sse_imm8_operand`(2) `emit_moffs_form`(2) `emit_far_form`(2) `emit_enter_form`(1) | 21 |
| 驱动 | `encode_insn`(3) `resolve_rip_fixes`(2) `check_vec_rm_range`(1) `lang_asm_assemble`(1) | 7 |
| 合计 | | **105** |

码表 347 → **420**（新增 73 个 + 复用 3 处），覆盖率 481/586（82.1%）→
**586/586（100%）**。

## 依据

- `docs/adr/0056-diagnostic-codes.md` D1 / D2 / D6 / D8
- 上游：TC-078 收口后用户选择「接着做 TC-079」

## 变更级别与理由

L2（用户可见行为：诊断行多出 `[码]`）。不新立 ADR。

## 设计方案（编码前必填）

1. **三处复用既有码，不新立**。105 处压在 76 种文案上，其中三种与 TC-078
   已打码的文案**一字不差**，按 D8「码绑定语义」必须同码：

   | 文案 | 复用 |
   | --- | --- |
   | `instruction requires an 8-bit immediate operand` | `AS096` |
   | `operand size mismatch in '%s'` | `AS120` |
   | `value % out of range for %s` | `AS023` |

   新码 `AS166`–`AS238` 连续编号，仍按源码首次出现顺序。

2. **一处「一次调用两种文案」按一个码**：`enc_desc_rm` 的 3542 行是
   `allow_wide ? "'%s' requires a 16-, 32- or 64-bit register" : "'%s'
   requires a 16-bit register"`——同一个 `diag_error_at` 调用里用三元选格式串。
   拆成两个码要改代码结构（把一个调用拆成两个分支），本批不做；码描述写成
   「该形式的寄存器位宽不符（16 位，或 allow_wide 时 16/32/64 位）」，把两种
   文案都覆盖。

3. **`diag_error`（无 `_at`）也要改**：`lang_asm_assemble` 的
   `branch relaxation did not converge` 是唯一一处没有位置参数的调用，改
   `diag_error_c(code, NULL, 0, …)`，保持「无文件/行号」的既有形态。

4. **不合并的近义对**（D8「宁可先拆细」）：`invalid VEX/EVEX/ModRM register
   encoding` 三条（三种编码域）、`'%s' requires a register or memory operand`
   与 `… a general-purpose register or memory operand`（后者是 GP 专用）、
   `instruction '%s' is not available in 64-bit mode` 与 `… is only available
   in 64-bit mode`（方向相反）、`invalid broadcast count …（带向量宽度信息）`
   与 `…（不带）`。

5. **收尾**：插入 `"ASnnn", ` 后逐条对齐续行（脚本按左括号列），再用物理行
   长度判超宽折行（TC-078 的两条教训：span 长度会漏行尾 `;`、折行别补 `);`）。

## 验收标准

- [x] `lang_asm.c` 零未打码点；全仓 `diag_*` 调用点 100% 带码
- [x] `gen_diag_codes.py --check` 绿，码表 347 → **420**，覆盖率
      **481/586 → 586/586（100%）**；`--self-test` 5/5
- [x] `AS` 段每码都至少有一个调用点（无僵尸码），描述无 ASCII 逗号
- [x] Debug + Release 完整 ctest 全绿（各 249/249）
- [x] 无新增编译警告（Debug / Release 均 0）；`lang_asm.c` 无新增 >84 列行
- [x] 受控文档升版（本轮 `+0.1`）
- [x] 提交信息含 type 前缀与编号锚点

## 实际改动 / 偏离项（完成后填写）

**改动清单**

- `src/lang_asm.c`：编码发射侧 105 处 `diag_error_at` → `diag_error_c_at`，
  其中 `lang_asm_assemble` 的 1 处走 `diag_error_c`（无 col）；
  **另修 21 处多缩进一倍的调用**（`temp/tc078_wrap.py` 的缩进 bug 造成，
  12 处属 TC-078 已提交代码、9 处本批新造）。
- `src/diag_codes.def`：新增 `AS166`–`AS238` 共 73 个码，码表 347 → **420**。
- `docs/diagnostics.md`（生成物）、`docs/development-status.md`、
  `docs/development-log.md`、本卡、`.ai/sessions/SESSION-20261121-08.md`。

**红/绿证据**

- 绿：`gen_diag_codes --check` `OK 420 个码 / 586/586`；`--self-test` 5/5；
  `lang_asm.c` 零未打码点（297 处全带码）；Debug / Release 各 **249/249**；
  两配置 0 警告；五道文档门禁 + `doc_version` 全绿。

**与设计方案的差异**

1. 三处复用按计划执行（`AS096`/`AS120`/`AS023`），md 数与描述数一致。
2. `enc_desc_rm` 的三元格式串按计划合并为一个码，没有改代码结构。
3. 计划外多做了「修缩进」：折行脚本把缩进写了两遍，TC-078 已提交的 12 处
   也受影响。只影响排版，但既然在本批发现就一并修平，并在编年里记了判据
   （`ind == 2 * 后续语句缩进`）。

**未解决问题**：`DS`/`DB` 两个前缀**零调用点**（反汇编与 `tatum-dbg` 目前没有
诊断），等它们长出诊断再打；按码抑制仍未做。
