---
card_id: TC-056
title: 新增 32 位目标文件输出（elf32 / win32 / macho32）
level: L2
status: Draft
owner: funnyddq
created: 2026-11-19
related_adr: [ADR-0048]
related_task: [P10]
related_inv: [INV-01, INV-02]
---

# TC-056 `-f elf32` / `-f win32` / `-f macho32`

> **L2**：三个新 CLI 取值与产物契约，并**改动一处语言可见行为**
> （`[sym]` 在 bits 32 下改为绝对寻址）。ADR-0048 §2 的 D1–D8 确认后本卡转
> `Confirmed` 再动代码。

## 目标

`tatum --frontend lang -f {elf32|win32|macho32}` 产出 32 位对象文件，节字节、
重定位、符号三项与 `nasm -f <同名>` 的结构对拍相等。

不在范围内（ADR-0048 §3）：`bits 16` 混进 32 位对象、GOT/PLT、`SECTDIFF`/
`SUBTRACTOR`、16 位格式（OMF/COFF16）。

## 设计方案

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
