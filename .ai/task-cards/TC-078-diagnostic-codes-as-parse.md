---
card_id: TC-078
title: 诊断码推进第六批：AS 前缀（解析 / 语句 / 求值 / 匹配）192 处
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-21
related_adr: [ADR-0056]
related_task: [TC-073, TC-074, TC-075, TC-076, TC-077 延续]
related_inv: [INV-06]
---

# TC-078 诊断码推进第六批：AS 前缀（解析 / 语句 / 求值 / 匹配）

## 目标

`AS` 是最后一个未打码前缀，`src/lang_asm.c` 里共 **297 处**。按函数族一刀
两断，本批收掉**解析、语句与指示字、求值、匹配报错**侧的 **192 处**，剩下
**编码发射侧 105 处**留给 TC-079。切分按函数边界，**同一个函数不会跨两张卡**。

| 分组 | 函数（处数） | 小计 |
| --- | --- | --- |
| 词法与字面量 | `asm_labels`(3) `decode_quoted`(3) `decode_char_const`(3) | 9 |
| 求值与符号 | `asm_eval`(5) `asm_eval_refs`(10) `eval_write`(4) `reloc_type_supported`(5) | 24 |
| 数值与操作数切分 | `check_value`(1) `split_operands`(1) `merge_local_refs`(1) `eval_scale`(2) | 5 |
| 内存操作数解析 | `parse_mem`(28) | 28 |
| 操作数解析 | `parse_operand`(18) `parse_decorators`(9) `extract_tail_decorator`(4) `parse_operands`(2) | 33 |
| 寻址分析 | `mem_analyze`(5) | 5 |
| 匹配报错 | `report_operand_class`(25) `report_match_error`(2) `expect_nops`(1) `dispatch_insn`(1) | 29 |
| cpu 门控 | `cpu_allows`(2) `reg_cpu_allows`(2) | 4 |
| 指示字 | `asm_bits`(7) `asm_cpu`(3) `asm_data`(1) `asm_float_data`(1) `asm_res`(4) `asm_align`(5) `asm_org`(5) `asm_section`(6) `asm_global_extern`(3) `asm_symbol_type`(5) `asm_validate_decls`(4) `asm_stmt_inner`(1) | 45 |
| 数据初值与节属性 | `eval_float_bits`(3) `parse_sec_attr`(5) `emit_value`(1) `check_nobits_write`(1) | 10 |
| 合计 | | **192** |

覆盖率 **289/586（49.3%）→ 481/586（82.1%）**；`AS` 的剩余 105 处（
`emit_*` / `enc_*` / `encode_insn` / `build_rex` / `resolve_rip_fixes` /
`validate_prefix` / `lang_asm_assemble`）由 TC-079 收口，届时 586/586 = 100%。

## 依据

- `docs/adr/0056-diagnostic-codes.md` D1（前缀按模块划分）、D2（可选契约）、
  D6（码表门禁）、D8（码绑定语义、宁可先拆细）
- 上游：TC-077 收口后用户在卡片中选择「AS 拆两卡」

## 变更级别与理由

L2（用户可见行为：诊断行多出 `[码]`）。不新立 ADR：ADR-0056 D7 的第六次执行。

## 设计方案（编码前必填）

1. **粒度：一条文案一个码，五处例外合并**。本批 192 处压在 **170 种文案**
   上，比 `PP`（109 处 / 91 种）更「一文案一场景」——它们分布在 30 多个
   函数里，同一句话很少跨函数重复。按 D8「宁可先拆细」，默认 **1:1**；
   只在**同一含义、同一修复动作、仅分支不同**处合并：

   | 合并 | 理由 |
   | --- | --- |
   | COFF win64 / COFF win32 / Mach-O 的「无 8/16 位重定位」 | 三个分支同一含义（窄重定位该格式不支持）、同一修复（加宽字段或换格式），只是格式名不同 |
   | `must be a %d-bit general register` 与 `…%s`（尾缀 ` or a memory operand`） | 同一分支的两种措辞，尾缀由 `reg_only` 决定 |
   | `must be a 16/32/64-bit general register` 与 `…%s` | 同上 |
   | `unknown section attribute '%s'` 与 `unknown section attribute` | 同一条检查的带名/不带名两种写法 |

   其余 165 种各自成码（`AS001`–`AS165`），**按源码首次出现顺序连续编号**，
   让码序与文件结构一致，便于后续维护时定位。

