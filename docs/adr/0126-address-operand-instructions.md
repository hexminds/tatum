---
title: 操作数即地址的三条指令（umonitor、movdir64b、enqcmd/enqcmds）
adr_id: ADR-0126
version: 1.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# ADR-0126 操作数即地址的三条指令

- **状态**：Accepted（2026-11-30，用户在下一批选项卡片上选定
  「umonitor / movdir64b / enqcmd(s)」）
- **日期**：2026-11-30
- **影响范围**：`tools/gen_insn_tables.py`（SSE 地址尺寸限定符与
  `m512` 类型词）、`tools/insns.dat`（12 行数据与头部说明）、
  `tools/cpus.dat`（新增 `enqcmd` 键）、`tools/xref_access.dat`
  （3 条访存分类）、`src/lang_asm.c`、`src/lang_disasm.c`、
  `src/diag_codes.def`（AS258）、`src/lang_cpu_tables.h` 与
  `src/lang_insn_tables.h`（生成物）、`docs/diagnostics.md`（生成）、
  `tests/compare_nasm/nasm_syntax_matrix.py`、`tests/unit/test_lang_asm.c`、
  `tests/unit/test_lang_disasm.c`、`docs/syntax-v0.1.md`、
  `docs/design-insn-tables.md`、审计报告
- **相关**：ADR-0124（把这三条明确推迟到本批）、ADR-0125（掩码扩到
  128 位，本批第 65 个键得以登记）、ADR-0023（地址尺寸由地址寄存器
  决定）、ADR-0010（`BR.A16/A32/A64` 的既有先例）

## 1. 背景与问题

ADR-0124 补了 8 个系统新助记符，同时明确推迟三条：`umonitor`、
`movdir64b`、`enqcmd`/`enqcmds`。它们的共同点是**寄存器操作数本身
就是地址**，编码选择不是由操作数尺寸前缀而是由**地址尺寸**决定：

- `umonitor r16/r32/r64`：`F3 0F AE /6`，rm 寄存器即被监视区的地址；
- `movdir64b r16/r32/r64, m512`：`66 0F 38 F8 /r`，目的寄存器是
  64 字节目标的地址，源内存是 64 字节数据块；
- `enqcmd`/`enqcmds r16/r32/r64, m512`：`F2`/`F3 0F 38 F8 /r`，
  目的寄存器是状态块地址，源内存是命令块。

在 64 位模式下 `r32` 写法要发 `0x67`（地址尺寸 32），`r64` 不发；
在 32/16 位模式下同理，`0x67` 把地址尺寸切换到非默认的一侧。寄存器
宽度与地址尺寸必须**成对**：`movdir64b eax, [rbx]` 或
`movdir64b rax, [ebx]` 都不成立——前者要求 32 位地址却给了 64 位
基址，后者反之。SDM 的 ENQCMD 条目原文也写明「寄存器操作数的宽度
由地址尺寸决定」。

现状的缺口有两层：

1. **数据表**：没有这三条助记符的行；没有 512 位内存类型词；SSE
   编码规格没有「指令级地址尺寸」限定符（只有 `BR.` 有）。
2. **编码器**：`0x67` 只在语句级按内存操作数的基址/变址宽度发射，
   纯寄存器操作数的 `umonitor` 不会被扫描到；也没有「目的寄存器
   宽度 ↔ 内存地址尺寸」的一致性校验。

只读探针（NASM 3.02 + iced-x86）实测字节：

