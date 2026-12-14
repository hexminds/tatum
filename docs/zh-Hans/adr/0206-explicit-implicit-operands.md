---
adr_id: ADR-0206
title: 显式写出隐式操作数的 24 条形式（blendv/mwait 族）
version: 1.0
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-03
source_of_truth: true
---

# ADR-0206 显式写出隐式操作数的 24 条形式

## 状态

Accepted（2026-12-03T22:08:50+08:00，用户选定「补 24 条非目标形式」）。

## 背景

形式级审计（TC-283，§11）把 117 条 `gap_reject` 中的 24 条归为「已定非目标」：
隐式 `xmm0` 别名（`blendvpd`/`blendvps`/`pblendvb`/`sha256rnds2`）
16 条、`mwait` 族显式寄存器（`mwait`/`mwaitx`/`tpause`/`umwait`）
8 条。当时的理由是「需要固定寄存器类型词与多操作数 FIXED 机制」。
2026-12-03 的只读复审（TC-291）
确认这两套机制**已经存在**（`K_FIXREG` 的 `ax`/`eax`/`rax`/`al`/`cl`、
末尾固定寄存器跳过 ModRM、`ASMONLY` 反汇编过滤），只需小规模扩展即可补齐。

实测（NASM 3.02 与 tatum 各编一次，
2026-12-03T22:07+08:00）显示显式写法与隐式写法**逐字节相同**：

| 显式写法 | NASM | 隐式写法 | NASM / tatum |
| --- | --- | --- | --- |
| `mwait eax,ecx` | `0F 01 C9` | `mwait` | `0F 01 C9` |
| `mwaitx eax,ecx` | `0F 01 FB` | `mwaitx` | `0F 01 FB` |
| `tpause eax,edx,eax` | `66 0F AE F0` | `tpause eax` | `66 0F AE F0` |
| `umwait eax,edx,eax` | `F2 0F AE F0` | `umwait eax` | `F2 0F AE F0` |
| `blendvpd xmm0,xmm1,xmm0` | `66 0F 38 15 C1` | `blendvpd xmm0,xmm1` | `66 0F 38 15 C1` |
| `pblendvb xmm0,[rax],xmm0` | `66 0F 38 10 00` | `pblendvb xmm0,[rax]` | `66 0F 38 10 00` |
| `sha256rnds2 xmm0,xmm1,xmm0` | `0F 38 CB C1` | `sha256rnds2 xmm0,xmm1` | `0F 38 CB C1` |

即第三（或第二）操作数只参与语法匹配，不占 ModRM/VVVV/imm 任何编码域。

## 决策

1. **补 24 条别名行，不改编码路径**。SDM 把 `xmm0`（blendv 族）、
   `eax`/`ecx`（mwait/mwaitx）与 `edx`/`eax`（tpause/umwait）
   定义为隐式操作数；NASM 只是允许在源级显式写出。补的是「显式写法」
   这一语法糖，字节本就相同，不新增编码格式、不改生成物既有字节。
2. **新增固定寄存器类型词 `xmm0`/`ecx`/`edx`**，
   沿用 `K_FIXREG` 的 `ax`/`eax`/`cl` 模式（只匹配寄存器号与宽度、
   不提供编码号）。与 `cl` 一样，末尾固定寄存器不占 ModRM：生成器的「跳过 imm/cl」
   循环扩展到新类型词，编码器与反汇编的 `rm_last` 判定同步。
3. **FIXED 形式放行多操作数**：`mwait eax,ecx` 与
   `mwaitx eax,ecx` 两个固定寄存器都不参与编码，
   故把 `kind == 2` 的校验从「void 或单个 `ax`/段寄存器」
   放宽为「全部操作数都在 `FIX_REG_TYPES` 内」。
   `tpause`/`umwait` 的 `r32,edx,eax` 走既有 SSE `/6` 路径，仅末尾两个固定寄存器被跳过。
4. **别名行标 `ASMONLY`**，反汇编仍输出既有的隐式形式（`mwait`、
   `blendvpd xmm0,xmm1` 等），Golden 不变；与 TC-290 的 APX ND 别名同口径。
5. **不改诊断码**：这 24 条从 `AS081`（操作数个数不符）
   转为接受；写错固定寄存器（如 `blendvpd xmm0,xmm1,xmm1`）
   仍按 `AS105` 拒收，由固定寄存器类型词的匹配校验给出。

## 理由

- 与 ADR-0123「NASM 宽松不算本仓缺口」不冲突：
  那一条针对的是 NASM 接受 **架构不存在**的形式；
  这 24 条是 SDM 明确定义的隐式操作数，NASM 与 SDM 都承认其存在，只是写法风格差异。
- 与 INV-01（逐字节相同）一致：实测显式/隐式编出同一字节，
  补的是源级接受能力，不改变任何既有产物的字节。
- `K_FIXREG` + 末尾跳过 ModRM 是既有模式（`shld/shrd` 的 `cl`），
  复用而不是另造机制，避免第二份寄存器名字表。

## 风险与缓解

- **`FIX_REG_TYPES` 放宽过宽**：`kind == 2` 若允许任意固定寄存器，
  `push es` 等既有行的诊断可能变化。缓解：只允许 `FIX_REG_TYPES` 中的类型词，
  不改段寄存器行，补单测覆盖 `mwait ebx,ecx` 等负例。
- **反汇编 Golden 漂移**：
  新增行若不标 `ASMONLY` 会让 `mwait` 解码成三操作数形式。缓解：
  24 行全部标 `ASMONLY`，跑 `test_lang_disasm` 全量确认零变化。
- **生成器角色分配漏改**：`cl` 的「跳过末尾」在生成器、编码器、
  反汇编三处各有一份。缓解：三处同步扩展，
  跑生成器 `--check` 与 `check_insn_tables`，并用矩阵 24 条正例钉住字节。

## 影响

- `tools/gen_insn_tables.py`（类型词、FIXED 校验、
  角色跳过）、`src/lang_asm_encode.c`、
  `src/lang_disasm_render.c`、`tools/insns.dat`、测试与文档。
- 能力键不变（沿用既有 `sse41`/`sha`/`sse3`/`monitorx`/`waitpkg`）。
- 审计 §11 的 24 条「非目标」转为「已补」，reject 110→86（全为 NASM 宽松）。
