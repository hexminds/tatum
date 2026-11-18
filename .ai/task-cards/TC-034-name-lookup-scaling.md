---
card_id: TC-034
title: 按名查表的规模化（符号表动态扩容、global 与重定位的排序二分）
level: L2
status: Completed
owner: funnyddq
created: 2026-11-19
related_adr: [ADR-0033]
related_task: [P8]
related_inv: [INV-01]
---

# TC-034 按名查表的规模化

> **定为 L2 的依据**（`change-control.md` §1）：①数据结构——`LangSymtab`
> 由「含 1024 元素数组的值类型」变成「含指针的类型」；②汇编器主流程——
> `lang_asm_assemble` 的 global 应用与 `asm_finalize_obj` 的重定位下标
> 两处算法替换。产物字节与符号顺序**零变化**。

## 目标（ADR-0033 D1–D3）

| 项 | 改动前 | 改动后 |
| --- | --- | --- |
| symtab 桶数 | 固定 1024 | 初始 1024、装载因子 1 时翻倍 rehash |
| `global` 应用 | 每个声明线性扫符号序（O(G·S)） | 排序 + 二分（O((S+G) log S)） |
| 重定位符号下标 | 每个重定位线性扫全符号表（O(R·S)） | 排序 + 二分（O((S+R) log S)） |

## 不变式

1. **产物零变化**：字节、符号出现序、重定位内容与下标都不变；golden 与
   单测期望一条都不改。
2. **`section_sym` 跳过规则不变**：节符号只经 `sec_idx` 引用，按名解析
   必须命中用户/extern 符号。
3. **接口不变**：`lang_symtab_init/free/define/find` 签名不变。
4. **不做**：`--list` 的 xref 去重、松弛轮复用、`#const` 作用域、
   记号驻留/arena（ADR-0033 D4 逐条给了理由）。

## 改动清单

- `src/lang_symbol.h`：`LangSymtab` 的 `buckets` 改指针 + `nbuckets`。
- `src/lang_symbol.c`：`init`/`free` 走堆数组；`define` 后按装载因子 rehash。
- `src/lang_asm.c`：`NameIdx` 与比较器；global 应用、`asm_reloc_sym_index`
  与 `asm_finalize_obj` 的重定位循环改用排序表 + `bsearch`。
- `tests/unit/test_lang_asm.c`：符号顺序/重定位下标不变的正例（大输入），
  以及 symtab 扩容后仍能查到早期符号的用例。
- 文档：ADR-0033 与索引、FR-82、`07-traceability`、
  `design-*`（若涉及）、`development-{status,log}`、`plan/roadmap.md`、
  `.ai/sessions/`。

## 验收

- [x] 全量 ctest Debug/Release 232/232（产物零变化的直接证据）。
- [x] 16 万标签 / 16k global / 8k 重定位三档耗时显著下降（同一语料前后各测）。
- [x] 五道文档门禁全绿。

## 验证记录

**实测环境**：Release（`temp/build-rel`），三次取最小；**改前数字是把
`src/lang_asm.c`、`src/lang_symbol.{c,h}` 临时 stash 掉、重新构建后在同一台
机器上测得**，不是引用分析稿的旧数字。

| 语料 | 改前 | 改后 | 变化 |
| --- | --- | --- | --- |
| 16 万标签（`L0: nop` × 16 万） | 0.862s | **0.473s** | −45% |
| 16k 符号 + 16k `global`（elf64） | 0.640s | **0.408s** | −36% |
| 8k 重定位（`mov rax, S_i`，elf64） | 0.119s | **0.063s** | −47% |

**产物零变化**：本批**没有任何 golden 或单测期望被修改**，全量 ctest
Debug/Release 各 232/232 通过即为证据（符号顺序、重定位下标、字节全不变）。

**新增测试**：`test_lang_symbol` 加一组扩容回归——5000 个符号（触发多次
rehash）、按 137 步长抽点回查、扩容前定义的早期符号仍可查、重复定义仍报
`duplicate symbol`；该 exe 共 **6562** 项检查通过。

**门禁**：`check_docs`、`gen_test_docs --check`、`check_doc_cpu_names`、
`check_insn_tables`、`doc_version --check` 全绿。