| 源码 | 位宽 | NASM 3.02 字节 |
| --- | --- | --- |
| `umonitor eax` | 64 | `67 F3 0F AE F0` |
| `umonitor rax` | 64 | `F3 0F AE F0` |
| `umonitor eax` | 32 | `F3 0F AE F0` |
| `umonitor ax` | 32 | `67 F3 0F AE F0` |
| `umonitor ax` | 16 | `F3 0F AE F0` |
| `umonitor eax` | 16 | `67 F3 0F AE F0` |
| `movdir64b rax, [rbx]` | 64 | `66 0F 38 F8 03` |
| `movdir64b eax, [ebx]` | 64 | `67 66 0F 38 F8 03` |
| `movdir64b eax, [ebx]` | 32 | `66 0F 38 F8 03` |
| `movdir64b ax, [bx]` | 16 | `66 0F 38 F8 07` |
| `movdir64b ax, [bx]` | 32 | `67 66 0F 38 F8 07` |
| `enqcmd rax, [rbx]` | 64 | `F2 0F 38 F8 03` |
| `enqcmd eax, [ebx]` | 64 | `67 F2 0F 38 F8 03` |
| `enqcmd ax, [bx]` | 16 | `F2 0F 38 F8 07` |
| `enqcmd ax, [bx]` | 32 | `67 F2 0F 38 F8 07` |
| `enqcmds rax, [rbx]` | 64 | `F3 0F 38 F8 03` |
| `enqcmds eax, [ebx]` | 64 | `67 F3 0F 38 F8 03` |
| `enqcmds ax, [bx]` | 16 | `F3 0F 38 F8 07` |
| `enqcmds ax, [bx]` | 32 | `67 F3 0F 38 F8 07` |

两处口径必须钉死：

- **不跟随 NASM 的两条缺陷**。① `bits 16` 下 `movdir64b eax, [bx]`，
  NASM 发 `67 66 0F 38 F8 07`，但 67 后 `07` 解码为 `[edi]`，与自己
  写的 `[bx]` 不符；② `bits 32` 下 `enqcmd eax, [ebx]`，NASM 直接报
  `invalid 16-bit effective address`。SDM 与 iced-x86 都承认 32 位
  地址尺寸下 `eax` 形式的 ENQCMD，故按 SDM 实现，并把这两条记入
  对比报告而非判据。
- **`umonitor ax` 在 64 位模式不成立**。长模式没有 16 位寻址，
  NASM 报 `instruction not supported in 64-bit mode`；本批按
  `AS202` 拒绝，与 `BR.A16` 同口径。

判定为**遗漏而非有意偏离**：三条都是 SDM 定义的独立指令，既有数据
表没有对应行；除上述两处 NASM 缺陷外，字节与 NASM、iced-x86 一致。
两处外部工具缺陷按既有约定登记为 **BUG-033**（`.ai/bug-log.md`），
S-02 的可信度注记与 §3 结论表同步补指针；对拍矩阵只收 NASM 确实
正确的 19 条组合。

## 2. 决策

### D1 新增 `m512` 类型词

在 `tools/gen_insn_tables.py` 的 `TYPE_WORDS` 末尾追加：

```
m512: K_VPATH, F_MEM_ONLY | F_NOSHARE, reg_w=-1, ext=-1,
      mem_w=64, E_MEM, E_VEC_ANY, H_DWQ
```

- `F_MEM_ONLY`：只收内存操作数。
- `F_NOSHARE`：512 位内存宽度不参与「同一语句共享宽度」推导，否则
  目的 `r32`（4 字节）会与 `m512`（64 字节）在 `match_insn_op` 里
  撞成宽度冲突。
- 宽度前缀可省略（与 `zmm/m512` 同口径）；`qword [rbx]` 因
  `mem_w=64` 被判宽度不符——与 NASM 拒绝 `movdir64b rax, qword
  [rbx]` 一致。`zword` 不是本项目的内存宽度词，本批不新增（既有
  `zmm/m512` 同样只接受裸内存）。

### D2 SSE 编码规格增加地址尺寸限定符 `A16/A32/A64`

`tools/gen_insn_tables.py` 的 `ENC_LEGACY_RE` 允许在 `SSE.` 之后、
强制前缀之前出现一个 `A16`/`A32`/`A64`：

```
umonitor  r32  SSE.A32.F3.0F:AE/6
```

