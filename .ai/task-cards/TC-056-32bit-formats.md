---
card_id: TC-056
title: 新增 32 位目标文件输出（elf32 / win32 / macho32）
level: L2
status: Done
owner: funnyddq
created: 2026-11-19
related_adr: [ADR-0048]
related_task: [P10]
related_inv: [INV-01, INV-02]
---

# TC-056 `-f elf32` / `-f win32` / `-f macho32`

> **L2**：三个新 CLI 取值与产物契约，并**改动一处语言可见行为**
> （`[sym]` 在 bits 32 下改为绝对寻址）。D1–D8 已于 2026-11-19 由用户确认，
> 卡面随之转 `Confirmed` 并开工；现已 `Done`，偏差见「落地记录」。

## 目标

`tatum --frontend lang -f {elf32|win32|macho32}` 产出 32 位对象文件，节字节、
重定位、符号三项与 `nasm -f <同名>` 的结构对拍相等。

不在范围内（ADR-0048 §3）：`bits 16` 混进 32 位对象、GOT/PLT、`SECTDIFF`/
`SUBTRACTOR`、16 位格式（OMF/COFF16）。

## 设计方案（确认时口径）

1. **枚举与 CLI**：`LANG_FMT_ELF32/WIN32/MACHO32`（4/5/6）、`TATUM_FORMAT_*`
   同步；`cli.c` 的 `-f` 与 `format_name()` 加三个取值；`lang_run.c` 三路分派。
2. **位宽门控**：三个格式都只接受 `bits 32`，否则报
   `format 'elf32' requires bits 32`（`bits` 门控那一处统一分派）。
3. **`[sym]` 绝对寻址**（D3）：`rip_rel` 判定加 `a->bits == 64`。
4. **重定位关口**（D4–D6）：`reloc_type_supported()` 按格式给出
   「8/16 位是否支持」「32 位绝对是否合法」；`dq sym` 在 32 位拆两条
   （加数 0/4），拆点放在**发射端**（`emit_data_value` 宽度分支），不放在 writer。
5. **三个 writer**：`lang_obj_write_elf32()` / `_win32()` / `_macho32()`，
   结构常量按 ADR-0048 D7 写；对齐与排序沿用 64 位口径（D8）。
6. **对拍脚本**：扩成一个多格式脚本 `tests/compare_nasm/obj32_struct.py`
   （三种格式共用一个 parser 骨架），CTest 一条用例覆盖三格式。

## 落地记录（与确认口径的四处偏差）

1. **缺省 `bits 32`，而非「必须显式写 `bits 32`」**：`asm_init` 里
   `a->bits = lang_fmt_is_obj32(format) ? 32 : 64`。因此 `-f elf32` 不写 `bits`
   直接可用；写 `bits 64` 仍报 `format 'elf32' requires bits 32`，写 `bits 16`
   同样报该文案（32 位格式不含 16 位模式）。ADR-0048 D9 第 1 条。
2. **`dq sym` 改为发射期拒收，不做拆分**：32 位重定位表里没有 64 位类型，
   拆两条 32 位重定位会把「指针语义」悄悄降级成「两个 32 位半段」。实测 NASM
   只发一条 `R_386_32` 并警告零扩展，本实现直接报
   `%s has no 64-bit relocation; use 'dd' or a 64-bit output format`。
   关口仍在 `reloc_type_supported()`（`R_X86_64_64` + `lang_fmt_is_obj32`），
   不在 writer。ADR-0048 D4 已改写。
3. **`emit_moffs_form()` 加符号偏移 + 重定位**：`bits 32` 下 `mov eax,[g]`
   命中 `A1`（moffs）而不是 ModRM，原实现只接受常量偏移 → 对 `[sym]` 报
   `undefined symbol`。改为「对象格式 + pass2 + `expr_has_symbol`」时走
   `eval_write` + `reloc_add(reloc_type_for_width(off_w))`，与 NASM 的
   `a1 00000000` + `R_386_32` 一致。这是本卡唯一新增的发射点。
