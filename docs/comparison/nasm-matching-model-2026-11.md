---
title: NASM 指令匹配模型调研（2026-11）
doc_id: COMPARE-NASM-MATCHING
version: 0.2
status: Draft
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: false
---

# NASM 的指令匹配模型：源码调研与「匹配 / 择优」分层的判据

> **本文件是对比分析报告，不是行为事实的权威来源。** 与
> [`../design-insn-tables.md`](../design-insn-tables.md)、
> [`../syntax-v0.1.md`](../syntax-v0.1.md)、[`../development-status.md`](../development-status.md)
> 冲突时以那几份为准。本文只回答「NASM 怎么做的、哪些值得抄」，**落地决策
> 不在本文**（按 ADR-0008，需另立 ADR 与任务卡）。
>
> **源码出处**：本地检出 `~/github/netwide-assembler/nasm`，`HEAD` =
> `fbdc88565`（`git describe` = `nasm-3.02-50-gfbdc88565`）。引用的两份文件
> 为 `asm/assemble.c`（**4169 行**，
> sha256 `2e24b69b…f809d2a`）与 `x86/insns.dat`（**6005 行**，
> sha256 `33428b74…cff3d4`）。文中行号即该检出中的行号；上游改动后行号会
> 漂移，§7 给了**可直接跑的 `git` 检索式**——按检索式复查比按行号可靠。

## 0. 这份报告回答什么

起因：有人建议把指令匹配拆成「硬性过滤 → 匹配评分 → 编码决策」三阶段，
并加入一条规则「两个模板评分相同且无法证明等价时报歧义」。本文用源码回答
三个问题：

| 问题 | 结论落在 |
| --- | --- |
| NASM 实际怎么选模板？有没有评分？ | §1、§2 |
| NASM 的「顺序契约」靠什么维持？ | §3 |
| 把「匹配正确性」与「编码偏好」分成两层，NASM 有无先例、有无反面教训？ | §2.5、§6 |

**不在范围**：逐条语法的对拍（见 [`../syntax-v0.1.md`](../syntax-v0.1.md)）、
功能差距清单（见 [`nasm-gap-analysis-2026-11.md`](./nasm-gap-analysis-2026-11.md)）。

## 1. 结论（先给判断）

1. **NASM 名义上有评分，实际是死代码，而且是「删掉了能用的、留下了没接上的」。**
   `MOK_FUZZY1`…`MOK_FUZZY8` 在 `assemble.c` 中只出现于枚举定义（第 56–66 行），
   全文件零处 `return MOK_FUZZY*`。`git log -S MOK_FUZZY` 显示这些名字只被
   一次提交碰过（`c9457d42a`，2024-08），那次提交删掉了原来那段**真在工作的**
   模糊回退（尺寸缺失时推断尺寸再重试），换上一套从未赋值的刻度（§2.3）。
2. **实际行为 = 表里第一个完全匹配者胜出。** `matches()` 只返回 `MERR_*` 或
   `MOK_GOOD`（全有或全无）；`find_match()`（第 2932 行起）的比较是
   `if (m > merr)`——**严格大于**，先到的匹配不会被同分者替换，且一旦
   `MOK_GOOD` 立即 `break`。
3. **NASM 真正的强项不是评分，是「尺寸约束求交 + 唯一性判定」。**
   `smsize = msize_mask` 之后逐操作数 `smsize &= isize[i]`，收尾要求
   `is_power2(smsize)`：交集为空报 `MERR_OPSIZEMISMATCH`，**不唯一**报
   `MERR_OPSIZEMISSING`。这就是「同分不许悄悄取首匹配」的真身——只不过它
   作用在**操作数尺寸**维度，不在模板维度。
4. **行序契约靠注释人工维护，没有任何生成器校验。** `insns.dat` 用
   「must」「must be the last」的口气写了至少六处行序规定（第 22、286、340、
   1011、1259、1577 行），而且**多数是为反汇编的表遍历服务**，不是为编码。
5. **NASM 把编码决策塞进了匹配层，并自认是 hack。** `jmp_match()` 的原文
   注释是 `/* This is a real hack. The jcc8 or jmp8 byte code must come
   first. */`；rel8 是否可用取决于 `delta` 与 `calcsize_speculative()`
   （复制指令、压住错误栈试算长度），第一趟对未知符号「乐观地」直接
   `return MOK_GOOD`。这是「匹配与编码不分开」的**成本实证**。
