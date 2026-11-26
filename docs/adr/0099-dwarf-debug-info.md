---
title: 汇编前端 -g DWARF 调试信息（第一阶段：ELF32/ELF64）
adr_id: ADR-0099
version: 1.0
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-26
source_of_truth: false
---

# ADR-0099 汇编前端 -g DWARF 调试信息（第一阶段：ELF32/ELF64）

- **状态**：Accepted（TC-136 已批准按 ELF32/ELF64 最小子集实现）
- **日期**：2026-11-26
- **影响范围**：`include/tatum/tatum.h`、`src/cli.{c,h}`、`src/config.{c,h}`、
  `src/lang_run.{c,h}`、`src/lang_obj.{c,h}`、新模块 `src/dwarf.{c,h}`、
  `tests/`、`syntax-v0.1.md` 与受控文档。
- **相关**：T8（`docs/comparison/nasm-gap-analysis-2026-11.md` §1/§4）、
  ADR-0052 D5（`LangAsmSpans`）、ADR-0063/0095（`LangSrcMap` 源坐标）、
  NASM 3.02 实测、`pyelftools 0.33`（只用于验证，非运行时依赖）。

## 1. 背景与证据

NASM 3.02 `-h -F` 实测：ELF32/ELF64 默认 DWARF，Mach-O 默认 DWARF，
win32/win64 默认 CodeView 8，`-f bin` 无调试格式。对同一份含
`section .data` / `section .text` / `global _start` 的源文件，`-g`
新增的节（`probe_dwarf.py` 用 Python 直接解析 ELF/COFF/Mach-O 节表）：

| 格式 | `-g` 新增节 |
| --- | --- |
| elf32 | `.debug_aranges`、`.rel.debug_aranges`、`.debug_pubnames`(空)、`.debug_info`、`.rel.debug_info`、`.debug_abbrev`、`.debug_line`、`.rel.debug_line`、`.debug_frame`(空)、`.debug_loc`(空) |
| elf64 | 同上，`rel` 换 `rela` |
| win32/win64 | `.debug$S`、`.debug$T`（CodeView，不是 DWARF） |
| macho32/64 | `__debug_abbrev`、`__debug_info`、`__debug_line`、`__debug_str` |
| bin | `-g` 无意义 |

`pyelftools 0.33` 解析 NASM elf64 产物的 DWARF 语义（`probe_dwarf_pyelftools.py`）：

```text
CU version=3
  DW_TAG_compile_unit: low_pc=0, high_pc=11, stmt_list=0,
    name=<源文件>, comp_dir=<源文件目录>, producer='NASM 3.02',
    language=32769 (DW_LANG_Mips_Assembler)
  DW_TAG_subprogram: low_pc=0, frame_base=[]
line program:
  addr=0x0 line=7 file=1;  addr=0x5 line=8;
  addr=0xa line=9;         addr=0xb end_sequence
```

即三条例外规则：① DWARF **版本 3**；② CU 与函数 DIE 都带 `low_pc`，
`high_pc` 是 CU 独占常量；③ 行表只记录**产生字节的语句**，地址来自
节内偏移，不产生字节的 `bits`/标签不进表。

Tatum 现状：完全没有调试信息输出。但两份必要数据已经在手：

- `LangAsmSpan`（ADR-0052 D5）逐语句记录 `line`（源行）、`sec`、`addr`、
  `len`、`bytes`，与 `-l` 清单同源；`collect_spans()` 已按 `ir->v[i].line`
  与节布局填好。
- `LangSrcMap`（ADR-0063/0095）把中间流 `%line` 映射到源文件与源行；
  `lang_srcmap_find()` 是唯一判据，ADR-0097 已确认不能再立第二份。

因此本卡不需要重新发明位置判据，只缺「把 span 编码成 DWARF 节」这一步。

## 2. 决策

### D1 第一阶段只覆盖 ELF32/ELF64 的 DWARF 3

`-g` 对 `-f elf32`/`-f elf64` 生效；`-f bin`/win32/win64/macho32/macho64
组合报用法错误（复用 `CL006`，不新增诊断码）。理由：

- ELF 是 NASM `-g` 的默认路径，也是 DWARF 语义最完整的路径；
- win 走 CodeView 8、Mach-O 走另一套节布局，是独立子系统，不应塞进一张卡；
- 一次覆盖全格式会让验证矩阵与回归风险失控。

后续格式另开卡，不在本卡范围内。

### D2 最小可用 DIE 与行表，不追空节

