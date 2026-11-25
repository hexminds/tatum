---
title: MASM 指令匹配模型考察（VS 2026 / 14.51）
doc_id: COMPARE-MASM-MATCHING
version: 0.4
status: Draft
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: false
---

# MASM 的指令匹配模型：二进制取证与三方对拍

> **本文件是对比分析报告，不是行为事实的权威来源。** 与
> [`../design-insn-tables.md`](../design-insn-tables.md)、
> [`../syntax-v0.1.md`](../syntax-v0.1.md)、[`../development-status.md`](../development-status.md)
> 冲突时以那几份为准。本文只回答「MASM 怎么做的、哪些值得抄」，**落地决策
> 不在本文**（按 ADR-0008，需另立 ADR 与任务卡）。
>
> **取证条件与本仓前一份 NASM 报告不同**：MASM **没有公开源码**，VS 只发
> 二进制。因此本文不引源码，只走三条可复现的证据路径：① 从
> `ml64.exe` 里提取**诊断串表**（错误分类学 = 判据阶段的镜像）；
> ② 逐条**行为探针**（真汇编、读 COFF `.text` 原始字节）；
> ③ **三方对拍**（MASM / NASM 3.02 / Tatum 同一语句）。§8 给全部命令。

## 0. 这份报告回答什么

承接 [`nasm-matching-model-2026-11.md`](./nasm-matching-model-2026-11.md) 与
ADR-0054 的争论：指令匹配要不要拆「硬性过滤 → 匹配评分 → 编码决策」，以及
「两个模板同分且不可证等价时该报歧义还是取首匹配」。前一份报告证明 NASM 是
**首匹配**（评分是死枚举）；这一份看**第三家的答案**，重点三问：

1. MASM 有没有候选评分 / 歧义裁决？
2. 它怎么处理「操作数宽度没写」这一类必然歧义的输入？
3. 它的错误分类学对 Tatum 的 `MATCH_KIND`/`MATCH_WIDTH` 有没有可借之处？

## 1. 结论（先给判断）

1. **MASM 既不评分，也不报歧义——它把决定权推回源码。** 里面对应的诊断是
   `A2023 instruction operand must have size`：宽度定不下来就拒绝汇编，
   而不是在候选里挑一个。**这是第三种消除歧义的手段**，与前两份报告里的
   「人工行序（Tatum）」「尺寸求交 + 唯一性（NASM）」并列。

2. **代价与收益都很清楚**：它只需要判「宽度定了没有」（一个布尔），不需要
   证明「两个候选等价」（那是 ADR-0054 里估 100–150 行的 silent 试编）。
   代价是**拒收大量今天 Tatum / NASM 能编的写法**（`call [rax]`、
   `inc [rax]`、`mov [rax], 1`、`fld [rax]`、`setz [rax]` 全部报错）。

3. **三家对「裸内存」是三种不同答案**（§5）：`call [rax]` MASM 报错 /
   NASM `FF 10` / Tatum `FF 10`；`inc [rax]` MASM 报错 / NASM **`FE 00`（byte！）**
   / Tatum 报错。**没有一家是对的或错的，这是口径差异**——所以任何「与外部
   汇编器逐字节对拍」的基线都必须**按家分开**，不能混用。

4. **等价编码真实存在，且三家各选各的**：`mov eax, ebx` MASM 发 `8B C3`、
   NASM / Tatum 发 `89 D8`（等长、同语义，方向位相反）；`mov rax, es`
   MASM 发 `48 8C C0`、NASM 发 `8C C0`（后者被 iced 解成 `mov eax, es`，
   但写寄存器时结果相同）。**这几个格子就是 ADR-0054 说的 `equivalent`
   类别**——判据只能是语义（iced 代码名）或各家自己的基线，**不能是跨家字节**。

5. **可借的是诊断分级，不是匹配算法**。MASM 的 34 条 `instruction/operand`
   消息分成三层（类型门 → 尺寸门 → 编码门，§3），正好对上 Tatum 现在挤在
   四个布尔里的 `best_pos`/`feat_full`/`imm_blocked`/`bcst_mismatch`。
   把匹配结果升级成分级错误码，是**不动编码路径**的纯收益。

## 2. 取证条件