6. **长度优化是文件级多趟，与模板选择解耦。** `-Ox` 的定义是
   「minimize branch offsets and signed immediate bytes, overriding size
   specification unless the `strict` keyword has been used」；单条指令级
   **没有**「试编所有候选取最短」。

一句话：该抄的是**求交、唯一性判定、分级错误码、择优与匹配解耦**；不该抄的是
**评分**——它在 NASM 里是一段没人验证的预留枚举，抄过来等于给本仓加一套
没有参照实现的打分层。

## 2. 源码证据

### 2.1 `matches()`：返回分类错误码，不返回分数

`assemble.c` 第 2996 行起的定义是
`static enum match_result matches(...)`，返回值的枚举（第 24–67 行）自带排序语义：

```c
enum match_result {
    /*
     * Matching errors. These should be sorted so that more specific
     * errors (higher priority) come later in the sequence.
     */
    MERR_INVALOP,
    MERR_OPSIZEINVAL,
    ...
    MERR_WRONGIMM,
    /*
     * Matching successes in decreasing order of fuzziness;
     * the fuzziness factor amounts to the factors (normally
     * operands) fuzzed.
     */
    MOK_FIRST,    /* First successful anything */
    MOK_FUZZY8,
    MOK_FUZZY7,   /* Matching unconditionally OK */
    ...
    MOK_FUZZY1,
    MOK_GOOD
};
```

两组注释各说明一件事：错误码**越具体越靠后**（可用于诊断优先级），成功码
**从「什么都不是」到「完全匹配」递增**。另有一处痕迹：`/* Matching
unconditionally OK */` 挂在 `MOK_FUZZY7` 上，而按语义它本该属于
`MOK_GOOD`——这套刻度写到一半就没再动过（§2.3）。

### 2.2 `find_match()`：首个 `MOK_GOOD` 立即胜出

```c
    merr = MERR_INVALOP;
    templist = &nasm_instructions[instruction->opcode];
    n = templist->ntemp;
    temp = templist->temp;

    for (i = 0; i < n; i++) {
        m = matches(temp, instruction);
        if (m > merr) {
            best = temp;
            besti = i;
            merr = m;
            if (merr == MOK_GOOD)
                break;
        }
        temp++;
    }

    if (merr >= MOK_FIRST) {
        /* If this was a fuzzy match it is confirmed now */
        merr = MOK_GOOD;
        instruction->itemp = best;
        instruction->itempindex = besti;
    }
```

三点值得记：

- 比较用 `>`（严格大于），因此**同分不替换**——先声明者胜；
- 尾段把任何 `>= MOK_FIRST` 的结果**归一成 `MOK_GOOD`** 返回，模糊匹配的
  分数到这里就丢了；
- 上层的调用点（第 1035、1307 行）只判 `m >= MOK_GOOD` / `m < MOK_GOOD`，
  没有任何地方消费分数。

### 2.3 `MOK_FUZZY` 是死枚举（实证 + 历史）

对 `fbdc88565` 的 `assemble.c` 全文检索 `MOK_`：

```
56:    MOK_FIRST,                  /* First successful anything */
58:    MOK_FUZZY8,
59:    MOK_FUZZY7,                 /* Matching unconditionally OK */
...
66:    MOK_GOOD
707:        if (m < MOK_GOOD)       <- 诊断文案分支
741:        return MOK_GOOD;        <- jmp_match()
775:    return MOK_GOOD;            <- jmp_match()
1035:        if (m >= MOK_GOOD)      <- 发射主干
1307:        if (m < MOK_GOOD)       <- calcsize
2963:            if (merr == MOK_GOOD)
2969:    if (merr >= MOK_FIRST)
2971:        merr = MOK_GOOD;
3401:    return MOK_GOOD;            <- matches() 的正常出口
```

`MOK_FUZZY1`…`8` 只出现在第 58–65 行的枚举定义里，**没有任何赋值**。

再往上翻历史（`git log -S MOK_FUZZY -- asm/assemble.c`），全仓只有一次提交
碰过这个名字：`c9457d42a`（2024-08-11，H. Peter Anvin，
「WIP checkpoint: more matching changes, starting to work on patterns」）。
该提交**做的是删减而非新增能力**：

