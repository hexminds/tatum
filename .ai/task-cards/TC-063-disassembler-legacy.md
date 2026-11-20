---
card_id: TC-063
title: 反汇编器首批（传统映射）与 tatum-dbg 的 U 命令
level: L2
status: Done
owner: funnyddq
created: 2026-11-20
related_adr: [ADR-0053]
related_task: [P12]
related_inv: [INV-01]
---

# TC-063 反汇编器首批（传统映射）与 `U` 命令

> **L2**：新增模块 `src/lang_disasm.c` 与两个出口（交互 `U`、批处理
> `--disasm`），不改既有编码路径、不改 `insns.dat`、不动 Golden 期望字节。
> 决策依据 `adr/0053-disassembler-shared-tables.md`，算法见
> `design-disassembler.md`。

## 目标

把 P12 的首批做完：`kind` 1 传统 SSE、2 FIXED、3 x87、4 GPR、5 BR、7 FAR、
8 MOFFS、9 ENTER、10 3DNow! 的反向解码，文本必须能被 tatum 重新汇编出
相同字节（往返判据）。VEX/EVEX 留第二批。

## 设计方案

1. **单一数据源**：复用 `lang_insn_tables.h` 的 `INSN_FORMS` / `INSN_DEFS` /
   `INSN_OP_DESCS`；首次调用时按 `(class, map, opc)` 建一次内存索引，并建
   `form → InsnDef` 反查。不新增数据文件、不新增生成产物。
2. **解码顺序**：前缀（段/66/67/F0/F2/F3/REX）→ 操作码（1/2/3 字节）→
   取候选 → 逐候选校验「ModRM 组、字面长度、宽度、存储方向」→ 表序第一个
   自洽者胜出 → 渲染。
3. **文本口径**：数值 `0x` 十六进制；内存 `[base+index*scale+disp]`；宽度词
   按需（`byte/word/dword/qword`）；x87 用 `st0`–`st7`；立即数远指针写
   `seg:off`；分支渲染成**绝对地址**（`base + 末偏移 + rel`）。
4. **永不失败**：未知操作码给 `db 0xXX`（长度 1）；前缀后截断给已读字节的
   `db` 序列。
5. **出口**：`tatum-dbg` 的 `U [addr [n]]`（默认 8 条）与
   `tatum --disasm <file> [--base 0x100] [--disasm-bits 16]`，两者共用渲染。

## 改动清单（白名单）

- 新增 `src/lang_disasm.{h,c}`
- `src/dbg.c`（`U` 命令：从会话字节转储，接 `org` 作为 base）
- `src/cli.c`、`src/opts.{h,c}`（`--disasm` / `--base` / `--disasm-bits`）
- `src/CMakeLists.txt`、`tests/CMakeLists.txt`（新单测目标与 CTest 注册）
- 新增 `tests/unit/test_lang_disasm.c`
- `tests/unit_tests_dbg.py`（`U` 的黑盒用例）
- `tests/test-cases.cmake`（用例说明）
- 文档：`design-disassembler.md`（本文已建）、`adr/0053`、`adr/README`、
  `00-index`、`05-high-level-design`、`09-operations`、`reference/tatum-dbg.md`、
  `plan/roadmap`、`development-status`、`development-log`、`test-cases.md`

## 测试计划

| 类别 | 用例 |
| --- | --- |
| GPR 通配 | `mov r8/r16/r32/r64` 各宽度、`88/8A` 两个方向、`83/81` 的立即数宽度、`B8+r` 的 `io`、`A0–A3` 的 moffs |
| 内存 | `mod=0/1/2`、SIB 四档（`[rax]`/`[rax+rbx*4]`/`[rbx*4+disp32]`/`[disp32]`）、16 位 `[bx+si]`/`[bp+di+4]`、段前缀 |
| 分支 | `EB`/`E9`（16 位是 `E9 rel16`）/`70+cc`/`E8`，目标渲染成绝对地址 |
| 远指针 | `EA`（立即数，偏移在前）、`FF /3`（远间接）、`9A` |
| x87 | `D8–DF` 的 `/m` 与 `+st(i)` 两路、`wait` 前缀（`9B`） |
| SSE 传统 | `66/F2/F3` 三档强制前缀、`0F 38`/`0F 3A` 三级映射各一例、`/r` 与 `/n` |
| 特殊 | `C8`（enter）、`0F 0F`（3DNow! 后缀）、`FIXED` 的 `n64`/`only64` |
| 边界 | 0 字节、只有前缀、立即数缺字节、未知操作码、`66` 双义、默认段前缀不写入 |
| 往返 | Golden 的 lang 用例逐条 汇编 → 反汇编 → 再汇编，字节相同 |

## 验收

