---
title: NASM ELF wrt 远端修饰（..gotoff/..got/..plt/..sym）
adr_id: ADR-0092
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-24
source_of_truth: true
---

# ADR-0092 NASM ELF `wrt ..gotoff` / `..got` / `..plt` / `..sym`

- **状态**：Accepted（2026-11-24；TC-128）
- **日期**：2026-11-24
- **影响范围**：`src/lang_asm.c`、`src/lang_obj.{c,h}`、`tests/unit_tests.py`
  与文档。不新增诊断码（沿用 `AS256`）。
- **相关**：ADR-0074（NASM 方言总规格与 §4.2 gap）、ADR-0090（`..gotpc`）、
  ADR-0048（ELF32 与 32 位对象格式）、ADR-0061（截断与重定位互斥）

## 1. 背景

ADR-0090 只落地了 `wrt ..gotpc`，同族的 `..gotoff`、`..got`、`..plt`、
`..sym` 仍登记为 gap 并一律报 `AS256`。四者在真实 PIC 代码里都出现过
（`..gotoff` 最常见），本卡按 NASM 3.02 实测补齐，判据仍是**节字节 +
重定位类型 + 符号 + 加数**与 NASM 一致，不比较整文件字节。

## 2. 实测事实

取证脚本：`temp/wrt2/probe.py`、`probe2.py`、`probe3.py`、`probe4.py`；
重定位解析复用 `temp/gotpc/dump_relocs.py`。所有样例均 `extern sym`，
本地符号 `loc` 定义在 `.data`。

### 2.1 接受面与符号要求

| 修饰 | ELF32 符号 | ELF64 符号 | ELF32 上下文 | ELF64 上下文 |
| --- | --- | --- | --- | --- |
| `..gotoff` | extern / 全局 / 普通局部 | 同左 | 非 PC、32 位字段 | 非 PC、**8 字节**字段 |
| `..got` | extern / 声明 `global` | 同左 | 非 PC、32 位字段 | 非 PC 32/64 位字段；PC 相对 32 位 |
| `..plt` | 任意符号 | extern / 声明 `global` | 仅 PC 相对 32 位 | 仅 PC 相对 32 位 |
| `..sym` | extern / 声明 `global` | 同左 | 非 PC、1/2/4 字节 | 非 PC、1/2/4/8 字节 |

- 普通局部符号（未 `global`）在 `..got`/`..sym` 下被 NASM 拒绝
  （`unable to find a suitable global symbol`）；`..gotoff` 接受并落到
  节符号。
- `..plt` 的 ELF32 后端接受普通局部（落节符号），ELF64 拒绝；本卡按
  更严的一侧统一要求 extern/`global`（ELF32 的局部形式登记为 gap）。
- 纯常量（`dd 5 wrt ..sym`）被接受且忽略修饰；`..got`/`..plt` 的左侧
  必须是裸符号，`sym+4` 在 ELF64 拒、ELF32 的 `..plt` 接受（gap）。
- 四者都只接受 elf32/elf64；其他格式与未知名字仍报 `AS256`。

### 2.2 重定位类型与字段口径

| 修饰 | ELF32 | ELF64 |
| --- | --- | --- |
| `..gotoff` | `R_386_GOTOFF` = 9 | `R_X86_64_GOTOFF64` = 25 |
| `..got` | `R_386_GOT32` = 3 | `R_X86_64_GOT32` = 3 / `GOT64` = 27 / `GOTPCREL` = 9 |
| `..plt` | `R_386_PLT32` = 4 | `R_X86_64_PLT32` = 4 |
| `..sym` | `R_386_8/16/32` = 22/20/1 | `R_X86_64_8/16/32/32S/64` = 14/12/10/11/1 |

字段/加数（REL 的加数在字段里，RELA 字段写 0）：

- `..gotoff`：字段 = 表达式值（**不加字段偏移**，与 `..gotpc` 不同）。
- `..got`：字段 = 表达式值（裸符号恒 0）。
- `..plt`：字段 = 表达式值 − 4。
- `..sym`：字段 = 表达式值；ELF64 的 `[abs]`/`lea` 用 `32S`，`mov imm` 与
  `dd` 用 `32`。
- 本地定义符号的 `..gotoff` 沿用 ADR-0074 D3 的节符号改写（字段加上符号
  节内偏移）；`..got`/`..plt`/`..sym` **不改写**，重定位直接打符号本身。