2. **不按行号、按「(级别, 归一化文案) → 码」查表**。本批全为 `error` 级、
   全走 `diag_error_at`，所以级别键恒定；文案键由 `temp/pp_survey.py` 的
   「抹注释 + 括号配对 + 拼接相邻字面量」得到（TC-077 已在 109 处上验证过，
   含 `')'` 字符常量的坑已修）。填充脚本 `temp/tc078_fill.py` 从被抹注释的
   等长文本取偏移、到原文改写，dry-run 逐条打印 `行 <- 码 [函数] 文案`。

3. **插入后的两处收尾**（与 TC-077 同法，脚本参数化）：
   - 续行缩进对齐到新左括号列（`diag_error_at(` → `diag_error_at_c(` 使列
     号 +2，前缀再加 `"ASnnn", ` 共 +11）；
   - 超宽行折行。本文件基线只有 1 行 >84 列，本批目标是不增加。

4. **`report_operand_class` 的 25 个分支不合并**。它是 25 个 `case` 分支各自
   成句（「必须是内存操作数」/「必须是掩码寄存器」/「必须是 st(0)」……），
   属于 D8 明确点名的「文案相似但修复动作不同」——用户要改的东西不一样，
   合并等于把码表变成「操作数类别不符」一个垃圾桶。

5. **测试影响**：本批不动任何断言。`AS` 侧诊断的既有 golden 用例
   （`fail_*`）只匹配消息正文，码插在 `error` 与消息之间不影响
   `PASS_REGULAR_EXPRESSION`；`test_fail_location` 那条钉的是 `PP070`，
   与 `AS` 无关。红阶段证据来自编译器与门禁：`gen_diag_codes.py --check`
   在码未登记时逐条点名。

## 验收标准

- [x] `AS` 侧本批 192 处零未打码点；`lang_asm.c` 未打码点恰好剩 105 处
- [x] `gen_diag_codes.py --check` 绿，码表 182 → **347**，覆盖率
      **289/586 → 481/586（82.1%）**；`--self-test` 5/5
- [x] `AS` 段每码都至少有一个调用点（无僵尸码），描述无 ASCII 逗号
- [x] Debug + Release 完整 ctest 全绿（各 249/249）
- [x] 无新增编译警告（Debug / Release 均 0）；`lang_asm.c` 无新增 >84 列行
- [x] 受控文档升版（本轮 `+0.1`）
- [x] 提交信息含 type 前缀与编号锚点

## 实际改动 / 偏离项（完成后填写）

**改动清单**

- `src/lang_asm.c`：192 处 `diag_error_at` → `diag_error_c_at("ASnnn", …)`
  （`AS` 解析侧全部）；185 处跨行调用的续行缩进右移 2 列，12 处超宽按
  「首行只留到 `col`」折开。
- `src/diag_codes.def`：新增 `AS` 段 **165 个码**（`AS001`–`AS165`），
  码表 182 → **347**。
- `docs/diagnostics.md`（生成物）、`docs/development-status.md`、
  `docs/development-log.md`、本卡、`.ai/sessions/SESSION-20261121-07.md`。

**红/绿证据**

- 绿：`gen_diag_codes --check` `OK 347 个码 / 481/586`；`--self-test` 5/5；
  手工抽查 `mov rax,[rip+bx]` → `error[AS040]`、未定义符号 → `error[AS012]`；
  165 个码全部有调用点（无僵尸码），165 条描述与文案逐条对照过一遍；
  Debug / Release 各 **249/249**；五道文档门禁 + `doc_version` 全绿。

**与设计方案的差异 / 踩到的坑**

1. **接口名写成 `diag_error_at_c`（错），实际是 `diag_error_c_at`**（码在前、
   位置在后）。192 处一次全错。先暴露它的不是编译器，而是
   `gen_diag_codes.py` 的覆盖率：分母从 586 掉到 **394**——它的 `TOTAL_CALL`
   只认 `_c_at`，改名后这 192 处既不在分子也不在分母。每次填完码先看分母
   有没有变，是这条教训的落地检查。
2. **折行脚本用 span 长度判超宽**，span 到 `)` 为止、漏掉行尾 `;`：
   `76 + 8 = 84` 看着没超、实际 85，两条漏折。改用**物理行**长度。
3. **折行补了 `);`、原 `;` 还在**，产出 `);;` 14 处——编译能过（空语句），
   靠肉眼复核 diff 才发现。
4. 码数 165 与预估一致（170 种文案合并 5 处）；`report_operand_class` 的 25
   个分支如实拆成 25 个码，没有合并。

**未解决问题**：`AS` 编码发射侧 **105 处**（`emit_*` / `enc_*` /
`encode_insn` / `build_rex` / `resolve_rip_fixes` / `validate_prefix` /
`lang_asm_assemble`）留给 TC-079；按码抑制仍未做。
