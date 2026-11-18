---
card_id: TC-033
title: 编码长度择优（mov imm32 零扩展短形式、[reg*s] 地址压缩）
level: L2
status: Completed
owner: funnyddq
created: 2026-11-19
related_adr: [ADR-0032]
related_task: [P8]
related_inv: [INV-01, INV-02]
---

# TC-033 编码长度择优

> **定为 L2 的依据**（`change-control.md` §1）：①产物字节——同一源码的
> 输出变短，golden 与对拍标签要跟着走；②语言可见行为——`[reg*3/5/9]`
> 从报错变可编；③指令数据——`insns.dat` 增一行、生成器增一个立即数码；
> ④诊断文案——比例白名单的错误文案改写。

## 目标（ADR-0032 D1/D2）

| 项 | 改动前 | 改动后 | NASM |
| --- | --- | --- | --- |
| `mov rax, 0x1234` | `48 C7 C0 34 12 00 00`（7） | `B8 34 12 00 00`（5） | 同 |
| `mov rax, 0xFFFFFFFF` | `48 B8 FF FF FF FF 00 00 00 00`（10） | `B8 FF FF FF FF`（5） | 同 |
| `mov rax, 0x80000000` | 10 字节 | `B8 00 00 00 80`（5） | 同 |
| `mov r8, 0x1234` | `49 C7 C0 34 12 00 00`（7） | `41 B8 34 12 00 00`（6） | 同 |
| `mov rax, -1` | `48 C7 C0 FF FF FF FF`（7） | **不变** | 同 |
| `mov rax, 0x100000000` | `48 B8 00 00 00 00 01 00 00 00`（10） | **不变** | 同 |
| `mov rax, [rax*2]` | `48 8B 04 45 00 00 00 00`（8） | `48 8B 04 00`（4） | 同 |
| `mov rax, [rax*1]` | `48 8B 00`（3） | **不变** | 同 |
| `mov rax, [r13*2]` | `4A 8B 04 6D 00 00 00 00`（8） | `4B 8B 44 2D 00`（5） | 同 |
| `mov rax, [rax*3]` | 报 `address scale must be 1, 2, 4 or 8` | `48 8B 04 40`（4） | 同 |
| `mov rax, [rax*5]` | 同上报错 | `48 8B 04 80`（4） | 同 |
| `mov rax, [rax*9]` | 同上报错 | `48 8B 04 C0`（4） | 同 |
| `mov rax, [rax*4]` | `48 8B 04 85 00 00 00 00`（8） | **不变** | 同 |
| `mov rax, [rsp*2]` | 报 `rsp/r12 cannot be an index register` | **不变** | 报错 |
| `mov rax, [rax + rbx*3]` | 报比例白名单错 | 报「有基址时只允许 1/2/4/8」 | 报错 |

## 不变式

1. **语义不变**：`mov r64, imm32` 的零扩展形式与符号扩展形式在值上等价
   （前者要求 `0..0xFFFFFFFF`，后者要求 `int32` 往返）；地址改写是
   纯等价变换。
2. **`mov rax, sym`（elf64）不变**：`idz` 对符号立即数 `BLOCKED`，仍走
   `C7/iz` 的 movabs 路径（10 字节 + `R_X86_64_64` 重定位）。
3. **两趟长度一致**：`idz` 的可选性只依赖常量值；含符号引用一律让位。
4. **`strict` 语义不变**：`idz` 的 `imm_code_width` 为 4，
   `mov rax, strict dword 5` 仍命中 4 字节字段的形式。
5. **前缀发射点不变**：`0x66`/REX 仍由 `emit_gpr_form` 单点发出，
   `idz` 只是让 REX.W 的判据多一个否定项。
6. **不做**：通用「多匹配取最短」层（ADR-0032 D3）、`[reg*4/8]` 改写、
   `mov r/m64, imm32` 内存目的的择优（`C7 /0` 已是唯一编码）。

## 改动清单

- `tools/gen_insn_tables.py`：`IMM_CODES` 增 `idz = 10`；`IMM_RANK` 改为
  显式表（`idz` 插在 `id` 与 `is` 之间）。
