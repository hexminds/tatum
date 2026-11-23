---
title: 标准宏包（`%use`、能力谓词与六个内嵌包）
adr_id: ADR-0081
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-23
source_of_truth: true
---

# ADR-0081 标准宏包

- **状态**：Accepted（funnyddq 2026-11-23 在「下一张卡」选项上选定
  **TC-117 标准宏包**；判据沿用 ADR-0074 的「与 nasm 3.02 逐字节相同」）
- **日期**：2026-11-23（TC-117）
- **影响范围**：`src/preproc.c` / `src/preproc.h` / `src/macro.h` / `src/lexer.h`
  / `src/lexer.c` / `src/lang_lexer.c`（内嵌包源、`%use`、能力谓词、包依赖的
  内建 token，以及 smartalign/vtern 暴露的三处词法与展开缺口）、
  `src/diag_codes.def`（`PP098`–`PP103`）
- **相关**：ADR-0074（NASM 方言与标准宏包缺口）、ADR-0078（能力类回答口径）、
  ADR-0080（标准宏族）、ADR-0054（取证判据层级）、ADR-0056（诊断码）

## 1. 背景

`nasm_macro_matrix` 在 TC-116 后是 **176 条 166 same / 0 diff / 8 gap /
2 nasm_err**。剩下 8 条全部围着 `%use`：5.7 的 `%ifusable`/`%ifusing`
两条，以及 7.x 的六个标准宏包。矩阵里 7.x 的用例目前只有
`bits 16 / %use <pkg> / db 1`，只能证明「包能加载」，不能证明包里的宏
真能产出相同字节；本卡把每个包都补一条功能用例。

NASM 3.02 的 `%use` 不是 `%include`：包源码编进二进制，
`nasm_find_use_package()` 按**大小写不敏感**的名字查表，`-I` 指目录也没用。
加载时执行的是 `macros/*.mac` 预处理后的宏定义文本，且每个包只加载一次。

## 2. 实测事实（nasm 3.02）

命令在 `temp/tc117/` 下跑过；`nasm -v` = `NASM version 3.02 compiled on
Jun 28 2026`。取证脚本只读 NASM 源码，不修改它仓。

### 2.1 `%use` 与能力谓词

源码（`asm/preproc.c`）：

```c
j = pkg && ((cond == PP_IFUSABLE) | use_loaded[pkg->index]);
```

```c
} else if (!use_loaded[pkg->index]) {
    use_loaded[pkg->index] = true;
    pp_start_stdmac();
    pp_add_stdmac(pkg->macros);
}
```

- `%ifusable <name>` 问「这个版本有没有这个包」，与是否已加载无关；
  `%ifusing <name>` 问「本文件是否已经 `%use` 过」。
- 负向与 `elif` 形态（`%ifnusable`/`%ifnusing`/`%elifusable`/
  `%elifnusing`）以及函数形态（`%isusable()`/`%isnusable()`/
  `%isusing()`/`%isnusing()`）在 3.02 下都成立，实测
  `db %isusable(fp), %isusable(nope), %isusing(fp), %isnusing(fp)`
  得到 `01 00 01 00`。
- 包名可以是裸标识符或引号串，大小写不敏感（`%use "FP"` 再问
  `%ifusing fp` 为真）；重复加载无副作用。
