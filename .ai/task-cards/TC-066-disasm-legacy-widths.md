---
card_id: TC-066
title: 反汇编器传统映射的尺寸/前缀缺陷清口
level: L2
status: Done
owner: funnyddq
created: 2026-11-20
related_adr: [ADR-0053]
related_task: [P12]
related_inv: [INV-01]
---

# TC-066 反汇编器传统映射的尺寸/前缀缺陷清口

> **L2**：只动 `src/lang_disasm.c` 与测试；不改 `insns.dat`、不改编码路径。
> 判据沿用 ADR-0053 D3（往返：反汇编文本能被 tatum 重新汇编出相同字节）。

## 背景

TC-065 收口后对 `test_lang_asm` 的 3116 条源码做全量往返，**4622 条语句里
133 条不一致**。此前一直记作「残余失败只剩已知非缺陷」，逐条复核后发现
**其中 131 条是真缺陷**，只是被前几轮的分类粒度盖住了。清点（`temp/rt_fails.tsv`）
把它们分成下面十一组（实施中又补出第十二组 G12），全部落在传统映射（首批，
TC-063）里，VEX/EVEX 无涉。

## 缺陷分组（数字为语句条数）

| 组 | 现象（字节 → 现在的解码 → 应为） | 条数 | 根因 |
| --- | --- | --- | --- |
| G1 | `05 2C 01 00 00` → `add ax, 0x12c` + 残渣 → `add eax, 0x12c` | ~57 | 累加器短形式（`{p+5}`/`A8`/`A9`）的固定寄存器操作数（`al`/`ax`/`eax`/`rax`）不参与 `form_width()`，宽度校验被跳过，`ax,imm`（`iw` 恒 2 字节）在 64 位模式下抢先匹配 |
| G2 | `F2 48 0F 2A C0` → `cvtsi2sd xmm0, eax` → `cvtsi2sd xmm0, rax` | ~30 | `REX.W` 没有传播到「按宽度选名字/宽度词」的分支：`cdqe`/`cqo`、`cmpxchg16b`、`xsave64`/`fxsave64`/`fxrstor64`、`popcnt`/`tzcnt`/`crc32`/`movbe`/`rdrand`/`rdseed`、`pextrq`/`pinsrq`、`movq xmm, r64`、`movq mm, r64` |
| G3 | `F3 90` → `rep nop` → `pause`；`F3 A6` → `rep cmpsb` → `repe cmpsb`；`F2 0F 38 F1` → `movbe` → `crc32`；`F3 0F AE E8` → `rep lfence` → `lfence` | ~6 | `F2`/`F3` 既是「重复前缀」又是「强制前缀」：解码时按重复前缀记下、匹配失败也没有回退成强制前缀 |
| G4 | `0F A0` → `push`（无操作数）→ `push fs` | 4 | `0F A0/A1/A8/A9` 的段寄存器 push/pop 没有对应形式，落进「只有助记符」的分支 |
| G5 | `41 50` → `push r8d` → `push r8`；`41 FF 20` → `jmp dword [r8]` → `jmp qword [r8]` | 4 | 64 位模式缺省操作数尺寸是 64（`push`/`pop`/`jmp`/`call`），解码按 32 渲染 |
| G6 | `48 0F B6 00` → `movzx rax, qword [rax]` → `movzx rax, byte [rax]` | 3 | `movzx`/`movsx` 的源宽度词取的是目的宽度，不是形式声明的 `mem_w` |
| G7 | `41 90` → `nop` → `xchg eax, r8d` | 1 | `90` 的 `nop` 判据漏了 `REX.B`（`41 90` 是 `xchg eax, r8d`） |
| G8 | `D9 30` → `fstenv` → `fnstenv` | 2 | x87 的 `FWAIT` 变体与无 `wait` 变体名字反了（`D9 30` 无 `wait`，`9B D9 30` 才带） |
| G9 | `48 0F B4 03` → `lfs rax, qword [rbx]` → `db` | 2 | 长模式下 `lfs`/`lss`/`lds` 没有 64 位目的形式，`REX.W` 应判非法 |
| G10 | `66 0F 3A 14 08 03` → `pextrb dword [rax], xmm1, 0x3` → `pextrb byte [rax], …` | 2 | `pextrb`/`pextrw` 的内存目的宽度词取错（按 GPR 宽度渲染） |
| G11 | `66 9C` → `pushf`（重编 `9C`）→ `pushfw`；`66 90` → `nop`（重编 `90`） | 3 | `0x66` 在 `pushf`/`nop` 这类「无操作数」形式上没有可表达的宽度词 |
| G12 | `0F 20 C0` → `db` → `mov eax, cr0`；`8E C0` → `db` → `mov es, ax`；`0F 02 C3` → `db` → `lar eax, bx` | 19 | 实施中发现的第十二组：`render_reg_or_mem()` 的 `switch (d->kind)` 缺 `cr`/`dr`/`tr`（kind 12/13/14）；`width_ok()` 不认 `N66`；`form_width()` 把 `OPF_NO_SHARE`（`rm16s`）的宽度当形式宽度 |

**固有边界（不修，登记）**：`imul rax, rbx, 7`（`48 69` 被重编择优成 `48 6B`）、
`push sym`（`68` 被择优成 `6A`）共 ~6 条——文本无法表达「必须用长立即数」；
`rip-rel` 1 条、cpu 门控编码二义 1 条（TC-065 已登记）。这 8 条要写进
`design-disassembler.md` §8，让「133」这个数字有交代。

## 实施方案

1. **G1**：`form_width()` 把累加器类固定操作数（`INSN_OP_AL/AX/EAX/RAX`）当
   宽度来源。**不能**把所有固定寄存器都算进去：`cl`（移位计数）与段寄存器
   （`es` 一类）的宽度与操作数尺寸无关，算进去会让 `shl eax, cl`（`w=1`）和
   `push es` 被宽度校验挡掉。
