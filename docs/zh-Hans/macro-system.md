---
title: 宏系统设计规范
doc_id: MACRO
version: 0.32
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-24
category: design
source_of_truth: true
---

# 宏系统设计规范

## 1. 范围

本文档描述 `%` 前缀宏预处理器（`--syntax=nasm`）的数据结构与展开语义，作为实现与测试的依据。用户可见的语法、示例与限制见 [`docs/keywords.md`](keywords.md)；模块分层与整体数据流见 [`docs/high-level-design.md`](high-level-design.md)。

第 1–9 节只覆盖该预处理器宏系统；其行为与 `src/macro.c`、`src/preproc.c` 的实现一致。自 ADR-0260 起，每个 `--syntax` 方言各自拥有一个宏/展开阶段：`%` 指令系统——§2.1 中的所有 `MK_*` 类型，包括 `%define`/`%idefine` 的 `MK_LAZY`——运行在 `--syntax=nasm` 下（默认：`%` 预处理 → 在内存中汇编；`-E` 只展开；`--no-preprocess` 直接汇编已展开文本）。`--syntax=masm` 与 `--syntax=asm86` 运行 MASM 文本预处理器（`MACRO`/`REPT`/`IF`/`INCLUDE`）。`--syntax=tatum`（默认）不运行 `%` 预处理器：它拒绝 `%define` 之类的 `%` 指令（`AS165`，指向 `#` 指令或 `--syntax=nasm`），改用自身的卫生 `#` 指令宏系统（`#const`、`#var`、`#expr`、`#macro`、`#for`、`#while`、`#repeat`）；其规范性规则见 [`docs/syntax-v0.1.md`](syntax-v0.1.md)，§10 是它背后的设计记录。

### 1.1 各 `--syntax` 方言的宏机制

每个方言各拥有唯一的宏/展开阶段，下表是快速对照。第 2–9 节是 `%` 方言的规范性参考，[`syntax-v0.1.md`](syntax-v0.1.md) §4–§5 是 `#` 方言的规范性参考，[`design-frontends.md`](design-frontends.md) §2.4 记录了 MASM 文本预处理器；下文 §11、§12 是本文档对 MASM 与 `#` 系统的规范摘要。

| `--syntax` | 宏定义 | 调用 | 形参 | 重复 | 局部标号 | 文本替换 |
| --- | --- | --- | --- | --- | --- | --- |
| `tatum`（默认） | `#macro NAME(p) { … }` | `NAME(args)` | 具名，支持默认值与变参 | `#for` / `#while` / `#repeat` | `#local a, b` | `#const` / `#var` / `#expr` |
| `nasm` | `%macro NAME 1-2` … `%endmacro` | `NAME arg` | 位置参数 `%1`、`%2`、… | `%rep` … `%endrep` | `%%label` / `%local` | `%define` / `%assign` / `%xdefine` |
| `masm` / `asm86` | `NAME MACRO p` … `ENDM` | `NAME arg` | 具名，`:REQ` / `:=default` / `:VARARG` | `REPT` / `IRP` / `IRPC` / `WHILE` … `ENDM` | `LOCAL a, b` | `EQU` / `TEXTEQU` / `CATSTR` |

#### 1.1.1 `--syntax=tatum`（默认）——卫生的 `#` 宏

原生 `#` 元语句在执行器中展开，没有独立的文本预处理器。形参类别（`tokens` / `ident` / `value` / `stmt`，外加操作数检查 `reg` / `mem` / `imm`）在调用处校验，因此错误的实参形状会在宏调用处失败，而不会在下游以难懂的编码错误浮现。

**场景——常量/表达式槽位 + 按操作数形状特化的宏：**

```text
#const MAX = 8

#expr align_up(v: value, a: value) = ((v) + (a) - 1) & ~((a) - 1)

#macro push_all(regs: tokens) {
    #for (r in regs) { push r }
}

#macro load(dst: value, src: value) {
    #if is_reg(dst) && is_imm(src)
        mov dst, src
    #elif is_reg(dst) && is_mem(src)
        mov dst, src
    #endif
}

push_all([rax, rbx, rcx])   // push rax / push rbx / push rcx
load(rax, 1)                // mov rax, 1
load(rax, [rbp - 8])        // mov rax, [rbp - 8]
```

`#const`/`#var` 在展开期绑定值，`#expr` 在调用处求值，`#macro` 替换语句。内省内建（`defined()`、`is_macro()`、`is_reg()` 等）见 [`syntax-v0.1.md`](syntax-v0.1.md) §4.2.2；§12 是其规范摘要，§10 是设计记录。

#### 1.1.2 `--syntax=nasm`——`%` 文本预处理器

`%` 预处理器先运行，随后把展开后的文本在内存中汇编（或加 `-E` 仅输出展开文本）。第 2–9 节是完整参考。

**场景——用 `%rep`/`%rotate` 遍历变长实参列表：**

```asm
%macro push_regs 1-*
    %rep %0
        push %1
        %rotate 1
    %endrep
%endmacro

push_regs rax, rbx, rcx   ; push rax / push rbx / push rcx
```

单行 `%define`/`%xdefine`/`%assign` 负责文本与数值替换（§3）；`%macro` 负责多行宏体（§4）；`%use <package>` 加载六个内建宏包（§3.13）。

#### 1.1.3 `--syntax=masm` / `--syntax=asm86`——MASM 文本预处理器

两个方言运行同一个 MASM 文本预处理器（`MACRO`/`REPT`/`IF`/`INCLUDE`）。`asm86` 是面向 PC BIOS 源码的冻结 16 位子集（ADR-0162）；`masm` 加入 [`design-frontends.md`](design-frontends.md) §2.4 记录的完整批次。

**场景——带默认值与每次调用独立局部标号的宏：**

```asm
.model small
.code
load_pair MACRO a:=<7>, b:=<8>
    LOCAL skip
    mov ax, a
    mov bx, b
    jmp skip
    inc ax          ; 永不执行
skip:
ENDM

start:
    load_pair          ; mov ax, 7 / mov bx, 8
    load_pair 1, 2     ; mov ax, 1 / mov bx, 2
end start
```

`&` 把形参与相邻文本拼接（`mov &reg&x, v`），`!` 转义下一个字符，`<>` 中的文本按字面处理（其中的逗号不拆分实参）。文本等价用 `EQU`/`TEXTEQU`/`CATSTR`/`SUBSTR`/`SIZESTR`/`INSTR`；§11 是完整规范。

## 2. 数据结构

### 2.1 `Macro`

| 字段 | 含义 |
| --- | --- |
| `name` | 存储键；`i` 变体已小写化 |
| `decl_name` | 声明时的原始拼写，供 `%??` 使用 |
| `kind` | `MK_LAZY` / `MK_EAGER` / `MK_NUM` / `MK_MULTI` |
| `icase` | 是否大小写不敏感（`%idefine`、`%imacro` 等） |
| `recursive` | 是否允许递归（`%rmacro`/`%irmacro`） |
| `nparams` | 单行宏形参个数；多行宏等于 `max_params` |
| `paren_decl` | 定义时是否书写了 `()`，决定零参函数式宏 |
| `body` | 替换体记号；`MK_NUM` 时为空 |
| `value` | 仅 `MK_NUM`：定义时求值得到的 int64 |
| `lines` / `n_lines` | 仅 `MK_MULTI`：捕获的宏体原始逻辑行 |
| `min_params` / `max_params` | 仅 `MK_MULTI`：实参个数范围 |
| `defaults` / `n_defaults` | 仅 `MK_MULTI`：可选参数默认值 |

### 2.2 `MacroStore`

- 链式哈希表，1024 个桶，哈希函数 FNV-1a。
- 键为 `Macro.name`；大小写敏感与不敏感定义共享存储键。单行宏与相同参数范围的多次定义后定义者覆盖前者；多行宏在同一键下可保存多个参数范围不重叠的重载定义。
- `ms_put` 同键替换并返回是否发生替换（用于单行宏重定义警告）。
- `ms_put_multi` 用于多行宏：同键同参数范围替换（返回 `MS_PUT_REPLACED`）；范围不重叠时追加为重载（`MS_PUT_ADDED`）；范围重叠返回 `MS_PUT_OVERLAP` 并回传冲突的已有范围；同一名字（忽略大小写）大小写敏感性不一致返回 `MS_PUT_CASE_CONFLICT`。
- `ms_find_multi_args` 按实参个数在精确键与 i 变体键中选择定义，`*n_defs` 回传同名定义数量，用于区分“无匹配重载”与“无定义”。
- `ms_find` 精确匹配；`ms_find_icase` 只命中 `icase == true` 的宏。
- `n_icase` 记录存储中 i 变体宏的数量；为 0 时跳过不敏感查找，避免为每个标识符做一次小写化比较。删除或替换最后一个 i 变体后计数归零。
- `PP` 持有两个独立的 `MacroStore`：`macros` 存单行宏，`mmacros` 存多行宏。两者的键空间互不影响。
- 不敏感查找的小写化优先使用 128 字节栈缓冲，只有超长名字才分配堆内存。
- `ms_remove` 先精确匹配，再尝试不敏感匹配；命中的同名多行宏重载全部删除。

### 2.3 命名空间

- `%define`/`%xdefine`/`%assign` 及字符串宏指令使用单行宏存储 `macros`；`%macro`/`%imacro`/`%rmacro`/`%irmacro` 使用多行宏存储 `mmacros`。同名定义可同时存在于两个命名空间，互不覆盖，也不产生重定义警告。
- 展开与调用按位置选择命名空间：单行宏展开只查 `macros`；行首标识符优先按多行宏调用解析（查 `mmacros`），未命中再走单行宏展开。
- `%ifdef`/`%ifndef` 在任一命名空间中命中都视为已定义；`%ifmacro`/`%ifnmacro` 只检查多行宏命名空间，任意一个重载存在即视为已定义。
- `%undef` 删除两个命名空间中的同名定义（多行宏含全部重载）；两者均无该宏时警告。`%unmacro` 与 `%unimacro` 只删除多行宏定义（含全部重载），未找到时警告；两者语义相同，**参数计数不参与定位**——`%macro d 1-2` 之后 `%unimacro d 0` 照样删掉（NASM 实测，ADR-0076 D6）。
- 同一命名空间内：单行宏重定义报告警告并替换；多行宏按参数范围重载，同范围才视为重定义并替换（详见 4.2）。
- 指令名本身大小写不敏感，宏名大小写敏感（`i` 变体除外）。

## 3. 单行宏

### 3.1 定义时处理

