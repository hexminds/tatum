---
card_id: TC-032
title: 正确性补口（imm64、rax 累加器、别名、64 位段超越、ELF 对齐、字符常量）
level: L2
status: Completed
owner: funnyddq
created: 2026-11-19
related_adr: [ADR-0031]
related_task: [P9]
related_inv: [INV-01, INV-03]
---

# TC-032 正确性补口

> **定为 L2 的依据**（`change-control.md` §1）：①语言可见行为——
> 64 位段超越从「报错」变「可用」、`db 'AB'` 从报错变可用、
> `and rax, 0xFFFFFFFF` 从静默错码变报错；②指令数据——`insns.dat` 增删
> 十余行，生成物与对拍矩阵跟着走；③产物契约——ELF64 的
> `sh_addralign` 语义变化；④CLI 诊断文案——值域错误与段超越错误文案改写。

## 目标（ADR-0031 D1–D8）

| 项 | 改动前 | 改动后 |
| --- | --- | --- |
| `mov rax, 0x100000000` | 报 out of range | `48 B8 00 00 00 00 01 00 00 00` |
| `mov rax, 0xFFFFFFFF` | `48 C7 C0 FF FF FF FF`（= -1，**错**） | `48 B8 FF FF FF FF 00 00 00 00`（值正确，长度待择优） |
| `mov rax, 0x80000000` | `48 C7 C0 00 00 00 80`（= -2³¹，**错**） | `48 B8 …`（值正确） |
| `and rax, 0xFFFFFFFF` | 静默发 `48 25 FF FF FF FF` | 报值域错误（点明符号扩展约束） |
| `add rax, 0x1234` | `48 81 C0 3412 0000`（7） | `48 05 3412 0000`（6） |
| `test rax, 0x1234` | `48 F7 C0 3412 0000`（7） | `48 A9 3412 0000`（6） |
| `mov rax, fs:[0x28]` | 报「只有 16/32 位可用」 | `64 48 8B 04 25 28 00 00 00` |
| `mov rax, ds:[rbx]` | 同上 | 报 `has no effect in 64-bit mode` |
| `movsxd rax, ebx` | 不认识 | `48 63 C3` |
| `pushfq` / `popfq` | 不认识 | `9C` / `9D`（非 64 位模式报错） |
| `fadd st0, st1`、`fadd st1`、`ffree st0` | 不认识 `st0` | `D8 C1`、`D8 C1`、`DD C0` |
| `section .data` 里 `dq 0` 的 `sh_addralign` | 1 | 8（`.text` 默认 16） |
| `db 'hello'` / `dw 'hi'` | 报错 | `68 65 6C 6C 6F` / `68 69` |
| `mov eax, 'abcd'` | 报错 | `B8 61 62 63 64` |
| `%assign i i+1` 于 `%rep` | 每轮 warning | 静默 |

## 不变式

1. **既有字节不变**：除上表列出的项与 `sh_addralign` 外，任何已能编的
   写法字节不变（`nasm_diff_8086` 只允许出现新增 `same`，`iced_check`
   零 mismatch）。
2. **短形式判据不变**：`83` 仍在 `81` 之前；`al` 行仍在最前；
   `add rax, 1` 仍走 `48 83 C0 01`。
3. **两趟长度一致**：立即数形式的可选性判定只依赖第一趟已知的量
   （纯常量、`$`、已定义符号）；含符号引用的立即数不在匹配阶段判值域。
4. **段超越模型不变**：只接受方括号外的 `fs:[...]`；语句级发射点、
   前缀组序（段 → `0x67` → `0x66`/REX）不动。
5. **`%assign` 之外的告警不变**：`%define`/`%xdefine`/`%macro` 重定义
   仍告警，`%undef` 未定义仍告警。
6. **不做**：`mov r64, imm32` 的 5 字节零扩展形式（择优层）、
   `[fs:rbx]` 写法、`movsxd rax, [rbx]` 省略宽度、`mov rax, [rax*2]`
   的地址优化——理由见 ADR-0031 §3。

## 改动清单

- `tools/insns.dat`：`mov gpr64,imm` 增 `B8/o+io`；`$arith rax,imm`；
  `test rax,imm`；`movsxd`；`pushfq`/`popfq`。
- `src/lang_insn_tables.h`：重新生成。
- `src/lang_asm.c`：`insn_imm_selectable` 往返判据（含 `enc_insn_db` 的
  值域兜底诊断）；`emit_gpr_form` 的 `case 5/6/7` 同源校验；
  `x87_name_index` + `parse_operand` 的 `st` 分支 + 标签名判定；
  段超越的 64 位判定；`sec_default_attrs` 的默认对齐；`asm_data`/
  `asm_float_data` 的 `max_align`；`decode_char_const` 多字节；
  字符串按元素宽度零填充。
