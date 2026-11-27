---
title: 汇编前端 -g 调试信息的其它目标格式（Mach-O DWARF / win CodeView 8）
adr_id: ADR-0101
version: 1.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-27
source_of_truth: false
---

# ADR-0101 汇编前端 -g 调试信息的其它目标格式（Mach-O DWARF / win CodeView 8）

- **状态**：Accepted（2026-11-27，用户卡片批准 TC-138 / TC-139 按分卡方案开工）
- **日期**：2026-11-27
- **影响范围**：`src/dwarf.{c,h}`、新模块 `src/codeview.{c,h}`、
  `src/lang_obj.{c,h}`、`src/lang_run.{c,h}`、`src/cli.c`、`tests/`、
  `syntax-v0.1.md` 与受控文档。
- **相关**：ADR-0099（ELF DWARF 第一阶段，本 ADR 是其 §5「后续」的展开）、
  ADR-0052 D5（`LangAsmSpans`）、ADR-0095/0097（`LangSrcMap` 源坐标）、
  NASM 3.02 实测、LLVM PDB 文档（CodeView 符号/类型记录规格）。

## 1. 背景与取证（2026-11-27）

### 1.1 NASM 3.02 `-g` 的非 ELF 路径实测

源 `a64.asm` = `bits 64 / section .text / global _start / _start: mov eax,1; ret /
section .data / dq 0x1234`，32 位版对应 `bits 32` + `dd`。
`nasm -f <fmt> -g` 与无 `-g` 对比（Python 直读 COFF/Mach-O 节表）：

| 格式 | 无 `-g` | `-g` 新增 | 备注 |
| --- | --- | --- | --- |
| win32 | 276 B | `.debug$S`(292 B, 4 reloc)、`.debug$T`(28 B) | section flags `0x42100040` = DISCARDABLE\|ALIGN_1\|INIT\|R，Machine=0x014c |
| win64 | 262 B | `.debug$S`(292 B, 4 reloc)、`.debug$T`(28 B) | 同上，Machine=0x8664 |
| macho32 | 276 B | `__DWARF,__debug_abbrev/info/line/str` | 段名 `__DWARF`，flags `0x02000000` |
| macho64 | 328 B | `__DWARF,__debug_abbrev/info/line/str` | 同上 |
| elf64 | 688 B | 2032 B | 已由 TC-136 覆盖 |

**关键事实**：

1. **Mach-O 也是 DWARF**，但 flavor 与 ELF 版不同：`__debug_info` / `__debug_line`
   头的 version 字段是 **2**（ELF 版是 3）；第 4 个节是 `__debug_str`
   （字符串表，`DW_FORM_strp` 引用），**没有** `.debug_aranges`；地址宽度
   随 32/64 位为 4/8 字节。NASM 把 4 个节放进独立段 `__DWARF`，section
   flags 为 `S_ATTR_DEBUG`-等价的 `0x02000000`。
2. **win 是 CodeView 8**，不是 DWARF：`.debug$S`（signature=4 =
   `CV_SIGNATURE_C13`）与 `.debug$T`（类型记录，sig=4）。**2026-11-27 二次
   逐字节解析修正**：`.debug$S` 是**子节序列**，每个子节 = 4 字节
   subsec_kind + 4 字节 size + payload；NASM 发 4 个子节 `f3`(STRTAB)、
   `f4`(FILECHKSMS)、`f2`(LINES)、`f1`(SYMBOLS)。SYMBOLS 内才是 2 字节
   len + 2 字节 kind 的符号记录，实测只发 `S_OBJNAME`(0x1101)、
   `S_COMPILE2`(0x1116)、`S_LABEL32`(0x1105)——**没有 S_GPROC32/S_END**
   （NASM 把标签登记为 label 而非 procedure）。`.debug$T` 为
   `LF_ARGLIST`(0x1201) + `LF_PROCEDURE`(0x1008)。`.debug$S` 的 4 个重定位
   指向 `.text`（label 与 LINES 的地址字段）。规格见 LLVM
   `CodeViewSymbols.html` / `CodeViewTypes.html`。初稿写的
   「S_GPROC32/S_COMPILE3」是按通用 C++ 工具链推测，被实测推翻。
3. 两者都**只在 `-g` 时**新增节；无 `-g` 的既有字节必须逐字节不变
   （ADR-0099 D4 的零回归守卫继续有效）。

### 1.2 Tatum 现状

- ELF 路径：`src/dwarf.c` 的 `dwarf_emit_elf()` 生成 DWARF 3 的 4 节
  （`.debug_abbrev/info/line/aranges`），坐标来自 `LangAsmSpans` +
  `LangSrcMap`；`lang_run.c:226-228` 只在 ELF32/ELF64 时把 `want_debug`
  置真，`lang_run.c:279-282` 调 emit。
- `src/cli.c:1264-1268` 对非 ELF 格式报 `CL006`：
  `--debug-info requires -f elf32 or -f elf64`。