- `MK_LAZY`（`%define`/`%idefine`）：保存宏体原文记号。
- `MK_EAGER`（`%xdefine`/`%ixdefine`）：定义点先展开宏体，保存展开结果。
- `MK_NUM`（`%assign`/`%iassign`）：定义点展开并求值为 int64，只保存数值；调用时展开为十进制字面量。**没有例外**——字符常量在表达式中是 1..8 字节小端打包的整数（`'ab'` → 25185），`%assign ch 'ab'` 存的就是 25185，展开为 `db 25185`（ADR-0051 D1）。
- 折叠字符常量时在**定义点**发一条警告，指向字符串宏的正确写法（ADR-0051 D2）：

  ```
  test.tasm:1: warning: character constant 'ab' folded into 25185 in
               '%assign ch'; use %define for a string macro
  ```

  判据是「宏体恰好是单个字符常量记号，且**解码后** ≥2 字节」：`'ab' + 0` 这类参与运算的写法属于求值意图，不告警；单字节常量（`'A'`）也不告警——折成字符码不丢信息，`%define K 'A'` 之后 `db K` 出的还是 `41`，那条「改用字符串宏」的建议在这里是错的（ADR-0068 D9）。告警不阻断构建。转义只属于反引号（ADR-0069）：`%assign NL` + 反引号常量 `` `\n` `` 折成 10，`db NL` 出 `0A`；而 `%assign BS '\n'` 是**两个字节**（`5C 6E` = 28252），会触发 `PP027`，文案改为指路反引号（单引号不处理转义）。
- 因此 `%assign ch 'ab'` 后 `db ch` 会报 `value 25185 out of range for db`（ADR-0031 D2 的不静默出码），而 `dw`/`dd`/`dq ch` 写出的仍是字符字节（`61 62`，后两档零扩展到元素宽度），与 NASM 一致。要按字符逐字节写出，用 `%define ch 'ab'` 或直接 `db 'ab'`。NASM 的 `%assign` 路径同样折成 25185，只是 `db` 处告警后截断——那是本项目的既有偏离，不是本次引入的。
- 这条契约由**端到端**用例钉住（`golden_assign_charconst_db`）：preproc 先产出含 `db 25185` 的中间文本，再喂给 lang 要求 `AS023` 拒收且不留产物。正向用例 `golden_assign` 里**不写裸 `db ch`**——它会把一个下游必然拒收的中间产物钉进期望文件，让期望本身不可汇编；那里只留 `dw ch` 一种合法写法（与元素宽度一致，装得下折叠值）。
- 「折成 25185 之后写出来到底是什么字节」由另一条**真汇编**的端到端用例 `golden_assign_charconst_bytes` 断言：`%assign` 折叠值按 `dw`/`dd`/`dq` 写回、`db 'ab'` 字符串路径、`%define` 字符串宏，三条路线给出的是同一批字符字节（宽度 > 1 时零扩展）。前段用例只比较中间文本，字节要跑一遍 lang 才验得到——因此那里**也不写** `db ch & 0xFF`：它只留低位 `61`、把 `'b'` 丢掉，与 `trunc`/掩码的单测重复，作为正向样例只会把真正该看的等价关系掩掉。
- 长度校验由表达式求值完成：超过 8 字节的字符常量（`'abcdefghi'`）报 `character constant too long (max 8 bytes)`；NASM 只告警并截取前 8 字节。表达式中的双引号字符串同样报错。

定义时丢弃宏体中的注释与 `%dnl` 之后的内容；`%N` 在此阶段转换为参数记号并校验 N 不超过形参个数。形参列表中的名字也在此时完成校验与替换：宏体中文本与形参名完全相同（大小写敏感）的 `TK_IDENT` 记号转换为参数记号，字符串常量与 `%name` 记号不参与匹配；重复形参名报错。宏体存储时不再保留形参名。

### 3.2 调用识别

- 无括号声明（`%define NAME ...`）：宏名以裸标识符出现即视为调用。
- 有括号声明（`%define NAME(p1,...) ...` 或 `%define NAME()`）：必须紧邻无空格的 `(` 才视为调用，否则按字面量保留且不报错。
- 实参个数必须与声明一致，否则报错。

### 3.3 实参处理

- 实参按顶层逗号切分；圆括号内的逗号不切分。单行宏不跟踪方括号 `[]`（多行宏调用则同时跟踪 `()` 与 `[]`）。
- 花括号 `{...}` 用于分组：内部逗号不切分，花括号本身被剥离。
- 实参在代入前**各自递归展开**（m4 式预展开）。此时被调用宏尚未压入展开栈，因此实参可以再次调用该宏。
- `%0` 为实参个数；`%1..%N` 与形参名引用均为对应实参的记号克隆，首记号继承调用处的空白与列号。形参名在定义期已转换为与 `%N` 相同的参数记号，因此两种写法行为一致。
- 显式空实参计入实参个数：`(a,)` 为 2 个，`(a,,c)` 为 3 个。**`()` 的口径取决于宏本身**：`%define f()` 是零参函数式宏，`f()` 是 0 个实参；而形参个数 > 0 的单行宏，`f()` 是**一个空实参**（NASM 口径，实测 `%defineq(a,b)` + `q()` 的报错是「exists, but not taking 1 parameter」）。是否“非空”由 `%ifempty`/`%ifnempty` 显式检测，`%0` 不区分。

实参分解的具体算法由 `parse_args`（单行宏调用，`src/preproc.c`）实现，多行宏调用使用规则相同的 `split_args`。分解并非简单地“按逗号切”，而是维护两个计数器：

- `depth`：跟踪嵌套括号层级。`parse_args` 进入宏调用左括号后初始为 `1`；单行宏只跟踪 `()`，多行宏的 `split_args` 同时跟踪 `()` 与 `[]`。
- `brace`：跟踪 `{}` 的嵌套层级。

只有同时满足 `depth == 1 && brace == 0` 的**顶层逗号**才是参数分隔符（`split_args` 处理的是不带外层括号的记号流，故以 `depth == 0 && brace == 0` 为判定条件）。三类括号的语义区别如下：

| 符号 | 是否保留在参数内 | 作用 |
| --- | --- | --- |
| `(` | 保留，且 `depth++` | 普通嵌套括号，括号内逗号不切分 |
| `)` | 保留，且 `depth--` | 同上 |
| `{` | 剥离（不进参数），`brace++` | 纯分组：把含逗号内容捆成一个实参 |
| `}` | 剥离（不进参数），`brace--` | 同上 |

> 注：单行宏 `parse_args` 只跟踪 `()`，不跟踪 `[]`；多行宏 `split_args` 额外跟踪 `[]`（`[` `]` 保留在实参内并影响 `depth`）。

关键代码（`parse_args` 中括号与逗号的判定）：

```c
if (t->kind == TK_PUNCT && strcmp(t->text, "{") == 0) {
    brace++;
    have_any = true;
    continue; /* 花括号剥离 */
}
if (t->kind == TK_PUNCT && strcmp(t->text, "}") == 0 && brace > 0) {
    brace--;
    have_any = true;
    continue; /* 花括号剥离 */
}
if (t->kind == TK_PUNCT && strcmp(t->text, ",") == 0 &&
    depth == 1 && brace == 0) {
    /* 顶层逗号：切分实参 */
    ...
}
tv_push(&cur, tok_clone(t)); /* 其余记号（含花括号内逗号）进入当前实参 */
```

以 `AREA(1 + 2, {3, 4})` 为例逐步分解：

| 步骤 | 读到的记号 | 状态变化 | 当前参数内容 |
| --- | --- | --- | --- |
| 1 | `(` | 进入宏调用，`depth=1` | — |
| 2 | `1` `+` `2` | 普通记号，push | `1 + 2` |
| 3 | `,` | `depth==1 && brace==0` → 切分 | 参数 1 = `1 + 2`，开始新参数 |
| 4 | `{` | `brace=1`，剥离 | （空） |
| 5 | `3` `,` `4` | `brace==1`，逗号非顶层 → 全部 push（逗号保留） | `3 , 4` |
| 6 | `}` | `brace=0`，剥离 | `3 , 4` |
| 7 | `)` | `depth=0`，结束 | — |

最终分解为两个实参：`1 + 2` 与 `3 , 4`（花括号被剥掉、中间的逗号作为普通记号保留在实参内）。花括号的价值在于把本身含逗号的内容捆成一个实参：`AREA(1 + 2, 3, 4)` 会切成 3 个实参，而 `AREA(1 + 2, {3, 4})` 的第 2 个实参是完整的 `3, 4`。花括号被剥离（`continue` 而非 `tv_push`），因此宏体拿到的实参不带 `{` `}`。

### 3.4 展开与重扫

展开引擎按“不动点重扫”工作：

1. 克隆替换体，压栈后递归展开替换体。
2. 用展开结果替换原调用区间。
3. 扫描位置跳过已完全展开的替换区间，避免无限重扫。

特例：替换体尾记号是函数式宏，且原文紧随其后有无空格 `(` 时，从替换起点重扫，以覆盖“宏别名后紧跟调用括号”的场景。

替换全部完成后，输出渲染为文本（空白归一化规则见 [`docs/keywords.md`](keywords.md) 第 8 节）。

### 3.5 自递归保护

- 展开期间当前宏被压入 `exp_stack`；若其名字在自身展开结果的重扫中再次命中，则跳过展开，输出字面量。因此 `%define foo foo` 不会死循环。
- 单行宏展开与多行宏/`%rep` 执行共享深度上限（内置默认 `TATUM_DEFAULT_MAX_DEPTH = 256`，可用配置键 `max-depth` 或命令行 `--max-depth` 调整），超出报错。

### 3.6 `%0` 的设计理由

`%0` 表示实参个数，而不是单独的 `%argc` 类内建名，理由如下：

- **索引机制统一**：`%1..%N` 引用第 N 个实参，`%0` 引用“第 0 号槽位”——槽位内容固定为实参个数。用户在宏体内只需记住“`%` 后数字即参数索引”一条规则，不引入新的保留字或第二套计数语法。
- **与 NASM 的认知兼容**：NASM 的 `%0` 语义相同，熟悉 NASM 的用户零学习成本。Tatum 的差异是 `%` 后的整串数字作为一个参数记号（§3.1），因此 `%12` 即第 12 参，无需 NASM 的 `%{10}` 消歧写法。`%00` 的局部标签前缀含义只在多行宏体中生效（§4.3 的替换表先于数字索引匹配）；单行宏体中 `%00` 按纯数字解析为索引 0，与 `%0` 相同。
- **计数口径 = 补齐后的实参个数**（ADR-0076 D3，NASM 语义）：多行宏先把实参补到 `min + 默认值个数`（截断到 `max`），`%0` 取补齐后的个数——`%macro r 1-3 7` 调 `r 5` 时 `%0` 是 **2**，而 `%macro r 1-3`（无默认值）调 `r 5` 时是 1。显式空实参仍计入（§3.3）；贪婪形态（`1+`）不补齐，`%0` 恒为 `min`。`%0` 不因 `%rotate` 改变（§4.5）。实参个数是调用时的事实、宏帧的常量；旋转只重排 `%1..%N` 的指向。若 `%0` 随旋转变化，`%rep` + `%rotate` + `%exitrep` 遍历实参的惯用法将失去终止依据。
- **取舍**：`%0` 只提供个数，逐参处理需配合 `%rep`/`%rotate`（§4.5、§5）。GAS 的 `.macro` 与 MASM 宏没有等价内建（GAS 只能借 `\@` 唯一序号技巧），说明这是可选但便利的设计，而非宏语言的必需品。