- `tools/insns.dat`：`mov gpr64,imm` 增 `B8/o+idz` 一行，排在 `C7/0+iz` 前。
- `src/lang_insn_tables.h`：重新生成。
- `src/lang_asm.c`：`imm_code_width` 的 `idz` 分支；`insn_imm_selectable`
  的 `idz` 值域与符号判定；发射 switch 的 `idz` 分支；`build_rex` 的调用
  点加 `f->imm != IMM_IDZ`；`eval_scale` 白名单放宽；地址项处理的
  `[reg*s]` 改写与「有基址时 3/5/9 报错」。
- `tests/unit/test_lang_asm.c`：上表逐项正负例（含 `[rsp*2]`、
  `[rax + rbx*3]` 的反例）。
- 文档：ADR-0032 与索引、`syntax` §9.3/§9.6/§9.7、
  `design-insn-tables.md`（形式数 + 实施记录）、FR-81、`07-traceability`、
  `development-{status,log}`、`plan/roadmap.md`、`.ai/sessions/`。

## 验收

- [x] 上表 15 行逐条与 NASM 3.02 对照通过。
- [x] `mov rax, -1` 仍 7 字节、`mov rax, 0x100000000` 仍 10 字节。
- [x] elf64 的 `mov rax, sym` 仍 10 字节 + `R_X86_64_64`。
- [x] `nasm_diff_8086` / `iced_check_8086` 零 mismatch。
- [x] `test_lang_asm` / `test_lang_obj` 全绿；全量 ctest Debug/Release 全绿。
- [x] 五道文档门禁全绿。

## 验证记录

**实测环境**：Release（`temp/build-rel`）、NASM 3.02（`nasm.EXE`）。

**逐条字节**（20 例，全部与 NASM 相同）：

| 写法 | 字节（tatum = NASM） |
| --- | --- |
| `mov rax, 0x1234` | `B8 34 12 00 00` |
| `mov rax, 0` | `B8 00 00 00 00` |
| `mov rax, 0xFFFFFFFF` | `B8 FF FF FF FF` |
| `mov rax, 0x80000000` | `B8 00 00 00 80` |
| `mov r8, 0x1234` | `41 B8 34 12 00 00` |
| `mov r9, 0xFFFFFFFF` | `41 B9 FF FF FF FF` |
| `mov rax, -1` | `48 C7 C0 FF FF FF FF` |
| `mov rax, -2147483648` | `48 C7 C0 00 00 00 80` |
| `mov rax, 0xFFFFFFFFFFFFFFFF` | `48 C7 C0 FF FF FF FF`（按 -1 落 C7） |
| `mov rax, 0x100000000` | `48 B8 00 00 00 00 01 00 00 00` |
| `mov rax, [rax*2]` | `48 8B 04 00` |
| `mov rax, [rax*3]` | `48 8B 04 40` |
| `mov rax, [rax*5]` | `48 8B 04 80` |
| `mov rax, [rax*9]` | `48 8B 04 C0` |
| `mov rax, [rax*4]` | `48 8B 04 85 00 00 00 00`（不改写） |
| `mov rax, [rax*8]` | `48 8B 04 C5 00 00 00 00`（不改写） |
| `mov rax, [r13*2]` | `4B 8B 44 2D 00`（disp8=0） |
| `mov rax, [r12*2]` | `4B 8B 04 24`（REX.X 与 REX.B 同发） |
| `mov rax, [rax*2+8]` | `48 8B 44 00 08` |
| `mov qword [rax*2], 5` | `48 C7 04 00 05 00 00 00` |

**反例**：`[rsp*2]` → `rsp/r12 cannot be an index register`；
`[rax+rbx*3]` → `address scale 3 cannot be encoded with a base register`；
`[rbx*6]` / `[rbx*7]` → `address scale must be 1, 2, 3, 4, 5, 8 or 9`。

**规模变化**：形式 2281 → **2282**、助记符 1064 与类型词 82 不变、
`insns.dat` 2755 → 2763 行。

**测试**：`test_lang_asm` 8062 → **8094** 项检查；`nasm_diff_8086` 306 例
（same 279 / bytes 1 / tatum_err 10 / both_err 16，mismatch 0）、
`iced_check_8086` 276 例零 mismatch；`golden_lang_cli_default_asm` 重生成
（`mov rax, 1` 7 → 5 字节）；Debug/Release ctest 各 **232/232**。

**门禁**：`check_docs` 74 docs / 1176 id refs / 32 ADRs、
`check_insn_tables`（两表一致 + 15 非法行 / 10 合法行）、
`check_doc_cpu_names` 144 names、`doc_version --check` 全绿。
