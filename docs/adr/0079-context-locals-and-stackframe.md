---
title: 上下文局部名与栈帧指令（`%$`/`%$$`、`%pop name`、`%stacksize`/`%arg`/`%local`）
adr_id: ADR-0079
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-23
source_of_truth: true
---

# ADR-0079 上下文局部名与栈帧指令

- **状态**：Accepted（funnyddq 2026-11-23 在「下一张卡」选项上选定
  **TC-115 上下文栈与栈帧**；判据沿用 ADR-0074 的「与 nasm 3.02 逐字节相同」）
- **日期**：2026-11-23（TC-115）
- **影响范围**：`src/preproc.c`（上下文结构、`%$` 解析、`%define` 系列的名字
  形态、`%stacksize`/`%arg`/`%local`）、`src/preproc.h`（上下文结构与栈帧状态）、
  `src/diag_codes.def`（`PP090`–`PP096`）
- **相关**：ADR-0077（预处理器函数，`%$localsize` 是普通上下文局部宏）、
  ADR-0075/0076（单行/多行宏引擎）、ADR-0074（NASM 方言判据）、
  ADR-0056（诊断码）、ADR-0039（多错误恢复）

## 1. 背景

`nasm_macro_matrix` 5.10（上下文栈）与 5.11（栈帧）共 6 条 `gap`，根因是
**上下文只有名字、没有任何名字空间**：

| 特性 | tatum 现状（TC-114 后） |
| --- | --- |
| `%$name` 上下文局部标签 | `PP070 unknown directive '%$val'` |
| `%$$name` 外层上下文名 | 同上 |
| `%define %$localmac` / `%assign %$x` | `PP008`（名字形态不被接受） |
| `%pop name`（名字校验） | `PP045 %pop takes no arguments` |
| `%stacksize` / `%arg` / `%local name:type` | `PP070` / `PP008` |

`%push`/`%pop`/`%repl`/`%ifctx` 早在 P4 就实现了，但既然局部名字全部不可用，
这组指令实际上只能当「给 `%ifctx` 打标签」用。本次补齐后 `%$`/`%$$` 成为
真正的作用域机制。

## 2. 实测事实（nasm 3.02，`-f bin` 字节 + `-E` 文本 + 错误文案）

命令均在 `temp/tc115/` 下跑过；`nasm -v` = `NASM version 3.02 compiled on
Jun 28 2026`。

### 2.1 `%$` / `%$$` 是「N 个 `$` 上溯 N 层」

三层上下文（`%push a` / `%push b` / `%push c`，编号 1/2/3）：

```
%$x equ 1      →  ..@3.x equ 1
%$$y equ 2     →  ..@2.y equ 2
%$$$z equ 3    →  ..@1.z equ 3
jmp %$l1       →  jmp ..@3.l1
jmp %$$l2      →  jmp ..@2.l2
jmp %$$$l3     →  jmp ..@1.l3
```

- 编号来自**上下文创建序号**（全局单调递增，与 `%push` 次数一一对应，
  不随弹出回收：push/pop/push 得到 2 号）。
- `%$top` 在**没有** `%push` 时报 `` `%$top': context stack is empty ``。
- `%$$x` 只有 1 层深时报 `` `x': context stack is only 1 level deep ``；
  该行**原样漏到输出**（NASM 的 detoken 失败后不清理），tatum 不复刻这个
  泄漏，见 D2。

### 2.2 `%$name` 有双重身份

```
%define %$v 11 / %push b / %define %$v 22
db %$v, %$$v   →  db 22, 11        （命中上下文局部宏）
%$val equ 7    →  ..@1.val equ 7   （未命中 → 标识符）
db %$val       →  db ..@1.val
```

- **优先查上下文局部单行宏**，未命中才当标识符。
- 局部宏名**大小写敏感**：`%define %$V 5` 之后 `%$v` 仍是标识符
  （`..@1.v`），`%$V` 才是 5。
