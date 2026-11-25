---
title: NASM ELF wrt ..gotpc 修饰
adr_id: ADR-0090
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: true
---

# ADR-0090 NASM ELF `wrt ..gotpc` 修饰

- **状态**：Accepted（2026-11-24；TC-126）
- **日期**：2026-11-24
- **影响范围**：`src/lang_asm.c`、`src/lang_obj.{c,h}`、
  `src/diag_codes.def`、`tests/unit_tests.py`、
  `tests/compare_nasm/obj32_struct.py` 与文档。
- **相关**：ADR-0074（NASM 方言总规格与 §4.2 gap）、ADR-0048（ELF32/32 位
  对象格式）、ADR-0054（取证层级）

## 1. 背景

ADR-0074 §4.2 把 `wrt ..gotpc` 一类 ELF 修饰登记为 P16 长尾缺口。当前
Tatum 在词法/表达式阶段就把 `wrt` 当多余记号，报 `PA006: unexpected token
'wrt' after expression`；NASM 3.02 在 ELF 输出格式下把它当作 PIC 重定位
修饰接受。本卡只处理 `..gotpc`；`..gotoff`、`..got`、`..plt`、`..sym`
等同族修饰不在范围内，继续登记 gap。

对象格式的判据不是整文件逐字节相同（时间戳、`.file` 符号、符号顺序不同），
而是**节字节 + 重定位类型 + 符号 + 加数**与 NASM 一致。

## 2. 实测事实

### 2.1 手册语义（NASM 手册 §9.10.3）

ELF 不支持段基址引用，故 `WRT` 被重新用于 PIC  relocation types；NASM
定义五个特殊符号 `..gotpc`、`..gotoff`、`..got`、`..plt`、`..sym`。
`wrt ..gotpc` 得到「当前节开头到 GOT 的距离」，实际地址需再加 `$$`。
`wrt ..plt` 只适用于本来就会产生 PC 相对重定位的上下文（如 `call`/
`jmp`），因为 ELF 没有绝对引用 PLT 项的重定位类型。

### 2.2 格式接受面（`temp/gotpc/probe.py`）

| 格式 | `mov eax, [sym wrt ..gotpc]` | `call sym wrt ..gotpc` |
| --- | --- | --- |
| `elf32` | 接受，产 `R_386_GOTPC` | 拒：`cannot produce PC-relative GOT references` |
| `elf64` | 接受，产 `R_X86_64_GOTPC32` | 接受，产 `R_X86_64_GOTPCREL` |
| `win32` / `win64` / `macho32` / `macho64` / `bin` | 拒：`symbol '..gotpc' not defined` | 同左 |

特殊符号名**大小写敏感**：`..GOTPC` 被 NASM 当作未定义符号拒绝。

### 2.3 重定位与字段口径（`temp/gotpc/dump_relocs.py`）

| 上下文 | 格式 | 重定位 | REL/RELA 字段与加数 |
| --- | --- | --- | --- |
| 非 PC 相对 32 位字段（`dd`、`mov imm`、`mov [abs]`） | ELF32 | `R_386_GOTPC` = 10 | REL；字段 = 表达式值 + 字段在节内偏移 |
| 同上 | ELF64 | `R_X86_64_GOTPC32` = 26 | RELA；字段写 0，加数 = 表达式值 + 字段在节内偏移 |
| `call` / `jmp` 目标 | ELF64 | `R_X86_64_GOTPCREL` = 9 | RELA；字段写 0，加数 = 表达式值 − 4 |

实测样例（均 `extern sym`）：

- ELF32 `dd sym wrt ..gotpc`：字段 `00 00 00 00`，重定位 GOTPC；
  `dd sym+4 wrt ..gotpc` 字段 `04 00 00 00`。
- ELF64 `dd sym+4 wrt ..gotpc`：加数 `4`；
  `mov eax, sym wrt ..gotpc` 字段偏移 1 → 加数 `1`；
  `lea rax, [sym wrt ..gotpc]` 字段偏移 3 → 加数 `3`。
