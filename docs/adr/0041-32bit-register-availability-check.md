---
title: 把 16/32 位模式的寄存器可用性校验收到形式发射统一入口
adr_id: ADR-0041
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-19
source_of_truth: true
---

# ADR-0041 16/32 位寄存器可用性校验收到形式发射统一入口

- **状态**：Accepted（用户 2026-11-19 选「修 `bits 32` 静默错码」）
- **日期**：2026-11-19
- **影响范围**：`src/lang_asm.c` 的形式发射入口与 `build_rex`；`syntax-v0.1.md`
  §9.3/§9.6 的模式门控表述
- **相关**：TC-043；缺陷在 TC-042 定点重跑时发现（那 2 条 `nasm_reject`）

## 1. 背景与问题

16 位与 32 位模式没有 REX 前缀，`r8`–`r15`、`spl`/`bpl`/`sil`/`dil`、
`xmm8`–`xmm15` 一类寄存器在那个模式下**不可编码**。tatum 已经有一条判据：

```c
if (a->bits != 64) {
    for (i…) if (ops[i].kind == OP_REG &&
                 (ops[i].reg->code >= 8 || ops[i].reg->force_rex)) → 报错
}
```

问题在这条判据写在 `build_rex()` 里，而 `build_rex()` 只有 **GPR 编码路径**会
调用，且调用点传的操作数个数并不一致：

| 调用点 | 传的 nops |
| --- | --- |
| `enc_in_out` | 1 |
| `enc_desc_rm` | 1 |
| `enc_gpr_form` | 1 |
| `emit_branch_form` | 1 |
| `enc_desc_mem` | **0**（传 `NULL`） |

也就是说，凡是**经 SSE / MMX / x87 / FIXED 编码器**发射的形式，这条校验
根本不执行。实测（`bits 32`）：

| 源 | 现在 | 应当是 |
| --- | --- | --- |
| `pmovmskb r12d, xmm0` | 静默编出 `66 0F D7 E0`（R12D 当 ESP） | `register 'r12d' is not available in 32-bit mode` |
| `pmovmskb r12d, mm0` | 静默编出 `0F D7 E0` | 同上 |
| `pextrw r12d, mm0, 1` | 静默编出 `0F C5 C0 01` | 同上 |
| `pextrw r12d, xmm0, 1` | 静默编出 `66 0F C5 C0 01` | 同上 |
| `movdqa xmm8, xmm0` | 静默编出 `66 0F 6F C0`（当 xmm0） | `register 'xmm8' is not available in 32-bit mode` |

对照：`movd r12d, xmm0` 与 `pinsrw xmm0, r12d, 1` 会正确报错——那两个寄存器
落在 **rm 字段**，`build_rex` 的 `nops = 1` 恰好覆盖到。同一个助记符族里
「写到 rm 字段报错、写到 reg 字段静默错码」，是最难被用户发现的那种不一致：
产物是**有效机器码**，只是操作数是另一个寄存器。

静默错码比报错严重得多：报错让用户改一行；静默错码让用户拿到一个跑起来
结果不对的二进制。

## 2. 决策

### D1 校验点移到 `emit_insn_form()` 入口

`emit_insn_form()` 是**唯一**的形式发射入口（全文件只有一个调用者：
`asm_stmt_inner` → 匹配循环里那个 `return emit_insn_form(...)`）。在它入口
遍历一次操作数，就把 GPR / SSE / MMX / AVX / x87 / FIXED 全部覆盖，不必逐个
编码器补。

位置选在 `n64` 判定与 `far` 反向校验之后、按 `f->kind` 分派之前——与既有的
两条「形式级通用校验」放在一起，读者找得到。

### D2 判据沿用 `code >= 8 || force_rex`

不新造概念：判据与 `build_rex` 里那条**同源**。

- `code >= 8`：`r8`–`r15`、`r8b`–`r15b`、`xmm8`–`xmm15`、`ymm8`–`zmm31` 等；
- `force_rex`：`spl`/`bpl`/`sil`/`dil`（低 8 位的「新」寄存器，必须有 REX
  才不会退化成 `ah`/`ch`/`dh`/`bh`）；
- 16 位模式的 `ah`–`bh` 是 `code 4..7` 且带 `high8` 标志，不受影响。

### D3 删掉 `build_rex` 里的旧循环

它既**不完整**（`nops` 传 1 或 0，看调用点心情），又是重复判定。留着会让
「到底谁负责这条校验」有两个答案，下一个人改错地方的概率不低。删掉后
`build_rex` 只剩「算 REX 字节」一个职责。

### D4 报错用操作数自己的位置

入口循环用 `ops[i].line` / `ops[i].col`，比 `build_rex` 传进来的语句级
`line`/`col` 更准——一条语句里 `pmovmskb r12d, xmm0` 的两个操作数列不同。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 逐个编码器补一遍校验 | 七类编码器 × 各自的调用点，漏一个就是同一类静默错码；而且 `build_rex` 的 `nops` 已经证明了「靠调用点自觉」必然漂移 |
| 把 `build_rex` 的 `nops` 全部改成 `ol->n` | 治标：只在调用了 `build_rex` 的路径生效，SSE/MMX/FIXED 仍然没有校验；且 `build_rex` 的职责会继续膨胀 |
| 在解析期（`parse_operand`）就按模式拒绝 | 解析层不知道最终匹配到哪个形式；同一个 `r12d` 在 `bits 64` 合法，而解析期拿不到「这条语句最终会不会用到它」的结论 |
| 加一个「模式不匹配的候选形式跳过」的匹配期过滤 | 会让「全部形式都被跳过」退化成 `unsupported instruction` 之类的错文案，丢掉「是寄存器不可用」这一具体原因（ADR-0020 §8 已就「全部被跳过时谁报错」踩过坑） |

## 4. 后果

**正面**

- 五类静默错码变成报错（上表），且文案与 rm 字段那条完全一致；
- 校验点从「7 个编码器各管一段」收敛成「1 个入口管全部」，新增编码种类
  不必再想这件事。

**负面 / 风险**

- 任何**合法**输入都不受影响：`bits 64` 整条短路；`bits 16`/`bits 32` 的合法
  寄存器都满足 `code < 8` 且无 `force_rex`。判据是纯数据属性，与形式无关。
- 若将来出现「32 位模式下 code ≥ 8 也能编」的编码（目前不存在，EVEX 的
  `zmm16`–`zmm31` 在非 64 位模式同样非法），这条校验需要按寄存器类放宽。
  触发条件写在这里，届时先改本条再改代码。

## 5. 复审触发条件

- 引入非 x86 目标或非「编号 0–7」的寄存器命名体系；
- 32 位模式支持 `xmm8`+ 的编码（需要非 REX 的扩展方式，当前没有）；
- 若 `build_rex` 将来被非 `emit_insn_form` 路径调用（例如手写整条编码的
  快捷路径），校验点要重新评估——**唯一入口**是这条决策的前提。