- 解析后写入既有 `InsnForm.ia`（复用 `BR.` 的字段，不新增结构体成员）。
- `ia` 的合法 kind 从「仅 5」放宽到「1 与 5」；其余 kind 仍强制清零。
- 同一行至多一个 A 限定符；`A16/A32/A64` 互斥，重复报生成器错误。
- `ia` 的语义是**指令级地址尺寸**：不产生 `66`，只决定 `0x67` 与
  操作数宽度的匹配口径。

### D3 数据行（12 行）

`tools/insns.dat` 的系统族段追加：

```
umonitor    r16               SSE.A16.F3.0F:AE/6   waitpkg
umonitor    r32               SSE.A32.F3.0F:AE/6   waitpkg
umonitor    r64               SSE.A64.F3.0F:AE/6   waitpkg
movdir64b   r16,m512          SSE.A16.66.0F38:F8/r movdir
movdir64b   r32,m512          SSE.A32.66.0F38:F8/r movdir
movdir64b   r64,m512          SSE.A64.66.0F38:F8/r movdir
enqcmd      r16,m512          SSE.A16.F2.0F38:F8/r enqcmd
enqcmd      r32,m512          SSE.A32.F2.0F38:F8/r enqcmd
enqcmd      r64,m512          SSE.A64.F2.0F38:F8/r enqcmd
enqcmds     r16,m512          SSE.A16.F3.0F38:F8/r enqcmd
enqcmds     r32,m512          SSE.A32.F3.0F38:F8/r enqcmd
enqcmds     r64,m512          SSE.A64.F3.0F38:F8/r enqcmd
```

行序按 `r16 → r32 → r64`；因为宽度不同，首匹配不会互相遮蔽。

### D4 新增 `enqcmd` 扩展键

`tools/cpus.dat` 的 `[isa]` 末尾追加第 65 个键：

```
enqcmd  ENQCMD  -  ortho  32   ; ENQCMD/ENQCMDS，CPUID.(EAX=7,ECX=0):ECX[29]
```

- `umonitor` 继续用 `waitpkg`，`movdir64b` 继续用 `movdir`（ADR-0124
  已按 CPUID 位登记）；`enqcmd`/`enqcmds` 的 `ECX[29]` 与 MOVDIR64B
  的 `ECX[28]` 是两位，不能合并。
- 追加在末尾，现有 64 个键的位序与掩码不变；掩码容量 128（ADR-0125）
  足够。

### D5 编码器：地址尺寸一致性与纯寄存器发射

`src/lang_asm.c` 在 `emit_insn_form()` 的 kind 分派之前，对
`kind == 1 && f->ia` 的统一处理：

1. `ia == 16 && a->bits == 64` → `AS202`（长模式无 16 位寻址）。
2. `ia == 64 && a->bits != 64` → `AS203`。
3. 每个内存操作数（含 RIP 相对）的 `mem_addr_bits()` 必须等于 `ia`，
   否则报新诊断 `AS258`，位置取该内存操作数。
4. 若语句没有内存操作数（只有 `umonitor`），且 `ia` 不等于模式默认
   地址尺寸，则在指令体首部发 `0x67`；`ia == 32` 且 `a->bits == 16`
   时沿用既有的 `width_needs_i386()` 门控（`AS230`）。
5. 有内存操作数时不在这里发 `0x67`：语句级 `emit_addr_prefix()` 已按
   地址寄存器宽度发射，而第 3 步保证它等于 `ia`，不会重复。

不特判助记符，行为全部由数据行的 `ia` 驱动（INV-03）。

### D6 反汇编：`ia` 参与传统 SSE 形式匹配

`src/lang_disasm.c` 的 `render_kind1()` 在入口加：

```c
if (f->ia && f->ia != c->adsz) return false;
```

- 64 位模式无 `0x67` 时 `adsz = 64`，只命中 `r64` 行；有 `0x67` 时
  `adsz = 32`，只命中 `r32` 行。
- 16 位模式默认 `adsz = 16`，`0x67` 后为 32。
- 渲染的寄存器宽度与内存地址宽度都由 `c->adsz` 给出，文本可被 Tatum
  重新汇编回相同字节。

### D7 访存分类

`tools/xref_access.dat` 追加：