- 删掉了 `MOK_JUMP`（原注释 `/* Matching OK but needs jmp_match() */`）；
- 删掉了一整段**真的在工作的**模糊回退——原文
  `/* No match, but see if we can get a fuzzy operand size match... */`：
  尺寸缺失时，对每个非寄存器操作数要求「剩余尺寸位恰好一个」
  （`if ((xsizeflags[i] & (xsizeflags[i]-1))) goto done; /* No luck */`），
  把推断出的尺寸写回操作数，**再跑一遍匹配**；
- 用 `MOK_FIRST` + `MOK_FUZZY8…1` 的递增刻度替代它，然后从未赋值。

所以准确的说法不是「NASM 的评分尚未实现」，而是：**NASM 曾有一段基于
「尺寸约束推一推、再重试」的模糊匹配，2024-08 的重构把它删了，留下的刻度
枚举没有接上任何生产者。** 那段被删的逻辑本身也不是评分——它是约束推断，
与 §2.4 的求交是同一个思路。

### 2.4 「唯一性判定」确实存在，但在尺寸维度

`matches()` 里，尺寸不是「先到先得」，而是收集全部约束求交（第 3239–3253 行）：

```c
    smsize = msize_mask;
    sm_missing = false;
    if (smmask) {
        unsigned int nosizemask = 0;
        for (i = 0; i < oprs; i++) {
            const unsigned int bit = 1U << i;
            if (isize[i]) {
                if (smmask & bit)
                    smsize &= isize[i];
            } else if (tsize[i] && !is_class(REGISTER, itype[i])) {
                nosizemask |= bit;
            }
        }
        sm_missing = !(smmask & ~nosizemask);
    }
```

收尾判定（第 3336–3341 行）：

```c
    if (smmask) {
        if (!smsize)
            return MERR_OPSIZEMISMATCH;
        else if (!is_power2(smsize) || (if_sx && sm_missing))
            return MERR_OPSIZEMISSING;
    }
```

`is_power2` 的语义是「只剩下**恰好一个**尺寸位」：交集为空 → 尺寸冲突；
**交集有两个以上可满足值 → 报「尺寸未指定」，拒绝自行挑选**。这条正是
「同分不许悄悄取首匹配」的可执行版本，而且它不依赖任何主观分数——只依赖
接受集的交集基数。

### 2.5 反面教训：松弛被塞进匹配层

`jmp_match()`（第 713 行起，注释就在函数上方）的原文与实现：

```c
/* This is a real hack. The jcc8 or jmp8 byte code must come first. */
static enum match_result
jmp_match(const insn *ins, const struct itemplate *temp)
{
    ...
    if (op0->opflags & OPFLAG_UNKNOWN) {
        /* Be optimistic in pass 1 */
        return MOK_GOOD;
    }
    ...
    delta = op0->offset - ins->loc.offset;
    if (delta < -128 + 2 || delta > 127 + 15) {
        /* This cannot be a byte-sized jump */
        return MERR_INVALOP;
    } else if (delta >= -128 + 15 && delta <= 127 + 2) {
        /* It is guaranteed to be a valid byte-sized jump, no need to test */
    } else {
        /* Borderline: need to do this the hard way... */
        int64_t isize = calcsize_speculative(ins, temp);
        if (isize < 0)
            return MERR_INVALOP;
        delta -= isize;
        if ((int8_t)delta != delta)
            return MERR_INVALOP;
    }
    return MOK_GOOD;
}
```

函数名叫 `matches()` 的同族，做的事却是**布局相关的编码决策**：要知道这条
指令自己的长度、要试算、要在第一趟对未知符号撒谎（乐观返回）。代价是连锁的：
`calcsize_speculative()` 必须复制指令、压住错误栈；`-O0` 必须靠
`OPTIM_NO_JMP_RELAX` 把这条路堵掉；行序被注释钉死成「jcc8 必须在前」。

这就是把「匹配」与「择优」混在一层之后，所有下游机制都要为它让路的实例。

## 3. 数据层证据：顺序契约靠注释

`x86/insns.dat` 里的行序规定（逐字摘录）：