- Mach-O writer 的 `macho_section_names()`（`src/lang_obj.c:1191-1249`）
  把未知节 `.debug_*` 自动映射到 `__DATA,__debug_*`，与 NASM 的
  `__DWARF` 段不符；`COFF` writer 的 `coff_section_flags()`
  （`src/lang_obj.c:868-883`）对调试节给出普通 `INIT|R` 属性，未带
  `LNK_INFO|LNK_REMOVE` 一类调试语义位。
- 全仓无 `CodeView`/`__DWARF`/`S_COMPILE`/`__debug` 等预留。

## 2. 决策

### D1 分两张卡，Mach-O 与 win 不合并

- **TC-138**：`-f macho32/macho64` 的 `__debug_*`（DWARF 2，复用并参数化
  `dwarf.c` 编码器）。
- **TC-139**：`-f win32/win64` 的 CodeView 8（新模块 `src/codeview.{c,h}`）。

理由沿用 ADR-0099 D1/D3：两种格式是**独立子系统**，一个改编码器参数与
段映射、一个写全新的记录流；合并会让验证矩阵与回归风险失控（ADR-0097 §3
的同型错误）。本 ADR 统筹两卡的共同决策，卡可分别批准、分别提交。

### D2 Mach-O：DWARF 2 + `__DWARF` 段，复用现有编码原语

`dwarf.c` 的 ULEB/SLEB/DIE/行表编码原语是格式无关的，给 `dwarf_emit()`
加一组参数（或新增 `dwarf_emit_macho()` 薄封装）控制：

- version 字段 2、节名 `__debug_abbrev` / `__debug_info` / `__debug_line` /
  `__debug_str`、地址宽度按 is64；
- CU DIE 的字符串属性用 `DW_FORM_strp`（指向 `__debug_str`）而不是
  ELF 版的 `DW_FORM_STRING`；`__debug_str` 节写 producer/name/comp_dir；
- 不生成 `__debug_aranges`（NASM 没有）；CU 的低/高_pc 与行表地址
  **不挂重定位**（2026-11-27 二次实测：NASM 的 4 个 `__debug_*` 节
  `nreloc` 全为 0，地址字段直接写 `.text` 节内偏移），由 Mach-O writer
  的段基址承载。这是与初稿「仍走重定位」的取证修正；若挂重定位会与
  NASM 的节 flags `0x02000000`（无 `LOC_RELOC`/`EXT_RELOC` 位）冲突。
- `macho_section_names()` 对 `__debug_*` 特判：段 `__DWARF`、flags
  `0x02000000`，不按「去点加 `__` → `__DATA`」的通用规则。

坐标仍来自 `LangAsmSpans` + `lang_srcmap_find()`，**不新立位置判据**
（ADR-0097 §3）。行表只记产生字节的语句（`sp->len > 0`），与 ELF 版同口径。

### D3 win：CodeView 8 最小子集，新模块独立实现

新增 `src/codeview.{c,h}`，入口 `codeview_emit_win(obj, spans, srcmap, name, is64)`，
生成两个节：

- `.debug$S`：`CV_SIGNATURE_C13` + 4 个子节，照 NASM 实测：
  `f3` STRTAB（空串表）、`f4` FILECHKSMS（源文件校验和）、
  `f2` LINES（span 的 `(节内偏移, 源行)`）、`f1` SYMBOLS
  （`S_OBJNAME`、`S_COMPILE2`、每个 `.text` 标签一个 `S_LABEL32`）。
  地址字段走 4 个重定位（实测 NASM `.debug$S` nreloc=4）。
- `.debug$T`：`LF_ARGLIST`(0) + `LF_PROCEDURE`（无参数 `void()`）。

节名/flags 按 NASM 实测（`.debug$S`/`.debug$T`，`char=0x42100040`：
`ALIGN_16BYTES|LNK_INFO|INIT|R`）；重定位类型由 COFF writer 现有映射承接。
不生成 `.debug$F`、全局哈希、局部类型等。规格以 LLVM 文档为准，字节以
NASM 3.02 实测对拍。

### D4 CLI/配置/API：`-g` 放开格式，bin 仍拒；组合错误复用 `CL006`

不改选项名、配置键 `debug-info`、公共 `TatumOptions.debug_info`。
只把 `src/cli.c:1264-1268` 的格式检查改成「非 bin 的六种对象格式允许」，
文案改为 `--debug-info requires an object format (not bin)`；
非装配前端仍报原 `CL006`。`lang_run.c` 的 `want_debug` 扩到六种对象格式，
emit 按 `aopt.format` 分派（ELF → `dwarf_emit_elf`、Mach-O → D2、
win → D3）。**不新增诊断码**。

### D5 验证判据是语义对拍 + 结构合法，不是逐字节

与 ADR-0099 D6 同口径：producer、绝对路径与节顺序必然不同；判据为
① 结构合法（自写解析器读节表与记录）、② 语义一致（同一源的下
`(地址→源行)` 序列与 NASM 相同；CodeView 的过程地址/行号记录与节布局一致）、
③ 零回归（无 `-g` 的 golden、三判据、七道门禁逐字节不变）。
本机无 macOS 调试器、MSVC 的 PDB 消费者端到端验证；结构体合法以
LLVM 文档与 NASM 实测双重取证代替。

