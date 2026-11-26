---
card_id: TC-138
title: -g 调试信息第二阶段：Mach-O 的 __debug_*（DWARF 2）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-27
related_adr: [ADR-0101, ADR-0099]
related_task: [T8]
related_inv: [INV-01, INV-05, INV-08]
---

# TC-138 -g 调试信息第二阶段：Mach-O 的 __debug_*（DWARF 2）

> **L2**：扩 `-g` 到 macho32/macho64，参数化现有 `dwarf.c` 编码器、
> 改 Mach-O 段映射与 CLI 格式白名单；必须先有 `Accepted` 的 ADR-0101。
> 按 ADR-0101 D1/D2：本卡只做 Mach-O，win CodeView 归 TC-139。

## 目标与取证事实

NASM 3.02 实测（2026-11-27，源 `temp/nasmdbg/a32.asm` / `a64.asm`）：

- `-f macho32/macho64 -g` 新增 `__DWARF` 段的 4 个 section：
  `__debug_abbrev` / `__debug_info` / `__debug_line` / `__debug_str`，
  flags `0x02000000`；`__debug_info`/`__debug_line` 头 version=**2**；
  第 4 节是字符串表（无 `.debug_aranges`）。
- Tatum 现有 `src/dwarf.c` 产 DWARF **3** + `.debug_aranges`，
  `lang_run.c:226-228` 只在 ELF 开 `want_debug`，`cli.c:1264` 拒非 ELF。
- `macho_section_names()` 会把 `.debug_*` 自动落 `__DATA`，需特判 `__DWARF`。

## 设计方案（五要素）

1. **改动点与文件**
   - `src/dwarf.{c,h}`：加 `dwarf_emit_macho()`（或给 `dwarf_emit_elf()`
     加 flavor 参数），把 version、节名、`DW_FORM_strp`、是否产 aranges
     参数化；复用 ULEB/SLEB/DIE/行表编码原语。
   - `src/lang_obj.c`：`macho_section_names()` 对 `__debug_*` 特判段名
     `__DWARF` 与 flags `0x02000000`。
   - `src/lang_run.c`：`want_debug` 纳入 macho32/macho64；emit 按格式分派。
   - `src/cli.c`：格式白名单放开到「非 bin 六种」，改 `CL006` 文案。
   - `tests/unit_tests.py`、golden、`docs/syntax-v0.1.md`、
     `docs/comparison/nasm-gap-analysis-2026-11.md`、状态/编年、ADR 索引。

2. **数据语义**
   - Mach-O DWARF 2：CU 字符串属性用 `DW_FORM_strp` 指向 `__debug_str`；
     `low_pc`/`high_pc` 与行表地址**不挂重定位**，直接写 `.text` 节内偏移
     （NASM 实测 4 个 `__debug_*` 节 `nreloc` 全为 0，见 ADR-0101 D2 取证修正）。
   - 行表仍只记产生字节的 span（`sp->len>0`），坐标经 `lang_srcmap_find()`
     换源行，不新立位置判据。
   - 不产 `__debug_aranges`；32/64 位地址宽度 4/8 字节。

3. **错误与边界**
   - `-f bin -g` 仍报 `CL006`（文案更新）；非装配前端组合不变。
   - `--show-config` 输出不变；无 `-g` 时 macho 对象字节逐字节不变。

4. **测试策略（红→绿）**
   - 新增 `TestMachoDebugInfo`（约 6 例）：macho64 有 4 个 `__debug_*` 节、
     段名 `__DWARF` + flags、DWARF 2 头、`__debug_str` 存在且无 aranges、
     行表 `(地址→源行)` 语义对拍、macho32 同样结构。
   - 保留 `test_g_with_bin_rejected`（更新文案断言）。
   - 绿后跑 Debug/Release CTest、`unit_tests.py`、三判据、七道门禁。

5. **文档同步**
   - `syntax-v0.1.md` §9 `-g` 段扩展到 macho；`nasm-gap-analysis` T8 的
     Mach-O 行改「已落地」；ADR-0101 转 Accepted；状态/编年/会话交接。

## 白名单（允许改动）

`src/dwarf.{c,h}`、`src/lang_obj.c`、`src/lang_run.c`、`src/cli.c`、
`tests/`、`tests/golden/expected/`、`docs/adr/README.md`、
`docs/adr/0101-debug-info-other-formats.md`、`docs/syntax-v0.1.md`、
`docs/comparison/nasm-gap-analysis-2026-11.md`、
`docs/development-status.md`、`docs/development-log.md`、
`.ai/sessions/`、`.workbuddy/memory/`。不改 `include/tatum/tatum.h`
（字段已在 ADR-0099 就位），不改 `src/config.{c,h}`、
不改 CodeView 相关（TC-139）、不改既有诊断码。

## 验收

- [x] ADR-0101 转 Accepted、本卡转 Confirmed（人工批准范围）
- [ ] 红阶段：新用例在改动前二进制上全红
- [ ] 绿阶段：全通过，`__debug_*` 段/头/行表语义对拍一致
- [ ] 无 `-g` 的 golden、三判据、七道门禁逐字节零变化
- [ ] Debug/Release CTest 各 280（或新增后计数）、`unit_tests.py` 全绿
- [ ] 受控文档、ADR 索引、状态与编年同步
- [ ] 提交信息含 type 前缀与 TC-138/ADR-0101 锚点（待用户授权）

## 实际改动 / 偏离项

- 已按方案落地：`src/dwarf.{c,h}` 加 `DwarfFlavor` 与 `dwarf_emit_macho()`，
  ELF 字节零变化；`src/lang_obj.c` 给 `.debug_*` 特判 `__DWARF` 段 +
  `MACHO_S_ATTR_DEBUG`；`src/cli.c` 放开格式白名单、`src/lang_run.c` 按
  格式分派。
- **取证修正**：初稿写「low_pc/high_pc 仍走重定位」，实测 NASM 4 节
  nreloc 全 0、地址写节内偏移，改为不挂重定位（已记回 ADR-0101 D2）。
- **集成坑**：`macho_section_names()` 的 `.debug_` 分支最初提前 `return`
  跳过公共 `memcpy(sect, …)`，节名写成栈垃圾（源文件 UTF-16 片段）；
  改为设 `is_debug` 标志走公共拷贝路径后修复。
- **验证**：红阶段 5 例全红，绿阶段 14 例（含继承 ELF）全绿；同源码
  ELF 行表 `pyelftools` 与 NASM 逐项一致；`unit_tests.py` 356→384
  （与 TC-139 合计）；Debug/Release CTest 各 280/280；三判据与七道
  门禁全绿。