| 行 | 原文 | 服务对象 |
| --- | --- | --- |
| 21 | `; These MUST be first in this file and must maintain the pattern of / Dx by size, RESx by size, INCBIN, and EQU in that order.` | 伪指令分派 |
| 286 | `; This is an entry for the disassembler and it must be the last of the JMP entries` | **反汇编** |
| 340 | `; This is an entry for the disassembler and it must be the last of the CALL entries` | **反汇编** |
| 1011 | `; CMPPS/CMPSS must come after the specific ops; that way the disassembler will find the / specific ops first and only disassemble illegal ones as cmpps/cmpss.` | **反汇编** |
| 1577 | `; Specific aliases first, then the generic version, to keep the disassembler happy...` | **反汇编** |

两件事值得注意：

1. **多数行序是为反汇编服务的，不是为编码。** NASM 的汇编方向靠
   §2.4 的尺寸求交兜底，行序主要在让反汇编的表遍历（同样是首匹配）优先命中
   更具体的助记符。
2. **没有任何生成器校验。** 全是 `;` 注释，写错了不会报错，只会静默改变
   行为——这与 Tatum 的 A2 校验（同签名同立即数码硬报错、窄立即数必须在前）
   相比是弱一档的。

## 4. 与 Tatum 现状的逐条对照

| 维度 | NASM | Tatum 现状 | 结论 |
| --- | --- | --- | --- |
| 硬过滤 | `matches()` 返回 `MERR_*` 分类码 | `lang_asm.c` 候选循环里 8 类布尔过滤（模式、装饰符、高位寄存器、类型/宽度、立即数值域、广播数、映射级 cpu、逐形式 `feat`） | 覆盖面已足，**诊断分级不如 NASM** |
| 尺寸约束 | `smsize &= isize[i]` 求交 + 唯一性 | `vw`/`gw` 两个整数**回填不覆盖**（TC-067 刚改） | Tatum 是「先到先得」，语义上弱于求交 |
| 优先级表达 | 纯注释 + 行序 | 行序 + `IMM_RANK`（生成器强制窄者在前，仅同签名） | **Tatum 强一档** |
| 歧义判定 | 尺寸维度有（`is_power2`）；模板维度无 | 同签名同立即数码硬报错；**跨签名无检测** | 两边都有缺口，形态不同 |
| 长度择优 | 文件级 `-Ox` 多趟 | 分支松弛 + 立即数秩 + `strict`；ADR-0032 D3 明确不做通用试编取最短 | 口径一致 |
| 数据校验 | 无 | A2 重叠检测 + 角色约定 + 重生成一致性门禁 | Tatum 强 |

**一句话**：Tatum 的匹配层在「过滤」和「同签名定序」上已经比 NASM 强；
缺的是 NASM 在**尺寸维度**做到的那件事——把约束收集起来求交、再判唯一。

## 5. 已知的真实缺口：跨签名可合一

`mov [rax], es` 这条输入，在 TC-067 之后同时满足三行：

```
mov   r16/m16,sreg   GPR.NONE:8C/s    → 66 8C 00
mov   r32/m32,sreg   GPR.NONE:8C/s    → 8C 00
mov   r64/m64,sreg   GPR.NONE:8C/s    → 48 8C 00
```

宽度归属**完全靠行序**（`r16/m16` 在最先 → 发 `66`）。这条约定目前写在
`insns.dat` 的注释与 ADR-0018 里，生成器查不出来：A2 的 `sig` 是**操作数
类型字符串相等**，`r16/m16` 与 `r32/m32` 不是同一个字符串，直接跳过。

形式化一下：两个形式（同助记符、同操作数个数）在输入集合上**可合一**
（unifiable），当且仅当存在一组操作数使两者都通过 `match_insn_op`。可合一
且字节不同，就是「无法证明等价却悄悄取首匹配」。`mov [rax], es` 正是此例：
内存位未指定宽度，两边都接受，其余位完全相同。

**注意不能用文本启发式代替可合一判定。** 本次试了一版「签名归一化后相等」
的文本级启发式（把类型词里的数字替换成占位符再比），在本仓 2074 条功能
数据行上得到 189 个「宽度族行对」、其中 22 个「宽在前」、涉及 18 个助记符。
逐条看，绝大多数是**误报**：

- `vcvtss2si r64,xmm/m32` 在 `r32,xmm/m32` 之前——宽度差在**寄存器位**，
  而真实输入的寄存器有确定尺寸，两位不可能同时匹配，不构成歧义；
- `push m64` 在 `push m16` 之前——`push [rax]` 在长模式下**本来**就是
  8 字节（模式默认宽度），这是语义而不是偏好。