- `src/preproc.c`：`%assign` 重定义不告警。
- `tests/unit/test_lang_asm.c`：上表逐项正负例；`db 'AB'` 由 fail 改 ok。
- `tests/unit/test_lang_obj.c`：`sh_addralign` 期望（`.text` 16、
  `.data` 8、`dq` 单独一条）。
- 文档：ADR-0031 与索引、`syntax` §2.4/§9.2/§9.6/§9.7、
  `design-object-files.md` D5、`design-insn-tables.md`（形式数）、
  FR-80、`07-traceability`、`development-{status,log}`。

## 验收

- [x] 上表 16 行逐条与 NASM 对照通过（长度差项单独标注）。
- [x] `add rax, 1` = `48 83 C0 01`、`mov rax, -1` = `48 C7 C0 FF FF FF FF`。
- [x] `bits 16`/`bits 32` 的段超越零变化；`pushfq` 在非 64 位模式报错。
- [x] `nasm_diff_8086` / `iced_check_8086` 零 mismatch。
- [x] `test_lang_asm` / `test_lang_obj` 全绿；全量 ctest Debug/Release 全绿。
- [x] 五道文档门禁全绿。

## 验证记录

**实测环境**：Release（`temp/build-rel`）、NASM 3.02（`nasm.EXE`）、
iced-x86（Python 3.15 解释器）。

**逐条字节**（`tatum --no-config --frontend lang -f bin`）：

| 写法 | 字节 | 与 NASM |
| --- | --- | --- |
| `mov rax, 0x100000000` | `48 B8 00 00 00 00 01 00 00 00` | 同 |
| `mov rax, 0xFFFFFFFF` | `48 B8 FF FF FF FF 00 00 00 00` | **不同**（NASM 发 5 字节 `B8 FF FF FF FF`——32 位 mov，写 eax 即零扩展，值正确且更短）→ D2 刻意不做择优，长度待后续 |
| `mov rax, 0x7FFFFFFF` | `48 C7 C0 FF FF FF 7F` | 同 |
| `and rax, 0xFFFFFFFF` | 报 `value 4294967295 out of range for 'and': a 64-bit operand takes a sign-extended 32-bit immediate` | NASM 只 warning 且编出值错字节 → 刻意偏离 |
| `and rax, 0x7FFFFFFF` | `48 25 FF FF FF 7F` | 同 |
| `add rax, 0x1234` | `48 05 34 12 00 00` | 同 |
| `add rax, 1` | `48 83 C0 01` | 同 |
| `test rax, 0x1234` | `48 A9 34 12 00 00` | 同 |
| `movsxd rax, ebx` | `48 63 C3` | 同 |
| `pushfq` / `popfq` | `9C` / `9D` | 同 |
| `mov rax, fs:[0x28]` | `64 48 8B 04 25 28 00 00 00` | 同 |
| `mov rax, ds:[rbx]` | 报 `segment override 'ds:' has no effect in 64-bit mode` | NASM 静默忽略 → 刻意偏离（文案点明） |
| `fadd st0, st1` / `ffree st0` / `fld st2` | `D8 C1` / `DD C0` / `D9 C2` | 同 |
| `db 'hello'` / `dw 'abc'` / `dd 'abcd'` | `68 65 6C 6C 6F` / `61 62 63 00` / `61 62 63 64` | 同 |
| `mov eax, 'abcd'` | `B8 61 62 63 64` | 同 |

**ELF64 节对齐**（`test_lang_obj` obj6/obj7）：`.text` `sh_addralign` = 16、
`.data`/`.rodata`/`.bss` = 8、自定义节 = 1、含 `float` 的 `.data` = 8；
`golden_lang_elf64_basic` 按新对齐重生成。

**规模变化**：形式 2268 → **2281**、助记符 1061 → **1064**、类型词 82 → 82、
`insns.dat` 2733 → 2755 行（+5 数据行 / +17 注释行）。

**测试**：`test_lang_asm` 8008 → **8062** 项检查；`nasm_diff_8086` 306 例
（same 279 / bytes 1 / tatum_err 10 / both_err 16，mismatch 0，与改动前一致）；
`iced_check_8086` 276 例零 mismatch；Debug/Release ctest 各 **232/232**。

**门禁**：`check_docs` 73 docs / 1159 id refs / 31 ADRs、
`check_insn_tables`（两表一致 + 15 非法行 / 10 合法行）、
`check_doc_cpu_names` 144 names、`doc_version --check` 全绿。