- 未知包报 `error: unknown `%use' package: `nope'`；行尾多余记号按
  `pp-trailing` 告警后忽略。
- `macros.pl` 给每个包注入两行：

  ```text
  %define __?USE_<PKG>?__
  %defalias __USE_<PKG>__ __?USE<PKG>?__
  ```

  第二行的目标**少一个下划线**。实测 `%use fp` 后 `%ifdef __?USE_FP?__`
  为真，`%ifdef __USE_FP__` 为假，`%ifdef __?USEFP?__` 也为假。这是
  NASM 自身的别名笔误；跟着它做才不会静默改分支。

### 2.2 六个包的实际依赖

`macros/*.mac` 直接读取的结果：

| 包 | 实际内容 | 额外依赖 |
| --- | --- | --- |
| `altreg` | `r0`–`r7`、`r0d/w/b/h/l`、`r8l`–`r31l` 的 `%idefine` | 无 |
| `fp` | `Inf`/`NaN`/`QNaN`/`SNaN`、`float8/16/32/64/80m/80e/128l/128h`、`bf16` | NASM 内建 `__?float*?__` / `__?Infinity?__` 等 token |
| `ifunc` | `ilog2`/`ilog2e`/`ilog2w`/`ilog2fw`/`ilog2f`/`ilog2c`/`ilog2cw` | NASM 内建 `__?ilog2*?__` token |
| `masm` | `segment`/`ends`/`proc`/`endp`/`end`/`st(x)`、`ptr`/`flat`/`offset`/`tbyte`，末尾 `default rel` | `__?masm_ptr?__` / `__?masm_flat?__` token |
| `smartalign` | `alignmode`（5 种模式）、覆盖 `align`、`__?ALIGN_*?__` | `sectalign`、`%[间接宏名]`、`times`、`%push/%pop` |
| `vtern` | 4 参数 `vpternlogd/q` 转 3 参数指令 | `%?` 调用名、局部宏 `%%imm` |

TC-116 只做了 `__?…?__` 的**普通**标准宏，没有做 `floatize`/`ifunc`/
`masm token` 三类内建 token（`docs/comparison/nasm-macro-gap-2026-11.md`
§8.2 关于「`fp` 依赖 TC-116 的 `__?float32?__`」的说法不准确）。本卡
必须一起补，否则包加载成功但宏体静默产出错字节。

### 2.3 内建 token 的字节口径

NASM `asm/floats.c` 的 `floatize` 把浮点常量转成**目标格式的整数位模式**
再进表达式求值；因此 tatum 在预处理器里产出整数即可，`dd`/`dw`/`db`
写出的字节相同。实测（`%use fp`）：

```text
db float8(1.5), float8(-2.0)          -> 3c c0
dw float16(1.5), bfloat16(1.5)       -> 00 3e c0 3f
dd float32(1.5), float32(Inf),
   float32(NaN), float32(SNaN)       -> 00 00 c0 3f 00 00 80 7f
                                        00 00 c0 7f 01 00 80 7f
dq float64(1.5), float64(-0.0)       -> 00 00 00 00 00 00 f8 3f
                                        00 00 00 00 00 00 00 80
```

`Inf`/`NaN`/`SNaN` 是 `__?Infinity?__` / `__?QNaN?__` / `__?SNaN?__`
记号，只在 `floatize` 的参数位置有意义；`dd Inf` 两侧都失败。

`ilog2*` 对非 2 的幂：`ilog2e` 报错，`ilog2w`/`ilog2fw`/`ilog2cw`
告警 `ilog2 argument is not a power of two` 但仍求值；`ilog2f`/`ilog2c`
静默。实测 `ilog2(8), ilog2e(16), ilog2f(10), ilog2c(10)` 得
`3, 4, 3, 4`。

`masm` 包实测（32 位）：

```text
mov eax, dword ptr foo        -> a1 00 00 00 00
mov eax, dword ptr flat:foo   -> a1 00 00 00 00
mov eax, offset foo           -> b8 00 00 00 00
```

`ptr` 把后面的表达式变成内存引用，`flat:` 被吃掉，`offset` 展开为空。

### 2.4 实现期暴露的三处前置缺口

不先把这三处补上，六个包虽然能加载，功能用例仍会失败或卡死：

1. `FOO_%[N]`：NASM 把紧贴在标识符/数字两侧的 `%[...]` 先粘成完整名字
   （`FOO_16`）再参与宏展开；tatum 原先只处理 `%[...]` 作为**独立**记号，
   于是 smartalign 的 `__?ALIGN_%[__?BITS?__]BIT_GROUP?__` 停在半展开名字。
2. smartalign 的 `%assign %$pad (((%1) - (($-$$) % (%1))) % (%1))` 在汇编前
   就要 `$` 的值。词法器把 `$` 与 `$$` 都给成 `TK_IDENT`，且 `$$` 是**单个**
   记号；原实现按 `TK_PUNCT` 的两个 `$` 找，永远替换不到。
3. `%push` 产出的 `..@N.name` 在 tatum 方言下被 `lang_lexer` 以零长度记号
   扫出，外层指针不前进，形成原地死循环。

另有一处既有偏差：`%defalias A B` 在 B 未定义时，NASM 的 `%ifdef A` 为假；
tatum 原先只看别名项是否存在，导致包内那个 NASM 笔误别名被误判为真。

## 3. 决策

### D1 `%use` 走内嵌包表，不走 include 路径

`PP` 增一张六个包的表（名字、源码行、加载标志）。名字大小写不敏感，
接受裸标识符或引号串；未知包报新码 `PP099`。重复 `%use` 只执行一次。
不新增 `-I` 搜索，也不允许从文件覆盖内嵌包——这正是 NASM 的行为。

包源码按 `macros.pl` 的输出等价形态内嵌：去掉 `USE:`/注释行，保留全部
`%define`/`%imacro`/`%unimacro`，并在最前面补上那两行 `__?USE…?__` 定义。
源码文件头带 NASM 的 BSD-2-Clause 与版权声明（只读复制，不改它仓）。

### D2 加载包源码时**抑制输出与清单**，但执行其副作用

执行入口是现有 `exec_source()` 的内存行源；临时把 `pp->out` 换到丢弃流、
`pp->listing` 置 NULL、`pp->line_markers` 关掉，执行后恢复。这样
`masm.mac` 末尾的 `default rel` 被吞掉，`smartalign.mac` 末尾的
`alignmode generic` 仍然真正执行（它只 `%define`，无输出）。
`__?USE_<PKG>?__` 与带错误的 `__USE_<PKG>__` 别名按 D1 原样复现。

### D3 能力谓词按「包表」而非「宏是否定义」判定

新增 `CA_USABLE` / `CA_NUSABLE` / `CA_USING` / `CA_NUSING` 四种条件参数，
一次性登记 12 个名字（`if/ifn/elif/elifn` × `usable/using`）与 4 个函数
（`is/isn` × `usable/using`）。语义严格照 §2.1 的按位或：
`usable = 在包表中`，`using = 本 PP 实例的加载标志`。`%ifdef` 一类
能力探测不受影响（ADR-0078 D1）。

### D4 包依赖的 NASM token 落在预处理器内建宏上

tatum 没有独立的表达式 token 层，故把 `__?float*?__` / `__?ilog2*?__` /
`__?Infinity?__` 等注册为 `MK_BUILTIN` 的函数/对象形态：
`nparams = 1` 的内建在 `expand_macro_at()` 的实参展开之后、通用代入之前
转到专用函数；无参的内建展开为一个不透明标记名，只给浮点转换函数识别。
这样 `%ifdef` 成立，且不必让汇编器认识新 token。

### D5 `floatize` 产出整数位模式

支持 `float8`(E4M3)、`float16`、`bfloat16`、`float32`、`float64` 的
正规值、非规格值、零、Inf、QNaN、SNaN；按 IEEE round-to-nearest-even
从 `strtod()` 的 double 位模式换算。`float80m/e` 与 `float128l/h`
以 double 为源做 best-effort（16 位以上的精度与超出 double 的指数范围
不保证），在 `docs/macro-system.md` 登记为已知偏离。非法实参报 `PP101`。

### D6 `ilog2` 的四种语义

`ilog2e` 非 2 的幂报 `PP102`（error），`ilog2w` 报 `PP103`（warning），
两者仍返回 `floor(log2)`；`ilog2f` 静默返回 `floor(log2)`，0 返回 0；
`ilog2c` 静默返回 `ceil(log2)`，0/1 返回 0。`ilog2fw` 复用 `ilog2w`，
`ilog2cw` 按包源码的 `w*0 + c` 形态自然得到告警 + ceil。

### D7 MASM `ptr`/`flat` 只在包加载后做记号改写

`__?masm_ptr?__` 展开为内部标记；`exec_line()` 在普通展开后、写出前，
若 `PP.masm_loaded` 为真则把 `SIZE ptr NAME` 改写成 `[NAME]`（`SIZE`
保留），把 `flat:` 删除。`offset` 本就是空宏，`tbyte`/`st(x)` 由包源码
处理。没有 `%use masm` 时这两类标记不存在，通用路径零回归。
用户自己写 `default rel` 仍不支持；只有包内那一行被吞掉。

### D8 新增诊断码

| 码 | 级别 | 含义 |
| --- | --- | --- |
| `PP098` | error | `%use` / 能力谓词缺少包名 |
| `PP099` | error | 未知的标准宏包名 |
| `PP100` | warning | `%use` / 能力谓词的行尾多余记号被忽略 |
| `PP101` | error | 浮点转换函数的实参不是浮点常量或特殊记号 |
| `PP102` | error | `ilog2e` 的实参不是 2 的幂 |
| `PP103` | warning | `ilog2w` / `ilog2cw` 的实参不是 2 的幂 |

### D9 相邻 `%[...]` 先粘贴、再展开

`handle_mref_bracket()` 在括号内完整展开后，检查 `%[` 左侧和 `]` 右侧
是否紧邻标识符/数字（无空白）。紧邻时把三端正文拼成一个名字，重新词法
分析并完整展开，再从合并结果处回扫。独立 `%[...]` 的旧语义不变。

### D10 `$`/`$$` 按文本识别，`$$` 在 bin 模型下为 0

`pp_resolve_here()` 同时接受 `TK_IDENT`/`TK_PUNCT` 且按 `text` 匹配
`$` 与 `$$`；后者逐字替换成 0，前者替换成 `PP.loc`。`PP.loc` 只对 smartalign
加载后的输出行做轻量记账（数据、`times`、对齐），不把汇编器的完整布局逻辑
搬进预处理器。

### D11 `..@N.name` 两种方言都整体扫描

`lang_lexer` 对以 `..` 开头且后接 NASM 标识符首字符的序列调用
`scan_ident()`；`scan_ident()` 在该形态下改用 NASM 字符集，即使当前是
tatum 方言。否则零长度记号会让词法循环卡死。

### D12 别名跟随目标；包内 `%unimacro` 静默

`%ifdef` 经 `macro_defined()` 解析别名链，目标缺失或成环即按未定义处理；
`%ifdefalias` 仍只看别名项本身，不受影响。包源码执行期间置
`PP.loading_package`，使 `%unmacro`/`%unimacro` 对「未定义」不报 `PP026`
（NASM 加载包时不告警），但删除副作用照常发生。

## 4. 后果

- 宏矩阵 186 条：**183 same / 0 diff / 0 gap / 3 nasm_err**。原 8 条
  `gap` 全部转 `same`；新增 10 条（六包功能用例、能力谓词否定/函数形态、
  包宏名探测、未知包负例），`EXPECT` 中 8 条 gap 全部删除。
- 诊断码 473 → 479，调用点覆盖 **754/754**；`docs/diagnostics.md` 重生成。
- 已知偏离（全部写进 `docs/macro-system.md`）：
  1. `float80*`/`float128*` 的精度与指数范围受 double 源限制；
  2. `%use masm` 不改变后端默认寻址（`default rel` 只被吞掉）；
  3. `__USE_<PKG>__` 别名按 NASM 的笔误指向不存在的目标；
  4. 包源码在预处理清单里不出现（NASM 也把 stdmac 当虚拟 include 隐藏）。
- 包源码属于 NASM（BSD-2-Clause），只在 `src/` 内嵌并保留版权头；
  不修改 NASM 仓的任何文件。