生成 4 个节：`.debug_info`、`.debug_abbrev`、`.debug_line`、
`.debug_aranges`。每个节内地址字段走 `LangObjReloc`，让 writer 现有
的 `.rela.*` 机制自动产出重定位节。

DIE 集合只取：一个 `DW_TAG_compile_unit`（属性
`producer`/`name`/`comp_dir`/`language`/`low_pc`/`high_pc`/`stmt_list`）
与每个全局 `function` 符号一个 `DW_TAG_subprogram`（`low_pc`/`high_pc`/
`external`）。不生成 `.debug_frame`、`.debug_loc`、`.debug_pubnames`
（NASM 这三个本来就空）；不生成局部变量与类型 DIE。

行表用 DWARF 3 的 line program：`DW_LNE_set_address` +
`DW_LNS_advance_line` + `DW_LNS_copy`，末尾 `DW_LNE_end_sequence`；
文件表只有源文件一项（0 基）。

### D3 坐标来源是 span + srcmap，不新增位置判据

每个 span 的 `line` 先经 `lang_srcmap_find()` 换成源行与源文件；
找不到标记时用 `-g` 入口的文件名与 `line` 原值。宏体内多条语句
落到同一源行是允许的（NASM 同样如此）。不解析源码文本、不另写
`%line` 识别器——ADR-0097 §3 已否决这条路。

### D4 调试节作为普通 `LangObjSection` 加入

`lang_obj_add_section()` 已支持任意节名、`PROGBITS`、`align` 与重定位；
ELF writer 遍历所有节自动布局数据、生成 `.rela.<name>`、填 shstrtab。
因此不扩展 writer 的节模型，只在汇编成功后追加调试节。要求：
**无 `-g` 时对象字节零变化**（现有全部 golden 与逐字节判据即守卫）。

### D5 CLI/API 与配置

新增 `-g` / `--debug-info`（布尔，默认关）与 `TatumOptions.debug_info`。
配置文件键 `debug-info`，沿用命令行 > 配置 > 默认优先级，`--show-config`
输出该键。与 `-E`/`--dump-tokens`/`--disasm` 互斥（`CL006`）。

### D6 验证判据是语义对拍，不是逐字节

NASM 与本项目的 producer、源文件绝对路径、节顺序都不同，逐字节比较
DWARF 没有意义。判据分三层：

1. **结构合法**：`pyelftools` 能解析 CU 与行表，无异常；
2. **语义一致**：同一份源文件下，Tatum 与 NASM 的行表
   `(地址 → 源行)` 序列相同，`DW_AT_low_pc`/`high_pc` 与节布局一致；
3. **零回归**：无 `-g` 时所有 golden、三判据、七道门禁零变化。

本机没有 gdb/readelf/objdump，端到端调试器验证不在本卡能力内；
`pyelftools` 只装在开发机，不进运行时依赖与构建门禁。

## 3. 拒绝的路径

- **一次覆盖全格式**：win 的 CodeView 与 Mach-O 的节布局是独立子系统，
  合并会污染验证矩阵（ADR-0097 §3 的同型错误）。
- **逐字节对拍 NASM 的 DWARF 节**：producer/路径不同，且 NASM 自身
  在 `.debug_*` 里写绝对路径——对拍只会逼本项目抄无意义细节。
- **引入运行时 DWARF 库**：项目无第三方运行时依赖；自行编码 ULEB128
  与固定 DIE 布局即可覆盖本卡范围。
- **从源码文本重新识别 `%line`**：位置判据必须只有 `lang_srcmark_parse()`
  一份（ADR-0097 §3）。

## 4. 风险与复审触发

- DWARF 3 的消费者兼容性无法在本机 gdb 上验证；若后续拿到 Linux
  /macOS 环境，须补一次 gdb `info line` / `list` 实测，结果记回本节。
- 宏展开与 `%include` 的源行映射可能与 NASM 有细节差异；第一版测试
  只覆盖单文件与 `%line` 手工标记，`%include` 场景列为已知边界。
- 若第一版产物被 `pyelftools` 判为损坏，或行表语义对拍超过 1 处
  差异，暂停并回到本节复审，不靠放宽判据放行。

## 5. 后续（不在本卡）

- `-f win32/win64` 的 CodeView 8（`.debug$S`/`.debug$T`）；
- `-f macho32/macho64` 的 `__debug_*`；
- 局部变量/类型 DIE、`.debug_frame`、压缩行表；
- `-w`/`-Werror` 警告分级（T8 的另一半，另卡）。
