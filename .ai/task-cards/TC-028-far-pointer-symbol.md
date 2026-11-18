---
card_id: TC-028
title: 远指针的符号求值（偏移侧收符号、段侧拒绝）
level: L2
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0027]
related_task: [P8]
related_inv: [INV-01, INV-03, INV-06]
---

# TC-028 远指针的符号求值

> **定为 L2 的依据**（`change-control.md` §1）：①「语言可见行为」——
> `jmp`/`call <seg>:<sym>` 从报错变可编，段侧写符号的文案换新；②「编码字节」
> ——原本无字节可出，现在出与 NASM 同字节的 `EA`/`9A`；③「文档契约」——
> `syntax` §9.7 的缺口条目改写、用户手册报错表换行。
> 范围经实测收窄：`elf64` 只能 `bits 64`，长模式没有 `ptr16:16`/`ptr16:32`，
> **不存在需要重定位的字段**（ADR-0027 §1）。本卡只做「bin 下的符号求值」。

## 目标

| 写法 | 模式 | 期望字节 | NASM 3.02 |
| --- | --- | --- | --- |
| `jmp 0x1000:target`（`org 0x7C00`，`target` = `0x7C05`） | `bits 16` | `EA 05 7C 00 10` | 同 |
| `call 0x1000:target` | `bits 16` | `9A 05 7C 00 10` | 同 |
| `jmp 0x1000:target+4` | `bits 16` | `EA 09 7C 00 10` | 同 |
| `jmp 0x1000:target`（无 `org`） | `bits 16` | `EA 05 00 00 10` | 同 |
| `jmp 0x1000:target`（`org 0x10000`，`target` = `0x10007`） | `bits 32` | `EA 07 00 01 00 00 10` | 同 |
| `jmp start:0x10`（段侧符号） | `bits 16` | 报错：`far pointer segment must be a constant` | `EA 10 00 05 7C`（**偏离**） |
| `jmp 0x1000:0x10000` | `bits 16` | 报错：`far pointer offset out of 16-bit range` | 报错（`short jump out of range` 类） |
| `jmp 0x1000:nosuch` | `bits 16` | 报错：`undefined symbol` | 报错 |

## 不变式

1. **长度与符号值无关**：段恒 2 字节、偏移 2（`bits 16`）/ 4（`bits 32`），
   两趟定长，不得引入松弛迭代。
2. **求值口径与 `moffs`/`disp` 一致**：符号取绝对地址（`org` 参与），
   不做段基折算。
3. **值域只在发射期判**（第二趟拿真实值），语法层不判——语法层拿不到
   符号值，两处判会分裂成两套口径。
4. **段侧仍必须是常量**，文案明确说明「标签值是地址不是选择器」。
5. **`bits 64` 的拒绝不变**：`far pointer is not available in 64-bit mode`
   （这正是 elf64 场景的答复）。
6. `bits 16` 既有常量形式的字节零变化（本卡只放宽输入，不改编码）。

## 改动清单

- `src/lang_asm.c`：`parse_operand` 远指针分支把 `expr_has_symbol(se) ||
  expr_has_symbol(oe)` 拆开——只拒 `se`，新文案；更新分支上方注释与
  `emit_far_form()` 头注释（原文写「段与偏移都必须是常量」）。
- `tests/unit/test_lang_asm.c`：TC-028 段（4 正例 + 3 负例），并把既有
  `far pointer operands must be constants` 断言改成新文案。
- 文档：ADR-0027 与索引、`syntax` §9.7、FR-67 改写 + FR-77、
  `07-traceability`、用户手册 `.md`/`.tex` 的错误表、`development-status`
  的缺口表与关键数字、`development-log`、`plan/roadmap`。

## 验收

- [x] 五个正例字节与 NASM 3.02 一致（`bits 16` 三例 + `bits 32` 一例 +
      表达式一例）。
- [x] 三条负例文案明确：段侧符号、偏移越界、未定义符号。
- [x] `bits 64` 与 elf64 的拒绝文案不变。
- [x] `test_lang_asm` 全过、`nasm_diff_8086`/`iced_check_8086` 零 mismatch、
      Debug/Release ctest 232/232、五道文档门禁全绿。

## 验证记录

| 项 | 结果 |
| --- | --- |
| 与 NASM 3.02 逐字节（`-f bin`） | 5 例全同：`EA 05 7C 00 10`、`9A 05 7C 00 10`、`EA 09 7C 00 10`、`EA 05 00 00 10`、`EA 07 00 01 00 00 10` |
| 负例 | 段侧符号（新文案）、`org 0x10000` 的 16 位越界、`undefined symbol 'nosuch'`、`bits 64` 的 `not available in 64-bit mode` |
| 边界输入 | `jmp 0x1000:eax` → `undefined symbol 'eax'`（寄存器不是表达式）；`jmp 0x1000:[bx]` → `expected expression`；`target*2` 正常求值 |
| `test_lang_asm` | 7940 → **7954**（5 正例 + 3 负例 + 原断言改文案的 6 项） |
| `nasm_diff_8086` / `iced_check_8086` | 306 例 / 276 例，零 mismatch，标签零改动 |
| Debug / Release ctest | 各 232/232 |
| 数据表 | **零改动**（2266 形式 / 1061 助记符 / 81 类型词不变） |
| 文档门禁 | `check_docs` 69 docs / 1066 id refs / 27 ADRs、`gen_test_docs --check`、`check_doc_cpu_names`、`doc_version --check`、`check_insn_tables` 全绿 |

## 偏离与已知限制

1. **段侧写符号报错**而 NASM 接受（`jmp start:0x10` → `EA 10 00 05 7C`）：
   标签值是地址、段基是选择子，差一个 `/16` 折算（ADR-0027 D2）。
2. 偏移求值是**绝对地址**，不做段基折算；要段内偏移得自己写
   `jmp 0x1000:target-0x10000`。
3. `jmp 0x1000:eax` 的文案是 `undefined symbol 'eax'`（寄存器出现在表达式
   位置），不是专门的「不能用寄存器」——不影响可判定性，未为此加特例。
4. 不引入重定位：ELF32 / 16 位目标文件若将来出现，远指针需要重新设计
   （ADR-0027 §5）。
