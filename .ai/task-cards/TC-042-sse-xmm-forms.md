---
card_id: TC-042
title: 补 SSE xmm 形式的 pinsrw / pextrw / pmovmskb
level: L1
status: Confirmed
owner: funnyddq
created: 2026-11-19
related_adr: []
related_task: [P8]
related_inv: [INV-01, INV-02, INV-03, INV-04]
---

# TC-042 补 SSE xmm 形式的 pinsrw / pextrw / pmovmskb

> **定级 L1 的依据**（`change-control.md` §1）：只加 `insns.dat` 第一层
> 纯数据行，不新增编码种类、不改语言可见行为、不动编码器 C 代码。缺的是
> 同一助记符的 xmm 变体，编码串与 MMX 行同构（只多一个 `66`）。
>
> **授权**：2026-11-19 用户指令「继续推荐的修复」，对应
> `../comparison/libjpeg-turbo-corpus-2026-11.md` §9 的 P2 项。

## 背景

真实语料验收（TC-041）遗留两条缺表：`insns.dat` 只登记了 MMX 形式，
`pinsrw xmm` 与 `pmovmskb r32,xmm` 报
`operand 1 of 'pinsrw' must be an mm register or a 8-byte memory operand`。
排查同族时发现 `pextrw` 同样只有 MMX 行（语料里 4 次，未被前面的统计
单独指出，因为拒绝归到了同一类标签）。

语料出现频次：`pinsrw` 142 次、`pmovmskb` 34 次、`pextrw` 4 次。

## 目标

| 写法 | 改动前 | 改动后（NASM 3.02 实测） |
| --- | --- | --- |
| `pinsrw xmm0, eax, 2` | 报「must be an mm register」 | `66 0F C4 C0 02` |
| `pinsrw xmm1, r9d, 7` | 同上 | `66 41 0F C4 C9 07` |
| `pinsrw xmm2, word [rbx], 3` | 同上 | `66 0F C4 13 03` |
| `pextrw eax, xmm0, 3` | 报「operand 2 … must be an mm register」 | `66 0F C5 C0 03` |
| `pextrw r9d, xmm1, 5` | 同上 | `66 44 0F C5 C9 05` |
| `pmovmskb eax, xmm0` | 报「must be an mm register」 | `66 0F D7 C0` |
| `pmovmskb r9d, xmm2` | 同上 | `66 44 0F D7 CA` |

32 位模式同形（无 REX）：`66 0F C4 C0 02` / `66 0F C5 C0 03` /
`66 0F D7 C0`。

## 不变式

1. **MMX 形式字节不变**：`pinsrw mm0, eax, 2` 仍是 `0F C4 C0 02`（无 `66`），
   `pextrw eax, mm0, 3` 仍是 `0F C5 C0 03`，`pmovmskb eax, mm0` 仍是
   `0F D7 C0`。现有 `nasm_diff_8086` / `iced_check` 不得出现新的 mismatch。
2. **行序**：xmm 行排在对应 mm 行**之前**（同助记符首匹配，宽类型在前，
   与本表 `pcmpeqb`/`punpcklbw` 的既有排法一致）。
3. **门控按真实性标**：`pinsrw`/`pextrw` 的 xmm 形式属 SSE（Pentium III），
   标 `sse`；`pmovmskb r32,xmm` 属 SSE2，标 `sse2`——后者在 `cpu p3` 下
   应当被拒。
4. **不做**：AVX 形式（`vpinsrw`/`vpextrw`/`vpmovmskb`，属 P9 批次）、
   `pinsrb`/`pinsrd`/`pinsrq`（语料未用，且 `pinsrq` 要 REX.W 另立行）、
   `pextrw r64, xmm`（SDM 无此形式，Rex.W 被忽略）。

## 改动清单

- `tools/insns.dat`：在 2751–2753 三行前各插一行 xmm 形式（共 +3 行，
  列对齐沿用现有风格）。
- `include/tatum/insn_tables.h`：重新生成（ADR-0003，不手改）。
- 不新增单测：数据行由 `check_insn_tables.py`、`iced_check.py` 与语料
  对拍覆盖；本卡不引入新编码路径，无需新测试文件。

## 生成器与检查脚本

- 生成器：`tools/gen_insn_tables.py`
- 检查：`tests/check_insn_tables.py`（重新生成必须与已提交头文件一致）、
  `tests/compare_nasm/iced_check.py`（回读编码）、
  `tests/compare_nasm/nasm_diff.py`
- 语料侧：`tools/corpus/instr_mix.py`（缺表拒绝应清零）

## 验收（`change-control.md` §2「第一层指令数据行」）

| 项 | 判据 |
| --- | --- |
| 重新生成 | `python tools/gen_insn_tables.py` 后 `tests/check_insn_tables.py` 通过 |
| NASM 核对 | 上表 7 条逐字节相同（`temp/tc042/` 的探针） |
| iced 核对 | `python tests/compare_nasm/iced_check.py` 零 mismatch |
| 完整 ctest | Debug / Release 全绿（既有 5 个 lang 失败属 TC-040，另计） |
| 语料 | `instr_mix.py` 的 `tatum_reject` 里不再有这三条助记符 |

## TDD 证据

