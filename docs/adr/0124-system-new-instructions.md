---
title: 系统新指令小族（rdpid/cldemote/movdiri/ptwrite/senduipi/umwait/tpause/lkgs，8 个助记符）
adr_id: ADR-0124
version: 1.0
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# ADR-0124 系统新指令小族

- **状态**：Accepted（2026-11-30T15:20:00+08:00，用户在选项卡片上选定
  「系统新指令小族（推荐）」）
- **日期**：2026-11-30
- **影响范围**：`tools/cpus.dat`（7 个新扩展键）、`tools/insns.dat`
  （13 行数据）、`tools/xref_access.dat`（3 条访存分类）、
  `src/lang_cpu_tables.h` 与 `src/lang_insn_tables.h`（生成物）、
  `tests/compare_nasm/nasm_syntax_matrix.py`、
  `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
  `docs/syntax-v0.1.md`、`docs/comparison/nasm-insn-coverage-audit-2026-11.md`
- **相关**：ADR-0115（覆盖审计）、ADR-0117（纯数据行补码）、
  ADR-0044（按 CPUID 位拆特征键）、ADR-0022（控制寄存器族门控）

## 1. 背景与问题

TC-163 审计把 `rdpid`/`cldemote`/`movdiri`/`ptwrite`/`senduipi`/
`umwait`/`tpause`/`lkgs` 列为候选。只读探针（`temp/probe172`）确认
它们都在既有传统前缀编码（kind 1）能力内：`0F`/`0F38` 映射、
`F2`/`F3`/`66` 强制前缀、`/N` 组号、`W` 位与 `m`/`m16`/`m32`/`m64`
类型词全部够用。缺的是**名字、数据行与特征键**。

| 源码（`bits 64`） | NASM 3.02 字节 |
| --- | --- |
| `rdpid eax` / `rdpid rax` | `F3 0F C7 F8` |
| `rdpid r8` | `F3 41 0F C7 F8` |
| `cldemote [rax]` | `0F 1C 00` |
| `cldemote [eax]` | `67 0F 1C 00` |
| `movdiri [rax], eax` | `0F 38 F9 00` |
| `movdiri [rax], rax` | `48 0F 38 F9 00` |
| `movdiri [rax], r8d` | `44 0F 38 F9 00` |
| `movdiri [rax], r8` | `4C 0F 38 F9 00` |
| `ptwrite eax` | `F3 0F AE E0` |
| `ptwrite rax` | `F3 48 0F AE E0` |
| `senduipi rax` | `F3 0F C7 F0` |
| `senduipi r8` | `F3 41 0F C7 F0` |
| `umwait eax` | `F2 0F AE F0` |
| `tpause eax` | `66 0F AE F0` |
| `lkgs eax` / `lkgs ax` | `F2 0F 00 F0` |
| `lkgs word [rax]` / `lkgs [rax]` | `F2 0F 00 30` |
| `lkgs [eax]` | `67 F2 0F 00 30` |

两处口径要先钉死：

- **`rdpid` 与 `lkgs` 的宽度写法**。iced-x86 把 `F3 0F C7 F8` 解成
  `RDPID_R64`、把 `F2 0F 00 F0` 解成 `LKGS_R32M16`；NASM 同时接受
  32 位拼写（`rdpid eax`、`lkgs ax`）。这些拼写产生的字节完全相同，
  宽度只是写法，故按「别名行」登记，与 `rdpid` 的 r32/r64 同口径。
- **不纳入本批的三条**：`umonitor eax`（操作数本身是地址，NASM 在
  64 位模式下对 r32 发 `0x67`，而 kind 1 的 `r32` 不发地址尺寸前缀）、
  `movdir64b`/`enqcmd(s)`（目的寄存器宽度必须与地址尺寸配对，iced 的
  `MOVDIR64B_R32_M512`/`R64_M512` 由 `0x67` 选择；现有类型词无法
  表达这种配对，硬加两行会让反汇编文本语义错误）。三条留待下一批
  连同地址尺寸能力一起做。

判定为**遗漏而非有意偏离**：八条都是 SDM 定义的独立指令，既有
数据表没有对应行；NASM 与 iced-x86 的字节一致（上表逐条实测）。

## 2. 决策

- **D1 补 13 行数据**（`tools/insns.dat` 的系统族段，CET 之后）：

  ```
  rdpid       r32               SSE.F3.0F:C7/7        rdpid
  rdpid       r64               SSE.F3.0F:C7/7        rdpid
  cldemote    m                 SSE.NP.0F:1C/0        cldemote
  movdiri     m32,r32           SSE.NP.0F38:F9/s      movdir
  movdiri     m64,r64           SSE.W.NP.0F38:F9/s    movdir
  ptwrite     r32               SSE.F3.0F:AE/4        ptwrite
  ptwrite     r64               SSE.W.F3.0F:AE/4      ptwrite
  senduipi    r64               SSE.F3.0F:C7/6        uintr
  umwait      r32               SSE.F2.0F:AE/6        waitpkg
  tpause      r32               SSE.66.0F:AE/6        waitpkg
  lkgs        r32               SSE.F2.0F:00/6        lkgs
  lkgs        r16               SSE.F2.0F:00/6        lkgs
  lkgs        m16               SSE.F2.0F:00/6        lkgs
  ```

  `rdpid` 的两行、`lkgs` 的 r32/r16 两行字节相同，靠操作数宽度区分
  写法；反汇编按行序取第一条（`rdpid` 为 r64、`lkgs` 为 r32），重装配
  字节不变。`lkgs` 的
  `m16` 按 SDM/iced 的 `LKGS_R32M16` 登记，宽度前缀可省略。
- **D2 新增 7 个扩展键**（`tools/cpus.dat` 的 `[isa]` 末尾追加）：
  `rdpid`（RDPID，`CPUID.(EAX=7,ECX=0):ECX[22]`，32 位起）、
  `cldemote`（CLDEMOTE，`ECX[25]`，32 位起）、`movdir`
  （MOVDIRI/MOVDIR64B，`ECX[27]`/`ECX[28]`，32 位起）、
  `ptwrite`（PTWRITE，`CPUID.(EAX=14H,ECX=0):EBX[4]`，32 位起）、
  `uintr`（UINTR/SENDUIPI，`CPUID.(EAX=7,ECX=0):EDX[5]`，64 位）、
  `waitpkg`（WAITPKG/UMONITOR/UMWAIT/TPAUSE，`ECX[5]`，32 位起）、
  `lkgs`（LKGS，`ECX[18]`，64 位）。全部 `parent -`、`class ortho`，
  与 `prefetchw`/`gfni` 同形态。
- **D3 访存分类**（`tools/xref_access.dat`）：`cldemote a`（只作用于
  缓存行）、`movdiri w -`（目的内存整值覆盖）、`lkgs r`（从内存读
  选择子）。其余六条操作数全是寄存器，不登记。
- **D4 型号行本批不动**：七条特性的 CPUID 位按产品线（Tremont /
  Ice Lake / Sapphire Rapids / Zen 2+）分布，逐型号归属需单独核对；
  未写 `cpu` 时默认不限制，写入 `cpu <型号>` 时保守拒绝。型号数据
  另批补，不与本批的字节判据混在一起。
- **D5 判据**：矩阵加 18 条（全部 `same`）；单测逐字节断言含扩展
  寄存器（`r8`）与 `0x67` 变体；反汇编整段往返 17 条；审计报告
  两侧成功 965 → **973**、候选 313 → **305**，`--check` 复现——这 8 条
  由候选转为「两侧都成功」，其余候选不动。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 每条助记符单独一个键（rdpid/cldemote/movdiri/ptwrite/senduipi/umwait/tpause/lkgs） | `CpuFeat` 是 64 位掩码，现有 57 键，加 8 就溢出；只能按 CPUID 组并键 |
| 本批顺带把 `CpuFeat` 扩到 128 位 | 属独立的生成器/头文件/诊断改造，与本批字节判据无关；且 7 键正好填满 64 位，扩容留到下一次新增键时单独立 ADR |
| 把 `lkgs` 挂在既有 `fsgsbase` 下 | LKGS 是 `CPUID.7.0:ECX[18]` 的独立位，挂在 FSGSBASE 会让只有 FSGSBASE 的型号误放 |
| 只登记 `rdpid r64` / `lkgs r32`，拒绝 32/16 位拼写 | 审计模板本身就是 `rdpid eax`、`lkgs ax`；字节相同，拒绝拼写没有依据 |
| 本批一并做 `umonitor`/`movdir64b`/`enqcmd(s)` | 需要「操作数即地址」的 `0x67` 发射与「寄存器宽度 ↔ 地址尺寸」配对，属编码器/生成器改动；本批只收纯数据行 |
| 跟随 NASM 把 `lkgs dword [rax]` 当合法 | NASM 自己拒绝（`invalid combination`），SDM/iced 是 m16；不跟随 |

## 4. 后果

**正面**：补上 8 个系统新助记符，审计候选一次性减 8；反汇编随唯一
源自动获得解码，不需要另写分支；`waitpkg`/`movdir`/`uintr` 三个键
为后续 `umonitor`/`movdir64b`/`enqcmd` 预留了门控。

**负面**：`[isa]` 达到 **64/64**，`CpuFeat` 掩码已满；下一批只要新增
一个扩展键就必须先做掩码扩容（另立 L2 ADR）。型号行未更新，`cpu
icelake` 之类会保守拒绝这些指令，直到型号数据补齐。

**复审触发**：① 下一次需要新扩展键时；② 补 `umonitor`/
`movdir64b`/`enqcmd(s)` 时；③ 型号数据批次给 `[cpu]` 行补这些键时。

**验收**：18 条矩阵用例逐字节一致；单测正负例通过；反汇编往返一致；
审计报告候选 313 → 305 且 `--check` 逐字节复现；Debug/Release CTest
全绿、构建零 warning。