| 项 | 值 |
| --- | --- |
| 工具 | `ml64.exe`，`Microsoft (R) Macro Assembler (x64) Version 14.51.36260.0` |
| 路径 | `C:\Program Files\Microsoft Visual Studio\18\Enterprise\VC\Tools\MSVC\14.51.36231\bin\Hostx64\x64\ml64.exe` |
| 大小 | 752,016 字节（单文件，指令表与诊断串都内嵌） |
| 源码 | **无**。VS 2026 只发二进制，微软从未公开 MASM 源码 |
| 对照物 | NASM 3.02（`~/AppData/Local/Programs/NASM/`）、Tatum `build/bin/Release`（`--frontend lang -f bin`） |
| 解码裁定 | `iced-x86`（`~/AppData/Local/Programs/Python/Python315`） |

**Git Bash 里跑 `ml64` 必须加 `MSYS2_ARG_CONV_EXCL='*'`**：MSYS 会把 `/c`
当成路径改写成 `C:/`，于是 `ml64 /c x.asm` 变成「打开文件 C:/」，
报 `fatal error A1000:cannot open file : C:/`。这个坑会浪费半小时。

## 3. 诊断串表：MASM 的错误分类学

`ml64.exe` 里的字符串是 UTF-16LE（ASCII 扫是空的）。提取后与
`instruction`/`operand` 相关的共 **34 条**，按语义可以整齐地分成三段：

**第一段 · 类型门**（谁不能出现在哪个位置）

```
byte register cannot be first operand
word register cannot be first operand
special register cannot be first operand
coprocessor register cannot be first operand
operand must be a memory expression
memory operand not allowed in context
immediate operand not allowed
operands must be in same segment
operands have different frames
```

**第二段 · 尺寸门**（这一层就是假说中的「第二阶段」）

```
instruction operand must have size          <- A2023，歧义的主要出口
instruction operands must be the same size  <- A2022，两个操作数互相矛盾
invalid operand size for instruction
```

**第三段 · 编码门 / 门控**

```
invalid instruction operands                <- A2070，前面都过了但组合不成一条
instruction prefix not allowed
instruction or register not accepted in current CPU mode
instruction form requires 80386/486
instruction does not allow NEAR/FAR indirect addressing
instruction does not allow FAR direct addressing
too many operands to instruction
no operands allowed for this instruction
EGPRs (r16-r31) are not supported for this instruction
```

**关键事实**：整张表里**没有** `ambiguous`、`multiple matches`、`best match`、
`score` 一类字样，也没有「请用 xxx 显式指定」之外的消歧提示。也就是说，
MASM 的可观测行为里**不存在「多个候选都合法，选一个」这一步**——它在
第二段就要求源码把尺寸说清楚。

> 反过来，`A2022` 与 `A2023` 的分工也很说明问题：**缺信息**（尺寸没给）
> 与**信息矛盾**（`dword ptr` 对 16 位的 `sreg`）用两条不同诊断，正是
> 分层判定留下的痕迹。

## 4. 行为探针（一）：什么时候它拒绝

`_TEXT SEGMENT` 包一条语句，`ml64 /c`，直接读 COFF `.text`（节名
`.text$mn`，**不是** `.text`；清单 `/Fl` 会把立即数按一个字段显示成
`000003E8`，不能逐字节读）。

| 语句 | MASM 14.51 | 说明 |
| --- | --- | --- |
| `push [rax]` | `FF 30` | 唯一一类自带默认宽度的：模式尺寸 |
| `pop [rax]` | `8F 00` | 同上 |
| `call [rax]` | `A2023` | 间接调用不给默认 |
| `jmp [rax]` | `A2023` | |
| `inc [rax]` / `neg [rax]` / `not [rax]` / `mul [rax]` | `A2023` | GPR 族裸内存一律不猜 |
| `add [rax], 1` / `and [rax], 1` / `test [rax], 1` | `A2070` | 立即数也不提供宽度 |
| `mov [rax], 1` | `A2070` | |
| `shl [rax], 1` | `A2023` | 连 `1` 都不算宽度来源 |
| `setz [rax]` | `A2023` | 明明只有 byte 一种，仍要求显式 |
| `fld [rax]` / `fstp [rax]` / `fadd [rax]` / `fild [rax]` | `A2023` | x87 不猜 |
| `movq xmm0, [rax]` / `movd xmm0, [rax]` | `A2070` | |
| `vpmovsxbw xmm0, [rax]` / `vmovdqu ymm0, [rax]` | `A2070` | |
| `movsxd rax, [rbx]` | `A2070` | 要写 `dword ptr` |
| `push dword ptr [rax]` | `A2070` | 64 位模式没有 32 位 push |