### 3.7 空宏的空白处理

宏体为空时（如 `tests/golden/cases/define_basic.tasm` 的 `%define EMPTY`），展开把调用记号连同文本删除，但空白不归宏所有：每个记号携带自己的前导空白（`sp_before`/`sp_count` 与原始空白文本 `ws`），删除的只是记号本身。空宏前导空白的处置如下：

- 默认（`empty-ws=keep`）：若调用记号带前导空白且其后还有记号，前导空白并入下一个记号——空白文本按原顺序拼接、空白计数相加（“默认不丢字节”）。
- `empty-ws=drop`：仅当后继记号也携带空白时，删除后继空白、只保留调用记号的前导空白；其余情况与 keep 相同。
- 行尾的空宏没有后继记号，其前导空白随宏一起消失。

以 `%define EMPTY` 为例，各搭配的输出如下：

| 输入 | keep（默认） | drop |
| --- | --- | --- |
| `db EMPTY 7`（前后各 1 个空格） | `db  7`（两段叠加） | `db 7` |
| `db  EMPTY 7`（前 2 后 1） | `db   7` | `db  7` |
| `db EMPTY  7`（前 1 后 2） | `db   7` | `db 7` |
| `db EMPTY,7`（仅前导空白） | `db ,7` | `db ,7` |
| `db ,EMPTY 7`（仅后继空白） | `db , 7` | `db , 7` |
| `db EMPTY`（行尾，仅前导空白） | `db` | `db` |
| `db<TAB>EMPTY<SP>7`（前导 TAB、后继空格） | `db<TAB><SP>7` | `db<TAB>7` |

设计理由：

- **keep 为默认**遵循“默认不丢字节”原则：空宏删除后空白总量不变，两侧空白按原顺序拼接。代价是视觉上的双空格——`db  7` 看起来像疏漏，实际是前导与后继两段空白的如实保留。
- **drop 面向修饰符占位用法**：宏作为可选修饰符删除后，期望相邻记号回到单空格分隔而不是留下双空格，此时显式配置 `empty-ws=drop`（`tests/golden/cases/empty_ws.tasm` 的 `empty_ws_keep`/`empty_ws_drop` 用例覆盖两种取值）。
- 该差异只在 `whitespace=preserve`（默认）下可见：`normalize` 模式渲染时把记号间空白统一归一化为单个空格，keep/drop 的结果相同（选项仍被接受，便于脚本固定配置）。

### 3.8 自名、条件逗号与间接引用（NASM 方言）

以下四项在 `--syntax=nasm` 下与 NASM 3.02 逐字节对齐（ADR-0075），**单行宏与多行宏同口径**：

| 写法 | 语义 |
| --- | --- |
| `%?` / `%*?` | 调用时的名字拼写（`%*?` 是 2.15.04 前的历史拼写，与 `%?` 同义） |
| `%??` / `%*??` | 声明时的名字拼写（存于 `Macro.decl_name`） |
| `%,` | 紧随其后的形参展开**非空**时才产出一个逗号 |
| `%[...]` | 宏间接引用：括号内**完整展开**后取文本当宏名 |

`%?` 族在单行宏里也有效（早期文档记的「只在多行宏体中有意义」已作废）。词法上 `?` 不是标识符起始字符，`%*?` 是散件（`%` + `*` + `?`，`%*??` 更散成两个 `?`），因此在**构建宏体时**把它们合成一个 `TK_MREF`，语义交给 `substitute_args`；`%,` 同样在构建宏体时合成 `TK_MREF ","`。

`%[...]` 的括号内是**完整展开**而不是单层替换——判据是实测：

| 定义 | 表达式 | NASM 结果 |
| --- | --- | --- |
| `%define n bar`、`%define bar 7` | `%[n]` | `7` |
| `%define name bar`、`%define foo_bar 22` | `%[foo_%[name]]` | `22` |
| 同上再加 `%define n bar`、`%define bar 7` | `%[foo_%[name]]` | `foo_7`（未定义符号） |

第三行是关键：若按「单层替换」内层得 `bar`，会拼出 `foo_bar`；NASM 出 `foo_7`，说明内层也被完整展开。展开结果若不是宏名就**直接当内容**接上去（`%[bar]` 里 `bar` 的宏体是 `7`，结果就是 `7`）。未闭合报 `PP076`。

### 3.9 别名与清表（NASM 方言）

| 指令 | 语义 |
| --- | --- |
| `%defalias NAME TARGET` / `%idefalias` | 记别名，**不复制宏体**：展开时按 TARGET 的**当前**定义重定向 |
| `%undefalias NAME` | 只删别名，普通宏与多行宏不受影响 |
| `%ifdefalias` / `%ifndefalias`（含 `%elif…`） | 只认别名（普通宏不算） |
| `%aliases on` / `%aliases off` | 全局开关；off 时别名按未定义处理，原样留在输出里 |
| `%clear` | 清空**单行宏**表（含别名），多行宏不动 |
| `%clear defalias` | 只清别名 |
| `%defstr` / `%idefstr`、`%deftok` / `%ideftok` | 字符串宏指令的大小写不敏感变体 |

别名解析走 `macro_resolve()`：沿 `Macro.target` 找真正承载宏体的那一项，成环时靠展开栈（`exp_push`/`exp_pop`）+ 步数上限 64 断掉。因为不复制宏体，TARGET 之后被 `%undef` 或重定义，别名**跟着变**：

```
%define real 9
%defalias al real
%undef real
%define real 5
db al          ; NASM 与 tatum 都是 5
```

### 3.10 预处理器函数（NASM 方言，ADR-0077）

手册 5.5 的 26 个函数本质是**内建单行宏**：按实参展开为字符串，可用于任何会做单行宏展开的位置。因此它们和用户单行宏共用同一个展开循环（`pp_expand()` 的 `%name` 分支 + 一张分派表），不经过表达式解析器。

调用形态只认**紧邻无空格的 `(`**；没有 `(` 时按字面量透传。实参切分复用 `parse_args()`：`{}` 剥离、顶层逗号切分、圆括号配平（这正是 NASM 对函数实参的规则）。函数名大小写不敏感（`%EVAL` 与 `%eval` 等价）。

| 分组 | 函数 | 备注 |
| --- | --- | --- |
| 数值 | `%abs` `%eval` `%hex` `%count` `%find` `%findi` `%strlen` `%ord` `%limit` | `%abs` 按无符号幅值（`INT64_MIN` 不带负号）；`%hex` 小写 `0x`；`%eval` 多实参输出逗号分隔 |
| 字符串 | `%str` `%substr` `%strcat` `%hs2b` `%b2hs` `%chr` `%num` `%tok` | `%chr` 取 mod 256；`%b2hs` 小写；`%num` 见下 |
| 选择/空 | `%sel` `%cond` `%selbits` `%null` `%map` | 只展开被选中的实参 |
| 环境/文件 | `%env` `%realpath` `%pathsearch` `%depend` | 见下 |
| 谓词 | `%is*()` 26 个 | 见 §3.10.3 |

#### 3.10.1 缺省值与惰性

- `%substr()` 的缺省长度是 **`-1`**（到串尾），而**指令** `%substr` 的缺省长度是 `1`——两套口径并存，不要统一。
- `%ord()` 的缺省长度是 **`1`**（与 `%substr` 相反），索引同为 1 基、`start ≤ 0` 当 1。
- `%null()` 实参既**不展开**也不输出；`%sel`/`%cond`/`%selbits` 只展开选中那一个；`%find`/`%findi` 命中即停。
- **`%count` 只做 `%[...]` 间接展开**，单行宏与嵌套函数调用一概不展开：

  ```
  %define L a,b,46
  db %count(L)             ; 1
  db %count(%[L])          ; 3
  db %count(%count(1,2,3)) ; 1（内层根本没求值）
  db %count()              ; 1（空实参列表是一个空实参）
  ```

- **空展开不留记号**（`%sel` 越界、`%null`、`%!NAME` 找不到），被替换记号的前导空白交给其后那个记号：`db %sel(0,x), 3` → `db , 3`（不是 `db, 3`）。非空展开同理，接管者是新段的第一个记号——漏了两者会得到 `db,` / `dbhi` 这类黏连（ADR-0077 D3.1）。

#### 3.10.2 `%num` 与 `%limit`

`%num(value[, digits[, base]])`：第一实参按**无符号 64 位**编码。`digits` 为负（含缺省、`0`）时按自然长度；为正时短则左补 `0`、长则只保留**末位** `digits` 位（上限 255）。`base` 取 `2..64`，负值只认 `-2/-8/-10/-16`（分别前置 `0b/0q/0d/0x`）；字符集 64 号：`0-9 a-z A-Z @ _`。

`%limit(name[, which])` 的键名**沿用 Tatum `--max-*` 口径**，只有 `rep` 与 NASM 同名同义同默认值：

| 键 | 对应开关 | 默认 |
| --- | --- | --- |
| `rep` | `--max-rep` | 1000000 |
| `macro-levels` | `--max-depth` | 256 |
| `include` | `--max-include` | 64 |

`which` 取 `current`（缺省）/`reset`/`default`/`maximum`；尚无 `%pragma limit`，故 `current == reset`。未知键返回 `0`（`errors` 也算未知：`--max-errors` 只挂 lang 段）。

#### 3.10.3 `%is*()` 谓词族

每个 `%if` 变体都有一个对应函数（含 `%isn*` 负向形式），展开为 `1`/`0`，可在源码任意位置使用。Tatum 已实现的是「`%if` 条件已支持」的那批：

```
%is %isn %isdef %isndef %isdefalias %isndefalias
%isidn %isnidn %isidni %isnidni %isid %isnid
%isnum %isnnum %isstr %isnstr %istoken %isntoken
%isempty %isnempty %isctx %isnctx %isenv %isnenv
%ismacro %isnmacro
```

实现方式是构造「指令 + 实参」形状的记号流，喂给 `%if` 的**同一份**求值器，所以 `%isidn(a,a)` 与 `%ifidn a,a` 不会漂移。`%ifnum` 与 `%isnum` 都认可带 `+`/`-` 号的整数常量（`%isnum(-12)` 是 1）。