- 局部宏是「本上下文的 `%define` 命名空间」：`%define`/`%xdefine`/
  `%idefine`/`%ixdefine`/`%assign`/`%iassign`/`%undef` 接受 `%$name` 形态
  （`%defstr`/`%deftok`/`%strcat` 一类的「字符串指令」本轮**未**接线，
  它们的名字仍只认普通标识符；不影响矩阵判据，记为已知缺口）。

### 2.3 `%pop name` 大小写不敏感、不匹配不弹栈

```
%push a / %push b / %pop a
→ error: `%pop' in wrong context: b, expected a
→ 之后 db %$x 仍解析成 ..@2.x（栈没动）
```

- 比较用**大小写不敏感**（`%push A` 后 `%pop a` 通过），与局部宏名的大小写
  敏感相反——NASM 源码 `nasm_stricmp(p, cstk->name)`。
- 匿名上下文在文案里显示 `anonymous`。
- `%push` / `%pop` / `%repl` 的**名字都可以省略**；名字位置不是标识符时报
  `` `%push' expects a context identifier ``；名字之后还有杂物只告警
  `trailing garbage after `%push' ignored`。

### 2.4 `%stacksize` 是**全局状态**，与 `bits` 无关

NASM 源码（`asm/preproc.c`，`case PP_STACKSIZE`）四个模型：

| 模型 | StackSize | StackPointer | ArgOffset（首个参数） | LocalOffset |
| --- | --- | --- | --- | --- |
| `flat` | 4 | `ebp` | 8 | 0 |
| `flat64` | 8 | `rbp` | 16 | 0 |
| `small` | 2 | `bp` | 6 | 0 |
| `large` | 2 | `bp` | 4 | 0 |

- **与 `bits` 完全无关**：`bits 16` 下 `%stacksize flat` 仍然是 `(ebp+8)`。
- 状态在 `%pop` 之后**仍然有效**（实测 `%pop` 后 `mov eax,[a]` 还是
  `[(ebp+8)]`），也不需要 `%push` 就能用。
- 缺参报 `` `%stacksize' missing size parameter ``，非法模型报
  `` `%stacksize' invalid size type ``（均为非致命）。
- `small` → 6、`large` → 4 **看起来反了**，但这就是 3.02 的实测与源码，
  照抄；手册没给数值。

### 2.5 `%arg name:type[, …]` 定义**全局**单行宏

```
bits 32 ; %stacksize flat
%arg a:word         →  a  ≡ (ebp+8)
%arg bb:dword       →  bb ≡ (ebp+12)
%arg c:byte         →  c  ≡ (ebp+16)
```

- 偏移步长 = `ALIGN(size, StackSize)`：flat 下 `word`/`byte` 都按 4 进位，
  `oword` 按 16（`%arg a:oword` 之后 b 在 +24）。
- 定义体是 `(寄存器±偏移)`，用的时候写 `mov eax, [a]` →
  `mov eax, [(ebp+8)]`（括号保留，NASM 也不化简）。
- 定义的宏**是全局的**：`%pop` 之后仍然可见（`define_smacro` 而非
  `%$` 局部）。
- 一行可以写多个（逗号分隔），同一行内继续累加。
- `ArgOffset` 跨指令累加；`%stacksize` 每次重置为模型的初始值。

### 2.6 `%local name:type[, …]` 是 TASM 局部变量，不是宏局部标签

```
%assign %$localsize 8
%stacksize flat
%local t:dword      →  t ≡ (ebp-4)
%local u:word       →  u ≡ (ebp-8)
%local v:byte       →  v ≡ (ebp-12)
```

- 每个名字的偏移 = `-(LocalOffset 累加值)`，步长同样是
  `ALIGN(size, StackSize)`；**偏移与本指令之前的 `%$localsize` 无关**。
