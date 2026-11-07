# tatum 架构说明（M6）

## 1. 模块划分

```
┌─────────┐   ┌──────────────┐
│  main   │──▶│    cli       │  参数解析（-o/-I/-D/--line-markers 等）
└─────────┘   └──────┬───────┘
                     ▼
            ┌─────────────────┐      ┌──────────┐
            │  preproc        │─────▶│  diag    │  诊断输出与计数
            │  （展开引擎）    │      └──────────┘
            └──┬───┬───┬───┬──┘
               │   │   │   │
      ┌────────┘   │   │   └────────┐
      ▼            ▼   ▼            ▼
┌──────────┐ ┌────────┐ ┌───────┐ ┌─────────┐
│  lexer   │ │ macro  │ │ expr  │ │ strutil │
│ 词法分析  │ │ 宏存储  │ │ 求值  │ │ 字符串   │
└──────────┘ └────────┘ └───────┘ └─────────┘
```

- `include/tatum/tatum.h`：公共 API（库化预留）。`tatum_run_file`
  是 M1 唯一入口。
- `strutil`：动态字符串缓冲区与字符串工具，无依赖。
- `diag`：`file:line: error|warning: msg` 格式，错误计数供
  退出码判定。
- `lexer`：把逻辑行切成记号流（`TokVec`），参数化指令前缀。
- `macro`：链式哈希（1024 桶，FNV-1a）存储宏定义。
- `expr`：int64 表达式递归下降求值。
- `preproc`：行循环、指令分发、宏展开引擎、渲染、`%include`。
- `cli`/`main`：命令行前端。

依赖方向严格单向：cli → preproc → {lexer, macro, expr, diag, strutil}。

## 2. 记号模型（lexer）

| 种类 | 含义 |
|------|------|
| `TK_IDENT` | 标识符——单行宏的**调用形态** |
| `TK_NUMBER` | 数字字面量（原文保留，合法性留给 expr） |
| `TK_STRING` | 字符串/字符常量（含引号原文） |
| `TK_MREF` | `%name`——行首为指令候选，行内为元记号；`%?`/`%??`/`%00` 亦为此类 |
| `TK_CONCAT` | `%+` |
| `TK_LITPCT` | `%%`（转义）或孤立 `%`（如取模），text 保留原文 |
| `TK_PUNCT` | 标点/运算符（两字符运算符已合并） |
| `TK_COMMENT` | `;` 到行尾 |
| `TK_PARAM` | 宏体参数引用（预处理器生成，index 0=%0） |

每个记号带 `line/col/sp_before`（前置空白标记），供渲染与诊断。

`lex_line` 在词法错误（如未闭合字符串）时产生诊断并返回 false；
`lex_line_quiet` 供条件假分支使用，不产生诊断，未闭合字符串按到
行尾处理。

### 2.1 关键歧义消解

1. **宏调用形态是裸标识符**（NASM/m4 式），`%name` 仅用于指令与
   元记号。行内未知 `%name` 原样透传（GAS `%eax` 安全）；行首
   未知 `%name` 报 "unknown directive"。
2. **指令名大小写不敏感**（strcasecmp 分发），**宏名大小写敏感**
   （`i` 变体以小写键存储；不敏感查找只命中 `icase=true` 的宏）。
3. **`%` 与取模**：`%` 后跟标识符首字符/数字 → `TK_MREF`；`%%`
   → 转义字面量；`%+` → 拼接；其余 → `TK_LITPCT`（孤立 `%`）。
   表达式求值前做变换：`TK_LITPCT("%")` → 取模运算符，
   `TK_MREF(纯数字)` → `%` + 数字。
4. **`?`/`~` 与运算符**：二者是标识符**内部**字符但不是首字符，
   使 `~5`、`a ? b : c` 能正确词法化（紧邻标识符时需空白分隔，
   见 keywords.md 1.3）。
5. **`$`**：后接十六进制数字 → 数字字面量；否则标识符首字符。

## 3. 展开引擎（preproc）

核心是不动点重扫，借鉴 m4：

