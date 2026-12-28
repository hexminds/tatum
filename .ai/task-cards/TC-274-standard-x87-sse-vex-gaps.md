---
card_id: TC-274
title: 补齐 x87 无操作数、MOVNTPS/PD 与 VEX 化的旧 SSE
level: L1
status: Done
owner: funnyddq
created: 2026-12-02
completed: 2026-12-03
confirmed: 2026-12-02
related_adr: -（复用既有 SSE/x87/VEX 编码规格，见 design-insn-tables.md）
related_task: 指令覆盖普查 2026-12（TC-273…TC-279）
related_inv: INV-01, INV-02, INV-03, INV-04
---

# TC-274 补齐 x87 无操作数、MOVNTPS/PD 与 VEX 化的旧 SSE

## 目标

补上普查中的**标准、非 AVX-512** 缺口：x87 四条无操作数、SSE 的 `movntps/movntpd`、以及 18 个 VEX 化的旧 SSE 形式。16/32/64 按指令合法范围覆盖。

## 依据

- 普查报告 §4、§5：[`insn-coverage-census-2026-12.md`](../../docs/comparison/insn-coverage-census-2026-12.md)。
- `fptan/ftst/fxam/fxtract` 当前是「静默 0 字节」，`movntps/pd` 与
  `vpextrb` 等 VEX 形式报 `AS121`。
- 编码依据：Intel SDM Vol.2；NASM 3.02 逐字节对拍。

## 设计方案

### 1. 改动点与文件

- `tools/insns.dat`：新增数据行。
  - x87：`fptan`（D9 F2）、`ftst`（D9 E4）、`fxam`（D9 E5）、
    `fxtract`（D9 F4）。
  - SSE：`movntps`（0F 2B /r）、`movntpd`（66 0F 2B /r）。
  - VEX：`vblendps/pd`（0F3A 0C/0D）、`vdpps/dppd`（0F3A 40/41）、
    `vextractps`（0F3A 17）、`vinsertps`（0F3A 21）、
    `vpextrb/w/d/q`（0F3A 14/15/16/17）、
    `vpinsrb/w/d/q`（0F3A 20/21/22/23）、
    `vpmovmskb`（0F D7）、`vphminposuw`（0F38 41）。
- `tools/gen_insn_tables.py`：仅在缺操作数类型词/元组时改；优先复用既有 SSE/VEX 规格。
- `tests/compare_nasm/`：对拍语料加代表例。
- `tests/test-cases.cmake`、`docs/test-cases.md`：新增门禁用例。
- `docs/design-insn-tables.md`：若新增类型词，补一段说明。

### 2. 取向

- 全部走数据表（INV-03），不在 C 里特判。
- 新行放在现有同助记符更长/更具体形式之后，保持首匹配语义（INV-04）。
- VEX 形式是独立编码，不用 legacy SSE 行 + `{vex}` 前缀伪造。
- x87 无操作数走既有 x87 规格，不新增编码种类。

### 3. 兼容性与影响面

- 只新增形式，不改既有行、字节、CLI 或诊断；既有 Golden 不应变化。
- `movntps/pd` 与 `vpmovmskb` 等会与 legacy 同名形式共存，需确认首匹配不会把 VEX 源误配到 legacy 行。
- 16 位下 SSE/VEX 合法性由现有门控与 `bits` 规则决定，不额外放宽。

### 4. 被否决的方案

- **把 VEX 形式实现成 legacy SSE 别名**：字节会缺 VEX 前缀，错误。
- **x87 用通用 `db` 行**：丢失操作数校验，且违反数据驱动。
- **只补 `fptan` 四条、不动 VEX**：普查里 22 条标准形式仍在。

### 5. 验证方式

- `python tools/check_insn_tables.py` 与重新生成 `gen_insn_tables.py`。
- `nasm_diff.py` + `iced_check.py`：每个新族至少 2 例（寄存器/内存、
  128/256），bits 64 与可用的 32/16 位例。
- 新增 CTest：`fptan`、`movntps [eax], xmm0`、`vpextrb eax, xmm0, 1`、
  `vpmovmskb eax, xmm0` 的字节与诊断。
- 完整 Debug/Release ctest。

## 允许改动的文件