## 5. 行为探针（二）：什么时候它愿意推断

| 语句 | MASM 14.51 | 依据 |
| --- | --- | --- |
| `mov [rax], eax` | `89 00` | 源寄存器给宽度 |
| `mov [rax], ax` | `66 89 00` | 同上 |
| `mov [rax], es` | `8C 00` | sreg 的固有宽度 |
| `mov [rax], ds` / `mov [rax], fs` | `8C 18` / `8C 20` | 同上 |
| `mov eax, dword ptr [rbx]` / `mov eax, [rbx]` | `8B 03` / `8B 03` | 目的寄存器给宽度 |
| `mov al, [rbx]` | `8A 03` | 同上 |
| `movups xmm0, [rax]` | `0F 10 00` | 该助记符只有一种内存宽度 |
| `vaddps zmm0, zmm1, [rax]` | `62 F1 74 48 58 00` | EVEX 三操作数，宽度唯一 |
| `cmpxchg [rax], eax` | `0F B1 00` | 第二操作数给宽度 |
| `xchg [rax], eax` | `87 00` | 同上 |
| `mov ax, es` / `mov eax, es` / `mov rax, es` | `66 8C C0` / `8C C0` / `48 8C C0` | 源 sreg + 目的宽度 |
| `mov es, ax` / `mov es, eax` / `mov es, rax` | `66 8E C0` / `8E C0` / `48 8E C0` | 目的 sreg，源宽度可任意 |
| `mov es, word ptr [rax]` | `8E 00` | |
| `mov word ptr [rax], es` / `mov [rax], es` | `8C 00` / `8C 00` | 见 §7 的 iced 裁定 |
| `mov dword ptr [rax], es` / `mov qword ptr [rax], es` | `A2022` / `A2022` | 与 sreg 的 16 位矛盾 |
| `mov al, es` | `A2070` | 8 位目的装不下 sreg |

**规则归纳**：宽度**只能**来自「已定型的另一个操作数」或「该助记符唯一
的内存形式」；`push`/`pop` 靠模式默认；其余一律 `A2023`。**「猜一个最像的」
这件事在 MASM 里不存在。**

## 6. 三方对拍（MASM / NASM 3.02 / Tatum）

`←` 表示三家字节一致。

| 用例 | MASM 14.51 | NASM 3.02 | Tatum |
| --- | --- | --- | --- |
| `push [rax]` | `FF 30` | `FF 30` | `FF 30` ← |
| `pop [rax]` | `8F 00` | `8F 00` | `8F 00` ← |
| `call [rax]` | `A2023` | `FF 10` | `FF 10` |
| `inc [rax]` | `A2023` | **`FE 00`** | `operand size required` |
| `mov [rax], es` | `8C 00` | `8C 00` | `66 8C 00` |
| `mov word [rax], es` | `8C 00` | `8C 00` | `66 8C 00` |
| `mov dword [rax], es` | `A2022` | `invalid operand sizes` | `8C 00` |
| `mov ax, es` | `66 8C C0` | `66 8C C0` | `66 8C C0` ← |
| `mov eax, es` | `8C C0` | `8C C0` | `8C C0` ← |
| `mov rax, es` | `48 8C C0` | `8C C0` | `48 8C C0` |
| `mov es, eax` | `8E C0` | `8E C0` | `8E C0` ← |
| `mov es, rax` | `48 8E C0` | `8E C0` | `8E C0` |
| `add rax, 6` | `48 83 C0 06` | `48 83 C0 06` | `48 83 C0 06` ← |
| `add rax, 1000` | `48 05 E8 03 00 00` | 同 | 同 ← |
| `push 1000` | `68 E8 03 00 00` | 同 | 同 ← |
| `push 128` | `68 80 00 00 00` | 同 | 同 ← |
| `push 0FFFFFFFFh` | `6A FF` | `6A FF`（有 warning） | `6A FF` ← |
| `and rax, 255` | `48 25 FF 00 00 00` | 同 | 同 ← |
| `and eax, 0FFFFFFFFh` | `83 E0 FF` | 同 | 同 ← |
| `imul rax, rbx, 1000` | `48 69 C3 E8 03 00 00` | 同 | 同 ← |
| `mov eax, 1` | `B8 01 00 00 00` | 同 | 同 ← |
| `test al, 1` | `A8 01` | 同 | 同 ← |
| `xchg eax, ecx` | `91` | `91` | `91` ← |
| `mov eax, ebx` | **`8B C3`** | `89 D8` | `89 D8` |
| `movups xmm0, [rax]` | `0F 10 00` | 同 | 同 ← |
| `vpmovsxbw xmm0, qword [rax]` | `C4 E2 79 20 00` | 同 | 同 ← |
| `vpmovsxbw xmm0, [rax]` | `A2070` | `C4 E2 79 20 00` | `C4 E2 79 20 00` |
| `vaddps zmm0, zmm1, [rax]` | `62 F1 74 48 58 00` | 同 | 同 ← |