真实疑点只有 `vpmovsx*`/`vpmovzx*` 一族（`xmm/m128` 排在 `xmm/m64` 之前，
裸内存 `[rax]` 两边都接受）。所以这条判据必须建立在**类型词的接受集**上，
而不是操作数文本上——这也是它不能「半小时写完」的原因。

顺带一个反例，说明为什么**不能**给操作数宽度定一个全局秩：`push [rax]`
取最宽（模式默认），`mov [rax], es` 取最窄（`66 8C 00`）。两者都对，但
取向相反——因为前者是「操作数宽度跟着模式走」，后者是「段选择子只有 16 位
内容，写出宽度没有别的依据」。**立即数可以全局排序（窄=短，单调），
操作数宽度不行。**

## 6. 对 Tatum 的判据（建议，未落地）

### 6.1 认下两层拆分，但第二层不是分数

「模板匹配」与「编码择优」分开是正确的，而且是**本仓已经在做的事**（
`match_*` 只做可行性，`emit_*_form` 做发射，`insn_imm_selectable` 把值域
判断挡在匹配期）。真正要做的是把这条线**划清并写死**：

| 层 | 输入 | 输出 | 允许的决策依据 | 禁止 |
| --- | --- | --- | --- | --- |
| L1 匹配 | 操作数列表、模式、cpu | 可行形式集合 `S` + 尺寸约束交集 | 可行性（类型、宽度、值域、能力、装饰符） | 任何「顺序」与「偏好」 |
| L2 选择 | `S` | 唯一形式 `f`，或「歧义」诊断 | 数据声明的优先级 → 等价性证明 | 数值评分、运行时开关 |
| L3 编码 | `f` | 字节与长度 | 长度优化（松弛、`strict`、立即数回退） | 改变 `f`（ADR-0032 D3） |

L1 现在已合规（`mode_skip`/`continue` 全是纯过滤）；L3 也已合规（ADR-0032 D3
否决了「收集前 K 个匹配各编一次取最短」）。**要动的只有 L2 的表达方式。**

### 6.2 「可配置」只能是数据声明，不能是运行时开关

要区分两种「可配置」：

| 形态 | 例子 | 判断 |
| --- | --- | --- |
| 静态：写进数据/源码 | `insns.dat` 行尾 `prio=10`、代码里的秩表 | ✅ 可 diff、可评审、可门禁校验，字节确定 |
| 动态：命令行/环境变量 | `-Opick-shortest`、`TATUM_STRICT_SIZES=1` | ❌ 同一份源码在不同配置下产出不同字节 |

第二条是硬约束，来自本仓已确立的不变式：`assemble(disasm(bytes)) == bytes`
（ADR-0053 D3）、与 NASM 的逐字节对拍基线、两趟长度一致。一旦编码选择依赖
运行期配置，「同一输入同一输出」就不再成立，语料回归（`tests/corpus/`）的
数字也就失去可比性。

**结论**：把「编码偏好」表达成**数据里的一列**，不是运行期的旋钮。

### 6.3 用「声明优先级 + 可合一检测」，不用评分

具体形状（**仅为建议，需 ADR 决策**）：

1. `insns.dat` 行尾可选 `prio=<n>`，缺省 0；生成器按 `(prio, 声明序)` 校验
   全序，`InsnForm` 加一个字段。**成本低**——A3 已改成 designated
   initializers，加字段不会静默错位（对比 2026-11-10 那次 `Form()` 参数错位）。
2. 生成器把**当前行序一次性固化成显式 `prio` 值**，此后任何重排都必须改
   `prio`。这一步零字节变化，是纯「把隐式契约写成显式」。
3. 新增行若与既有行**可合一**且未声明 `prio`，生成期报错（或按
   `--ambiguity=error` 的策略）。可合一判定需要类型词的机器可读接受集——
   `TYPE_WORDS` 现在只有人读的描述文字与 `reg_w`/`mem_w`，**这才是主要成本**
   （估 1–2 天，不是二十行）。
4. 等价性证明（可选，第二步）：两个候选各编一次比字节——相同即真等价
   （`mov es, eax` 与 `mov es, rax` 都是 `8E C0`），不同即歧义。需要一条
   silent 发射路径（`emit_*_form` 会发诊断、会做 `cpu_allows` 报错），
   估 100–150 行。