- ELF64 `call sym wrt ..gotpc`：加数 `-4`。
- 本文件已定义的局部符号也走同一公式：ELF32 `mov eax,[sym wrt ..gotpc]`
  在 `sym` 位于节内偏移 5 时写字段 `6`；ELF64 同类样例加数 =
  符号偏移 + 字段偏移。重定位符号按 ADR-0074 D3 的既有口径落到节符号。
- ELF64 `call sym+4 wrt ..gotpc` 被 NASM 拒（`invalid access to an external
  symbol`）；`call` 到本文件定义的局部符号触发 NASM 自身 panic，均不纳入
  本卡兼容面。
- **PC 相对内存**：`lea rax, [rel sym wrt ..gotpc]` 得
  `R_X86_64_GOTPCREL`，字段 0、加数 `-4`——与 `call`/`jmp` 同口径
  （`temp/gotpc/probe2.py`）。
- **隐式绝对**：`mov eax, [sym wrt ..gotpc]` 与显式 `[abs ...]` 都是
  `R_X86_64_GOTPC32`，编码是绝对 disp32（`8B 04 25 …`），因为 NASM 的
  隐式默认是 `abs`（只发 `-w+implicit-abs-deprecated` 警告）。
- **常量与窄字段**：`dd 5 wrt ..gotpc` 被 NASM 接受并**静默忽略**修饰
  （`05 00 00 00`，无重定位）；`db`/`dw sym wrt ..gotpc` 与
  `mov rax, sym wrt ..gotpc` 也被接受，但会把 32 位 GOTPC 重定位塞进
  1/2/8 字节字段——NASM 在这里不校验字段宽度，产出的是坏对象。

### 2.4 源码依据

NASM 3.02 `output/outelf.c`（`temp/gotpc/outelf.c`）：ELF32 `OUT_ADDRESS`
在 `wrt == elf_gotpc_sect + 1` 时执行 `addr += s->len` 并挂
`R_386_GOTPC`；ELF64 同路径挂 `R_X86_64_GOTPC32` 并把字段清零；
ELF64 `OUT_REL4ADR` 对 `..gotpc` 用 `elf_add_gsym_reloc(..., R_X86_64_GOTPCREL,
true)`。实测输出是判据，源码只解释公式。

## 3. 决策

- **D1 作用面**：只在 `--syntax=nasm` **且** `elf32`/`elf64` 下识别 `wrt
  ..gotpc`。默认 tatum 方言不认 `wrt`，仍报 `PA006`；非 ELF 格式在 nasm
  模式下识别后由汇编层报 `AS256`，与 NASM 的「特殊符号未定义」同属拒绝，
  不静默当普通表达式。
- **D2 语法**：`expr wrt ..gotpc` 是后缀修饰，右侧只认小写 `..gotpc`
  （与 NASM 一致）；`..gotoff`/`..got`/`..plt`/`..sym` 与其他词报 `AS256`
  并登记 gap。左侧表达式复用现有「至多一个符号引用」的求值口径（ADR-0074
  D3），`sym+4` 一类常量偏移合法。
- **D3 上下文分流**：
  - 非 PC 相对 32 位字段（数据伪指令、指令立即数、绝对内存 disp32、
    moffs 偏移）：ELF32 发 `R_386_GOTPC` 并把加数写进字段；ELF64 发
    `R_X86_64_GOTPC32`、字段写 0、加数 = 求值字段 + 字段节内偏移。
  - ELF64 的 PC 相对上下文（`call`/`jmp` 近分支目标与 `rel`/`default rel`
    下的裸 `[sym]`）：发 `R_X86_64_GOTPCREL`、字段写 0、加数 =
    求值字段 − 4；只接受左侧是**裸外部符号**，常量偏移或本文件已定义
    符号报 `AS256`（NASM 分别报语法错误与 panic，不兼容其 panic）。
  - ELF32 的 PC 相对上下文报 `AS256`，与 NASM 的拒绝一致。
  - **隐式绝对**：nasm 方言下带 `wrt ..gotpc` 的无基址 `[sym]` 不套用
    「对象格式默认 rip-relative」，按 NASM 的隐式 `abs` 编码（否则连
    操作码都不同）；显式 `default rel` 与 `[rel ...]` 仍走 GOTPCREL。
  - 纯常量表达式（`dd 5 wrt ..gotpc`）与 NASM 一致：忽略修饰、不产
    重定位。
