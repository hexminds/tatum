---
title: "在 tatum 与 masm 方言中支持含内部点号的节名"
adr_id: ADR-0274
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-27
category: decision
source_of_truth: false
---

# ADR-0274 在 `tatum` 与 `masm` 方言中支持含内部点号的节名

## 背景

Matum 的 `#[section("NAME")]`（ADR-0053 S1 / TC-0177）以 `section NAME(...)` 发射操作系统内核与链接脚本常用的分层节名，如 `.text.boot`、`.data.ro_after_init`、`.bss.stack`。Tatum 的 `asm_section()` 原先只接受单个 `LANG_TOK_IDENT` 或引导点号 `.` 加一个 `LANG_TOK_IDENT`，因此：

- `--syntax=tatum` 把 `.text.boot` 切成 `.` / `text` / `.` / `boot`，报 `AS153: unexpected token after section name`；
- `--syntax=masm` 把它切成 `.text` / `.` / `boot`，报同样的 `AS153`；
- `--syntax=nasm` 因词法器把 `.` 纳入标识符续字符，已经接受 `.text.boot`。

Matum 因此不得不在语义阶段禁止节名含内部点号。COFF 长名表（写出器发 `<Zeros=0><Offset>`，共用解码器 `objfmt_coff_name()` 亦兼容 `/<offset>`）与 ELF（`shstrtab`）目标文件写出器已支持任意节名，缺口只在 `asm_section()` 的节名解析。

交接单还提到 `--syntax=masm` 搭配 `-f elf64`，这与既有 `CL006` CLI 契约（`--syntax=masm requires -f bin, omf, win32, or win64`）冲突。所有者裁定：保持 `CL006` 不变。

## 决策

1. 扩展 `src/lang_asm_directive.c` 中的 `asm_section()`，从记号流拼出属性列表之前的节名，且只接受：

   ```
   ^\.?[A-Za-z_][A-Za-z0-9_]*(\.[A-Za-z0-9_]+)*$
   ```

   总长上限 255 字节。具体地：以可选引导点号或标识符起头（MASM 方言的标识符本身可能带前导点、NASM 方言的标识符本身可能含点），随后消费零个或多个「`.` + 标识符或纯十进制数字记号」段（使 `.rodata.str1.1` 可用）；首段不得以数字起头，后续段可以。
2. 非法节名统一报新错误码 `AS295`（`invalid section name`），覆盖连续点号（`..`）、尾随点号（`.text.`）、非法字符与超长名称；真正缺名（没有名字记号，或只有孤立的 `.`）仍报 `AS149`；合法节名之后的额外记号仍报 `AS153`。
3. 不修改词法 DFA、`merge_local_refs` 或 NASM 的字面带引号节名（NASM 3.02 对 `section ".text.boot"` 会把引号原样保留在 ELF 节名中，去引号反而与 NASM 不兼容）。不修改 `CL006`：`--syntax=masm` 仍仅限 `-f bin`、`-f omf`、`-f win32`、`-f win64`。
4. 目标文件写出器与 `tatum-link` 无需改动：ELF64 `shstrtab` 与 COFF `/<offset>` 长名已可往返，`link_coff.c` 按标志/前缀规范化链接后 PE 节名（后果见下）。

## 备选方案

- **让词法器把 `.` 纳入 tatum/masm 标识符字符集**：会破坏局部标号引用（`.loop`）、MASM 成员访问（`base.field`）及 `syntax-v0.1.md` §2.5 的形式化 DFA 与差分测试；否决。
- **接受并去掉带引号节名（`section ".text.boot"`）**：NASM 3.02 把引号原样写进 ELF 节名，去引号会静默偏离 NASM；否决。
- **放开 `--syntax=masm` + `-f elf64`**：改动 `CL006` CLI 契约，而 Matum 并不使用这一组合（Linux 用 `tatum` + `elf64`，Windows 用 `masm` + `win64`）；按所有者裁定否决。

## 兼容性与影响

- 既有单点前缀与无点节名的标志、对齐与目标文件字节完全不变。
- `--syntax=nasm` 行为不变（其含点标识符已满足新语法）。
- 新接受的节名按既有 `sec_default_attrs()` 取默认属性（`alloc`/progbits/align=1，除非显式声明）；不按 `.text` 等前缀推断属性，避免 `.text.boot` 在调用方另有声明时被静默标成可执行。
- `AS295` 加入 `src/diag_codes.def` 及重新生成的表与文档；诊断码总数变为 607，调用点 1707（两处新调用点：`AS295` 用于非法名，`AS149` 用于孤立 `.`）。
- 链接后的 PE 映象按 `link_coff.c` 的 `coff_canon()` 依标志/前缀规范化自定义 COFF 节名（`.text.boot` → `.text`）；输入 COFF 目标文件仍在字符串表中保留完整长名。ELF 链接输出保留完整节名。

## 验证

- `tests/unit/test_lang_obj.c` 红/绿测试：`tatum` + `elf64`/`win64`、`masm` + `win64` 下的 `.text.boot(exec, alloc, align=16)`、`.data.init(write, alloc)`、`.bss.boot(nobits, write, alloc)`；节表名称/标志/对齐断言；`.text.boot_entry` 的 COFF `/<offset>` 长名；非法 `.text..boot` / `.text.` → `AS295`；`CL006` 不变。
- `tatum-link` + `tatum-nm` 对 >8 字节 COFF 节名的端到端检查；完整 Debug/Release CTest、`python tools/verify.py --docs-only`、`python tools/format.py --check`。

## 复审触发条件

当下游需要本语法之外的节名（如含 `-`、`$` 或带引号名称）、`--syntax=masm` 需要支持 `-f elf64`，或 `tatum-link` 需要在 PE 输出中保留不同的自定义 COFF 节名时复审。