- **红**（实现前，`temp/tc042/p64.asm`，7 行）：

  ```
  p64.asm:2:8: error: operand 1 of 'pinsrw' must be an mm register or a 8-byte memory operand
  p64.asm:3:8: error: operand 1 of 'pinsrw' must be an mm register or a 8-byte memory operand
  p64.asm:4:8: error: operand 1 of 'pinsrw' must be an mm register or a 8-byte memory operand
  p32.asm:4:13: error: operand 2 of 'pextrw' must be an mm register or a 8-byte memory operand
  ```

  （`pmovmskb` 行同样报错；`bits 32` 探针复现同形。）
- **绿阶段**：数据行加入并重新生成后，探针逐字节等于 NASM 产物；
  `instr_mix.py` 中这三条助记符的拒绝数归零。

## 允许改动的文件

- `tools/insns.dat`
- `include/tatum/insn_tables.h`（生成物，重新生成）
- `docs/insn-coverage.md` 等由生成器产出/校验的文档（若 `--check` 要求同步）
- `.ai/task-cards/TC-042-*.md`（本卡）

## 实际改动 / 偏离项（完成后填写）

**改动清单**

| 文件 | 改动 |
| --- | --- |
| `tools/insns.dat` | 2751–2753 三行前各插一行 xmm 形式（`+3`）：`pextrw r32,xmm,imm8`（`SSE.66.0F:C5/r+ib`，sse）、`pinsrw xmm,r32/m16,imm8`（`SSE.66.0F:C4/r+ib`，sse）、`pmovmskb r32,xmm`（`SSE.66.0F:D7/r`，sse2） |
| `src/lang_insn_tables.h` | 重新生成：2282 → 2285 形式，`first_form` 全体 +3（插入点之后） |
| `docs/design-insn-tables.md` | §2 数据流快照 2282 → 2285 形式、2763 → 2764 行，升版 0.46 → 0.47 |

**红/绿证据**

- 红（实现前，`temp/tc042/p64.asm` 与 `p32.asm`）：7 条写法共 6 条报
  `error: operand 1 of 'pinsrw' must be an mm register or a 8-byte memory
  operand`，`pextrw` 报 operand 2 同款；`pmovmskb` 同。
- 绿（实现后）：
  - 探针 `temp/tc042/{p64,p32}.asm` 与 NASM **逐字节相同**（36 / 19 字节）。
  - 语料定点重跑（`temp/tc042/rerun.py`，取 `mix2.json` 里这三条助记符的
    全部 220 条记录）：
    | 结果 | 条数 |
    | --- | --- |
    | `same` | 170 |
    | `both_err`（两边都拒，均因 32 位模式下写了 `r8`–`r15`） | 48 |
    | `nasm_reject`（见偏离项 1） | 2 |
    | **`bytes_diff` / `tatum_reject`** | **0 / 0** |

    即修复前 168 条 `tatum_reject` 全部转为「编出与 NASM 相同的字节」。
  - 门控核对：`cpu pentium3` 下 `pinsrw`/`pextrw` 的 xmm 形式可用
    （`66 0F C4 C0 02` / `66 0F C5 C0 01`），`pmovmskb r32,xmm` 被拒并给出
    `requires SSE2`，`pmovmskb r32,mm` 仍可用（`0F D7 C0`）；`cpu 386` 下
    三条全部报 `requires SSE`。
  - 不变式：`pinsrw mm0,eax,2` / `pextrw eax,mm0,3` / `pmovmskb eax,mm0`
    的字节仍是 `0F C4 C0 02` / `0F C5 C0 03` / `0F D7 C0`，与 NASM 相同。
  - `check_insn_tables.py`：两处头文件一致；`nasm_diff_8086` 与
    `iced_check_8086` 通过。
  - CTest：Debug 与 Release 均为「非 golden 23/23」+「golden 133/134（Debug）
    / 206/207（Release）」，唯一失败 `golden_lang_dump_tokens_err` 属 TC-040。

**偏离项**

1. **发现一个既有缺陷，不在本卡修**：32 位模式下把 `r8`–`r15` 写在
   **reg 字段**（第一操作数）时未校验，`pmovmskb r12d, xmm0` 编出
   `66 0F D7 E0`（R12D 被当作 ESP）。这是**既有行为**——未改动的 MMX 行
   `pmovmskb r12d, mm0` 同样编出 `0F D7 E0`，`pextrw r12d, mm0, 1` 同样。
   对照 `movd r12d, xmm0` 会正确报
   `register 'r12d' is not available in 32-bit mode`，说明校验在 GPR 路径
   有、在这类「reg 字段 + 寄存器类目的操作数」路径没有。修它要动匹配/发射
   代码（L2），本卡是纯数据行（L1），故只记录。定点重跑里那 2 条
   `nasm_reject` 就是它（`pmovmskb r12d, xmm0` / `pmovmskb r11d, xmm5`）。
2. **行数顺带校正**：文档原记 `insns.dat` 2763 行，实测 HEAD 为 2761
   （`wc -l`），加 3 行后 2764。本次写实测值，`+3` 与形式数 `+3` 一致。
3. **未改 `development-status.md`**：与 TC-041 同一理由（按批次整体重写），
   快照里的 2282 个形式留待下次整体刷新。

**提交**：见 `git log`（提交号在交接记录里回填）。