```
pp_expand(tv, depth):
  for i in [0, n):
    TK_CONCAT   → handle_concat：合并左右记号文本 → 重新词法 →
                  递归展开 → 替换 [i-1, i+2)，从 i-1 重扫
    TK_MREF("str") → expand_str_op：%str(...) 展开并字符串化
    TK_IDENT    → 查宏（精确 → 不敏感）；未命中或"进行中"则跳过
                  命中 → expand_macro_at
```

`expand_macro_at`：

1. **无参宏**（`nparams == 0` 且非 `paren_decl`）：替换体 = 宏体克隆
   （`MK_NUM` 为十进制数值记号）。
2. **函数式宏**（`nparams > 0` 或 `paren_decl`，后者的零参形态即
   `%define NAME()`）：要求紧邻无空格 `(`（否则按字面量保留，不报错）。
   `parse_args` 按顶层逗号切分（花括号分组并剥离）；
   实参与形参个数必须一致；**实参先各自递归展开**（m4 式预展开，
   此时本宏未压栈，实参可递归调用本宏）；再代入 `TK_PARAM`
   （`%0` → 计数，`%k` → 第 k 个实参克隆，首记号继承空白/列号）。
   `MK_NUM` 不克隆宏体，直接生成数值记号。
3. 替换体先与本宏压栈后递归 `pp_expand`（**防自递归**：
   `%define foo foo` 展开为字面量 `foo` 并终止），再替换原调用
   区间。
4. 扫描位置：默认跳过已完全展开的替换区间；**特例**——替换体
   尾记号是函数式宏且原文紧随其后有无空格 `(` 时，从替换起点重扫
   （覆盖 `%define f g` 后 `f(1)` 的别名调用场景）。

深度上限 `PP_MAX_DEPTH = 256`。

### 3.1 定义时处理（handle_define）

- 名字必须是 `TK_IDENT`；紧邻无空格 `(` 才解析参数列表（名字仅
  计数校验），并置 `paren_decl=true`。`%define NAME()` 因此是
  **零参函数式宏**：调用必须写 `NAME()`，裸 `NAME` 不展开。
- 宏体克隆时：丢弃注释与 `%dnl` 之后内容；`%N` 转 `TK_PARAM`
  并在**定义时**校验 N ≤ 形参数。
- `MK_LAZY`（%define）：存原文；`MK_EAGER`（%xdefine）：定义时
  展开后存结果；`MK_NUM`（%assign）：定义时展开并求值，只存
  int64，宏体清空。
- 重定义：警告后替换。

### 3.2 输出与恒等性质

- `exec_line` 维护 `line_changed`：任何展开/拼接/`%dnl` 截断/
  `%%` 转义都会置位。
- **未修改行快速路径**：`fputs(原文)`，保证字节级恒等（含行首
  空白、注释、行内未知 `%name`）。
- 修改行 `pp_render`：行首空白按首记号列号保留；其余记号间空白
  归一化为单空格；`TK_MREF` 渲染为 `%`+name；`TK_LITPCT("%%")`
  渲染为单个 `%`；注释原文输出。
- 多行宏的宏体行**始终**按记号渲染（空白归一化），不存在字节级
  恒等快速路径。
- `--line-markers`：`PP` 记录上次输出位置（文件副本 + 行号）；每次
  输出行前调用 `mark_output_line`，位置变化时先写
  `%line <行号> "<文件>"`。宏体行沿用调用行位置；指令行不触发标记。
- `%dnl` 预扫描在词法后、指令判定前：位于行首则整行（含换行）
  无输出，否则截断该记号起的内容。

### 3.3 `%include`