## 3. 否决的路径

- **一次覆盖 win + Mach-O 为一张卡**：ADR-0099 §3/ADR-0097 §3 已否决同型
  合并；两套记录格式、两套 writer 映射、两套消费者，验证矩阵不同。
- **逐字节对拍 NASM 的调试节**：NASM 写绝对路径与固定 producer，逐字节
  只会逼本项目抄无意义细节（ADR-0099 D6）。
- **为 CodeView 引入第三方库**：项目无第三方运行时依赖；最小记录集自行
  编码即可（ADR-0099 §3 同型）。
- **从源码文本重新识别 `%line`**：位置判据必须只有
  `lang_srcmark_parse()` 一份（ADR-0097 §3）。
- **让 `-g` 对 bin 静默生效**：bin 无对象格式承载调试节，静默是欺骗；
  明确报 `CL006`。

## 4. 风险与复审触发

- CodeView 8 的 `S_COMPILE3`/行号子节在链接为 PDB 后才被消费者读取；
  本机无 `llvm-pdbutil` / `link` 端到端验证时，判据降级为「结构合法 +
  与 NASM 记录序列语义一致」，若后续拿到 Windows 调试环境须补一次实测。
- Mach-O 的 `__DWARF` 段能否被 ld64 正确合并未经本机验证；`__debug_str`
  的 `DW_FORM_strp` 偏移基数须与 DWARF 2 规范一致，验证靠自写解析器 +
  NASM 对拍。
- 若实现中发现 NASM 的 CodeView 行号记录与 `LangAsmSpans` 的粒度无法
  一一对应（宏展开/ `%line` 场景），暂停并按 ADR-0099 §4 的口径复审，
  不靠放宽判据放行。
- NASM 升级（当前基线 3.02）改变任一格式默认调试格式 → 重新取证 §1。

### 4.1 消费者端复审（2026-11-27T08:32:13+08:00）

本机找到 MSVC 14.52 工具链中的 `llvm-symbolizer.exe` / `link.exe` /
`dumpbin.exe` 后，补做真实消费者验证。判据从「自写解析器结构合法」
升级为「消费者能读出源码行 / 能链接」，当前结论是**三类产物不等价**：

- **Mach-O 通过**：`llvm-symbolizer` 对 `-f macho64 -g` 对象输出
  `t.asm:5:0` / `t.asm:6:0`，rc=0。D2 的「不挂重定位、写节内偏移」
  被真实消费者确认。
- **ELF 未通过**：`llvm-symbolizer` 报
  `address range table at offset 0x0 has a premature terminator entry at offset 0x10`，
  只给 `_start` 与 `??:0:0`。逐字节对照 NASM：`.debug_aranges` 中
  Tatum 把 `high_pc` 写成占位 0 + 重定位加数 6（`.rela.debug_aranges`
  offset `0x18`），未重定位的未链接对象里 `(low_pc,high_pc)=(0,0)`
  被 LLVM 当作提前终止项；NASM 的 `high_pc` 直接写常量 6，只有
  `low_pc` 走重定位。`src/dwarf.c` 的 `emit_aranges()` 应对 `high_pc`
  写常量，修复需新卡批准。
- **win 未通过**：MSVC `link.exe /DEBUG` 对 Tatum `win64 -g` 对象报
  `LNK1235` + `LNK4209`，NASM 同源码对象 rc=0；无 `-g` 的 Tatum
  对象也报 `LNK1235`，说明 COFF 符号表有更基础的兼容性缺陷——
  `coff_write()` 写出全零首符号，临时删除后无调试对象可链接。
  `-g` 对象另有 CodeView 结构偏差：f3/f4/f2/f1 子节未做 4 字节对齐
  （Tatum 下一子节从 `0x13` 起，NASM 从 `0x4c` 起）；`.debug$T`
  的 `LF_PROCEDURE` 数据为 8 字节，NASM 为 12 字节。临时修符号表
  与重定位类型后仍 `LNK4209`，`llvm-symbolizer` 无源码行。

本节只登记事实与判据升级；不在此改代码。三类修复应另立 ADR/任务卡，
获批后再实现并重跑消费者验证。

## 5. 验收

1. `-f macho32/macho64 -g` 产物含 `__DWARF` 段 4 节，DWARF 2 头，
   `(地址→源行)` 与 NASM 对拍一致；无 `-g` 字节零变化。
2. `-f win32/win64 -g` 产物含 `.debug$S`/`.debug$T`，记录结构能按
   LLVM 规格解析，过程地址/行号与源码一致；无 `-g` 字节零变化。
3. `-f bin -g` 与非装配前端 `-g` 继续报 `CL006`；`--show-config` 输出不变。
4. Debug/Release CTest、`unit_tests.py`、三判据、七道门禁全绿。
5. `syntax-v0.1.md`、`nasm-gap-analysis-2026-11.md`、
   `development-status.md`、`development-log.md` 与 ADR 索引同步。
