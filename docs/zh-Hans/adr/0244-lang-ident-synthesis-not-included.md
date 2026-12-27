---
title: "P27-M4：卫生标识符合成（`#ident(...)`）不纳入，设计冻结"
adr_id: ADR-0244
version: 0.3
status: Superseded
owner: funnyddq
last_reviewed: 2026-12-28
category: decision
source_of_truth: true
---

# ADR-0244 P27-M4：`#ident(...)` 卫生标识符合成不纳入

- **状态**：**Superseded**（2026-12-27；ADR-0261 重开 P27-M4 并交付 `#ident(...)` / `#sym(...)`，故下文 D1 不再成立）
- **取代者**：ADR-0261
- **日期**：2026-12-17
- **范围**：`docs/syntax-v0.1.md` §10/§11 措辞、`docs/plan/roadmap.md` §17 M4、`docs/development-status.md`、`docs/development-log.md`、`docs/adr/README.md`。**无代码、无语法变更、无生成产物变更、无 preproc 或 `lang` 实现变更。**
- **相关**：ADR-0049（§2 D2/D3 与 §5 复审触发条件 2）、`docs/plan/roadmap.md` §17 P27-M4、`docs/syntax-v0.1.md` §4.4（`ident` 参数）、§4.5（`#local`）、§5.2（`#for` 区间）、§6（卫生性）、§8.2（替换）、§8.3（仅 int64 编译期值）、§10/§11。

> **已被取代（2026-12-27）**：ADR-0261 重开 P27-M4，并把标识符合成实现为 `#ident(...)`（卫生）
> 加上 `#sym(...)`（显式公共符号），同时带来编译期字符串值（`LVAL_STR`）。下文 D1 记录的
> 决策作为历史保留；附录 A 冻结的设计成为已实现的设计，`docs/syntax-v0.1.md` §10 / §11 中
> 的「不纳入」条目也相应改写。

## 1. 背景与问题

`docs/plan/roadmap.md` §17 中的 P27-M4 是可选项「受控卫生标识符合成（`#ident(...)`，触发 `ADR-0049` §5 复审）」。其构想：宏体可从部件合成全新标识符，例如 `#ident(entry, i)` 产生一个每次求值都不同的、带卫生前缀的名字。这将关闭 `#local` 留下的唯一缺口。

`#local`（§4.5）的粒度是固定的：**每次宏展开 × 每个声明点一个全新名字**，且同一展开循环多次时名字不变。因此 `#for` 体无法通过 `#local` 声明逐迭代标签；第二次迭代定义同一标签会报普通重复定义。该行为是确定性的且已文档化，不是缺陷。

提议的 `#ident(...)` 将是一个窄范围的拼接形式：部件限于标识符与非负整数，结果总带展开号前缀（`..@<n>.<parts>`），仅在 `#macro` 体内可用。这正是「token 拼接」能力，`ADR-0049` §5 复审触发条件 2 说它必须导致 D2/D3 被重新裁决。

## 2. 决策

### D1 不纳入

**不引入** `#ident(...)`。`#local` 加 `#for` 已覆盖常见情形（每次展开的全新标签）；剩余情形（动态数量的逐迭代不同名字）没有消费者，由显式展开或固定名字解决。语言保持「编译期值仅 int64」（§8.3）与「替换是 token 序列并置」（§8.2）且无通用粘贴操作符的性质。

### D2 证据：无消费者

- 对下游语料库做了只读检查（`C:\Users\marcv\src\hexminds\matum`，全部 `.asm` 源）：零处出现 NASM `%+` / `%%name`、MASM `&` 拼接或 `LOCAL` 声明。该特性要服务的模式在本项目主要汇编语料库中不存在。
- `--frontend=lang` 除测试套件外没有外部用户语料；在消费者出现前添加语法是投机性的，会扩大规范与诊断面（`EX069`/`EX070`、`syntax-v0.1.md` §4.8、手册更新、ADR-0049 增补）。

### D3 设计冻结，而非删除

完整的 `#ident(...)` 设计保留在附录 A 中，以便未来决策无需重复论证。重新开启仍需新 ADR；附录 A 是起点，而非授权。

### D4 对 ADR-0049 D2/D3 的重新裁决（消费复审触发条件 2）

