---
title: 按名查表的规模化（符号表扩容、global 与重定位的排序二分）
adr_id: ADR-0033
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-19
source_of_truth: true
---

# ADR-0033 按名查表的规模化

- **状态**：Accepted（用户 2026-11-19 选「做第三档：架构与性能」）
- **日期**：2026-11-19
- **影响范围**：`src/lang_symbol.h`/`src/lang_symbol.c`（桶数动态化）、
  `src/lang_asm.c`（global 应用与重定位符号下标）

## 1. 背景与问题

分析稿 §4.2 实测出四条随规模超线性的路径，本文处理其中两条纯「按名查表」
的，外加符号表本身的固定桶数：

| 路径 | 代码 | 实测 |
| --- | --- | --- |
| 符号表桶数固定 1024、永不扩容 | `lang_symbol.c` | 2 万标签 0.089s → 16 万标签 **1.22s**（5.4× 轮次间） |
| `global` 应用：每个声明线性扫符号序 | `lang_asm.c` `lang_asm_assemble` | 16k 符号 + 16k global **1.22s**（无 global 0.39s） |
| 重定位符号下标：每个重定位线性扫全符号表 | `lang_asm.c` `asm_reloc_sym_index` | 8k → 16k 符号 0.12s → 0.39s（2× 规模 ≈ 3.2× 时间） |

三条都是「每项扫一遍全表」，规模一上来就是二次。修法不需要新抽象：
桶数指数扩容、两处先排序再二分——后者与本仓既有的「生成期排序 + 二分」
（`reg_lookup`，ADR-0029）同一套路。

## 2. 决策

### D1 符号表桶数动态扩容

`LangSymtab` 由 `LangSymNode *buckets[1024]` 改成
`LangSymNode **buckets; size_t nbuckets;`，初始 1024；`define` 后若
`n > nbuckets`（装载因子 1）则翻倍 rehash。

- 选「装载因子 1 + 翻倍」而非固定 4096：桶是独立 `malloc` 的节点，
  翻倍只需重挂链、不复制名字；空表仍是 1024（99% 的输入用不到更大）。
- `lang_symtab_init` 失败路径：`calloc` 失败走 `diag_oom()`，与本文件
  既有的节点分配一致。
- 对外接口不变（`init`/`free`/`define`/`find`），只有结构体字段变了，
  调用方零改动。

### D2 `global` 应用改成「排序 + 二分」

原先是对每个 `global_decls[i]` 线性扫 `sym_order`（O(G·S)）。改为：
把 `sym_order` 的下标按名排序一次（O(S log S)），每个声明二分查找
（O(G log S)）。

排序只发生在**临时下标数组**上，`sym_order` 本身的顺序不动——
它决定对象文件里符号的出现序（ADR-0028），必须保持。

### D3 重定位符号下标改成「排序 + 二分」

`asm_reloc_sym_index` 原先对每个重定位线性扫 `obj->syms`。改为在
`asm_finalize_obj` 的重定位循环之前，构造一张「名字 → 下标」的排序表
（跳过 `section_sym`，语义与原先的 `continue` 一致），循环内二分。

`section_sym` 跳过规则必须保留：节名可能与用户符号同名，节符号只经
`sec_idx` 引用；按名解析必须命中用户/extern 符号。

### D4 本批不做，另立卡

| 项 | 为什么不在本批 |
| --- | --- |
| `--list` 的 xref 去重（`asm_note_ref`） | 需要 `(名字, 行)` 哈希集，key 是二元组；且只在 `-l` 时生效，收益面窄于上面三条。分析稿实测 80 万行 13.6s → 值得做，但要单独测（`--list` 的 golden 也得跟着核） |
| 松弛轮与第一趟合并 | 要把 relax 轮建的 `Asm` 提升为最终布局：listing 记录、`asm_validate_decls`、global 应用、pass 2 的尺寸重置四处的语义都要重新确认。收益最高（无分支文件 −21%），风险也最高，单独立卡 |
| `#const` 作用域线性查找 | 在 `lang_exec.c`（`%` 前端），与汇编器的符号表不是一套 |
| 记号驻留 + arena | 改动面覆盖词法与 IR 两层，需全量回归；分析稿单列 T5 |

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 三处都改用哈希表 | 与本仓既有风格不一致（`reg_lookup`、`string_lookup` 都是排序 + 二分）；排序+二分无需管理桶与装载因子，代码量更小，`strcmp` 比较次数也更可预测 |
| symtab 一次给到 65536 桶 | 空表就是 512KB，而 99% 的输入只有几十个符号；动态扩容的代价只在超大文件上出现 |
| 只扩容 symtab，不动另两处 | `global` 那条的 1.22s 与符号表扩容无关（是 O(G·S) 的嵌套扫），不修就仍在 |

## 4. 后果

- **输出零变化**：字节、符号顺序、重定位内容都不变；golden 与单测的
  期望值一条都不用改（本批唯一的测试增量是超大输入的**性能护栏**与
  symtab 扩容后的查找正确性）。
- 时间复杂度：`global` 应用 O(G·S) → O((S+G) log S)；重定位下标
  O(R·S) → O((S+R) log S)；符号定义/查找在装载因子 1 下保持 O(1) 摊销。
- 内存：symtab 多一个指针数组（`1024 × 8B` 起），大文件按需翻倍；
  另两处的临时排序表在函数结束时释放。
- 顺带把 `LangSymtab` 从「值类型含大数组」变成「含指针」，任何
  `memcpy`/`memset` 该结构的地方都必须改成 `init`/`free`——本仓只有
  `asm_init`/`asm_dispose` 一处，已随之调整。

## 5. 复审触发条件

- 输入规模稳定超过百万级符号时，二分表的 `qsort` 常数会变成瓶颈
  （届时再考虑哈希）；
- 若引入并行汇编，`LangSymtab` 的可变桶数组需要重新设计并发模型；
- 若 `--list` 的 xref 改成哈希，D2/D3 的排序表可共用同一套小结构。

## 6. 依据

- 分析稿 `temp/analysis/2026-11-19-nasm-gap-analysis.md` §4.2（临时报告）。
- 基线脚本：`tools/bench_assemble.py`（不入 CTest，计时判据人工核对）。
- 实测见 `docs/development-log.md` 的 TC-034 条目。