搜索顺序：当前文件目录（`dir_of` 取最后一个 `/` 或 `\`）→ `-I`
顺序；用 `fopen` 探测存在性。嵌套上限 64。诊断中的文件名始终
为打开的实际路径。

### 3.4 条件指令

- `PP` 维护条件栈 `CondFrame{file,line,parent,active,taken,seen_else}`；
  `pp_active()` 以栈顶 `active` 判断当前行是否参与处理。
- 活动行：正常词法 → `pp_cond_directive` 优先匹配条件指令 → 其余
  指令与展开流程。
- 非活动行：`lex_line_quiet` 后只识别条件指令以跟踪嵌套，其余内容
  丢弃，因此假分支内的语法错误、未知指令与 `%error` 均不影响编译。
- 条件块以文件为边界：`pp_do_file` 记录进入时的栈深，结束时仍有
  未闭合帧则逐条报 `unterminated conditional block` 并弹出，避免
  条件块跨 `%include` 泄漏。
- 参数求值：`%if` 先 `pp_expand` 再 `expr_eval`；`%ifidn`/`%ifidni`
  两侧各自展开后逐记号比较；`%ifnum`/`%ifstr`/`%iftoken`/`%ifempty`
  展开后判断记号形状；`%ifdef`/`%ifndef` 不展开，经 `ms_find` 与
  `ms_find_icase` 查询；`%ifctx`/`%ifnctx` 不展开，与上下文栈顶
  名字做大小写敏感比较（无上下文时前者为假、后者为真）。
- `%error`/`%warning` 在活动区展开消息并渲染为诊断；`%error` 计入
  错误计数，影响退出码。

### 3.5 多行宏与循环执行

- `Macro` 增加 `MK_MULTI`，宏体以**原始逻辑行**数组保存（定义时按
  词法块捕获，同名嵌套按层数配对；`%macro`/`%imacro`/`%rmacro`/
  `%irmacro` 都计入层数，`capture_block` 以指令名数组识别开启行）。
- 宏声明支持精确个数、`最少-最多` 范围与默认值列表：`Macro` 保存
  `min_params`/`max_params` 与 `defaults[]`（默认值以记号序列保存，
  执行时才展开）；`%imacro` 以 `icase=true` 存小写键，原始拼写另存
  `decl_name` 供 `%??` 使用；`%rmacro`/`%irmacro` 置 `recursive`。
- 执行以"行源（`Src`）"为抽象：文件源经 `read_logical_line` 读取；
  内存源遍历宏体/%rep 行数组。`exec_source` 循环取行并交给
  `exec_line`；宏调用与 `%rep` 通过递归 `exec_source` 深度优先执行，
  深度与单行宏共享 `PP_MAX_DEPTH`。
- 多行宏调用压入 `MacroFrame`：实参列表、宏体副本（防止执行期间
  `%undef`/重定义导致悬空）、宏名键/声明拼写/调用拼写副本、`%%`
  局部标签序号与 `exit` 标志。
- **递归保护**：调用前沿 `mframe` 链比较存储键；普通宏命中自身即报
  `recursive invocation of macro`，`recursive` 宏放行（仍受深度上限）。
- 调用时先校验实参个数在 `[min_params, max_params]` 内，再把列表
  补齐到 `max_params`：第 k 个缺省实参取 `defaults[k - min_params]`，
  无默认值则为空。默认值在建立 `MacroFrame` 之后逐项经
  `body_substitute` 解析，因此其中的 `%N`/`%0`/`%%`/`%00`/`%?`/`%??`
  可以引用已就位实参与更早的默认值。`%rotate` 作用于补齐后的列表。
- 宏体行执行前做 `body_substitute`：`%0` → **实际传入**的实参个数，
  `%1..%N` → 实参记号，`%%name` → `..@<序号>.<name>`，`%00` →
  `..@<序号>.`，`%?` → 调用拼写，`%??` → 声明拼写；生成记号的行号
  统一指向调用行，诊断因此定位到调用点。
- `%exitmacro` 置 `MacroFrame.exit`；`exec_source` 与 `%rep` 循环均在
  每行/每次迭代前检查，实现当前宏的立即终止（不影响外层宏），宏结束
  时若已 exit 则静默截断该宏内打开的条件栈。
- `%rep` 经 `capture_block` 捕获正文，求值次数后逐次以内存行源
  执行；`RepFrame.exit` 实现 `%exitrep`（所属行源在下一行前立即
  截断）。
- `pp_expand` 跳过 `MK_MULTI`；多行宏调用仅由 `exec_line` 在行首
  识别（首个记号是 `TK_IDENT` 且命中 `MK_MULTI`）。
- `cond_check_base` 统一处理条件块边界：文件、宏调用与 `%rep` 三者
  结束时都会报告并弹出未闭合的条件帧（`%exitmacro` 除外）。

### 3.6 上下文栈

- `PP` 维护 `ctx` 字符串数组（`strdup` 拥有）与 `n_ctx/cap_ctx`。
- `%push [name]` 压入（省略名字为空名）；`%pop` 弹出，空栈报错；
  `%repl name` 替换栈顶名称，空栈报错。
- 上下文名大小写敏感，栈在文件、`%include` 与宏调用之间共享；文件
  结束时允许残留上下文，不报错。

### 3.7 字符串指令

- 共用工具（`preproc.c` 顶部）：`string_decode` 取字符串常量内容
  （反引号串解释转义对，单/双引号串取原文）；`string_encode` 把
  字节序列写成反引号字面量（`\` 与 `` ` `` 加反斜杠）； 
  `stringize_tokens` 按渲染规则把记号序列拼为文本（注释截断、
  空白归一化）。