## 3. 决策

- **D1 入口**：`wrt` 解析仍只在 nasm 方言启用；`nasm_wrt_check` 从只认
  `..gotpc` 扩为五个特殊符号的白名单，格式限定 elf32/elf64，名字大小写
  敏感，未知名字报 `AS256`。
- **D2 `..gotoff`**：ELF32 只接受 32 位非 PC 字段 → `R_386_GOTOFF`；
  ELF64 只接受 8 字节非 PC 字段 → `R_X86_64_GOTOFF64`；PC 相对一律拒。
  ELF32 的 `dq` 形式（NASM 把 32 位重定位塞进 8 字节字段）按
  ADR-0048 D4 拒收并登记 gap。
- **D3 `..got`**：左侧必须是裸符号（系数 1、常量为 0），符号可为 extern
  或本文件声明 `global`；普通局部拒。ELF32 只接受 32 位非 PC 字段 →
  `R_386_GOT32`，PC 相对拒。ELF64 32 位非 PC → `GOT32`、64 位非 PC →
  `GOT64`、PC 相对 → `GOTPCREL`（加数 = 值 − 4）。
- **D4 `..plt`**：只接受 PC 相对 32 位字段（`call`/`jmp`、rip-relative
  内存）；ELF32 → `R_386_PLT32`，ELF64 → `R_X86_64_PLT32`；加数 = 值 − 4。
  符号要求 extern 或声明 `global`；非 PC 上下文报 `AS256`（ELF 没有绝对
  PLT 重定位）。
- **D5 `..sym`**：只接受非 PC 绝对字段，强制重定位打**符号本身**（绕过
  节符号改写）；宽度 1/2/4/8 用对应 RELA/REL 类型，ELF64 的 32 位有符号
  位移上下文用 `32S`。ELF32 的 8 字节字段按 ADR-0048 D4 拒。
- **D6 字段宽度**：宽度不足/超出的组合（`db sym wrt ..gotoff`、
  `dq sym wrt ..gotoff`、`mov r64, sym wrt ..plt` 等）一律 `AS256`，
  不退化成「窄字段 + 宽重定位」的坏对象。
- **D7 内部类型**：新增 `GOT32=3`、`GOT64=27`、`GOTOFF64=25`，以及仅
  ELF32 使用的 staging 类型 `LANG_R_ELF32_PLT32` / `LANG_R_ELF32_GOTOFF`
  （避免与 ELF64 的 4/9 编号冲突），由 ELF32 writer 映射成 4/9；
  `reloc_type_supported` 是唯一支持性关口。

## 4. 与 NASM 的有意偏离

1. ELF32 `dd sym+4 wrt ..sym`：NASM 的 REL 字段写 0（丢掉常量），链接结果
   错误；本实现写 4（S + 4），逐字节不同但语义正确，登记为偏离。
2. ELF32 `..plt` 接受普通局部与 `sym+4` 的形式：本实现统一要求
   extern/`global` 且裸符号，报 `AS256`，登记为 gap。
3. ELF32 `dq` 配 `..gotoff`/`..sym`：NASM 写出 32 位重定位 + 8 字节字段，
   本实现按 ADR-0048 D4 拒收，登记为 gap。
4. ELF64 `..gotoff` 只认 8 字节字段、`..got` 只认 4/8 字节字段：与 NASM
   实测一致，不是偏离。

## 5. 验证

- `tests/unit_tests.py` 新增 `TestWrtFamily`：逐项断言 `.text` 字节、
  重定位偏移/类型/符号/加数；拒绝面覆盖格式、大小写、宽度、PC 相对、
  普通局部与常量。
- 与 NASM 对拍：`nasm_diff_elf32/64` 的既有矩阵不变；新增用例以
  `dump_relocs` 手工核对（重定位不进字节对拍）。
- 完整 Debug/Release CTest、三判据、七道门禁。

## 6. 备选与未采纳

- **把 `..got`/`..sym` 也改写为节符号**：会丢掉「强制符号级重定位」的
  本意，链接器无法做符号插入/替换，否决。
- **放宽到非 ELF 格式**：COFF/Mach-O 没有对应类型，静默退化成普通重定位
  会制造假兼容，否决。
- **复刻 ELF32 `..sym` 丢常量的 NASM 缺陷**：字节能对上但产物是错的，
  按 `.ai/bug-log.md` 的判责口径不复刻，登记偏离。
