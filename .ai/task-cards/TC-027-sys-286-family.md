---
card_id: TC-027
title: 80286 系统指令族收尾（LAR / LSL / ARPL + invlpg 门控）
level: L2
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0026]
related_task: [P8]
related_inv: [INV-01, INV-03, INV-06]
---

# TC-027 80286 系统指令族收尾

> **状态**：`Done`（2026-11-18）。范围经实施期实测修正：用户选择的是
> 「整族 16 条」，但复核发现 **13 条早已由手写编码器支持**，真正缺的只有
> `lar`/`lsl`/`arpl`；更正过程见 ADR-0026 §6，教训见 `design-insn-tables.md` §5。
> 定为 L2 的依据（`change-control.md` §1）：①「语言可见行为」——三条助记符
> 从 `unsupported instruction` 变可编、`arpl` 在长模式仍报错、`invlpg` 在
> `cpu 286` 由静默编码变报错；②「编码字节」——两处与 NASM 3.02 的刻意
> 偏离；③「生成物契约」——数据表新增 4 行、生成器新增 1 个类型词。

## 目标（实施后的实际口径）

| 写法 | 模式 | 字节 | NASM 3.02 |
| --- | --- | --- | --- |
| `lar ax, bx` | `bits 16` / `bits 32` / `bits 64` | `0F 02 C3` / `66 0F 02 C3` / `66 0F 02 C3` | 同 |
| `lar eax, bx` | `bits 32` | `0F 02 C3` | 同 |
| `lar rax, bx` | `bits 64` | `48 0F 02 C3` | `0F 02 C3`（漏 REX.W，**偏离**） |
| `lar eax, [eax]` / `lar eax, word [eax]` | `bits 32` | `0F 02 00`（同字节） | 同 |
| `lar eax, dword [eax]` / `lar eax, ebx` | `bits 32` | 报错 | 静默接受（**偏离**） |
| `lsl ax, bx` / `lsl eax, [eax]` | 同上 | `0F 03 C3` / `0F 03 00` | 同 |
| `arpl bx, cx` | `bits 16` / `bits 32` | `63 CB`（恒无 66） | 同 |
| `arpl word [bx], cx` | `bits 16` / `bits 32` | `63 0F` / `67 63 0F` | 同 |
| `arpl [eax], cx` | `bits 32` | `63 08` | 同 |
| `arpl bx, cx` | `bits 64` | 报错（`63` = MOVSXD） | 同 |
| `invlpg [bx]` | `bits 16`，`cpu 286` | 报 `requires i386` | （硬件同样不能执行） |

其余 13 条（`sldt`/`str`/`lldt`/`ltr`/`verr`/`verw`/`smsw`/`lmsw` 与
`sgdt`/`sidt`/`lgdt`/`lidt`/`invlpg`）的字节不变，仍由
`enc_desc_rm()`/`enc_desc_mem()` 承担。

## 不变式

1. **手写路径与数据表不得重复登记**：`insn_db_lookup()` 的表查发生在手写
   分派之前，重复登记会遮蔽旧路径（本卡实施第一步即踩到，见 ADR-0026 §6）。
2. `lar`/`lsl` 的宽度由**目的寄存器**决定（r16 发 `66`、r32 不发、r64 发
   `REX.W`），源恒 r/m16：源写 `dword` 或 32 位寄存器报错。
3. 源的宽度**不参与共享宽度**（新类型词 `rm16s` 的 `F_NOSHARE`）——
   否则 `lar eax, word [eax]` 会被判成宽度冲突。
4. `arpl` 两个操作数恒 16 位、任何模式不发 `66`；`bits 64` 一律拒绝。
5. `invlpg` 的额外能力要求按**调用点**传参（`enc_desc_mem` 的 `feat`），
   不写在函数名上；8086 文案仍走 `I286` 分支。
6. `bits 16` 既有字节零变化（本批只新增助记符，不动任何现有行）。

## 改动清单

- `tools/insns.dat`：`lar`/`lsl`（`gprW,rm16s`）+ `arpl`（`gprmW,gpr16`）
  共 3 行，另加该节头注释（含「不要重复登记 13 条」的警告）与头部类型词
  列表的 `rm16s` 一行。
- `tools/gen_insn_tables.py`：新增类型词 `rm16s`（`K_VPATH` + `F_NOSHARE`）。
- `src/lang_asm.c`：`enc_desc_mem()` 增加 `CpuFeat feat` 参数与第二道
  `cpu_allows()`；五个调用点补参，`invlpg` 传 `CPU_FEAT_I386`（BUG-022）。
- `src/lang_insn_tables.h`：重新生成（1061 助记符 / 2266 形式 / 81 类型词）。
- `tests/unit/test_lang_asm.c`：TC-027 段 15 正例 + 7 负例（含 4 条文案断言）。

## 验收

- [x] 三条助记符在三模式的可编写法与 SDM 一致（NASM 一致或已在 ADR-0026
      D5 登记的偏离）：66 例逐字节比对，只剩 2 类刻意偏离。
- [x] `lar eax, dword [eax]`、`lar eax, ebx`、`bits 64` 的 `arpl` 报错，
      且文案明确（`operand 2 of 'lar' must be a 16-bit general register`
      等）。
- [x] `cpu 8086` 下 `lar`/`arpl` 报 `requires 80286`；`invlpg` 在 `cpu 286`
      报 `requires i386`、在 8086 报「0F 指令不存在」；`cpu 386` 起正常。
- [x] `test_lang_asm` 7940 项全过；`nasm_diff_8086` 306 例与
      `iced_check_8086` 276 例零 mismatch；Debug/Release ctest 各 232/232；
      四道文档门禁全绿。

## 验证记录

| 项 | 结果 |
| --- | --- |
| 三模式比对（`lar`/`lsl`/`arpl` 22 类写法 × 3 模式 = 66 例） | 2 类刻意偏离（`REX.W` 4 例、源严格性 5 例），其余 57 例字节相同 |
| `test_lang_asm` | 7886 → **7940** |
| `insns.dat` | 2704 → **2729** 行；形式 2263 → **2266**；助记符 1058 → **1061**；类型词 80 → **81** |
| `nasm_diff_8086` / `iced_check_8086` | 306 例 / 276 例，零 mismatch，标签零改动 |
| Debug / Release ctest | 232/232（本卡只动 Debug；Release 同批复跑） |
| 文档门禁 | `check_docs` 68 docs / 1018 id refs / 26 ADRs；`gen_test_docs --check`、`check_doc_cpu_names`、`doc_version --check` 全绿 |

## 偏离与已知限制

1. 13 条手写实现**不迁移**：它们的宽度词表达结构字节数
   （`sgdt tword [bx]`、`invlpg byte [bx]`），数据表表达不了。
2. `arpl dword [bx], cx` 的宽度冲突报在操作数 2 上（`/s` 只能用 `gprmW`）。
3. `lar eax, ebx` 与 `lar eax, dword [eax]` 报错而 NASM 接受——判据是
   「SDM + 解码能还原源码写法」（ADR-0026 D5）。
4. `bits 64` 的 `lar rax, …` 发 `REX.W`，NASM 3.02 漏发（与 BUG-015 同族）。
