---
card_id: TC-029
title: 清单的符号表与交叉引用附录
level: L2
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0028]
related_task: [P8]
related_inv: [INV-01, INV-03, INV-06]
---

# TC-029 清单的符号表与交叉引用附录

> **定为 L2 的依据**（`change-control.md` §1）：①「语言可见行为」——`-l`
> 的产物多出两节，且既有「清单结束于最后一条语句」的边界被改写；
> ②「文档契约」——`syntax` §9.7 的清单段、用户手册 `-l` 一节、`testing`
> 的描述都要改；③「测试契约」——约 10 处 `list_nth_line(t, N) == NULL`
> 哨兵断言要改。不改产物字节、不改数据表。

## 目标

`-l` 的清单在语句行之后追加：

```
; symbols (3)
name                 value  sec    line
start                0000   .text  3
msg                  0010   .data  12
main.loop            0005   .text  7

; xref (2)
symbol               refs
msg                  14, 18
start                9
```

| 项 | 规则 |
| --- | --- |
| 符号顺序 | 定义顺序（`Asm.sym_order`），不排序 |
| value | `org + 段 file_off + 段内偏移`，与语句行地址同算法、同宽度（`bits 16` 4 位、其余 8 位） |
| refs | 升序去重，定义行不算；只列有引用的符号，按首次引用行排序 |
| 空表 | 仍打印 `; symbols (0)` / `; xref (0)` |
| elf64 | 跳过 NULL 符号与节符号 |

## 不变式

1. **产物不变**：两节只写进 `-l` 目标，`-f bin`/`-f elf64` 的输出文件
   零字节变化。
2. **不开 `-l` 时零成本**：`want_list` 为假即不收集引用。
3. **引用在符号求值的唯一入口收集**（`lang_symtab_find` 命中那一层），
   覆盖立即数、位移、分支、`moffs`、远指针全部形态，不在各操作数里
   重复写。
4. 地址口径与语句行**同一函数**，不得各算一遍。
5. 既有语句行格式（行号/地址/字节/源码的列宽与续行规则）一行不改。

## 改动清单

- `src/lang_asm.c`：`Asm` 增加引用记录数组（名字 + 行号）；符号解析入口
  在 `want_list` 时追加；`render_listing()` 末尾追加两节。
- `tests/unit/test_lang_asm.c`：改既有「清单结束」哨兵；新增符号表
  与 xref 的正例（含局部标签、`org`、多段、无符号文件）、`-l` 未开启时
  无额外输出。
- 文档：ADR-0028 与索引、`syntax` §9.7 清单段、FR-78、
  `07-traceability`、用户手册 `.md`/`.tex` 的 `-l` 一节、
  `development-status`、`development-log`、`plan/roadmap`。

## 验收

- [x] 符号表的 value 与语句行里同一标签的地址逐字一致（`bits 16` 的
      `start` = `0100`、`msg` = `010C`，与语句行同一地址）。
- [x] 局部标签以完整名出现（`main.loop`），xref 用它同一名字。
- [x] 无符号文件只打 `; symbols (0)` 与 `; xref (0)`，无空表头。
- [x] 不开 `-l` 时产物与改动前逐字节相同（`nasm_diff_8086` 306 例、
      `iced_check_8086` 276 例零 mismatch）。
- [x] `test_lang_asm` 全过、Debug/Release ctest 232/232、五道文档门禁全绿。

## 验证记录

| 项 | 结果 |
| --- | --- |
| `test_lang_asm` | 7954 → **7980**（4 处哨兵改造 + 新增 TC-029 段） |
| `golden_lang_listing` | 期望文件追加 `; symbols (2)` 与 `; xref (1)` 两节 |
| `nasm_diff_8086` / `iced_check_8086` | 306 / 276 例零 mismatch（产物不变） |
| Debug / Release ctest | 各 232/232 |
| 数据表 | 零改动 |
| 文档门禁 | `check_docs` 70 docs / 1085 id refs / 28 ADRs；其余四道全绿 |

## 偏离与已知限制

1. 不做统计信息（各段字节数、指令条数）——需要先定义口径（按语句还是
   按展开行）。
2. 交叉引用只到行、不到列。
3. 宏展开语句仍不标注「来自宏」。
4. `asm_init` 是**逐字段赋值**而不是 `memset`：`Asm` 加字段必须同时补
   初始化，否则 `-l` 直接段错误（本卡实测踩过）。