2. **G2/G5**：先定位「宽度是从哪来的」——`compute_widths()` 已经把 `REX.W`
   算进 `c->opsz`，缺的是**渲染侧**没用它：按 `d->reg_w` 取宽度的分支要
   在 `reg_w == 4 && rex_w(c)` 时抬到 8；按宽度选名字的（`cdqe`/`cqo`/
   `cmpxchg16b`/`xsave64`…）要在 `form` 之外看 `REX.W`。逐组核对 `insns.dat`
   里成对的 row 之后再改，不做统一「加 8」。
3. **G3**：`F2`/`F3` 在匹配阶段既当重复前缀、也当强制前缀试两次（第二次以
   「已消费」的形态进候选循环），并让 `pause`/`lfence`/`crc32` 一类强制前缀
   形式优先于重复前缀的渲染。
4. **G4/G7/G8/G9/G10/G11**：逐一在 `FORM` 数据与渲染分支上补齐，每组加
   对应用例。

## 改动清单（白名单）

- `src/lang_disasm.c`
- `tests/unit/test_lang_disasm.c`
- 文档：`design-disassembler.md`（§8 固有边界补 8 条、§7 批次表脚注）、
  `development-status`、`development-log`

## 测试计划

| 组 | 用例 |
| --- | --- |
| G1 | `05`/`25`/`2D`/`3D`/`A9` 在 64 位下的 `eax`/`rax` 两档；`bits 16` 的 `ax` 档；`F3 90` 不退化成 `add ax` |
| G2 | `cdqe`/`cqo`、`cmpxchg16b`、`xsave64`/`fxsave64`、`popcnt`/`tzcnt`/`crc32`/`movbe`/`rdrand`/`rdseed` 的 `REX.W` 与不带 `REX.W` 两向 |
| G3 | `pause`、`repe cmpsb`/`rep movsb`、`lfence`、`crc32 r64` 与 `movbe` 互不串 |
| G4–G11 | 每组 1–2 条，含「应退化成 `db`」的 `REX.W + lfs` |
| 回归 | 全量扫描 3116 条源码，`62`/`C4`/`C5` 的往返不得退化；`test_lang_disasm` 既有 1019 项全绿 |

## 验收

- [ ] 十组各自的最小用例通过，`test_lang_disasm` 断言只增不减
- [ ] 全量扫描的失败数从 133 降到只剩固有边界（≈8 条）
- [ ] 五道文档门禁全绿；Debug/Release 全量 ctest 全绿
- [ ] `tatum` 既有产物字节零变化

## 验收结果

- [x] 十组各自的最小用例通过，`test_lang_disasm` 断言只增不减
  → 实际 **十二组**（新增 G12：特殊寄存器操作数与 `N66`/`OPF_NO_SHARE`），
  断言 1019 → **1455**，全绿。
- [x] 全量扫描的失败数从 133 降到只剩固有边界（≈8 条）
  → **133 → 12**：立即数择优 7、`rip-rel` 4、cpu 门控 1。比预估多 4 条，因为
  `rip-rel` 实际是 4 例而不是 1 例（`mov`/`lock add`/`C7 /0`/`vpshufd` 各一），
  已在 `design-disassembler.md` §8.1 逐类登记。
- [x] 五道文档门禁全绿；Debug/Release 全量 ctest 全绿
  → Debug 245/245、Release 245/245；门禁见提交说明。
- [x] `tatum` 既有产物字节零变化
  → 只动 `src/lang_disasm.c` 与单测；`insns.dat`、编码路径未触碰，
  全量扫描的 `asm_fail` 与收口前同为 3。

## 偏离项

1. **多出第十二组（G12，19 条）**。原分组表里没有它，是实施时对着
   `temp/rt_fails.tsv` 复核出来的：`0F 20`/`0F 21`/`0F 22`/`0F 23`/`0F 24`/`0F 26`
  （`mov cr/dr/tr`）与 `8E`、`arpl`、`lar`/`lsl` 全都整条 `db`。根因三条写进
  卡内 G12 行；`tr0`–`tr2` 不存在，渲染按 `code < 3` 判失败（否则文本汇编器不认）。
2. **`rip-rel` 的数量估计偏低**。计划写 1 条，实际 4 条（`48 8B 05`、`C7 05`、
   `C5 F9 70 05`、`F0 01 05`）。它们都属同一类边界，不进修复范围。
3. **扫描口径在本轮又改了一次**，且这次改的是**判定语义**：`db` 分解能凑回
   原字节，但那等于「没认出来」，现在判失败。不改这条，32 位模式下 `62` 会被
   `db 0x62` + 残渣「凑」过，EVEX 的失败被藏起来（当时读数 ok=2725 bad=11 就是
   这么来的）。
4. **扫描脚本的两处工程加固**（不属产品代码）：子进程 `stdin=DEVNULL` +
   `timeout`（一次跑批因 `tatum` 等 stdin 卡死 30 分钟）；每次运行用
   `tempfile.mkdtemp()` 独占工作目录（两条扫描并行时互踩 `temp/rts.bin`，
   把 `asm_fail` 从 3 抬到 58、`bad` 从 48 抬到 71，看着像大面积回归）。
5. **未修：`8C` 的 32/64 位写出形式**（`mov eax, es` 一类）。数据表只登记了
   `r16/m16, sreg` 一行，属**缺形式**（ADR-0018 D3/D4 已被用户决定推迟，判据
   冻结在 TC-018「推迟项」表），不在本卡（L2 不改 `insns.dat`）范围内。
   反汇编侧的对应表现是 `8C C0` 退成 `db`，与「数据表里没有的编码」同口径。