- 指令末尾把 `%$localsize` **累加赋值**为 `total_size + %$localsize`
  （NASM 源码 `assign_smacro("%$localsize", …)`）。因为 `%$localsize` 是
  **上下文局部宏**，没有 `%push` 时报 `` `%$localsize': context stack is
  empty ``，且首次未预先 `%assign` 时得到 `4+` → `expression syntax error`。
- TASM 的尾缀 `= LocalSize` 被忽略（`%local t:dword = 4` 与不带 `=` 同义）。
- `%local` 与 tatum 既有的「宏局部标签」指令**同名不同义**，见 D5。

## 3. 决策

### D1 上下文结构改为「名字 + 编号 + 局部宏命名空间」

`PP.ctx` 从 `char **` 改为结构数组：

```c
typedef struct {
    char       *name;    /* NULL = 匿名 */
    unsigned long number; /* 创建序号，..@<number>.<name> 用 */
    MacroStore *locals;  /* 本上下文的 %define 命名空间（大小写敏感） */
} PPCtx;
```

`number` 来自新的 `PP.ctx_serial`（与 `macro_serial` **分开**：后者是
`%%label`/`%local` 的宏调用序号，前者是上下文序号，两者混用会让 `-E`
文本随无关宏调用漂移，虽然不影响字节但会让对拍噪声变大）。

### D2 `%$name` 的解析放在展开阶段，未命中降级为标识符

解析规则：MREF 记号文本以 `$` 开头 → 数出开头的 `$` 个数 k → 目标上下文 =
`ctx[n_ctx - k]`（k = 1 是栈顶）。取不到时按 D3 报错。

命中（目标上下文的 `locals` 有同名宏，**大小写敏感**）→ 按普通单行宏展开。

未命中 → 替换成 `TK_IDENT`，文本 `..@<number>.<名字>`。这样
`%$val equ 7`、`jmp %$lab`、`%$lab:` 三种形态共用一条路径，不需要给
「行首 `%$name`」单开分支。

**不复刻** NASM「解析失败后整行原样漏到输出」的行为（2.1 末尾）：tatum
报错后丢弃该行，与其余诊断路径一致（ADR-0039 层内继续、层间不级联）。

**行首 dispatch 例外**：`exec_line` 的指令分派遇到以 `$` 开头的 MREF 时
不算「未知指令」，直接落回普通语句路径（否则又变成 `PP070`）。文本全为
`$`（即 `%$`、`%$$` 后面没有名字）时按字面 `%` 记号输出，与 NASM 的
`TOKEN_OTHER` 一致。

### D3 两种上下文错误各一个码

- 栈空：`PP090`，文案 `` `%$name': context stack is empty ``。
- 层数不足：`PP091`，文案 `` `%$name': context stack is only N level(s) deep ``。

`%$` 前缀本身合法（可能是字面输出），所以判空只在「有名字但栈空」时发生。

### D4 `%push`/`%pop`/`%repl` 允许匿名，`%pop` 带名校验

- `%push` 无参 → 匿名上下文（`name = NULL`），不再报 `PP044`。
  `PP044` 的语义收窄为「实参不是上下文标识符」。
- `%pop [name]`：名字省略直接弹；给了名字则**大小写不敏感**比较，
  不匹配报 `PP092`（文案 `` `%pop' in wrong context: <栈顶名>, expected
  <给的名字> ``，匿名栈顶显示 `anonymous`）并且**不弹栈**（与 NASM 一致，
  否则后续 `%$` 会全部错位）。`PP045` 语义收窄为「实参不是上下文标识符」。
- `%repl [name]`：无参 → 改名为匿名。
- 名字之后的多余记号：沿用 NASM 的「告警后忽略」，用既有 `PP089` 的
  「多余实参被忽略」码族？不复用——`PP089` 的描述绑定 `%iffile`。新增
  `PP093`（warning，「上下文名之后的多余记号被忽略」）。

### D5 `%stacksize` / `%arg` / `%local` 按 NASM 的 C 实现照抄，不做「改进」