三条值得单独说的：

- **`mov eax, ebx`**：MASM 选 `8B`（reg ← r/m，目的在 ModRM.reg），
  NASM / Tatum 选 `89`（r/m ← reg）。等长、同语义。**这是 MASM 唯一
  可观测到的「编码偏好」**，方向与 `xor eax, eax` → `33 C0`、
  `xchg eax, ecx` → `91` 一致：能省字节就省，省不了就选 reg 在 reg 侧。
- **`inc [rax]`**：NASM 发 `FE 00`（`inc byte ptr [rax]`，iced 确认
  `mem_size=1`）——**NASM 对裸内存的默认是 byte**，这是三家差异最大的一格。
- **`push 0FFFFFFFFh`**：三家都折成 `6A FF`（按 -1 处理，取 imm8）。
  值域判据是「有符号可容纳」，不是「类型宽度」，三家一致。

## 7. 8C/8E 的「等价编码」：一个活样本

这一族正好同时命中三件事：ADR-0018 的老账、ADR-0054 的 `equivalent`
类别、以及「跨家字节对拍不可用」。用 iced 裁定：

| 字节 | iced 代码名 | 语义 |
| --- | --- | --- |
| `8C 00` | `MOV_R32M16_SREG` | 内存侧 **16 位**访问（`M16`），若目的是寄存器则写 32 位（零扩展） |
| `66 8C 00` | `MOV_RM16_SREG` | 内存侧 16 位、寄存器侧 16 位 |
| `48 8C C0` | `MOV_R64M16_SREG` | 寄存器侧 64 位 |
| `8C C0` | `MOV_R32M16_SREG` | = `mov eax, es` |
| `48 8E C0` / `8E C0` | `MOV_SREG_R64M16` / `_R32M16` | 只读源低 16 位，两种同语义 |

结论：**`8C 00` 与 `66 8C 00` 写内存都是 2 字节**，差别只在「目的若是
寄存器，写 16 位还是 32 位」。所以

- Tatum 发 `66 8C 00`（`word` 形式）是**精确**的，只是比 MASM/NASM 多一字节；
- Tatum 接受 `mov dword [rax], es` / `mov qword [rax], es` 并给 `8C 00` /
  `48 8C 00`，MASM/NASM 都拒收——**这不是「无歧义的放宽」，是谎报宽度**：
  三条编码的内存侧都是 2 字节（`memory_size = 2`），`dword` / `qword` 标注
  不生效。已登记 BUG-023（2026-11-20）；
- `mov rax, es` 处 NASM 掉 `REX.W`（`8C C0`），因为对寄存器目的而言零扩展
  结果相同；MASM 与 Tatum 都保留。

**这三个格子正好是 ADR-0054 `equivalent` 类的三个实例**：语义相同、字节不同、
各家自选。反过来说：**任何「拿 MASM 当逐字节基线」的做法都会在这几格假红。**

## 8. 与 NASM / Tatum 的模型对照