`%isdef(%strlen)` 是 `1`、`%isdef(strlen)` 是 `0`——预处理器函数在 `%` 前缀命名空间里，裸标识符不算。

未实现（依赖尚未落地的上游特性）：`%isdirective`/`%isndirective`（要 `%ifdirective`）、`%isusable`/`%isusing`（要 `%use`）、`%isfile`/`%isnfile`（要 `%iffile`）。

#### 3.10.4 环境与文件

| 函数 | 口径 |
| --- | --- |
| `%env(name[, default...])` | 变量存在 → 带引号的值；不存在 → 额外实参原样（可多个）；都没有 → 空串 |
| `%!NAME` | 变量值按词法切成记号插入；变量不存在 → 告警 `PP085` + 空展开 |
| `%realpath(s)` | 文件存在 → 绝对路径，否则原样（**不**搜 include 路径） |
| `%pathsearch(s)` | **只在 include 路径**里找（不查源文件目录、不查 CWD），找不到原样 |
| `%depend(s)` | 登记进依赖表并原样返回 |

#### 3.10.5 形参声明修饰符（`%define`）

手册 5.3.1 的三个修饰符在 Tatum 里按字面落地（`Macro.param_mod` 按形参顺序一项一字节）：

| 写法 | 语义 |
| --- | --- |
| `%define f(&x)` | 实参**展开后转引号字符串**；实参本身是字符串则再引一次 |
| `%define f(&&x)` | 同上，但实参已是字符串时不重复加引号 |
| `%define f(!x)` | 不剥空白与花括号（Tatum 的实参收集恒剥离，此位目前是占位） |
| `%define f(a+)` | 贪婪：末位形参吸收剩余实参（逗号连接） |

`&` 的口径容易误判成「只是要求展开」，实测会差出静默错字节：

```
%define p(x) x      db %map(p,1,2,3)   →  01 02 03（数值）
%define q(&x) x     db %map(q,1,2,3)   →  31 32 33（'1','2','3'）
```

### 3.11 杂项指令（NASM 方言，ADR-0078）

#### 3.11.1 `%ifdirective` / `%iffile` 与它们的 `%is*()`

| 指令 | 判定 | 备注 |
| --- | --- | --- |
| `%ifdirective <名>` | 该名字是不是**本实现**支持的预处理器指令或汇编伪指令 | 预处理器指令要带 `%`，伪指令用裸名；只看第一个记号 |
| `%iffile "<路径>"` | 该路径存在且是普通文件 | 实参**必须**是引号串；**不搜索** include 路径（要搜就 `%pathsearch()` 包一层） |

两者都可写成 `%is*()` 函数（`%isdirective(name)`、`%isfile("p")`）与负向形式（`%ifndirective`、`%isnfile` 等），还都有 `%elif…` 变体。引号串先解码再判，所以 `%ifdirective "%ifndef"` 与不带引号等价。

`%ifdirective` 回答的是 **Tatum 的能力**，不是抄 NASM 的表：

```
%ifdirective %define     ; 1
%ifdirective db          ; 1（汇编伪指令，裸名）
%ifdirective mov         ; 0（指令不是伪指令）
%ifdirective %use        ; 1（TC-117 起 %use 已实现）
%ifdirective align       ; 1（tatum 把它当伪指令；NASM 里是 stdmac 宏，答 0）
%ifdirective default     ; 1（TC-119 起 default rel|abs 已实现）
```

#### 3.11.2 `%note`、`%pragma`、`%line`

- `%note <消息>`：只往**清单**里写一行（控制台与错误输出都没有）。消息不加引号时其中的单行宏会被展开；没有 `-l` 时是纯 no-op。Tatum 只在**预处理清单**（`--syntax=nasm|masm|asm86` 下的 `-E` 加 `-l`）里渲染它，汇编清单不渲染（ADR-0078 D4）。
- `%pragma <命名空间> <指令> [实参…]`：**未知的 pragma 不是错误**，一律静默忽略。已实现 `ignore`（无条件忽略）、`preproc sane_empty_expansion`（只记账）、`limit <键> <值>`（`rep`/`macro-levels`/`include`，值必须十进制，0 表示不限制）。
- `%line n[+m] [文件]`：把报告用的行号/文件名改掉，**不影响字节**。`n` 是本行对应的行号，其后每行加 `m`（缺省 1，`+0` 表示都同号），`n` 可以是 0；作用域是当前文件（`%include` 进新文件时还原）。汇编清单与行标记会跟着走，但 `asm` 前端的**诊断**行号仍按中间流行号报（BUG-025，未修）。

### 3.12 上下文局部名与栈帧（NASM 方言，ADR-0079）

#### 3.12.1 `%$name` / `%$$name`

`%push` 压入的每个上下文都有自己的**局部命名空间**：

| 写法 | 含义 |
| --- | --- |
| `%$name` | 栈顶上下文的局部名（向上数第 1 层） |
| `%$$name` | 再上一层（第 2 层），依此类推——`$` 的个数就是层数 |

局部名有两种身份，按「先查局部宏」判定：

```
%push c
%define %$loc 4      ; 定义本层局部单行宏（大小写敏感）
db %$loc            ; → db 4
%$val equ 7         ; 没定义过局部宏 %$val：按标识符处理
db %$val            ; → db ..@1.val
%pop
```

- 未命中局部宏时降级为标识符 `..@<上下文序号>.<名字>`。序号是**创建序号**（全局单调递增，`%push` 一次加一，弹出不回收），与 `%%label`/`%local` 用的宏调用序号是两套计数器。
- 局部宏名**大小写敏感**（`%$Loc` 与 `%$loc` 互不相干）；`%pop NAME` 的上下文名比较却**大小写不敏感**，且名字不匹配时**不弹栈**（只报错），否则后续 `%$name` 会整体错位。
- `%push` / `%repl` 可以不带名字（匿名上下文），`%pop` 也可以不带名字；省略名字时 `%ifctx a` 一律为假。
- 没有 `%push` 时用 `%$name` 报 `PP090`；`$` 的个数超过栈深报 `PP091`。

#### 3.12.2 `%stacksize` / `%arg` / `%local NAME:SIZE`

这三条是 TASM 风格的栈帧辅助，**只定义名字、不生成任何代码**，与 `bits` 无关（状态是全局的，`%pop` 之后仍然有效）：

| 模型 | 对齐粒度 | 基址寄存器 | 第一个参数 |
| --- | --- | --- | --- |
| `flat` | 4 | `ebp` | `ebp+8` |
| `flat64` | 8 | `rbp` | `rbp+16` |
| `small` | 2 | `bp` | `bp+6` |
| `large` | 2 | `bp` | `bp+4` |

```
%stacksize flat
%arg a:word, b:dword      ; a ≡ (ebp+8)、b ≡ (ebp+12)：按 4 字节栈槽对齐
%arg c:oword              ; c ≡ (ebp+16)，步长 16
mov eax, [a]              ; → mov eax, [(ebp+8)]
```

- 每个名字被定义成**全局**单行宏（`%pop` 之后仍可见），展开体是 `(寄存器±偏移)`，所以取值要自己写方括号。
- `%local NAME:SIZE` 用**负**偏移，并在指令末尾把 `%$localsize` **累加赋值**（`%$localsize = 本次总量 + 旧值`），所以要先在当前上下文里 `%assign %$localsize 0`：

```
%push f
%assign %$localsize 0
%stacksize flat
%local t:dword            ; t ≡ (ebp-4)，%$localsize 变成 4
%local u:word             ; u ≡ (ebp-8)
%pop
```

- `%local` 有两种含义，按**第一个名字后面有没有冒号**区分：有冒号是这里的 TASM 局部变量；没有冒号（`%local a, b`）是 §4.9 的**宏局部标签**。NASM 3.02 对后者直接报语法错（它只认 `%%foo`），Tatum 保留旧形态，属有意偏离（ADR-0079 D5）。
- 尺寸名只认 `byte`/`word`/`dword`/`qword`/`tword`/`oword`/`yword`/`zword`，其它名字报 `PP096`；结构缺失（缺名字/冒号/类型）报 `PP095`；`%stacksize` 的模型非法报 `PP094`；`%local` 找不到 `%$localsize` 报 `PP097`。

### 3.13 标准宏（NASM 方言，ADR-0080）

`__?…?__` 族是**无参内置宏**（与 `__FILE__` 并列），大小写敏感，`%ifdef`/ `%undef` 自动生效。27 个名字里常用的取值形态：

| 形态 | 宏 | 说明 |
| --- | --- | --- |
| 数值 | `LINE` / `BITS` / `PASS` | `PASS`：只预处理 3、汇编终趟 2 |
| 引号串 | `FILE` / `DATE` / `TIME` / `NASM_VER` | Tatum 的 `FILE` 用反引号（`db` 字节同，`%defstr` 文本不同） |
| 裸标识符 | `PTR` / `OUTPUT_FORMAT` / `NASM_MAJOR` 等 | `db __?OUTPUT_FORMAT?__` 因而不是数据串 |
| 记号序列 | `SECT` / `DEFAULT` / `NASM_LIMITS` | `SECT` 默认 `[section .text]` |

- `__?LINE?__` 取**记号所在行**：多行宏体内是定义处行号，与 `__LINE__`（调用点）不同。
- `__?SECT?__` 只被**裸** `section NAME` 更新，`[section NAME]` 不更新；Tatum 没有 `segment`/`absolute` 指令。
- 版本族报**方言兼容级别 3.02**（`__?NASM_VER?__` = `"3.02"`、MAJOR 3、MINOR 2，`VERSION_ID` = `0x03020000`），不是 Tatum 自身版本；`__?NASM_LIMITS?__` 与 `%limit` 同源报 Tatum 自己的极限名。
- 已知偏离：`-E` 下 `BITS`/`PTR` 反映 `[bits]`（NASM 恒 16）；Tatum 不支持 `[default]`，`DEFAULT` 恒报默认串；`SOURCE_DATE_EPOCH` 不生效。

汇编侧三个标准宏（只在 `--syntax=nasm` 下认）：

```
struc pt, -40        ; pt = pt.x = -40，pt_size = 4；无逗号形式仍拒
 .x resd 1
endstruc
db 1
alignb 4             ; 填 0 → 01 00 00 00；struc 内只推进绝对偏移
sectalign 16         ; 单调抬节对齐、不生成字节；on/off 只切标志
```

`alignb` 复用 `align` 的参数校验（`AS132`–`AS136`）；`sectalign` 的对齐值缺失、非常量或不是 2 的正幂报 `AS248`。

### 3.13 标准宏包 `%use`（ADR-0081，TC-117）