4. **writer 共用实现**：`lang_obj_write_win64()` / `_macho64()` 改名成
   `static coff_write(obj, out, is64)` / `macho_write(obj, out, is64)`，
   末尾各留两个 public 包装。ELF32 因结构差异较大（`Elf32_Sym` 16 字节、
   `Rel` 8 字节独立节）单写 `lang_obj_write_elf32()`。
5. 对拍口径另有三处**刻意差异**（不修）写进 ADR-0048 §9.5 与 §5：
   macho32 加数写 0（NASM 写 `0−指令末尾`）、本地目标 `extern=0` 编码不同、
   COFF 节 flags 与 Mach-O `LOC/EXT_RELOC` flags 不比。脚本改为「屏蔽重定位
   字段后比节字节」+ flags 掩掉 `0x300`。

## 改动清单（白名单）

- `src/lang_obj.h`、`src/lang_obj.c`（三个 writer + 结构常量）
- `src/cli.c`、`src/lang_run.c`、`include/tatum/tatum.h`（格式取值与文案）
- `src/lang_asm.c`（`rip_rel` 收窄、`bits` 四档门控、`reloc_type_supported` 分派、
  `dq sym` 拆分）
- `tests/unit/test_lang_obj.c`、`tests/compare_nasm/obj32_struct.py`、
  `tests/CMakeLists.txt`、`tests/test-cases.cmake`、`docs/test-cases.md`（重新生成）
- `docs/adr/0048-*.md`、`docs/adr/README.md`、`docs/design-object-files.md`、
  `docs/syntax-v0.1.md`、`docs/guide-user-manual.{md,tex}`、
  `docs/development-status.md`、`docs/development-log.md`、`docs/plan/roadmap.md`、
  `.ai/sessions/`

## 验收

1. 同一份源（`call g` / `mov eax,[g]` / `ret` / `dd g`）与 NASM 三格式结构对拍相等：
   头字段、节字节与 flags、重定位集合 `(节名, offset, 类型, 目标符号)`、符号集合。
2. `mov eax,[g]` 在三个 32 位格式下产生**绝对**重定位（`R_386_32`/`DIR32`/
   `VANILLA pcrel=0`），且节字节与 NASM 逐字节相同。
3. 负例：`bits 16`/`bits 64` 各报 `requires bits 32`；win32 的 `dw sym`
   报 `COFF (win32) has no 16-bit relocation`；`-f elf32` 配 preproc 前端报
   `--format=elf32 requires --frontend=lang`。
4. `-f bin|elf64|win64|macho64` 的既有产物字节不变（回归）。
5. Debug/Release 全量 ctest 全绿，五道门禁全绿。

## 验证矩阵

`docs/testing.md` §1.1「编码器/输出 writer」行：先写失败测试（结构对拍 + 负例），
再实现；未改数据表，`check_insn_tables.py` 不受影响。

## 验收结果（2026-11-19）

| 项 | 结果 |
|---|---|
| `obj32_struct`（4 用例 × 3 格式） | **OK**（节字节、重定位、符号三项全等） |
| `test_lang_obj` | **700/700**（原 552，新增 7 个用例 148 项断言） |
| CTest 注册 | **242**（原 241，新增 `obj32_struct`） |
| `docs/test-cases.md` | 重新生成，242 个用例均有说明（`--check` 通过） |
| 回归 | `-f bin\|elf64\|win64\|macho64` 既有单测与对拍全绿 |
| 负例 | `bits 64`/`bits 16` → `requires bits 32`；win32 的 `dw sym` → `COFF (win32) has no 16-bit relocation`；`dq sym` → `has no 64-bit relocation`；preproc 前端配 elf32 → 既有 `--format=elf32 requires --frontend=lang` |

Debug/Release 全量 ctest 与五道门禁在提交前统一跑，结果见
`.ai/sessions/SESSION-20261119-19.md`。
