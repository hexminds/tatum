---
title: 对象格式下接受 NASM global sym:function
adr_id: ADR-0089
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: true
---

# ADR-0089 对象格式下接受 NASM `global sym:function`

- **状态**：Accepted（2026-11-24；ADR-0074 §4.2 的 P16 剩余缺口之一）
- **日期**：2026-11-24（TC-125）
- **影响范围**：`src/lang_asm.c`、`src/diag_codes.def`、
  `tests/unit_tests.py`、`tests/compare_nasm/coff_struct.py`、
  `tests/compare_nasm/obj32_struct.py` 与文档。
- **相关**：ADR-0074（NASM 方言与逐字节判据）、ADR-0086（bin 下无类型
  global/extern）、ADR-0046（Tatum 既有 `type` 指令）、ADR-0054（取证层级）

## 1. 背景

ADR-0086 只放宽了 `--syntax=nasm -f bin` 下的**无类型** `global`/`extern`；
对象格式的带类型声明仍是 ADR-0074 §4.2 登记的缺口。当前 Tatum 对
`global foo:function` 报 `AS156`（`global requires a list of symbol names`），
而 NASM 3.02 在 ELF/COFF 下把它当作「声明 + 符号类型」接受，只会改变
符号表里的类型字段，不改变节字节。

这项缺口不能用 `-f bin` 的逐字节矩阵检验：对象文件本身在两种实现里
结构不同（时间戳、`.file` 符号、符号顺序，见 ADR-0045/0047/0048），
判据必须落到**符号表字段与节字节**。

## 2. 实测事实

### 2.1 逐格式接受面（`temp/gsym/alltypes.py`）

| 类型词 | elf64 / elf32 | win64 / win32 | macho64 / macho32 |
| --- | --- | --- | --- |
| `function` | 接受 | 接受 | 拒绝 |
| `data` | 接受 | 拒绝 | 拒绝 |
| `object` | 接受 | 拒绝 | 拒绝 |
| `notype` | 接受 | 拒绝 | 拒绝 |
| `weak` / `hidden` 等 | 接受 | 拒绝 | 拒绝 |
| 未知词 | 拒绝 | 拒绝 | 拒绝 |

Mach-O 后端只认 `private_extern`（`output/outmacho.c` 的
`macho_deflabel()`）；其余 `special` 词报 `unrecognised symbol type`。

### 2.2 符号表落点

- ELF（`temp/gsym/dump_syms.py`）：`function` → `st_info=0x12`
  （`STB_GLOBAL|STT_FUNC`），`data`/`object` → `0x11`（`STT_OBJECT`），
  `notype` → `0x10`（`STT_NOTYPE`）。
- COFF（`temp/gsym/coff_probe.py`）：`function` →
  `Type=0x0020`（`DT_FCN`）、`StorageClass=0x02`（external）；
  `data`/`object` 等被 NASM 拒绝，不能把 Tatum 的「静默写 0」当成兼容。
- 源码依据：`output/outelf.c` 的 `elf_deflabel()` 与 `output/outcoff.c` 的
  `coff_deflabel()`。判据仍是 NASM 3.02 的实测输出，源码只用于解释。

### 2.3 与既有 `type` 指令的关系

Tatum 的 `type NAME function|object`（ADR-0046）已经能把类型写进
`TypeDecl`，最终由符号出现序应用为 `LangObj.syms[].sym_type`。NASM 侧
`global NAME:function` 与 Tatum 侧 `global NAME` + `type NAME function`
在结构对拍脚本里已经等价（`coff_struct.py` / `obj32_struct.py` 的现有用例）。
因此本卡不新增符号字段，只新增一条通向同一 `TypeDecl` 的语法入口。

## 3. 决策

- **D1 作用面**：只在 `--syntax=nasm` **且** `lang_fmt_is_obj(format)` 下
  解析带类型声明。默认 Tatum 方言仍报 `AS156`；`-f bin` 分支仍按 ADR-0086
  报 `AS253`，两处都不动。