### 6.4 落地顺序

| 步 | 内容 | 风险 | 收益 |
| --- | --- | --- | --- |
| ① | `prio=` 字段 + 把现状固化 | 零运行时风险（字节不变） | 行序意图进数据、可 diff |
| ② | 可合一检测（接受集模型）+ 生成期报错 | 中（要建类型词接受集，可能翻出既有违规） | 拦住 TC-067 那类新增隐患 |
| ③ | 等价性字节探针 | 高（silent emit） | 把「可证明等价」与「歧义」分开 |

判据必须锁死：**golden 字节零变化 + 全量往返不回退**（现为
`ok=2701 / bad=12`）。否则就是借「防隐蔽错误」之名改了编码规则。

### 6.5 不采纳清单

| 方案 | 否决理由 |
| --- | --- |
| 数值评分（操作数精确度、模板特异性…） | NASM 的 `MOK_FUZZY*` 从未被赋值，且它替换掉的那段旧逻辑也不是评分而是尺寸推断（§2.3）；**没有参照实现**。分数是主观量，跨形式不可比，任何一次数据改动都可能让别的助记符换形式且不可预测 |
| 运行时 `-O` 级/环境变量 | 破坏「同源同字节」，语料回归与 NASM 对拍失去可比性（§6.2） |
| 通用「收集候选取最短」 | ADR-0032 D3 已否决（发射要区分「试编失败」与「真写错」），本轮不重开 |
| 给操作数宽度定全局秩（窄者在前） | 反例见 §5 末：`push [rax]` 取宽、`mov [rax], es` 取窄，取向相反 |
| 继续靠注释维持行序 | 已有反例成本（TC-067 的宽度归属只能靠读注释发现），且生成器无法校验 |

## 7. 复现方法

按本地检出查（推荐，不受网络与上游漂移影响）：

```bash
cd ~/github/netwide-assembler/nasm
git log -1 --format='%h %ad' --date=short   # 应为 fbdc88565 2026-xx-xx
wc -l asm/assemble.c x86/insns.dat          # 应为 4169 与 6005

# 评分是否落地（预期：9 行，全在枚举定义里，无一处 return）
grep -n "MOK_" asm/assemble.c

# 评分的历史（预期：只有 c9457d42a 一次提交）
git log --oneline -S "MOK_FUZZY" -- asm/assemble.c

# 被删掉的旧模糊回退（预期：见到 opsizemissing / xsizeflags 那段）
git show c9457d42a -- asm/assemble.c | grep -n -B2 -A24 "fuzzy operand size match"

# 首匹配判定（预期：if (m > merr)）
grep -n -A6 "m = matches(temp, instruction)" asm/assemble.c

# 尺寸求交与唯一性（预期：smsize &= isize[i] / is_power2(smsize)）
grep -n "smsize\|is_power2" asm/assemble.c

# 行序契约（预期：6 处注释，其中 4 处提到 disassembler）
grep -n "must come\|must be the last\|first, then\|disassembler" x86/insns.dat
```

无本地检出时按远端取（本机需走 socks 代理，与 `.git/config` 里的传输参数同源）：

```bash
unset http_proxy https_proxy HTTPS_PROXY
curl -sL --socks5-hostname 127.0.0.1:10808 \
  https://raw.githubusercontent.com/netwide-assembler/nasm/master/asm/assemble.c \
  -o /tmp/assemble.c
```

`-O` 的语义（`-O0`/`-O1`/`-Ox`/`-Ov` 与 `strict`）在 NASM 手册
2.1.24 节，原文：「`-Ox`: Multipass optimization. Minimize branch offsets and
signed immediate bytes, overriding size specification unless the `strict`
keyword has been used」。

## 8. 更新规则

- 上游 `assemble.c` 若真的启用了 `MOK_FUZZY*`（`git log -S "return MOK_FUZZY"`
  出现新提交），§1 第 1–2 条与 §6.5 的否决理由必须重写——那意味着评分模型
  真的被接上并验证过了。
- 本文的数字只有两处是「本文自测」：类型词/行序的 dry-run（§5）与数据行
  计数。本仓的形式数、用例数一律以
  [`../development-status.md`](../development-status.md) 为唯一出处。
- 结论一旦被 ADR 采纳，本文该条标注「见 ADR-00xx」，但**不复制 ADR 正文**
  ——避免两份不同步。
