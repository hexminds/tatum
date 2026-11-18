---
card_id: TC-037
title: 末轮松弛结果复用为第一趟
level: L2
status: Completed
owner: funnyddq
created: 2026-11-19
related_adr: [ADR-0036]
related_task: [P8]
related_inv: [INV-01]
---

# TC-037 末轮松弛结果复用为第一趟

> **定为 L2 的依据**（`change-control.md` §1）：①汇编器主流程——
> `lang_asm_assemble` 的趟结构从「松弛轮 × N + 第一趟 + 第二趟」改成
> 「松弛轮 × N（末轮即第一趟）+ 第二趟」；②`relax_step` 的所有权语义
> 由「内部建、内部销毁」改成「建完交给调用方」。布局、字节、符号序、
> 重定位、清单与 xref **零变化**。

## 目标（ADR-0036）

| 项 | 改动前 | 改动后 |
| --- | --- | --- |
| 有松弛时跑几趟 pass 1 | N 轮 + 1 趟 | N 轮（末轮即第一趟） |
| 无分支文件（N=1） | 2 趟 | **1 趟** |
| `--branch-relax none` | 第一趟 + 第二趟 | 不变 |

## 不变式

1. **产物零变化**：布局、字节、符号序、重定位、清单、xref 全部不变；
   golden 与单测期望一条不改。
2. **第二趟前重置清单**（`design-assembler-passes.md` §3）：`cur`、
   `last_label`、`cpu_restricted`/`cpu_feat`/`cpu_name`、
   `has_cur_override`/`cur_override`。
3. **清单与 xref 在松弛轮内就绪**：`want_list` 入轮前设、`list` 每轮分配，
   只有末轮那份被保留。
4. **失败路径干净**：任一轮失败即销毁该轮的 `Asm` 与 `list` 并整体失败。
5. **不做**：操作数解析结果缓存（属记号驻留 + arena，ADR-0033 D4）。

## 改动清单

- `src/lang_asm.c`：
  - `relax_step` 改成「建 Asm、跑 pass 1、定偏移、判定分支」并**交出**
    `Asm`（`changed` 由出参返回）；判定循环拆成 `relax_check_branches`。
  - `lang_asm_assemble`：松弛循环持有末轮 `Asm`；`changed == false` 时复用，
    否则销毁重建；`--branch-relax none` 走原第一趟路径。
  - pass 2 前的状态重置集中到一处并加注释指向设计文档。
- `tests/unit/test_lang_asm.c`：无分支 + 有分支 + 清单 + xref 的组合回归；
  分支需升级（rel8 → rel32）时第二趟字节与第一趟布局一致的回归。
- 文档：`design-assembler-passes.md`（新增，06 组）、ADR-0036 与索引、
  FR-85、`07-traceability`、`00-index` 06 行、`development-{status,log}`、
  `plan/roadmap.md`、`.ai/sessions/`。

## 验收

- [x] 产物零变化（golden + 既有断言零修改，Debug/Release ctest 232/232）。
- [x] 同一语料 stash 前后各测：无分支 200k 行 −20% 左右，有分支语料同向改善。
- [x] 五道文档门禁全绿。

## 验证记录

**实测环境**：Release（`temp/build-rel`），20 万行，5 次取最小。改前数字在
动代码之前测得；`--branch-relax none` 作为「只跑一趟 pass 1 + 一趟 pass 2」的
理论下限作参照。

| 语料 | 改前 auto | 改后 auto | relax-none（下限） | 变化 |
| --- | --- | --- | --- | --- |
| 无分支（`mov rax, rbx`） | 0.498s | **0.382s** | 0.381s | −23% |
| 有分支（`L: nop` + `jmp L`） | 0.470s | **0.361s** | 0.354s | −23% |

两条语料都贴到下限，说明重复的那趟确实整趟省掉了。

**产物零变化**：golden 与既有断言一条未改；产物大小逐字节一致
（600001 B / 300001 B）；全量 ctest Debug/Release 各 232/232。

**新增测试**：`test_lang_asm` 两组——①`jmp l` + `dw $ - start` 的字节
（`EB 02 02 00 C3`），钉住「第二趟的 `$` 按自身位置求值」；②rel8 → rel16
升级（`resb 126` 把目标推到 131）后清单自洽：分支 `E9 80 00`、`dw` `03 00`、
符号 `done` 在 `0083`。8106 → **8112** 项。有效性已验证：临时删掉
`has_cur_override = false` 的重置后立刻红 7 项。

**门禁**：`check_docs`、`gen_test_docs --check`、`check_doc_cpu_names`、
`check_insn_tables`、`doc_version --check` 全绿。