- **D2 词表按格式收口**：
  - ELF32/ELF64：`function` → `LANG_SYM_FUNC`；`data`/`object` →
    `LANG_SYM_OBJECT`；`notype` → `LANG_SYM_NOTYPE`。
  - COFF win32/win64：只接受 `function` → `LANG_SYM_FUNC`。
  - Mach-O：所有类型词都拒（与 NASM 一致），不假装落点。
  - `weak`/`hidden`/`protected`/`internal`/`default`/`gnu_ifunc`/`private_extern`
    与未知词一律报新码 `AS255`。ELF/Mach-O 里 NASM 接受其中一部分，但
    Tatum 没有 bind/visibility 模型；静默忽略会改变链接语义，故登记为
    `gap`，不静默通过。
- **D3 语法**：`global`/`extern` 的符号列表允许逗号**或空白**分隔，每项
  是 `name` 或 `name:type`；末尾空冒号（`name:`）按无类型处理（沿用
  ADR-0086 D3 的判据）。带类型项同时登记普通声明与 `TypeDecl`；重复声明
  同类型幂等、异类型沿用 `AS160` 冲突诊断。`extern name:type` 与
  `global name:type` 共用同一套解析。
- **D4 实现复用**：不扩 `LangSymType`、不改 `LangObj`/writer；把带类型
  声明转成既有 `TypeDecl`，由现有第一趟末校验和符号出现序应用逻辑落地。
  这样 ELF 的 `st_info`、COFF 的 `Type` 仍由 ADR-0046 的单一路径产生。
- **D5 诊断**：新增 `AS255`
  （`unsupported special symbol type`），覆盖未知词、格式不支持词与
  bind/visibility 词。`AS156` 仍用于「不是符号名列表」，`AS160` 仍用于类型冲突。
- **D6 不做的项**：不改 `-f bin` 带类型声明；不实现 ELF bind/visibility；
  不实现 Mach-O `private_extern`；不碰 `wrt ..gotpc`、`-O`、`%pragma`；
  不改默认方言。以上均登记为偏离或后续缺口，不静默吞掉。未定义的
  `global foo:function` 仍被 ADR-0046 的既有校验（`AS162` + `AS164`）拒绝，
  与普通 `global foo` 未定义的口径一致；NASM 接受但 Tatum 不产符号，
  作为既有 gap 处理，不在本卡扩面。

## 4. 替代方案

- **A 两种方言都接受**：推翻 ADR-0074 D3 的默认方言边界，否决。
- **B 为 bind/visibility 扩 `LangObjSym`**：一次改动触及三个 writer 与
  诊断/清单口径，收益超出本卡；登记 gap 后另开卡，否决。
- **C 在 writer 里按名字特判 `global foo:function`**：把类型语义散落到
  三个后端，且绕开 ADR-0046 的单一路径，否决。
- **D 当作普通 global、忽略 `:type`**：会在 ELF/COFF 里静默丢掉链接语义，
  属于最危险的 `diff`，否决。

## 5. 负面后果

- `asm_global_extern()` 多一条 nasm 对象格式分支，且 `global` 声明语法
  从此既产声明又产类型，维护者需要按 ADR-0086/0089 区分 bin 与对象格式。
- 新的 `AS255` 与 `AS160` 在「同一符号声明两次不同类型」时可能只报其中
  一条，取决于先后顺序；测试覆盖先后两种顺序，保证至少一条错误足够定位。
- ELF 的 `weak`/`hidden` 仍是 gap：用户写这类 NASM 源会被 Tatum 拒绝，
  不会静默产出错误链接属性。

## 6. 复审触发条件

- 矩阵或结构对拍出现 `global sym:type` 的 `diff:`（两侧成功但符号字段
  不同）→ 立即检查 D2/D4 的格式门控与应用时机。
- 有真实语料使用 ELF bind/visibility 词或 Mach-O `private_extern` →
  重开 B 方案。
- NASM 后续改变某格式的类型词表 → 重新取证 D2 表格。

## 7. 风险与验证

- 先写红阶段：结构对拍脚本把类型用例的两端都改成 `global add:function`，
  当前 Tatum 应报 `AS156`；单测同时钉住默认方言与 bin 分支零变化。
- 绿阶段要求：ELF32/ELF64 的 `st_info`、COFF 的 `Type`/`StorageClass`
  与 NASM 一致；Mach-O、未知词、格式不支持词两侧都拒。
- 回归：Debug/Release CTest、`unit_tests.py`、三判据与七道门禁全绿；
  `global-type` 在 `-f bin` 矩阵里仍是 `nasm_err`。