| 维度 | Tatum（现状） | NASM 3.02 | MASM 14.51 |
| --- | --- | --- | --- |
| 候选表示 | 数据表 `insns.dat`，按行序 | 模板链，按行序 | 内部指令表（不可见） |
| 消除歧义的手段 | **人工行序 + 注释契约** | 尺寸求交 `smsize &= isize[i]` + `is_power2` 唯一性 | **要求源码显式**（`A2023`） |
| 多候选同分 | 取首匹配（隐式） | 取首匹配（`if (m > merr)`） | **不存在这一步**（定不下来就报错） |
| 宽度默认来源 | 类型词 `mem_w`（0 共享 / -1 随 L / -2 不限） | `isize[]` 交出来的唯一尺寸 | 另一个操作数 / 助记符唯一性 / `push`·`pop` 模式默认 |
| 等价编码偏好 | 未定义（跟 NASM 走） | `89` 方向、`8C C0` 掉 REX.W | `8B` 方向、保留 REX.W |
| 诊断粒度 | 4 个布尔 → 一条消息 | 12 个 `MERR_*` 分类码 | 34 条消息、分三段 |
| 歧义可观测性 | 静默（靠 golden 兜） | 静默（`merr` 严格大于） | **显式拒绝** |

一句话：**三者都在「不让机器猜」这条线上，但手段的成本不同**——
Tatum 靠人守行序（便宜但会漏），NASM 靠尺寸求交（要数据带规格），
MASM 靠拒收（最便宜，代价是表达能力）。

## 9. 对 Tatum 的判据（状态：部分已落地）

> **2026-11-20 更新**：本节五条建议已逐条处置，落地位置：
>
> | 条 | 结论 | 落点 |
> | --- | --- | --- |
> | 1 真多解报错 / 宽度唯一不强制标注 | 采纳 | ADR-0054 **D7** |
> | 2 诊断分级 | **最小版已落地**（宽度冲突优先），完整版另卡 | ADR-0054 §8、TC-068 |
> | 3 `equivalent` 判据 | **原「同一 iced 码」已撤回**，改为语义级 + 手册形式表 | ADR-0054 §9 的 0.5 条 |
> | 4 见证套件加三格 | 已落地 | `test_lang_asm.c`「宽度默认的见证套件」 |
> | 5 跨家基线分家 | 维持现状（本文 §6 即 MASM 白名单起点） | `nasm_diff.py` 不变 |
>
> 下文的建议正文保留原样（含已撤回的措辞），便于追溯当时的推理。

1. **不采纳「MASM 式要求显式」作为默认口径，但理由要换掉**。原先写的是
   「与『宁宽勿窄』的既有口径矛盾」——那是 TC-067 开发日志里的一句措辞，
   **不是**本仓任何 ADR / 需求 / 流程文档定的原则（2026-11-20 全仓复查：
   仅三处出现，全是本轮自述），不能当判据。站得住的理由是这个拒收集合
   里混了两种东西：
   - `inc [rax]` / `add [rax], 1` / `mov [rax], 1`：**真多解**
     （`FE 00` / `FF 00` / `48 FF 00` 都合法），拒收是对的，Tatum 今天
     也拒收——这一格三家里只有 NASM 悄悄选了最窄的 `FE 00`；
   - `call [rax]` / `jmp [rax]` / `setz [rax]` / `fld [rax]`：长模式下宽度
     **唯一**（`FF /2` 只有 `r/m64`、`setz` 只有 `m8`），再要求显式标注
     不消除任何歧义，只是少一种写法；而 MASM 自己也不一致（`push [rax]`
     同样由模式定宽，它却收）。

   所以本条的正确表述是：**「真多解必须报错」采纳，「宽度唯一也强行要标注」
   不采纳**；后者属语法风格，不是正确性。
2. **采纳「诊断分级」**。把 `match_insn_op` 的返回值从
   `MATCH_OK / MATCH_KIND / MATCH_WIDTH` 扩成三段：类型不匹配、宽度不可定、
   宽度冲突、能力门控、立即数值域 —— 对应 MASM 的前两段。这是纯诊断收益，
   不动任何一个字节（ADR-0054 §6 的 S2 可以并进去）。
3. ~~**ADR-0054 的 `equivalent` 类别有了现成的判定口径**：**看 iced 代码名**
   ……真正的 `equivalent` 应当要求**同一 iced 码**。~~

   **已撤回（2026-11-20，ADR-0054 0.5）**，两处错：① `mov eax, ebx` 的
   `8B C3` 是 `MOV_R32_RM32`、`89 D8` 是 `MOV_RM32_R32`，**不是同一 iced
   码**——按原判据这对公认的等价编码会被判成不等价；② iced 是实现不是
   规范，其 `Code` 枚举粒度由 Decoder 分派决定（比手册形式行更细），
   `memory_size` 是注解字段。它在本仓还自相矛盾过一次（`8C 00` 的码名带
   32、`memory_size` 却是 2，ADR-0018 §1.2）。
   现行判据是**语义级 + 手册形式表**，层级见 ADR-0054 §9 的 0.5 条；
   iced 只保留「交叉检查」位。