- **D4 实现复用**：新增内部重定位类型
  `LANG_R_X86_64_GOTPC32`（26）与 `LANG_R_X86_64_GOTPCREL`（9）；ELF32
  writer 把前者映射为 `R_386_GOTPC`，后者不走 ELF32。继续经过
  `reloc_add()` / `reloc_type_supported()` 唯一关口；COFF/Mach-O 不支持
  两种类型，由关口报 `AS256`。不新增符号字段、不改文本清单格式。
- **D5 诊断**：新增 `AS256`（error），覆盖非 ELF 格式、其他 `wrt` 特殊
  符号、PC 相对上下文的非法左侧、以及任何无法映射到当前格式的
  GOTPC 重定位。不用 `PA006` 代替：`PA006` 表示语法层不认，本卡让 nasm
  方言认得语法后由语义层给出可定位的拒绝理由。
- **D6 不做的项与偏离**：`..gotoff`/`..got`/`..plt`/`..sym`、`wrt dgroup`
  （OBJ 格式的段基址语义）、动态链接器行为验证、GOT 节本身的内容生成。
  **字段宽度**：只接受 32 位字段；`db`/`dw sym wrt ..gotpc`、
  `mov r64, sym wrt ..gotpc` 在 NASM 里被接受但写出「窄字段 + 32 位
  重定位」的坏对象，本实现报 `AS256`（登记为有意偏离）。`-O`、
  `%pragma`、ELF bind/visibility 与 Mach-O `private_extern` 仍是独立缺口。

## 4. 替代方案

- **A 把 `wrt ..gotpc` 当普通标识符差**：会触发 `AS012 undefined symbol`
  或更糟的静默错字节，否决。
- **B 只为 `dd sym wrt ..gotpc` 开特例，指令操作数继续拒绝**：会留下
  最常见的 `mov eax,[sym wrt ..gotpc]` 缺口，否决。
- **C 把 GOTPC 伪装成 PC32/PLT32 重定位**：重定位类型错误，链接期语义
  完全不同，属于静默 diff，否决。
- **D 在 writer 里按源码文本特判**：绕开 `reloc_add()` 唯一关口，新增
  发射点必漏（ADR-0041 同一教训），否决。

## 5. 负面后果

- 表达式层多一种带修饰的表示，`asm_eval_refs`、`expr_has_symbol` 与
  重定位发射点都要识别它；漏一处可能在第一趟漏估长度。
- ELF32 与 ELF64 的字段/加数口径不同（REL 写字段、RELA 写加数），
  测试必须分别钉住两种，否则容易只在一种格式上通过。
- `..gotpc` 的真实链接语义依赖链接器构造 GOT；本卡只保证 Tatum 产出的
  对象与 NASM 的节字节/重定位一致，不验证最终可执行映像。

## 6. 复审触发条件

- 结构对拍出现 `wrt ..gotpc` 的字节、重定位类型、符号或加数不一致 →
  立即停发并核对 D3 公式。
- 有真实语料使用 `..gotoff`/`..got`/`..plt`/`..sym` → 新开卡扩 D2 词表。
- NASM 后续改变 GOTPC32/GOTPCREL 的选择或加数口径 → 重跑
  `temp/gotpc/probe.py` 并重取 D3 表格。

## 7. 风险与验证

- 先写红阶段：ELF32 结构对拍与 ELF64 单测在改实现前应因 `PA006` 失败；
  默认方言与 `-f bin` 的负例先钉住零变化。
- 绿阶段要求：ELF64 的 `dd`、`mov imm`、`mov [abs]`、`lea`、`[rel ...]`
  与 `call`/`jmp` 的节字节、重定位类型、符号与加数在单测里逐项钉住
  （期望值取自 `temp/gotpc/*.py` 实测）；ELF32 的非 PC 场景另走
  `obj32_struct.py` 的节/重定位/符号结构对拍。非 ELF、其他特殊符号、
  ELF32 PC 相对与非法字段宽度都报 `AS256`。
- 回归：Debug/Release CTest、`unit_tests.py`、三判据与七道门禁全绿；
  既有对象格式 golden 与 `type`/`global sym:type` 用例零退化。