`ADR-0049` §5 第 2 项（「当 lang 引入 token 拼接时，重新裁决 D2/D3」）在此得到回答。因为**不引入** `#ident(...)`，D2/D3 的前提并未失效：仍无 `%+` 等价物。即便在冻结的附录 A 设计下结论也不变：

- D2（`%00`）：`#ident` 会自动提供卫生前缀，而这正是 `%00` 唯一的合法用途；仍无用户可见的拼接操作符把前缀与任意文本结合。
- D3（`%?` / `%??`）：lang 宏名大小写敏感，标识符可字面传给 `#ident(...)`，因此「宏名值」仍无用武之地。
- D4（字符串宏指令）：不变；`#ident` 产生标识符，从不产生字符串值。

ADR-0049 文本不编辑；本 ADR 即所记录的重新裁决。

### D5 文档措辞

- `syntax-v0.1.md` §10 增加一行：NASM `%+` 类 token 粘贴**不纳入**（ADR-0049 / ADR-0244；卫生替代方案已设计但推迟，见附录 A）。
- `syntax-v0.1.md` §11 记录 P27-M4 已了结（不纳入），重新开启需要新提案与新 ADR。
- `plan/roadmap.md` §17 将 M4 标记为由本 ADR 关闭。
- `development-status.md` 把 P27-M4 从「未开始」移入已完成/已关闭摘要；`development-log.md` 增加一条记录。

## 3. 替代方案与拒绝理由

| 方案 | 拒绝理由 |
| --- | --- |
| 现在按附录 A 实现 `#ident(...)` | 仓库、matum 语料或用户代码中无消费者；代价是新语法形式、两个诊断、一个规范章节与一个 ADR-0049 增补，全为未演练的模式 |
| 把路线图项保持为「可选 / 未开始」而不做决策 | 那正是 ADR-0049 为消除的 TBD 状态；它会让每次规划轮次重复同样的争论 |
| 引入通用 `%+` 风格 token 粘贴 | 违反卫生目标（结果可能成为用户可见符号）、与 ADR-0049 矛盾，且严格强于任何消费者所需 |
| 带冲突检查的非卫生合成 | 宏层没有符号表；冲突只能在名字发射后的汇编期检测，故检查会迟、不完整且与 `#local` 的定义期检查不一致 |
| 仅依赖 `#local` 而不记录任何东西 | 逐迭代缺口是真实的，会作为未文档化的限制反复浮现；附录 A 加复审触发条件使其成为可裁决的非目标 |

## 4. 影响

**正面**

- P27（及路线图最后一个可选项）在无投机语法或诊断代码的情况下关闭。
- 设计及其理由被保留；未来重新开启从附录 A 开始，而非重新推导语义与拒绝理由。
- 除文档外零代码、测试、生成产物或门禁变更。

**负面**

- 真正需要逐迭代不同名字的宏必须显式展开或使用固定名字，更冗长；这是被接受的取舍。
- 若该模式日后在真实源中出现两次，本决策必须由新 ADR 推翻（见 §5），而非临时修补。

**中性**

- 无现有程序改变行为；`#local`、`#for`、参数类别、`%`-preproc 指令与 `--syntax=nasm`/`masm` 均不动。

## 5. 复审触发条件

1. 真实源（本仓库、`matum` 或用户代码）包含**两处**需要逐迭代不同符号名的循环，且绕行方案超过三行。
2. 代码生成器或下游工具需要合成 `lang` 符号名作为输出契约（如 `matum` 发射 `lang` 源）。
3. `#local` 的粒度变为逐迭代，从而移除本项要填补的缺口。
4. lang 因无关原因获得字符串值编译期值或通用拼接操作符，使窄范围 `#ident(...)` 变得冗余或新近可负担。

## 6. 附录 A —— 冻结的 `#ident(...)` 设计（未实现）

### A.1 语义