4. **见证套件（ADR-0054 D2）要加三格**：`mov word [rax], es`、
   `mov dword [rax], es`、`mov eax, ebx` —— 前者锁住 `66` 的归属，后者锁住
   方向位。理由是这三格**三家各不相同**，一旦有人按 MASM/NASM 的字节去
   「修正」Tatum，只有 golden 能挡住。
5. **跨家对拍基线必须按家分开**（本仓已有 `nasm_diff.py`）。本文 §6 的表
   可以直接作为「与 MASM 对拍时的已知差异白名单」的起点。

## 10. 顺带发现的两件事（不在本轮范围）

- **ml64 14.51 已经吃 APX**：`add r16, r17` = `D5 58 03 C1`、
  `push r16` = `D5 10 50`（`D5` 是 REX2 前缀）。诊断串里也有
  `EGPRs (r16-r31) are not supported for this instruction`——说明它按指导偶
  支持，只是部分形式不支持。Tatum 侧尚无 APX，属路线图议题。
- **MASM 对「哪些形式接受裸内存」是逐形式的**，且不一致：
  `movups xmm0, [rax]` 接受，`movq xmm0, [rax]` 不接受；
  `vaddps zmm0, zmm1, [rax]` 接受，`vpmovsxbw xmm0, [rax]` 不接受。
  这条正好印证 ADR-0054 否决「静态交集模型」的判断：**连厂商自己的实现
  都是逐形式手工决定，没有一条能自动推出的通用规则。**

## 11. 复现方法

```bash
cd /c/Users/marcv/src/hexminds/tatum

# 1) 诊断串表（UTF-16LE；ASCII 扫是空的）
python - <<'PY'
import re
p = (r"C:\Program Files\Microsoft Visual Studio\18\Enterprise\VC\Tools\MSVC"
     r"\14.51.36231\bin\Hostx64\x64\ml64.exe")
s = re.findall(rb'(?:[\x20-\x7e]\x00){6,}', open(p,'rb').read())
for t in (x.decode('utf-16-le') for x in s):
    if 'operand' in t.lower() or 'instruction' in t.lower(): print(t)
PY
# 预期：34 条，无 ambiguous / score 字样

# 2) 行为探针：脚本已转正到 tools/probes/（masm_probe.py 覆盖裸内存/段寄存器/
#    x87·SSE·movq 的推断边界，threeway_insn.py 做三方对拍），只写 temp/probes/，
#    不进 CTest。结果见 §4/§5/§6；下面是等价的最小手工命令。

# 3) 手工跑一条（Git Bash 必须加 MSYS2_ARG_CONV_EXCL）
ML="/c/Program Files/Microsoft Visual Studio/18/Enterprise/VC/Tools/MSVC/14.51.36231/bin/Hostx64/x64/ml64.exe"
printf '_TEXT SEGMENT\n    inc [rax]\n_TEXT ENDS\nEND\n' > temp/masm/a.asm
MSYS2_ARG_CONV_EXCL='*' "$ML" /c /nologo /Fotemp/masm/a.obj temp/masm/a.asm
# 预期：error A2023:instruction operand must have size

# 4) iced 裁定某条 8C/8E 的语义
~/AppData/Local/Programs/Python/Python315/python.exe -c "
import iced_x86
i=iced_x86.Decoder(64, bytes.fromhex('8C00')).decode()
codes={v:k for k,v in vars(iced_x86.Code).items() if isinstance(v,int)}
print(codes[int(i.code)], i, i.memory_size)"
```

## 12. 更新规则

- 上游换 MASM 大版本（14.51 → 更高）后，§3 的 34 条与 §4/§5 的探针结果
  必须重跑；诊断文案变动意味着判据层有改动。
- 若 MASM 日后引入显式歧义诊断（出现 `ambiguous` 一类串），§1 第 1 条与
  §9 的取舍必须重写。
- 本文的数字只对 `14.51.36260.0` 成立，**不要**把 §6 的对照表当跨版本事实。