`%use <包名>` 加载 NASM 3.02 的六个内嵌宏包；包名大小写不敏感，可裸写或带引号。**包源码编进二进制**，`-I` 指目录也不会改成从文件加载，这点是有意与 `%include` 区分的。重复加载无副作用；未知包报 `PP099`。

| 包 | 典型用法 | 额外说明 |
| --- | --- | --- |
| `altreg` | `mov r0l, r3h` | 数字寄存器别名 |
| `smartalign` | `align 16` | 覆盖内置 `align`，按模式生成多字节 nop |
| `fp` | `dd float32(1.5), float32(Inf)` | `floatize` 出整数位模式；`bf16` 多行宏 |
| `ifunc` | `dd ilog2(8)` | `ilog2e/w/f/c` 四种非 2 幂口径 |
| `masm` | `mov eax, dword ptr foo` | 吞掉 `flat:`；包内 `default rel` 仍只在加载时吞掉，用户侧已由 TC-119 支持 |
| `vtern` | `vpternlogd xmm1,xmm2,xmm3,0xaa` | `%?` 自名调同名真指令，不递归 |

能力谓词按**包表**与**本文件加载状态**判定，不按宏是否定义：

```
%ifusable fp        ; 1（这个版本有 fp 包）
%ifusing  fp        ; 0（本文件还没 %use）
%use fp
%ifusing  fp        ; 1
db %isusable(fp), %isusable(nope), %isusing(fp), %isnusing(fp)   ; 1,0,1,0
```

否定/elif 形态 `%ifnusable`/`%ifnusing`/`%elifusable`/`%elifnusing` 与函数形态 `%isnusable()`/`%isnusing()` 同源。包源码里的非定义行不进 `-E` 输出，也不进清单；`%unmacro`/`%unimacro` 在加载期间对未定义静默。

`macros.pl` 注入的 `__USE_<PKG>__` 别名目标少一个下划线，这是 NASM 自身的笔误：跟着它做，`%use fp` 后 `%ifdef __?USE_FP?__` 为真、`__USE_FP__` 为假。不要「顺手修好」，否则会静默改用户分支。

`smartalign` 的 `%[...]` 紧贴标识符（如 `__?ALIGN_%[__?BITS?__]BIT_GROUP?__`）按「先粘成完整名字再展开」处理；`%assign` 在汇编前就能读到 `$`/`$$`，其中 `$$` 在 bin 平面模型下为 0。预处理器产出的 `..@N.name` 局部标号在两种方言下都整体扫描，不会因零长度记号卡死词法循环。

## 4. 多行宏

### 4.1 定义捕获

- `%macro`/`%imacro`/`%rmacro`/`%irmacro` 均以 `%endmacro` 结束。
- 定义时按**词法块**捕获两端指令行之间的全部逻辑行；同名嵌套按层数配对，四种形式都计入层数。
- 两端的指令行不属于宏体，也不产生输出。

### 4.2 调用与参数

- 调用位于行首，首个记号是宏名；也允许行首标签链前缀（连续的 `label:` 或 `label::`），每个标签按调用点单独成行输出，宏体随后展开，与 NASM 的「宏调用上的标签」语义一致。标签链后未命中多行宏时，整行按普通行处理。实参以顶层逗号分隔，`()`、`[]` 内的逗号不切分，花括号用于分组。
- 形参规格收四种形态（ADR-0076 D1）：`3`（精确）、`1-3`（区间）、`1-*`（无上界）、`1+`（**贪婪**，无上界且最后一个形参吸收剩余实参）。`1+` 调用 `g 1,2,3` 时 `%1` 是 `1,2,3`（一个实参），`%0` 是 1；`2+` 调 `t 1,2,3,4` 时 `%1`=`1`、`%2`=`2,3,4`、`%0`=2。贪婪形态不参与默认值补齐。`0+` 是 NASM 的退化形态，报 `PP012`。
- 同名定义按参数范围重载：范围相同视为重定义并替换；范围互不重叠时共存；范围重叠在定义时即报错（`overlaps existingdefinition`），因此调用时最多命中一个定义。同一名字的重载必须大小写敏感性一致。
- 调用按实际实参个数选择重载：无匹配时，单一定义沿用 `expects ... argument(s)` 诊断，多个定义报 `no overload of macro ... accepts ... argument(s)`。
- 调用时把实参列表补齐到 `min + 默认值个数`（再截断到 `max`）：第 k 个缺省实参取 `defaults[k - min_params]`，没有默认值则为空。补齐后的个数就是 `%0` 的口径（§3.6），也是 `%{A:B}` 端点的可取值范围。形参范围之内的更大索引（如 `1-3` 调 `r 5` 时的 `%3`）允许书写，展开为空。
- 默认值在建立宏帧之后逐项解析，因此其中的 `%N`、`%0`、`%%`、`%00`、`%?`、`%??` 可以引用已就位的实参与更早的默认值。
- 实参以文本方式代入宏体，在宏体行执行时才继续展开（与单行宏的预展开不同）。

### 4.3 宏体替换

宏体每一行执行前创建替换后的记号序列：

| 记号 | 替换为 |
| --- | --- |
| `%0` | 实际传入的实参个数（口径与设计理由见 §3.6） |
| `%1..%N` | 第 N 个实参的记号（超出补齐后个数则为空） |
| `%{A}` / `%{A:B}` | 第 A..B 个实参用逗号连接；A>B 反向；负索引从末尾计（`-1` 为最后一个）；端点越界报 `PP077` |
| `%+N` / `%-N` | 第 N 个实参必须是条件码：`%+N` 输出其小写规范化形式，`%-N` 输出**反向**条件码（`e→ne`、`z→nz`、`pe→po`）；非条件码报 `PP078` |
| `%%name` | 唯一局部标签 `..@<序号>.<name>` |
| `%00` | 局部标签前缀 `..@<序号>.` |
| `%local` 声明的名字 | 唯一局部标识符 `..@<序号>.<名字>` |
| `%?` / `%*?` | 调用时的名字拼写（`*` 形态是同义历史拼写） |
| `%??` / `%*??` | 声明时的名字拼写 |

- 序号按宏调用递增（从 1 开始），同一次调用内共享。
- 生成记号的行号统一指向调用行，诊断因此定位到调用点。
- `%local` 由宏帧保存声明列表，仅对声明之后执行的宏体行生效；`%local` 指令行本身豁免代入（其参数是声明名而非代码）。

### 4.4 执行模型

- 执行以“行源”为抽象：文件源按逻辑行读取；宏体与 `%rep` 正文是内存行源。
- 宏调用与 `%rep` 通过递归执行行源实现深度优先执行，深度与单行宏共享内置默认上限 `TATUM_DEFAULT_MAX_DEPTH`（可配置）。
- 宏帧保存宏体副本、实参列表、名字副本、局部标签序号与退出标志，避免执行期间 `%undef`/重定义导致悬空引用。
- 宏体行始终按记号渲染输出，不存在文件行的字节级恒等快速路径。

### 4.5 `%rotate`

- 仅可在多行宏体内使用。
- 先按补齐后的实参列表左移表达式指定的位数；负数等价右移，位数按列表长度取模。
- 影响同一宏上下文中后续行的 `%1..%N`；`%0` 不变（理由见 §3.6）。

### 4.6 `%exitmacro` 与 `%exitrep`

- `%exitmacro` 置位当前宏帧的退出标志，跳过该宏剩余行（含尚未执行完的内层 `%rep` 迭代），返回调用者。
- `%exitrep` 置位 `%rep` 帧的退出标志，立即结束最内层循环。
- 二者均只影响最内层所属结构，出现在结构之外时报错。
- 二者属于主动终止：退出时相应结构内仍未闭合的条件帧被静默丢弃，不再报告 `unterminated conditional block`。

### 4.7 递归保护

- 普通多行宏在展开期间再次直接或间接调用自身时报 `recursive invocation of macro`。
- `%rmacro`/`%irmacro` 允许递归，但仍受深度上限约束。
- 递归检测基于宏帧链上的存储键与参数范围比较：不同参数范围的重载视为不同定义，允许相互调用。

### 4.8 条件块边界

- 条件块不能跨文件、宏调用或 `%rep` 边界。
- 文件、宏调用与 `%rep` 结束时，若仍有未闭合条件帧，则报告 `unterminated conditional block` 并弹出。
- `%exitmacro` 与 `%exitrep` 属于主动终止，其结构内未闭合的条件块被静默丢弃。

### 4.9 `%local`

- 宏帧维护 `locals` 名字数组（`strdup` 拥有），随调用创建、随调用释放。
- `%local a, b` 在每个名字通过标识符与重复校验后追加到当前帧；同一调用中重复声明报错，缺少名字或出现非标识符也报错。
- 宏体代入时，与声明表匹配的标识符替换为 `..@<序号>.<名字>`；声明行自身豁免代入，因此重复声明检查看到的是原始名字。
- 声明按执行顺序生效：同一宏体内先使用后声明的名字不会被替换。

## 5. `%rep`

- 语法块由 `%rep <expr>` 与 `%endrep` 配对；正文按词法块捕获，同名嵌套按层数配对。
- 次数先宏展开再求值，必须非负，否则报错。
- 单次迭代次数上限内置默认为 `TATUM_DEFAULT_MAX_REP = 1000000`，超出报错，避免误输入造成长时间无输出；可用配置键 `max-rep` 或命令行 `--max-rep` 调整。
- 每次迭代以内存行源执行正文，循环体不建立新的宏上下文，因此可与 `%rotate` 配合遍历实参。
- 正文内存行源逐行记录捕获时的原始行号，诊断与 `--line-markers` 指向正文实际所在行；宏体内部的 `%rep` 因宏体行统一按调用行定位，仍指向调用点。
- `%rep` 可出现在宏体内，此时循环体仍处于该宏的参数上下文中。

## 6. 条件与上下文

- 条件指令由 `preproc.c` 的条件栈统一管理，语义见 [`docs/keywords.md`](keywords.md) 第 6 节。
- 假分支只以 `lex_line_quiet` 识别条件指令，不解析、不展开、不报错。
- 上下文栈 `%push`/`%pop`/`%repl` 在文件、`%include` 与宏调用之间共享，名称大小写敏感。

## 7. 诊断与错误处理

- 所有宏系统错误经 `diag_error` 上报，带文件名与行号；宏体中的错误定位到调用行。
- 已报告的错误累计计数，最终决定 `tatum_run_*` 的返回值。
- 内存分配失败统一调用 `diag_oom()`：经当前诊断上下文报告 `out of memory` 后以退出码 2 终止（不返回）。
- 重复定义报警告并替换，不中断处理。

## 8. 常量与上限