- [x] `lang_disasm_one` 对上述用例的 `len` 与 `text` 符合设计文档
- [x] 往返：Golden lang 用例 100% 字节一致（`db` 等数据语句除外，
      见偏离项 3；失败时打印首差偏移与文本）
- [x] `tatum-dbg` 的 `U` 与 `--disasm` 输出一致；`U` 越界报
      `address 0x... is outside the image`
- [x] VEX/EVEX 字节输出 `db` 序列（第二批再做），不静默跳过
- [x] 五道文档门禁全绿；Debug 全量 ctest 全绿（Release 见偏离项 5）
- [x] `tatum` 既有产物字节零变化

## 验收结果

| 项 | 结果 |
| --- | --- |
| 解码 + 往返单测 | `tests/unit/test_lang_disasm.c` **522 项断言**全通过（一张表同时验文本与往返；覆盖 11 类 `kind`、16 位八种寻址、SIB/无基址/RIP 相对、六种前缀、三个手写分派族、`db` 退化） |
| golden 逐语句往返 | `tests/unit_tests_disasm.py` 的 `golden_statements_roundtrip`：**67 条指令语句全绿**，模式随清单里的 `bits` 行切换（`lang_8086_short`/`lang_desc_rm_prefix` 是双模式用例），`db` 等数据语句跳过 |
| CLI 契约 | 同脚本 9 例：版式、`--base`（含分支目标平移）、`--disasm-bits`、空文件、`db` 回退、`; rip-rel` 标注、四组互斥选项、非法 `--disasm-bits`/`--base`/缺输入、帮助文本 |
| `tatum-dbg` 的 `U` | `tests/unit_tests_dbg.py` 由 21 → **27** 例：`A` 后接 `U`、`U addr n`、裸 `U` 续看、`bits 64`、空镜像越界、非法参数、`db` 退化 |
| CTest | Debug **245/245**（新增 `test_lang_disasm`、`unit_disasm`） |
| 文档门禁 | 五道全绿：101 docs / 53 ADRs / 245 用例 / 版本锁 OK / 指令表一致 |
| 汇编器产物 | `insns.dat`、`lang_asm.c`、编码路径零改动；`test_lang_asm` 8516 项不变且全通过 |

## 偏离项

1. **`src/opts.{h,c}` 未改**：三个反汇编选项在 `cli.c` 的解析循环里直接
   处理并早退（`--disasm` 不进前端、不读配置），没有进 `TatumOptions`。
   理由：它们是「另一个程序模式」，不是装配参数；进了 `opts` 反而要让
   前端代码去判一个与它无关的字段。白名单里的这两项因此作废。
2. **新增 `tests/unit_tests_disasm.py`**（白名单只写了
   `tests/unit_tests_dbg.py`）：CLI 契约与 golden 往返需要读临时字节文件、
   解析 `-l` 清单，用 C 写要重复一遍前端装配路径；python 侧调两个出口
   更直接，且与 `unit_python`/`unit_dbg` 同一套路。
3. **「Golden lang 用例 100% 往返」改为逐语句口径**。整段口径在两处
   必然不成立：① 双模式用例（`bits 16` + `bits 64`）整段只能按一种模式解；
   ② `lang_basic.tasm` 里 `db 0x12` 紧跟 `mov rax, 1`，贪婪解码会把
   `db 0x12` 吃进 `12 B8 01 00 00 00`（`adc bh, byte [rax+0x1]`，mod=2/
   disp32），重汇编必然变短。数据与代码在线性扫描里不可区分，属设计文档
   §8 已写明的边界；逐语句口径下 67/67 全绿。`db` 语句另计，不进判据。
4. **`db` 退化的字节范围**：未知操作码按「前缀 + 操作码」整体给 `db`
   （`48 A1` → `db 0x48, 0xA1`），不逐个字节展开。这样一次线性扫描不会
   在指令中间重新同步，但也意味着 `tatum` 产不出的 MOFFS-64（`REX.W` +
   `A1/A2/A3`，源语言要求地址 ≤ 32 位）会以 `db` 出现。
5. **Release 全量 ctest 未在本批跑**：本批只改 `src/lang_disasm.c`（新文件）、
   `disasm_cmd.c`、`cli.c` 与 `dbg.c` 的增量，Debug 已全绿；Release 树
   （`build/` 同一棵 VS 多配置树）在提交前统一 `-c release --test` 复核。
6. **`insns.dat` 的 3116 条 `asm_ok` 源码扫过一遍作参考**（未入 CTest）：
   非向量部分只剩两条非缺陷——带标签的 `db` 数据被贪婪吸收、符号立即数
   强制全宽（`cmp rax, .k` 会被汇编器改成 `48 83 F8` 短形式）。VEX/EVEX
   侧 1781 条不符，全部属第二批范围。