这三条在 NASM 里**不是标准宏**而是预处理器内建（`asm/preproc.c` 的
`case PP_STACKSIZE` / `PP_ARG` / `PP_LOCAL`）。tatum 同样内建，语义照 §2.4–2.6，
包括看起来反了的 `small`(6) / `large`(4) 与「与 `bits` 无关」。

`%local` 与 tatum 既有的宏局部标签**同名不同义**，按第一个名字后面有没有
`:` 区分：

- 有 `:` → TASM 局部变量（本次新增，NASM 语义）。
- 没有 `:` → 保持 tatum 既有的宏局部标签（`%local a, b`）。这是**有意偏离**
  NASM 3.02：3.02 对 `%local foo` 报 `` syntax error processing `%local'
  directive ``（宏局部标签只能用 `%%foo`）。tatum 的这个形态已在
  `keywords.md` §4.9 与矩阵之外的用例里公开，收窄它属于破坏性变更，
  不在本卡范围；记入 `docs/comparison/nasm-macro-gap-2026-11.md` 的偏离表。

栈帧状态（`StackSize`/`StackPointer`/`ArgOffset`/`LocalOffset`）放在 `PP`
上，**全局**、不进上下文帧，与 NASM 的静态变量等价。

`%arg`/`%local` 定义的宏是**全局**单行宏（`ms_put`），不是上下文局部宏。

### D6 诊断码 `PP090`–`PP096`

| 码 | 级别 | 含义 |
| --- | --- | --- |
| `PP090` | error | `%$name` 的上下文栈为空 |
| `PP091` | error | `%$` 的个数超过上下文栈深度 |
| `PP092` | error | `%pop` 的上下文名与栈顶不匹配 |
| `PP093` | warning | 上下文名之后的多余记号被忽略 |
| `PP094` | error | `%stacksize` 的模型缺失或非法 |
| `PP095` | error | `%arg`/`%local` 的声明缺名字、缺冒号或缺类型 |
| `PP096` | error | `%arg`/`%local` 的类型不是尺寸名（`byte`…`zword`） |
| `PP097` | error | `%local` 需要当前上下文已有 `%assign` 形态的 `%$localsize` |

（`PP096` 是「类型无法解析」，与 `PP095` 的「结构性缺失」分开：NASM 两种
文案也不同——`missing size type parameter` vs `invalid size type`。
`PP097` 也是**有意偏离**：NASM 那里是「`4+` 表达式语法错」，tatum 换成一条
说明白的话；另外 tatum 只认 `%assign` 建立的数值定义，`%define %$localsize 8`
会报这一条，而 NASM 会展开再求值。）

## 4. 后果

- 5.10 / 5.11 共 **6 条 `gap` → `same`**（`pop-name`、`ctx-label`、
  `ctx-outer-label`、`ctx-macro`、`arg`、`local`），另补 11 条钉口径用例
  （匿名 `%push`、`%pop` 名字大小写、`%$$` 三层、`flat64`、`small`/`large`、
  `oword` 对齐、`%local` 的 `%$localsize` 累加、局部宏名大小写）。
- 宏矩阵 **161 条 129/13/17/2 → 172 条 146 same / 13 diff / 11 gap /
  2 nasm_err**，`EXPECT` 32 → 26，与登记零不符；5.10 **12/12**、
  5.11 **7/7**。
- 诊断码 464 → **472**（`PP090`–`PP097`），覆盖 721 → **738**；
  `test_directives` 1205 → **1313** checks；CTest **280/280** 双档、
  `unit_tests.py` **268**、七道文档门禁全绿。
- 破坏性：`%pop` 从「一律报错」变成接受名字；`PP044`/`PP045` 的文案与
  语义收窄。`%local` 的无冒号形态不变。
- 已知边界：`%$name` 未命中导致的 `..@N.name` 标识符会进入汇编器，若该
  上下文从未定义过该标签，错在汇编层（`AS` 码）而不是预处理层——与 NASM
  一致，不额外拦截。