1. 形式：`#ident(part1, part2, ...)`，仅出现在**普通语句**的 token 流中（标签位置、操作数位置或助记符位置）。
2. 仅允许在 `#macro` 体内；顶层没有展开号，该形式报 `EX069`（「`#ident` is only allowed inside `#macro`」）。
3. 每个部件先经与普通语句相同的名字替换遍（`#const`、`#var`、形参、`#for` 变量展开），然后必须恰好是一个 token：标识符（逐字使用）或非负整数字面量（规范化为十进制文本）。其余一切 —— 字符串、浮点、负整数、带括号操作数或空部件 —— 报 `EX070`（「`#ident` argument must be a non-negative identifier or integer literal」）。
4. 第一个部件必须是标识符，使结果以字母或下划线开头。
5. 结果拼为 `..@<expansion-number>.<part1><part2>...`，与 `#local` 共享卫生命名空间。同展开 + 同部件 = 同名字；不同展开或不同整数部件 = 不同名字。
6. 它不是值：不能出现在 `#const`、`#var`、`#if`、`#expr` 或 `#for` 头中；这些位置在解析期拒绝它。
7. 该拼写无法在源中直接书写（`..@N.x` 仅输出），因此它无法制造用户可见符号，也无法逃出卫生边界。
8. 确定性：求值是内联的；一次展开中部件相等的两处引用表示同一符号。

### A.2 示例

逐循环不同标签（`#local` 无法填补的缺口）：

```text
#macro dispatch_table(n: value) {
    #for (i in 0..n) {
        dq #ident(entry, i)
    }
    #for (i in 0..n) {
        #ident(entry, i):
            mov eax, i
            ret
    }
}
dispatch_table(3)
```

展开 1 中这发射 `dq ..@1.entry0` … `dq ..@1.entry2` 与匹配的 `..@1.entry0:` …
`..@1.entry2:` 标签。两个 `#for` 循环共享展开号，故表能解析。

同展开内的同名复用：

```text
#macro guarded(mask: value) {
    test eax, mask
    jz #ident(skip, mask)
    add eax, 1
    #ident(skip, mask):
}
```

`guarded(4)` 然后 `guarded(8)` 产生 `..@1.skip4` 与 `..@2.skip8`；不同调用中的相同掩码仍因展开号不同而不同。

被拒绝的形式：

```text
#ident()                // EX070：至少一个部件
#ident(1, x)            // EX070：第一个部件必须是标识符
#ident(buf, 1.5)        // EX070：浮点不是部件
#ident(buf, [rax])      // EX070：操作数不是部件
#ident(buf, "x")        // EX070：字符串不是部件
#ident(buf, -1)         // EX070：负整数不是标识符字符
#ident(buf)             // 顶层：EX069
#const x = #ident(a, 1) // 解析错误：不是表达式
```

### A.3 实现草图（供未来 ADR 使用）

- `src/lang_parser.c`（`parse_meta_stmt`）：当指令名为 `ident` 时，回退两个 token 并调用 `parse_raw`，使语句开头的 `#ident(...)` 留在原始语句内。
- `src/lang_exec_macro.c`（`subst_tokens`）：识别 `#` + `ident` + `( ... )` 组，替换部件、验证，并发射一个 `IDENT` token；用 `ex->mctx` 守卫（`EX069`）并以 `ex->serial` 作展开号。
- `src/diag_codes.def`：`EX069` / `EX070`；重新生成 `src/diag_codes_table.h` 与 `docs/diagnostics.md`。
- 测试：`tests/unit/test_lang_exec.c`（先红后绿）加一个 `TestLangIdentSynthesis` 黑盒类（字节、诊断、展开链提示、确定性）。
- 门禁：完整 Debug/Release `ctest`、`gen_diag_codes.py --check` 与文档/门禁套件。

## 7. 依据

- `docs/plan/roadmap.md` §17 P27-M4 行（「可选受控卫生标识符合成（`#ident(...)`，触发 `ADR-0049` §5 复审）」）。
- ADR-0049 §2 D2/D3 与 §5 复审触发条件 2；`docs/syntax-v0.1.md` §4.4（`ident` 不做 gensym）、§4.5（`#local` 全新名字粒度）、§8.2（并置替换）、§8.3（仅 int64 编译期值）、§10/§11（对齐表与开放问题）。
- 实现证据：`src/lang_exec_macro.c`（`call_macro` 构建 `..@<serial>.<name>` 全新名字；`subst_tokens` 执行标识符替换）、`src/lang_exec.c`（`exec_local` 从 `mctx->fresh` 绑定 `LVAL_LOCAL` 名字）、`src/lang_lexer.h`（`#` 的 `LANG_TOK_META`）、`src/lang_parser.c`（`parse_meta_stmt`、`parse_raw`）。
- 语料证据：对 `matum/**/*.asm` 的只读 grep 返回 `%+`、`%%name`、`&`-拼接与 `LOCAL` 零匹配。