| 常量 | 值 | 说明 |
| --- | --- | --- |
| `MS_BUCKETS` | 1024 | 宏存储哈希桶数量 |
| `TATUM_DEFAULT_MAX_DEPTH` | 256 | 宏展开与行源递归深度上限（默认） |
| `TATUM_DEFAULT_MAX_INCLUDE` | 64 | `%include` 嵌套上限（默认） |
| `TATUM_DEFAULT_MAX_REP` | 1000000 | `%rep` 单次迭代上限（默认） |

三项均为内置默认值，分别可由配置键 `max-depth`/`max-include`/ `max-rep` 或命令行 `--max-depth`/`--max-include`/`--max-rep` 覆盖（优先级：命令行 > 配置文件 > 内置默认）。

## 9. 已知限制

- 默认值仅支持与“最少-最多”参数形式配合。
- `%00` 只在多行宏体（含默认值）中有特殊含义；文件顶层按普通行内 `%name` 处理。`%?`/`%??`（及同义的 `%*?`/`%*??`）**单行宏体里也生效**（§3.8），早期「单行宏不纳入」的记录已由 TC-111 / ADR-0075 取代。
- `%deftok` 产生的宏体不识别参数引用（宏本身无参数）。
- 字符串宏指令按字节处理，不感知字符编码。

## 10. 新语言设计记录（exp/modern-macro 草案）

> 本节是设计记录。第 1–9 节描述 `%` 前缀宏预处理器（`--syntax=nasm`）；本节记录原生 `tatum` 方言宏语言背后的决策，这些决策在它合并并成为默认方言（`--syntax=tatum`）之前于原 `exp/modern-macro` 分支上做出。词法、语法分析、执行器、汇编器（含 x86-64 常用整数子集指令编码）与 CLI 接入已实现。定稿规则见 [`docs/syntax-v0.1.md`](syntax-v0.1.md)。
>
> 下文留待决定的条目已由后续 ADR 定稿：ADR-0241（`#include` / `#import`）、ADR-0242（宏展开链）、ADR-0243（操作数形参类别 `reg` / `mem` / `imm`）、ADR-0244（标识符合成——明确不纳入）、ADR-0250 / ADR-0255 / ADR-0256（三级汇编期内省）与 ADR-0253（文档注释）。这些 ADR 在 `syntax-v0.1.md` 中具规范性；本节只是设计过程的历史快照。ADR-0261（提议中）将取代 ADR-0244，以卫生 `#ident(...)` / 公开 `#sym(...)` 重开标识符合成，并加入编译期字符串值（`LVAL_STR`）；尚未接受或实现。

### 10.1 设计方法

- 逐决策点推进：每一步先列出候选方案与具体例子，再选择；前一项确定后才进入下一项。
- 原则：语义明确优先于隐式行为；正确性优先于实现便利；不要求兼容现有 `%` 语法。
- 记录方式：保留候选方案与被否决的理由，便于后续复查。

### 10.2 前期决策（决策 1–8）

#### 决策 1：全解析语句模型

候选：

- A 行透传：只识别元语句，其余行原样输出，保证字节恒等。
- B 全解析：整份源文件先词法、语法解析，再执行。
- C 混合：能解析的行解析，解析失败的行透传。

对比：A 无法在解析层校验操作数与语句结构，错误只能等到下游；C 会让同一份文件出现两套行为，语法边界难以界定。

结论：**B**。放弃行透传与字节恒等，语句成为结构化对象。

#### 决策 2：元语句前缀

候选：

- A 沿用 `%`。
- B 改为 `#`。
- C 不使用前缀，靠关键字区分。

结论：**B**，前缀可配置，默认 `#`；宏调用是裸标识符，不此前缀。

#### 决策 3：语句结束与注释

候选：

- A `;` 结束语句，`;` 同时是注释起始。
- B 换行结束语句，`;` 只作同一行内多语句分隔，注释用 `//` 与 `/* */`。

```text
mov rax, 1; mov rbx, 2    // 两条语句
// 这是注释
```

结论：**B**。`;` 不再是注释，避免“同一字符既结束语句又开始注释”的歧义。

#### 决策 4：续行

候选：

- A 所有括号与所有块内部的换行都不结束语句。
- B 只有 `()` 与 `[]` 内部的换行不结束语句。
- C 使用反斜杠显式续行。

结论：**B**。`{}` 是语句块，块内换行仍结束语句；括号内换行属于表达式排版，不切分语句。

#### 决策 5：构造分类

候选：

- A 沿用 `%define` 与 `%macro` 两类。
- B 分为 `#const`、`#expr`、`#macro` 三类。
- C 只用单一 `#macro`。

```text
#const MAX = 0x100
#expr  align_up(v: value, a: value) = ((v) + (a) - 1) & ~((a) - 1)
#macro push_all(regs: tokens) { ... }
```

结论：**B**。值、表达式槽、语句槽的求值时机不同，分成三类可以让“何时求值”由构造本身决定，而不是靠额外修饰。

#### 决策 6：块结构

候选：

- A 花括号 `{}` 必选。
- B 使用 `#end` 类结束标记。
- C 依靠缩进。

结论：**A**。块边界显式；不存在悬挂 `#else`，`#else` 绑定最近的未配对 `#if`。

#### 决策 7：控制流集合

候选：

- A 最小集：`#if`、`#else`、`#while`。
- B 完整集：`#if` / `#elseif` / `#else`、`#while`、`#repeat`、`#for`、`#break`、`#continue`、`#return`；用 `defined()` / `is_macro()` 取代 `#ifdef` 一族。

结论：**B**。完整的控制流避免用宏递归模拟简单循环，也让 `defined()` 成为普通表达式的一部分。

#### 决策 8：条件写法

候选：

- A `#if cond`。
- B `#if (cond)`，括号必写。

结论：**B**。括号同时解决了括号内换行不结束语句的问题；不使用 `#else if`，统一写作 `#elseif`。

### 10.3 本次决策（决策 9–21）

#### 决策 9：参数模型

问题：宏参数是裸记号序列，还是带类别？

候选：

- A 统一裸记号序列：

```text
#macro save(reg) {
    push reg
    mov  reg, 0
}
#macro emit(stmt) { stmt }
```

  `save(rbx)` 可用，但 `save([rbp - 8])` 也会静默通过，生成非法指令，错误要等到下游编码才暴露；宏接受什么只能写在注释里。

- B 逐参数标类别：

```text
#macro save(r: register) { ... }
#macro emit(s: statement) { ... }
#expr  align_up(v: value, a: value) = ...
#macro twice(body: tokens) { body
    body }
```

  调用点即可校验，签名自文档化；代价是语法变重，且类别集必须封闭。

- C 类别可选：不标注 = 裸记号序列，标注 = 调用点契约：

```text
#macro save(reg) { ... }                 // 无契约，等价 tokens
#macro save_checked(r: register) { ... } // 有契约，调用点校验
```

结论：**C**。拼指令文本是宏汇编的常态，保持轻量；需要安全的宏再加标注。

#### 决策 10：类别闭集

候选：

- A 四类：`tokens` / `ident` / `value` / `stmt`。
- B 三类：`tokens` / `ident` / `value`，语句槽用 `tokens` 表达。
- C 四类再加操作数类别（`register` / `mem` / `imm` 等）。

| 类别 | 调用点校验 | 替换语义 |
| --- | --- | --- |
| `tokens`（默认） | 不校验 | 任意记号序列按原文替换 |
| `ident` | 恰好一个标识符 | 使用调用点传入的名字，不做幂等改名 |
| `value` | 一个表达式 | 在调用点求值，宏体按值使用 |
| `stmt` | 恰好一条语句 | 按语句结构替换 |

```text
#macro counter(name: ident, init: value) {
    name: .word init
}
#macro emit(s: stmt) { s }
#expr  align_up(v: value, a: value) = ((v) + (a) - 1) & ~((a) - 1)

counter(my_ctr, 0)      // → my_ctr: .word 0
counter([rbp - 8], 0)   // 调用点报错：expected ident
emit(mov rax, 1)        // → mov rax, 1
emit(mov rax; mov rbx)  // 调用点报错：expected stmt
```

结论：**A**（四类）。操作数类别依赖指令语义层，暂不加入，等编码器落地后再扩展。

#### 决策 11：可变状态

问题：`#while (cond)` 的条件必须能变化，但语言此前没有任何可变状态，条件永远不变。

候选：

- A `#var` 与 `#const` 分离，只有 `#var` 可赋值：

```text
#const LIMIT = 8
#var n = LIMIT
#while (n > 0) {
    db n
    n = n - 1
}
```

- B `#const` 本身可重新赋值（类似 `%assign`）：

```text
#const n = 8
#while (n > 0) { db n; n = n - 1 }
```

- C 不引入可变状态，删除 `#while`，循环只用 `#for` / `#repeat`。

结论：**A**。可变性显式；`#const` 被赋值是编译期错误；每个展开帧拥有独立的 `#var` 实例。

#### 决策 12：`#for` 形式

候选：

- A 序列迭代：

```text
#for (r in [rax, rbx, rcx]) { push r }
#for (i in 0..8)            { db i }
#for (op in ops)            { op }
```

- B 仅范围：列表遍历靠 `#repeat` 加下标或递归宏。
- C C 风格三段式：

```text
#for (i = 0, i < n, i = i + 1) { ... }
```

  头部必须换分隔符（`;` 已是语句分隔符），并且比 `0..n` 啰嗦。

结论：**A**。序列只在 `#for` 头部与参数中作为语法形式存在，不是一等值；循环变量每次迭代建立新绑定。

#### 决策 13：范围语义

候选：

- 方案 1：含两端 `a..b`，默认步长 `+1`，可写 `step`。
- 方案 2：半开 `a..<b`，默认步长 `+1`，可写 `step`。
- 方案 3：含两端且不支持 `step`。

过程：先选择方案 2；随后在写降序例子时发现，要包含 0 必须写 `8..<-1 step -1`，端点减一的负担转移到了反向，于是返回重选。最终明确为：**左闭右开，默认步长 1，可写 `step n`**。

```text
#for (i in 0..8)          { db i }   // 0..7
#for (i in 8..0 step -1)  { db i }   // 8..1
#for (i in 8..-1 step -1) { db i }   // 8..0
#for (i in 0..8 step 2)   { db i }   // 0,2,4,6
```

规则：从 `a` 开始按 `step` 走；升序要求 `i < b`，降序要求 `i > b`；`step 0` 报错；起点不满足条件时零次迭代。

#### 决策 14：范围记号

候选：

- A `a..b` 即左闭右开，不引入 `..<`：

```text
#for (i in 0..8) { db i }    // 0..7
```

- B 只保留 `a..<b`：

```text
#for (i in 0..<8) { db i }   // 0..7
```

结论：**A**。记号更短，与 Rust 的 `0..len` 一致；代价是 `0..7` 表示 0 到 6，表示 8 个元素要写 `0..8`。

#### 决策 15：`#expr` 定义体