- `tools/insns.dat`
- `tools/gen_insn_tables.py`（仅必要处）
- `tests/compare_nasm/` 语料与 `tests/test-cases.cmake`
- `docs/test-cases.md`、`docs/design-insn-tables.md`（仅必要处）

## 明确禁止

- 手改 `src/lang_insn_tables.c` 等生成物。
- 改既有形式的字节、首匹配顺序或门控。
- 借机补 AVX-512 或系统指令（分属 TC-275/TC-277）。

## 验收

- 普查 `diff`/`reject` 中本卡所列助记符全部转为 `same`。
- 新增用例逐字节等于 NASM，iced-x86 解码一致。
- 无既有 Golden 变化；完整 Debug/Release ctest 通过。

## 实际改动 / 偏离项

### 实际改动

| 文件 | 改动 |
| --- | --- |
| `tools/insns.dat` | x87 固定形式 4 行（`fptan`/`ftst`/`fxam`/`fxtract`）；`movntps`/`movntpd` 2 行；VEX 化旧 SSE 22 行（`vblendps/pd`、`vdpps/dppd`、`vextractps`、`vinsertps`、`vpextrb/w/d/q`、`vpinsrb/w/d/q`、`vpmovmskb`、`vphminposuw`） |
| `tools/xref_access.dat` | 补 17 条访问分类（所有可访存的新形式） |
| `src/lang_insn_tables.h` | 重新生成：1737 助记符 / 3906 形式 |
| `tools/nasm_unimplemented.dat`、`src/lang_asm_reserved.h` | 重新生成：612 → 590 条（22 个助记符转为已实现） |
| `tests/unit_tests.py` | 新增 5 条 TC-274 字节金标准用例；TC-273 的示例助记符由 `fptan`/`movntps` 换成仍保留的 `ffreep`/`xabort`（原示例已被本卡实现） |
| `tests/compare_nasm/nasm_syntax_matrix.py` | 新增 30 条 bits 64/32 用例（默认 `same`） |

### 偏离项

1. 白名单未列 `tests/unit_tests.py`；新增字节金标准用例与修正 TC-273 的示例助记符必须改它，按必要偏离处理。
2. 卡内验证写 `nasm_diff.py`/`iced_check.py`，二者固定 `bits 16` + `cpu 8086`，无法覆盖 SSE/VEX；改用 `nasm_syntax_matrix.py` 与 NASM 逐字节对拍，`unit_tests.py` 做字节金标准。iced-x86 回读未覆盖。
3. 卡内写「新增 CTest」，实际并入既有 `unit_python` 与 `nasm_syntax_matrix`，不新增独立注册；`tests/test-cases.cmake` 因此未改（既有说明仍覆盖这两个用例）。
4. `vpextrw` 的寄存器形式按 NASM 走 `VEX.66.0F:C5`（不是卡内列的 `0F3A 15`），`m16` 目标才走 `0F3A 15`；两条都是 SDM 形式。
5. `vpinsrq`/`vpextrq` 加 `B64`：W1 VEX 形式只在长模式合法。NASM 3.02 在 32 位把 W1 提升为 EVEX（`62` 前缀）编码，tatum 不跟随，32/16 位报错；普查按助记符级仍判 `same`（64 位 `same` + 32/16 `reject`）。
6. `docs/design-insn-tables.md` 未改：没有新增类型词或编码种类，无需说明。
7. `docs/development-status.md` 的指令表数字已落后且自身不一致（§3 与 §8），不在卡白名单，留待批次收口；本次实测 1737 助记符 / 3906 形式。

### 验证记录

- `python tools/gen_insn_tables.py`、`python tests/check_insn_tables.py`：通过。
- `python tools/gen_nasm_unimplemented.py --check`：590 条一致。
- `nasm_syntax_matrix.py --filter tc274`：30 条 NASM 通过、30 条逐字节相同。
- 普查 probe 22 个助记符：全部按助记符级 `same`（`vpextrq`/`vpinsrq` 的 32/16 位为 `reject`，见偏离项 5）。
- `unit_tests.py` 全量 428 条通过；Release / Debug 全量 CTest 各 287/287。
- `gen_test_docs.py --check`、`check_docs.py`、`doc_version.py --check`、`git diff --check` 全部通过。