```
movdir64b   - r
enqcmd      - r
enqcmds     - r
```

`umonitor` 没有内存操作数，不登记；三个目的寄存器在语法上不是内存
操作数，登记为 `-`。

### D8 判据

- 矩阵新增 19 条（全部 `same`），覆盖上表 19 个 NASM 可接受组合。
- 单测逐字节覆盖 `r16/r32/r64`、`0x67`、高寄存器（`r8`、`r15d`）与
  两条失败路径（地址尺寸不一致）。
- 反汇编单测覆盖 `adsz` 选择（`67` 与否）与整段往返。
- 审计脚本重跑后，四条模板候选（`umonitor eax`、`movdir64b eax,
  [ebx]`、`enqcmd eax, [ebx]`、`enqcmds eax, [ebx]`）从「候选」转为
  「两侧都成功」；报告与 `--check` 逐字节复现。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 在 `lang_asm.c` 里按助记符特判地址尺寸与 `0x67` | 违反 INV-03（指令行为由数据表驱动）；同一个行为会在汇编器与反汇编器各写一份，必然漂移 |
| 新增一种编码 kind（如 `ADDR`） | 三条指令除地址尺寸外与既有 SSE 行同构；新增 kind 要同时改生成器、两个发射/渲染分支与全部校验，收益仅为一个限定符 |
| 用 `m` 代替 `m512` | `m` 不限制宽度，会接受 `movdir64b rax, qword [rbx]`；SDM 操作数是 m512，NASM 也拒绝 |
| 用 `zmm/m512` 表达内存 | 强制第一个操作数是 zmm，无法表达 `r32/r16`；若写成 `zmm/m512` 再放宽寄存器匹配，会把类型词语义弄乱 |
| 新增 `ar16/ar32/ar64` 类型词，把 `ia` 藏在类型词里 | `TYPE_WORDS` 目前没有「同时约束地址尺寸」的字段，要为它扩描述符结构；而 `ia` 字段已存在且 `BR.` 已验证，数据行限定符更小 |
| 让 `m512` 共享宽度（不加 `F_NOSHARE`） | 目的 `r32` 的 4 字节与内存 64 字节会撞成宽度不符，`movdir64b eax, [ebx]` 永远匹配不上 |
| 跟随 NASM：32 位模式拒绝 `enqcmd eax, [ebx]` | SDM 明确该形式在 legacy 模式合法，iced-x86 也解码；NASM 的报错是它的实现缺口，不作为本项目标准 |
| 跟随 NASM：16 位模式把 `[bx]` 编成 `[edi]` | 产物与源码写法不符，属 NASM 缺陷；本批以 `AS258` 拒绝不一致的地址尺寸 |
| 本批顺带补型号行的 `cpu` 归属 | 型号数据是独立批次（ADR-0124 D4 已登记），与本批字节判据无关 |

## 4. 后果

**正面**：ADR-0124 推迟的三条全部落地，审计候选再减 4；`ia` 从
「分支专用」变为「分支 + 传统 SSE 共用」，后续同类「操作数即地址」
指令（例如未来的 `prefetchi` 一类若采用相同编码）可直接复用；
`m512` 为 64 字节内存块提供正式类型词。

**负面**：`InsnForm.ia` 的语义面扩大，生成器与两个后端都要理解
`kind 1` 的 `ia`；`AS258` 是新增诊断码，诊断文档与计数随之增加；
`m512` 不接受显式 `zword` 宽度词，写法上仍以裸内存为准。

**复审触发**：① 出现新的「寄存器宽度 ↔ 地址尺寸」配对指令时；
② `zword` 等 512 位宽度词纳入语言时；③ NASM 修掉 16 位 `[bx]` 与
32 位 ENQCMD 两处缺陷、需要重跑对拍矩阵时。

**验收**：19 条矩阵用例逐字节一致；单测正负例通过；反汇编往返
一致；审计报告候选数按预期下降且 `--check` 逐字节复现；
Debug/Release CTest 全绿、构建零 warning。
