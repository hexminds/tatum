---
card_id: TC-055
title: 新增 -f macho64（Mach-O x86-64）目标文件输出
level: L2
status: Done
owner: funnyddq
created: 2026-11-19
related_adr: [ADR-0047]
related_task: [P9]
related_inv: [INV-01, INV-02]
---

# TC-055 `-f macho64`（Mach-O x86-64）目标文件输出

> **L2**：新增 CLI 取值与产物契约，并**收紧语言可见行为**（macho64 下
> 32 位绝对寻址报错）。ADR-0047 §2 的 D1–D8 已由用户确认（三个分叉全取
> 推荐项），本卡已转 `Done`。

## 目标

`tatum --frontend lang -f macho64` 产出符合 MH_OBJECT 的 `.o`：节字节、
重定位、符号三项与 `nasm -f macho64` 的结构对拍相等。

不在范围内（ADR-0047 §4）：`macho32`、`LC_DYSYMTAB`/`LC_UUID`、
GOT/SUBTRACTOR 类重定位、dyld 语义。

## 设计方案

1. **格式枚举与 CLI**：`LANG_FMT_MACHO64 = 3`；`cli.c` 的 `-f` 加
   `macho64`；文案列出四个取值。
2. **模式门控**：`bits != 64` 报 `format 'macho64' requires bits 64`
   （与 win64 同一处、同一写法）。
3. **节映射**（D4）：`.text`→`__text/__TEXT`、`.data`→`__data/__DATA`、
   `.bss`→`__bss/__DATA`（`S_ZEROFILL`）、`.rodata`→`__const/__TEXT`；
   其余 → `__<name>`（去前导点），`__DATA` 段（IR 可执行则 `__TEXT`）；
   名字超 15 字符报错。
4. **writer**：`lang_obj_write_macho64()`，布局为
   头(32) → `LC_SEGMENT_64`(72+80×N) → `LC_SYMTAB`(24，无符号则省略)
   → 节数据（按首现顺序，zerofill 不写）→ 各节重定位（8 字节/项）
   → 符号表（16 字节/项）→ 字符串表。加数不重写（D5）。
5. **32 位绝对寻址**：发射期报错（D5），与 win64 的 8/16 位诊断同一调用点。
6. **验证脚本**：`tests/compare_nasm/macho_struct.py`——解析两个 `.o`，
   比节字节 / 重定位四元组 / 符号四元组；忽略 `align` 与 `size=0` 的节。

## 改动清单（白名单）

- `src/lang_obj.h`、`src/lang_obj.c`（`LANG_FMT_MACHO64`、Mach-O 结构声明、
  writer）
- `src/cli.c`（`-f` 取值与文案）、`src/lang_run.c`（writer 分派）
- `src/lang_asm.c`（`bits` 门控、32 位绝对寻址诊断）
- `tests/unit/test_lang_obj.c`（最小文件布局、全链路、负例）
- `tests/compare_nasm/macho_struct.py`、`tests/CMakeLists.txt`、
  `tests/test-cases.cmake`、`docs/test-cases.md`（重新生成）
- `docs/design-object-files.md`、`docs/syntax-v0.1.md`、
  `docs/guide-user-manual.{md,tex}`、`docs/development-status.md`、
  `docs/development-log.md`、`docs/plan/roadmap.md`、`.ai/sessions/`

## 验收

1. 三节基线（`call g` / `mov eax,[g+8]` / `ret` + `dq g` + `rodata`）与
   `nasm -f macho64`（`default rel`）结构对拍相等：头字段、节名与节字节、
   重定位 `(节名, addr, 类型, 目标符号)`、符号 `(名字, n_type, n_sect, 值)`。
2. 负例：`bits 32` 报 `requires bits 64`；`mov eax, sym`、`dd sym`、
   `dw sym`、`[abs sym]` 各报 32 位绝对寻址错误（带行列号）；节名超
   15 字符报错。
3. 完全没有符号的源不产生 `LC_SYMTAB`。
4. `-f bin` / `-f elf64` / `-f win64` 的既有产物字节不变。
5. Debug/Release 全量 ctest 全绿，五道门禁全绿。

## 验证矩阵

`docs/testing.md` §1.1「编码器/输出 writer」行：先写失败测试（结构对拍 +
四条负例），再实现；未改数据表，`check_insn_tables.py` 不受影响。

## 落地记录

- **状态**：Done（2026-11-19）。ADR-0047 转 Accepted（v0.2）。
- **实现**：`lang_obj_write_macho64()` 约 300 行；`LANG_FMT_MACHO64` /
  `TATUM_FORMAT_MACHO64`；`cli.c` 的 `format_name()` 收敛两处
  `--format=%s` 文案；`lang_asm.c` 的 `lang_fmt_name()`、`bits` 门控与
  三处「requires an object format」文案。
- **两处与卡面草案的偏离**（已写进 ADR-0047 D3/D8 与
  `design-object-files.md` §8.5）：
  1. 节的 `addr`/`offset` 按节 `align` 上抬并在文件里填零（草案只说
     「按首现顺序」）；NASM 的 `align` 恒 0、节间不留缝，这是刻意的差异，
     也因此 `vmsize`/`filesize` 不可对拍。
  2. 新增 D8：节内重定位按 `addr` **升序**写出（稳定插入排序）；NASM 实测
     是创建顺序（降序），故对拍脚本按集合比较。
- **一处收口**：`reloc_add()` 收敛成唯一格式关口（新增
  `reloc_type_supported()`，签名加 `line/col`、返回 `bool`），八个发射点
  自动被覆盖；`emit_modrm()` 同步加 `line/col` 以透传位置。
- **验证**：`test_lang_obj` 427 → **552** 项；`macho_struct.py` 3 用例
  全一致；CTest 240 → **241**；Debug/Release 各 **241/241**；五道门禁
  全绿（93 份受控文档、47 条 ADR、241 个注册用例）。
- **未做**：`ld64` 真机链接验证（本机无 macOS 工具链），已列为
  ADR-0047 §5 的复审触发条件。
