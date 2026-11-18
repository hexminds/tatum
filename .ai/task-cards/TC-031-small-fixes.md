---
card_id: TC-031
title: 既有小问题清理（xchg 短形式、les 显式宽度、清单 seg:off）
level: L2
status: Done
owner: funnyddq
created: 2026-11-19
related_adr: [ADR-0030]
related_task: [P8]
related_inv: [INV-01, INV-03]
---

# TC-031 既有小问题清理

> **定为 L2 的依据**（`change-control.md` §1）：①「语言可见行为」——
> `xchg rax, rN` 的字节数变化、`les`/`lds` 多出一种写法、清单格式变化；
> ②「指令数据」——`insns.dat` 改两行，生成物与对拍矩阵都要跟着走；
> ③「文档契约」——`syntax` §9.7 的偏离清单增删条目。

## 目标（ADR-0030 D1/D2/D5）

| 项 | 改动前 | 改动后 |
| --- | --- | --- |
| `xchg rax, rbx` | `48 87 D8`（3 字节） | `48 93`（2 字节，NASM 一致） |
| `les eax, dword [eax]` | 报 `operand size mismatch` | `C4 00`（NASM 一致） |
| `les ax, dword [eax]` | 报 `operand size mismatch` | 仍报错（宽度须与目的一致） |
| 清单 `seg:off` | `0x1234: 0x5678` | `0x1234:0x5678` |

## 不变式

1. **既有字节不变**：除 `xchg <r64>, <r64>` 与 `<r64>, <r64>` 的短形式外，
   任何已能编的写法字节不变（对拍矩阵只允许出现新增的 `same`）。
2. **短形式判据不变**：`90+r` 仍要求一个操作数是累加器；`xchg bx, cx`
   依旧走 `87 /r`。
3. **宽度一致性在发射端判**：`mfarld` 的显式宽度必须等于目的宽度，
   不引入 `F_MEM_MODE`（`les`/`lds` 的宽度由目的寄存器定，与模式无关）。
4. **清单只改 `seg:off` 一处**：列宽、续行、两节附录的格式不动。
5. **不做**：`xchg` reg-reg 定向（等价编码）、`rep` 前缀顺序（要动前缀
   骨架、零语义收益）——理由见 ADR-0030 D3/D4。

## 改动清单

- `tools/insns.dat`：新增 `xchg gpr64,rax` 与 `xchg rax,gpr64`（`90/o`）。
- `src/lang_insn_tables.h`：重新生成。
- `src/lang_asm.c`：`mfarld` 的显式宽度校验（发射端）；清单 `seg:off` 格式。
- `tests/unit/test_lang_asm.c`：`xchg` 三档（16/32/64）短形式与
  `xchg bx, cx` 的反例；`les`/`lds` 显式宽度的正负例；清单 `seg:off` 断言。
- `tests/golden/expected/*`：受 `seg:off` 影响的期望文件。
- 文档：ADR-0030 与索引、`syntax` §9.7、FR-79、`07-traceability`、
  `design-insn-tables.md`（若形式数变化需记一笔）、`development-{status,log}`、
  `plan/roadmap`。

## 验收

- [x] `xchg rax, rbx` = `48 93`、`xchg rax, rax` = `48 90`；`xchg bx, cx`
      仍走 `87 /r`（`66 87 CB`，与 NASM 的 `66 87 D9` 同长、定向不同）。
- [x] `les eax, dword [eax]` = `C4 00`、`les ax, word [eax]` = `66 C4 00`、
      `les ax, dword [eax]` 报 `operand size mismatch`。
- [x] 清单无 `0x…: 0x…` 形式（`0x1234:0x5678`），标签 `msg:` 仍留空格。
- [x] `nasm_diff_8086` / `iced_check_8086` 零 mismatch。
- [x] 全量 ctest Debug/Release 全绿、五道文档门禁全绿。

## 验证记录

| 项 | 结果 |
| --- | --- |
| `test_lang_asm` | 7980 → **8008**（新增 21 项：xchg 三档、les 正负例、清单 seg:off） |
| 形式 / 类型词 | 2266 → **2268** / 81 → **82**（新类型词 `rax`） |
| `nasm_diff_8086` / `iced_check_8086` | 306 / 276 例零 mismatch |
| Debug / Release ctest | 各 232/232 |
| 文档门禁 | `check_docs` 72 docs / 1127 id refs / 30 ADRs |
| 已知代价 | `xchg bx, cx` 仍与 NASM 定向不同（等价编码，ADR-0030 D3） |