候选：

- A 使用 `{}`：

```text
#expr align_up(v: value, a: value) {
    ((v) + (a) - 1) & ~((a) - 1)
}
```

- B 使用 `=`：

```text
#expr align_up(v: value, a: value) = ((v) + (a) - 1) & ~((a) - 1)
```

过程：本题在推进到一半时被要求返回上一步重定范围，之后重新提出。

结论：**B**。`=` 专用于值，`{}` 严格保留给语句块；长表达式依靠 `()` 内部换行排版；展开结果作为一个整体参与外层表达式。

#### 决策 16：`#local` 机制

候选：

- A 显式 `#local`，声明置于宏体开头。
- B 显式 `#local`，可在任意位置、顺序生效。
- C 全自动卫生，所有宏内定义自动唯一，另设 `#global` 逃生口。

讨论中提出：能否不放在宏体开头，但保证先声明后使用？

结论：可以。采用**显式声明 + 先声明后使用**。以下内容天然隔离，不需要 `#local`：

- 形参；
- `#for` 循环变量；
- `#var` 绑定。

`#local` 只处理宏体内作为文本输出的标签或符号。

#### 决策 17：`#local` 位置与作用域

候选：

- 1 只允许宏体顶层，不得嵌入 `{}` 块。
- 2 任意位置，作用域到宏体末尾。
- 3 任意位置，作用域到所在 `{}` 块末尾。

结论：**3**。为了不产生“定义是新鲜名、引用是字面名”的断裂，补充：

- 先声明后使用；
- 被声明的名字不得在该块之外以标识符出现，否则定义时报 `local 'tmp' escapes its block`；
- 新鲜名粒度 = 每次宏展开 × 每个声明点；
- 同一块在 `#for` 中执行多轮时名字不变，循环体内定义同名标签按普通重复定义报错。

```text
#macro gen(flag: value) {
    #if (flag) {
        #local tmp
        tmp: nop
        jmp tmp
    }
    // 此处不能再出现 tmp
}
```

#### 决策 18：自由名解析

候选：

- 1 执行时解析（动态）：宏体执行时按当前全局环境解析其他宏、`#const`、`#expr`。

```text
#macro call_helper() { helper() }
#macro helper() { db 1 }
call_helper()          // 执行时 helper 已存在，展开成功
```

- 2 定义时解析（词法）：定义点捕获绑定，之后重定义不影响；必须严格先定义后使用，无法互递归。
- 3 混合：宏名动态解析，值名按定义时捕获。

结论：**1**。汇编源文件天然按“先定义后使用”的顺序书写，宏通常放在 `include` 中、调用点在之后；动态解析让宏库互相调用不需要额外机制，且形参与 `#local` 已经隔开了可能被捕获的名字。汇编符号仍交给符号表，在汇编期全局解析。

#### 决策 19：递归策略

候选：

- 1 默认允许递归，靠深度上限兜底：

```text
#macro gen_table(n: value) {
    #if (n > 0) {
        db n
        gen_table(n - 1)
    }
}
```

- 2 默认禁止，签名后加 `recursive` 修饰符：

```text
#macro gen_table(n: value) recursive { ... }
```

- 3 使用单独的 `#rmacro` 定义头。

结论：**1**。少一个修饰符；写错的递归会在深度上限处报错，错误信息必须包含调用链（如 `gen_table -> gen_table -> ...`），以便定位。

#### 决策 20：上限暴露

候选：

- 1 默认值可配置：`max-depth` 256、`max-include` 64、`max-iter` 1,000,000。
- 2 全部内置固定。
- 3 只有深度可配置。

结论：**1**。与现有工具的三个键保持一致；循环次数可调，满足生成大规模查表数据的场景。`max-iter` 同时约束 `#repeat (n)` 的 `n`、`#while` 的迭代次数与 `#for` 的元素个数。

#### 决策 21：输出模型

候选：

- 1 语句 IR，直接交给编码器；`--emit-asm` 仅作诊断转储。
- 2 只输出规范化汇编文本，由下游汇编器再解析。
- 3 只输出目标码，不提供文本形式。

结论：**1**。IR 节点带源位置，编码器直接消费；`--emit-asm` 一条语句一行，用于人工检查，不属于编译路径，也不承诺与输入字节相同。

#### 决策 22：词法基础

候选：

- 沿用现有 `%` 预处理器的约定：标识符可含 `.`/`@`/`#`/`$`/`?`/`~`，数字支持 `$hex` 与 `_` 分隔符，字符串保留原文、反引号串支持转义（该划分与 ADR-0069 的最终语义一致），以 `\` 行尾续行。
- 收紧为现代子集：标识符仅 `[A-Za-z_][A-Za-z0-9_]*`；数字仅十进制与 `0x`/`0b`/`0o`；字符串统一反斜杠转义；取消 `\` 续行。
- 混合：沿用标识符、数字与字符串约定，但取消 `\` 续行。

结论：**收紧为现代子集**。新语言不要求兼容现有 `%` 语法，收紧后的记号集合歧义更少；续行由 `()`/`[]` 内部换行承担，不需要两套机制。词法与语法分析模块按此实现于 `src/lang_lexer.c`、`src/lang_ast.c`、`src/lang_parser.c`（含单元测试）；执行器实现于 `src/lang_exec.c`、`src/lang_ir.c`、`src/lang_run.c`（含单元测试与 Golden 用例），指令编码尚未实现。

#### 决策 23：零参调用、默认值、变参、`#return` 与运算符

候选：

- 零参调用沿用裸名字 `NAME`，与普通标识符不做区分。
- 零参调用统一写作 `NAME()`，定义也写 `()`。
- `#return` 允许带值。
- 形参默认值与变参是否纳入 v0.1。

结论：零参 `#expr` 与 `#macro` 调用统一写作 `NAME()`，定义同样写 `NAME()`；`#return` 只允许不带值，`#return expr` 是语法错误。v0.1 支持形参默认值（`name[: class] = <tokens>`，必须位于参数列表尾部且连续）与变参（`name...`，必须是最后一项，不能带类别或默认值）。表达式采用 C 风格优先级，一元 `+ - ~ !`，无三目与逗号运算符。词法额外识别变参后缀 `...`（优先于区间运算符 `..`）。

### 10.4 决策表汇总

| 议题 | 决定 |
| --- | --- |
| 处理模型 | 全解析；放弃行透传与字节恒等 |
| 元语句前缀 | 可配置，默认 `#`；宏调用是裸标识符 |
| 语句边界 | 换行结束；`;` 分隔同一行的多条语句（`()`/`[]` 内除外）；注释 `//`、`/* */` |
| 续行 | 只有 `()`、`[]` 内部换行不结束语句；`{}` 是块 |
| 词法 | 标识符 `[A-Za-z_][A-Za-z0-9_]*`；数字 0x/0b/0o；只有反引号串处理转义（ADR-0069，推翻本行的「字符串统一反斜杠转义」）；无 `\` 续行 |
| 块 | 花括号必选；无悬挂 `#else` |
| 条件 | `#if (cond)`、`#elseif (cond)`、`#else`；括号必写 |
| 循环 | `#repeat (n)`、`#for (x in seq)`、`#break`、`#continue` |
| 范围 | `a..b` 左闭右开；默认 `step 1`；`step 0` 报错 |
| 序列 | 列表 `[a, b]`、范围、`tokens` 参数；不是一等值 |
| 构造 | `#const` / `#expr`（`=`）/ `#macro`（`{}`） |
| 参数类别 | 可选标注；未标注 = `tokens`；闭集四类，仅调用点校验 |
| 形参默认值 | `name[: class] = <tokens>`，位于列表尾部且连续 |
| 变参 | `name...`，必须最后，不能带类别标注或默认值 |
| 零参调用 | `NAME()`；定义同样写 `()` |
| 运算符 | C 风格优先级；一元 `+ - ~ !`；无三目与逗号运算符 |
| `#return` | 不带值；`#return expr` 是语法错误 |
| 可变状态 | `#var` + `name = expr`；`#const` 不可赋值；帧隔离 |
| 卫生 | 形参、`#for`、`#var` 天然隔离；文本符号用块作用域 `#local` |
| 自由名 | 执行时解析；汇编符号交给符号表 |
| 递归 | 默认允许；深度上限兜底，错误带调用链 |
| 上限 | `max-depth` 256、`max-include` 64、`max-rep` 1,000,000 |
| 输出 | 带源位置的语句 IR → 编码器；`--emit-asm` 仅诊断 |

### 10.5 未决事项

- 转义序列的具体语义（各转义对应的字节）与字符常量的定义。
- 标签语法（普通标签/局部标签）、符号作用域与重定义规则。
- 指令与伪指令的语句形态（`db`、段切换等）。

### 10.6 与现有实现的差异

| 现有实现 | 新设计 |
| --- | --- |
| `%` 指令前缀 | `#`，可配置 |
| 行透传与字节恒等 | 全解析 + 语句 IR |
| `%macro` / `%endmacro` | `#macro { }` |
| `%if` / `%else` / `%endif` | `#if (cond) { }` / `#elseif` / `#else` |
| `%ifdef` 一族 | `defined()` / `is_macro()` |
| `%rep` / `%endrep` | `#repeat (n)` / `#for` |
| `%assign` | `#var` + 赋值 |
| `%%name`、`%local` | 显式 `#local`（块作用域） |
| `%rotate`、`%00`、`%?` 等 | 未纳入，TBD（`%?` 族在 `%` 方言已按 §3.8 落地） |
| 字符串宏指令 | 未纳入，TBD |

## 11. MASM 文本预处理器（`--syntax=masm` / `--syntax=asm86`）

`--syntax=masm` 与 `--syntax=asm86` 共用同一个文本预处理器（ADR-0260 D5）。它在词法/解析之前对整行源码做**文本替换**：形参按名字（大小写不敏感）代入，`&` 在紧邻形参时是连接符，`!` 转义下一个字符，`<>` 中的文本按字面处理（其中的逗号不拆分实参）。由于 `&` 在记号层与 `AND` 同形，本模块以**行文本**为输入，先做代入，再把结果交回正常的词法/渲染路径；宏体与重复体仍以原文行数组保存，与 NASM 侧一致。

### 11.1 数据结构

MASM 预处理器状态与 NASM `%` 预处理器状态相互独立（二者不合并：形参模型、默认值语法、`LOCAL` 语义与 `&` 拼接都不同——ADR-0231 §3 已否决「改写成 `%macro` 再交给 NASM 预处理器」）。

