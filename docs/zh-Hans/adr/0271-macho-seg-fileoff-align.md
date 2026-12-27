---
title: "将 Mach-O LC_SEGMENT[_64].fileoff 对齐到最大节对齐"
adr_id: ADR-0271
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-27
category: decision
source_of_truth: false
---

# ADR-0271 将 Mach-O `LC_SEGMENT[_64].fileoff` 对齐到最大节对齐

## 背景

`macho_write()`（`src/lang_obj_macho.c`）为整个 `MH_OBJECT` 文件写一个未命名的 `LC_SEGMENT[_64]`（ADR-0047 D3、ADR-0048 D7）。目前：

- `fileoff = hdr_len + sizeofcmds`（32 + 加载命令，或 32 位下的 28 + 加载命令）；
- `filesize = foff - (hdr_len + sizeofcmds)`，其中 `foff` 从 `hdr_len + sizeofcmds` 起步，各节按自身 `align` 上对齐；
- `vmsize = addr`，其中 `addr` 从 0 起步，各节按同样的 `align` 上对齐。

当 `hdr_len + sizeofcmds` 不是最大节 `align` 的倍数时，前导对齐空隙被计入 `filesize` 却没有计入 `vmsize`，得到 `filesize > vmsize`。在 macOS 11.7.11 / AppleClang 11.0.3 上会被 `otool`（`filesize field in LC_SEGMENT_64 greater than vmsize field`）与 `ld -r` 拒绝。即使最小的 `nop` 源在 `-f macho64` 下也产生 `vmsize = 1`、`filesize = 9`；`-f macho32` 有同样缺陷（此前在变基前的工作线上记为 BUG-027）。它也破坏了预期的段映射不变量 `sec_addr[i] == sec_off[i] - segment.fileoff`。

## 决策

1. 在布局文件之前计算 `max_align = max(1, 所有输出节的 align)`。
2. 计算 `seg_fileoff = align_up(hdr_len + sizeofcmds, max_align)`。
3. 把 `seg_fileoff` 同时用作段命令的 `fileoff` 和节偏移的起点 `foff`；写 `filesize = foff - seg_fileoff`。
4. 保持 `vmsize = addr` 以及所有节 `addr` 不变。
5. `macho_write()` 中的同一份实现同时覆盖 `macho64` 与 `macho32`。

这样对任意输入都有 `filesize <= vmsize`，并恢复 `sec_addr[i] == sec_off[i] - fileoff`（对没有前置 ZEROFILL 节的源）。

本决策修订 ADR-0047 D3（`fileoff` 与 `filesize` 的表述），并细化 ADR-0048 D7。

## 备选方案

- **`vmsize = max(addr, filesize)`，保持 `fileoff` 不变**：改动最小且能消除 `otool`/`ld64` 报错，但 `sec_addr[i]` 仍与 `sec_off[i] - fileoff` 相差前导填充，段的虚拟地址到文件映射仍自相矛盾。否决。
- **取消节对齐（NASM 的 `align = 0` 策略）**：会让四个字段都变小，但改变了已文档化的「真实对齐 + 零填充」策略（ADR-0047 D3），也更不利于链接器。否决。

## 兼容性与影响

- 节内容、符号表、重定位项与 CLI 行为不变。仅当 `hdr_len + sizeofcmds` 未按 `max_align` 对齐时，`LC_SEGMENT[_64].fileoff`、`filesize` 与各节 `offset` 变化。
- 受影响的测试：`tests/unit/test_lang_obj.c` 的段字段断言（`test_macho64_writer_*`、`test_macho32_writer_*`）、`macho64_struct`、`macho32_struct` 以及任何比较 Mach-O 原始对象偏移的 Golden。测试更新断言的是不变量，而非掩盖问题。
- 跨平台字节一致（INV-08）保持不变：公式只依赖头/命令大小与节对齐，在 Windows/Linux/macOS 上相同。

## 验证

- TDD：新增 `macho_segment_invariants()`，对最小与全链路 `macho64`/`macho32` 对象断言 `filesize <= vmsize` 与 `sec_off[i] - fileoff == sec_addr[i]`；红阶段必须在当前写入器上失败，绿阶段必须通过。
- macOS 真机：`otool -tv`、`otool -l` 与 `ld -arch x86_64 -r` / `ld -arch i386 -r` 接受最小对象与全对象；`clang` 链接并运行一个 `macho64` hello 对象。
- Debug 与 Release Ninja 全量构建零告警、完整 `ctest`、`python tools/verify.py --docs-only` 全绿。
