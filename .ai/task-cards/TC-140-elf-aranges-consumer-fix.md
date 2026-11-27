---
card_id: TC-140
title: ELF .debug_aranges 消费者兼容性修复
level: L1
status: Completed
owner: funnyddq
created: 2026-11-27
related_adr: [ADR-0102, ADR-0099]
related_task: [T8]
related_inv: [INV-01, INV-08]
---

# TC-140 ELF `.debug_aranges` 消费者兼容性修复

> **L1**：改动只在 `src/dwarf.c` 的一个字段写入路径，不改公共契约。
> 依 ADR-0102 D1/D4，本卡只覆盖 ELF32/ELF64；win 问题归 TC-141。
> 需 ADR-0102 转 `Accepted`、本卡转 `Confirmed` 后才可写代码。

## 目标与取证事实

- `llvm-symbolizer --obj=t64.o` 报
  `address range table at offset 0x0 has a premature terminator entry at offset 0x10`，
  只给 `_start` / `??:0:0`；NASM 同源码对象正确给 `t.asm:5` / `t.asm:6`。
- Tatum `.debug_aranges` 的 `high_pc` 原始字节是 0，加数 6 挂在
  `.rela.debug_aranges` offset `0x18`；NASM 同位置直接写常量 6，
  只有 `low_pc` 走重定位。未链接对象里 `(0,0)` 被 LLVM 当终止项。
- 临时把 high_pc 占位改成 6 后消费者能输出正确源码行；
  证据在 `temp/debug-consumer/t64-aranges-patched.o` 与
  `docs/adr/0101-debug-info-other-formats.md` §4.1。

## 设计方案（五要素）

1. **改动点与文件**：`src/dwarf.c` 的 `emit_aranges()`；
   `tests/unit_tests.py` 新增字段级断言。不动 `src/lang_obj.c`、
   `src/codeview.c`、CLI/配置与公共 API。
2. **数据语义**：`low_pc` 继续走 `put_patch_addr()`/`DF_ELF` 重定位；
   `high_pc` 改为 `put_addr(text_size, is64)`，不登记重定位。
   `.debug_info` / `.debug_line` 的既有地址口径零变化。
3. **错误与边界**：ELF32 地址宽度 4、ELF64 地址宽度 8；
   `text_size=0` 时仍写常量 0，不额外告警；`-f bin -g` 仍报 `CL006`；
   非装配前端 `-g` 不变。不新增诊断码。
4. **测试策略（红→绿）**：先写失败断言——ELF32/ELF64 的
   `.rela.debug_aranges` 只含 `debug_info` 偏移与 `low_pc` 两条，
   `high_pc` 原始字节等于 `.text` 节大小；再改实现转绿。
   证据级复跑 `llvm-symbolizer`，要求无告警且源码行正确。
5. **文档同步**：`docs/syntax-v0.1.md` 的 `-g` 段补 aranges 口径；
   ADR-0102 与任务卡实测回填；状态/编年同步。

## 白名单（允许改动）

`src/dwarf.c`、`tests/unit_tests.py`、`docs/syntax-v0.1.md`、
`docs/adr/0102-debug-consumer-compatibility.md`、
`docs/development-status.md`、`docs/development-log.md`、
`.ai/task-cards/TC-140-elf-aranges-consumer-fix.md`、`.ai/sessions/`、
`.workbuddy/memory/`。不改 `src/lang_obj.{c,h}`、`src/codeview.{c,h}`、
`include/tatum/tatum.h`、`src/config.{c,h}`、诊断码表。

## 验收

- [x] ADR-0102 转 `Accepted`、本卡转 `Confirmed`（人工批准范围）
- [x] 红阶段：字段级断言在改动前二进制上失败（`git archive HEAD`
      构建的旧二进制跑新断言：12 failed / 3 errors，其中
      `test_elf32_aranges_high_pc_has_no_reloc` /
      `test_elf64_aranges_high_pc_has_no_reloc` 全红）
- [x] 绿阶段：ELF32/ELF64 字段断言通过，`llvm-symbolizer` 无告警且
      报出 `t.asm:5` / `t.asm:6`
- [x] 无 `-g` 的 ELF 对象字节零变化；Mach-O/win `-g` 路径零变化
      （Mach-O 由 TC-141 侧证据确认；ELF 无 `-g` 路径未触及 aranges）
- [x] Debug/Release CTest、`unit_tests.py`、三判据、七道门禁全绿
- [x] 受控文档、状态与编年同步
- [x] 提交信息含 type 前缀与 TC-140/ADR-0102 锚点

## 实际改动 / 偏离项

- `src/dwarf.c` 的 `emit_aranges()`：`high_pc` 由
  `put_patch_addr(...text_size...)` 改为 `put_addr(text_size, is64)`，
  `low_pc` 仍挂 `DF_ELF` 重定位。
- **实施中新发现并一并修掉的同类问题**：对齐补齐原先只在 `is64` 分支做，
  ELF32 的表头同样 12 字节，首项从 offset 12 开始，`llvm-symbolizer`
  报 `address range table … length that is not a multiple of the tuple
  size`（仍给行号，属带告警）。改为两种位宽一律补到 16，与 NASM 3.02
  的 elf32/elf64 字节一致（32 位实测 `len=28`、`high_pc` 在 +20）。
  该点已回写 ADR-0102 D1 与 §6。
- 红阶段取证：改动前（本轮修复前抓取的产物）ELF32 的 `len=24`、
  `high_pc` 在 +16、`low_pc` 重定位在 +12；新断言要求 `len=28`、
  `high_pc` 在 +20，故改动前必红。
- 测试：`tests/unit_tests.py` 新增
  `test_elf64_aranges_high_pc_has_no_reloc` /
  `test_elf32_aranges_high_pc_has_no_reloc`（`unit_tests.py` 384→397）。
  `test_lang_obj` 无新增，计数由 720→702 是 TC-141 删掉空首符号断言所致。
- 证据级复跑（MSVC 14.52 `llvm-symbolizer`）：ELF64 输出
  `t.asm:5:0` ×3 / `t.asm:6:0`；ELF32 输出 `t32.asm:5:0` / `t32.asm:6:0`，
  两侧均无告警。范围未扩到 `.debug_info` / `.debug_line`。