| 结构 | 字段 | 用途 |
| --- | --- | --- |
| `MasmParam` | `name`、`def`、`req`、`vararg` | 一个形参：声明拼写、默认值文本（已剥 `<>`）、`:REQ`、`:VARARG` |
| `MasmDef` | `name`（小写键）、`decl`、`params`、`lines`、`ln`、`n_lines`、`def_file`、`def_line` | 一个宏定义：宏体按原文行保存，带逐行源位置 |
| `MasmBind` | `name`、`val` | 一条绑定：形参、循环变量或 `LOCAL` 名 → 代入文本 |
| `MasmFrame` | `prev`、`kind`（`MF_MACRO`/`MF_LOOP`）、`binds`、`id`、`exiting` | 一个展开帧；`exiting` 由 `EXITM` 置位 |
| `MasmNum` | `name`、`v`、`known` | `EQU`/`=`/`SIZESTR`/`INSTR` 产生的数值常量；`known` = 本层可求值 |
| `MasmState` | `defs`、`nums`、`conds`、`frame`、`serial` | 整体状态；`serial` 为 `LOCAL` 唯一名编号 |

文本等价（`name EQU <text>`、`name TEXTEQU <text>`）刻意复用 NASM 的 `pp->macros` 中 `MK_LAZY` 条目，使普通行能经既有 `pp_expand()` 路径自动展开它们。条件栈（`conds`）与 NASM 侧同形状，但独立存放。

### 11.2 宏定义与调用

```asm
name MACRO [p1[:REQ][:=<default>]], ... ENDM
```

- `name MACRO ...` ... `ENDM` 定义一个宏；名字键以小写存储（大小写不敏感）。
- 形参可带 `:REQ`（实参必填）或 `:=<default>`（缺省时用默认值）。`p:VARARG` 只允许作为**最后一个**形参，吸收剩余全部实参。
- 调用形式为语句位置的 `name arg1, arg2, ...`；调用前可带标签（`lbl: name args`），标签会被保留。

```asm
.model small
.code
sum MACRO a:=<7>, b:=<8>
    mov ax, a
    add ax, b
ENDM

start:
    sum          ; mov ax, 7 / add ax, 8
    sum 1, 2     ; mov ax, 1 / add ax, 2
end start
```

### 11.3 形参代入

- 代入**按名字**且大小写不敏感：宏体中形参标识符的每次出现都被替换为其实参文本。
- 紧邻形参的 `&` 做连接：`mov &reg&x, v` 在 `reg` = `a` 时变成 `mov ax, v`。
- `!` 转义下一个字符，抑制其特殊含义。
- `<>` 中的文本按字面处理：其中的逗号不拆分实参，也不被递归展开为文本等价。

### 11.4 `LOCAL` 与 `EXITM`

```asm
load_pair MACRO a:=<7>, b:=<8>
    LOCAL skip
    mov ax, a
    mov bx, b
    jmp skip
    inc ax          ; 永不执行
skip:
ENDM
```

- `LOCAL a, b` 为每次调用生成唯一标号 `@@L<number>_<name>`（`?` 在 Tatum 词法中是数值前缀，不能作局部名）。编号随 `MasmState.serial` 递增，因此同一宏的两次调用得到不同标号。
- `EXITM` 立即结束所属宏或重复块（置位帧的 `exiting` 标志）。

### 11.5 重复块

```asm
REPT n          ; 或 REPEAT n
IRP var,<a,b>
IRPC var,<abc>
WHILE expr
ENDM
```

- `REPT n`/`REPEAT n` 执行宏体 `n` 次。
- `IRP var,<a,b>` 让 `var` 遍历逗号分隔的字面列表；`IRPC var,<abc>` 让 `var` 遍历每个字符。
- `WHILE expr` 每轮重估条件；其迭代上限与 `--max-rep` 共用。

```asm
start:
    REPT 3
    nop                 ; nop x3
    ENDM
    IRP r,<ax,bx>
    inc r               ; inc ax / inc bx
    ENDM
    IRPC c,<12>
    push c              ; push 1 / push 2
    ENDM
end start
```

### 11.6 条件汇编

```asm
IF expr / IFE expr / IFDEF name / IFNDEF name / IFB arg / IFNB arg / IFIDN a,b / IFIDNI a,b
ELSE / ELSEIF ... / ENDIF
```

- `IF`/`IFE` 取常量表达式（`IFE` 在表达式为零时为真）；`IFDEF`/`IFNDEF` 判断某符号（`EQU`/`=`/文本等价/宏）是否已在本层登记；`IFB`/`IFNB` 判断实参空/非空；`IFIDN`/`IFIDNI` 比较两段文本（大小写敏感/不敏感）。
- `ELSEIF` 族与 `ENDIF` 可任意嵌套；条件块不得跨文件。

条件表达式支持 `+ - * / MOD SHL SHR`、关系运算 `EQ NE LT LE GT GE`（真 = `-1`）与 `NOT AND OR XOR`；字面量支持 `0FFh`/`1010b`/`777o`/`10d` 及 `0x` 前缀。

```asm
VER = 2
start:
    IF VER GE 2
    mov ax, 1
    ELSE
    mov ax, 2
    ENDIF
    IFDEF VER
    mov bx, 3
    ENDIF
    IFE VER - 2
    mov cx, 4
    ENDIF
end start
```

### 11.7 文本等价

- `name EQU <text>` 与 `name TEXTEQU <text>` 记录文本替换；裸实参会先展开文本等价，`<>` 中的不会。
- `CATSTR a, b` 拼接实参文本；`SUBSTR`、`SIZESTR`、`INSTR` 分别求子串、字节长度与 1 起始位置（不存在时为 0）。

```asm
a TEXTEQU <1>
b TEXTEQU <2>
c CATSTR a, b        ; c -> "12"
n SIZESTR <abcd>     ; n -> 4
```

### 11.8 包含与工具

- `INCLUDE file`、`INCLUDE <file>`、`INCLUDE "file"` —— 搜索顺序与 `%include` 相同。
- `PURGE name[, ...]` 删除宏与等价。
- `.ERR` 族——`.ERR`/`.ERRE`/`.ERRNZ`/`.ERRDEF`/`.ERRNDEF`/`.ERRB`/`.ERRNB`/`.ERRIDN`/`.ERRIDNI`/`.ERR1`/`.ERR2`——条件性报告 `AS286`，消息取自源码。

### 11.9 诊断与已知缺口

- `AS287` 覆盖 `MACRO`/`ENDM`/`REPT`/`IF` 的配对、签名与位置错误（缺少必填实参、实参过多、宏/重复/条件未闭合、孤立 `ENDM`）。
- `AS288` 报告条件表达式非常量。
- `AS286` 由 `.ERR` 族触发。

已知缺口：`%` 展开运算符、`IFDEF` 看不到代码标签（MASM 只在汇编遍才知道标签）、`OPTION` 语义，以及 HLL 条目（`.IF`/`.WHILE`/`.REPEAT` 语法糖）——后两者仍报告 `AS282`。

## 12. 原生 `tatum` `#` 宏系统（`--syntax=tatum`）

`--syntax=tatum`（默认）方言**不运行文本预处理器**：它拥有自己的卫生 `#` 指令宏系统，词法化并解析整个文件、执行元语句，产出**语句 IR** 直接交给汇编器——没有文本中间层。规范性语法参考见 [`syntax-v0.1.md`](syntax-v0.1.md)；§10 是设计记录。本节按与 `%`、MASM 相同的结构概括其展开语义。

### 12.1 定义

- `#const NAME = expr` —— 定义期求值，存为 int64，不可赋值。
- `#expr NAME(p: value, ...) = expr` —— 每次调用处求值；定义体用 `=`（不用 `{}`）；结果作为整体参与外层宏层表达式。
- `#macro NAME(p, ...) { ... }` —— `{}` 内是语句序列；调用为 `NAME(args)`；默认允许递归。
- `#var NAME = expr` —— 可变绑定，用 `name = expr` 赋值；每个展开帧拥有独立实例。
- `#local a, b` —— 宏体内部的静态声明，定义期处理；每次展开生成新名 `..@<展开号>.<name>`（用于以文本形式输出的标号）。
- `#import "lib.ttm" as alias` —— 把另一文件加载为隔离的编译期模块；其顶层 `#const`/`#expr`/`#macro` 以 `alias::NAME` 导出。

### 12.2 形参类别

形参写作 `name` 或 `name: class`；未标注 = `tokens`。标注是**调用处契约**，在调用处校验并按类别代入：

| 类别 | 调用处检查 | 代入 |
| --- | --- | --- |
| `tokens`（默认） | 无 | 原样代入记号序列 |
| `ident` | 恰好一个标识符 | 使用调用处传入的名字，不改名 |
| `value` | 一个表达式 | 调用处求值，按值使用 |
| `stmt` | 恰好一条语句 | 按语句结构代入 |
| `reg` / `mem` / `imm` | 形状检查（寄存器 / 带括号内存 / 无括号无逗号） | 原样代入，检查后同 `tokens` |

默认值写作 `name[: class] = <tokens>`，须连续位于列表末尾，其后只能跟变参 `name...`（变参既不能带类别也不能带默认值）。操作数类别 `reg`/`mem`/`imm` 仅限宏使用（用在 `#expr` 形参上报 `PA026`）；形状不符在调用语句报 `EX064`/`EX065`/`EX066`。

### 12.3 控制流

- `#if (cond) { ... } #elseif (cond) { ... } #else { ... }` —— 条件必须加括号且为 `value` 表达式；`defined()`/`is_macro()` 取代 `#ifdef`/`#ifndef` 族。
- `#while (cond) { ... }`、`#repeat (n) { ... }`、`#for (x in seq) { ... }` —— `seq` 是列表字面量 `[a, b, c]`、范围 `a..b`（左闭右开，可选 `step n`）或按顶层逗号拆分的 `tokens` 形参。
- `#break`/`#continue` 结束或进入最内层循环的下一轮；`#return` 无值返回当前宏。

### 12.4 卫生与名字解析

- 形参是卫生的：宏体内对它的引用不会捕获调用处的同名符号。
- 宏展开帧的父作用域是全局作用域：宏体能读全局 `#const`/`#var`/`#expr`/宏，但看不到调用处块的局部绑定。
- 编译期名字（宏、`#const`、`#expr`）在**执行期**对当前全局环境解析——后定义可见，且支持互递归。
- 未声明的标识符保持字面，可有意定义全局标号。

### 12.5 上限与诊断

| 项 | 默认 | 配置键 |
| --- | --- | --- |
| 宏展开深度 | 256 | `max-depth` |
| `#include` / `#import` 嵌套 | 64 | `max-include` |
| 单循环迭代数 | 1,000,000 | `max-rep` |

- 诊断带稳定错误码（渲染为 `file:line:column: error[EX015]: ...`），并带宏展开链作为 note；错误数上限为 `--max-errors`（默认 20）。
- 超过 `max-depth` 报错，消息须包含调用链（`gen_table -> gen_table -> ...`）。