- `%defstr NAME tokens...`：把 [2, arg_end) 切片，按 `%define` 规则
  截断 `%dnl`，`pp_expand` 后字符串化，定义 `MK_LAZY` 单字符串宏。
- `%deftok NAME string`：展开并解码字符串，用 `lex_line` 重新切分
  为记号作为宏体（丢弃注释与 `%dnl` 之后内容），按 `MK_LAZY` 存储。
- `%strcat`：`split_args` 切分实参，逐个展开并要求单字符串常量，
  解码后拼接，定义为字符串宏。
- `%strlen`：展开并解码单字符串，`MK_NUM` 存字节数。
- `%substr`：实参为“字符串, 起始[, 长度]”；起始 1 起始、负数从
  末尾计，长度非负并截断到末尾，结果定义为字符串宏。
- `%str(...)`：在 `pp_expand` 的扫描循环中作为 `TK_MREF("str")` 处理
  （`expand_str_op`）。要求紧邻 `(`，括号内记号递归 `pp_expand` 后
  字符串化，替换整个 `%str(...)` 区间并置 `line_changed`；括号
  不配对时报 `unterminated %str argument list`。

## 4. 表达式求值（expr）

- 递归下降：`?: → || → && → | → ^ → & → ==/!= → 比较 → 移位 →
  加减 → 乘除模 → 一元 → 初等`。
- 所有算术在 **uint64** 上进行（回绕、无 UB），对外解释为 int64。
- 除法/取模：C 截断语义；除零与 `INT64_MIN / -1` 报错。
- 移位计数 `<0` 或 `>=64` 报错；`>>` 算术右移（负数用
  `~((~x) >> n)` 可移植实现）。
- `&&`/`||`/`?:` 双侧求值（对齐 NASM；表达式无副作用故安全）。
- 数字合法性在求值时校验（非法数字字符、uint64 溢出均报错），
  词法层只宽松收集。
- 字符常量：单引号、1–8 字节、小端打包；双引号串报错。

## 5. 存储（macro）

- 链式哈希 1024 桶，FNV-1a；键为 `Macro.name`（`i` 变体存小写），
  `decl_name` 保留声明时的原始拼写（`%??` 使用）。
- `ms_put`：同键替换（返回 true 供重定义警告）。
- `ms_find_icase`：只命中 `icase=true` 的宏（大小写敏感宏不参与
  不敏感查找）。
- `ms_remove`：先精确后不敏感。
- 同一名字的大小写敏感与不敏感定义共享存储键，后定义者覆盖
  前者。

## 6. 测试

- `tests/unit`：5 个可执行文件（strutil/lexer/expr/macro/expand），
  覆盖正常路径、错误路径与边界条件；经 ctest 注册。
- `tests/golden`：端到端用例（42 正常 + 34 错误，共 76），cmake 脚本
  驱动 `tatum` 可执行文件，行尾归一化后文本比较；错误用例以非零
  退出码 + stderr 正则（`PASS_REGULAR_EXPRESSION`）校验。行标记
  用例通过 `NORMALIZE` 把用例目录前缀归一化为 `<root>`。

## 7. 跨平台约定

- C11、无第三方依赖；MSVC `/W4` 与 GCC/Clang `-Wall -Wextra
  -Wpedantic` 下零警告。
- `compat.h` 封装 `strcasecmp`（MSVC 为 `_stricmp`）。
- 路径拼接同时接受 `/` 与 `\`（`dir_of`）。
- 文件以文本模式读写（Windows 上 `\r\n` 可能归一化）。
