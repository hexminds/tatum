---
title: C 语言编码规范
doc_id: STYLE
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
category: quality
source_of_truth: true
---

# C 语言编码规范

## 1. 文档目的

本文档定义项目中 C 语言源代码的统一编码规范。

所有 C 语言源文件、头文件、测试代码及相关实现均应遵循本规范。

制定本规范的目的：

- 提高代码可读性和可维护性。
- 保持项目内部代码风格一致。
- 降低内存管理和资源管理错误。
- 避免未定义行为和实现相关行为。
- 提高代码的可移植性。
- 便于代码审查、调试和自动化测试。

如果本规范与项目已有的明确设计决策存在冲突，应优先遵循项目已经确定的设计决策，并及时更新相关规范。

## 2. C 语言标准

### 2.1 标准要求

项目应使用明确的 ISO C 标准，不得依赖编译器默认语言扩展。

- 优先使用 C11 标准。
- 如果现有模块明确要求 C99，可以使用 C99 标准。
- 不得未经评估引入更新标准中的特性。
- 不得依赖 GCC、Clang 或 MSVC 的非标准扩展。
- 不得将编译器扩展视为标准 C 语言功能。

### 2.2 严格编译

项目构建统一启用以下警告选项（见顶层 `CMakeLists.txt`）：

GCC / Clang：

```bash
-std=c11
-Wall
-Wextra
-Wpedantic
```

MSVC：

```bash
/W4
/utf-8
```

要求：

- 新增代码不得引入新的编译警告。
- 不得通过关闭警告、降低警告级别或随意添加警告抑制选项来掩盖代码问题。
- 如果某个警告确实无法避免，必须明确说明原因，并将抑制范围控制在最小范围。
- `-pedantic-errors`、`-Wconversion`、`-Wshadow` 等更严格选项可作为提交前的本地检查；当前尚未纳入项目构建。启用前必须先消化全部新增警告，并在各平台完成构建验证后再更新构建配置。

## 3. 文件组织

### 3.1 文件命名

- C 源文件使用 `.c` 扩展名。
- C 头文件使用 `.h` 扩展名。
- 文件名优先采用小写字母。
- 多个单词之间使用下划线分隔。
- 文件名应反映其主要职责。

例如：

```text
lexer.c
lexer.h
parser.c
parser.h
macro_processor.c
macro_processor.h
expression.c
expression.h
symbol_table.c
symbol_table.h
```

### 3.2 源文件组织

每个源文件应具有明确的功能边界。

建议按照以下顺序组织内容：

1. 文件头注释。
2. 项目内部头文件。
3. 标准库头文件。
4. 第三方头文件。
5. 私有宏定义。
6. 私有类型定义。
7. 静态函数声明。
8. 全局函数实现。
9. 私有函数实现。

避免在一个源文件中实现多个无关模块的功能。

### 3.3 头文件组织

头文件应提供模块对外公开的类型、常量和函数声明。

头文件必须使用 Include Guard：

```c
#ifndef PROJECT_LEXER_H
#define PROJECT_LEXER_H

/* Public declarations. */

#endif /* PROJECT_LEXER_H */
```

要求：

- Include Guard 名称必须唯一。
- 不得在头文件中定义不必要的全局变量。
- 避免在头文件中实现复杂函数。
- 避免不必要的头文件依赖。
- 能够使用前向声明时，优先考虑前向声明。
- 头文件必须能够独立正确包含。
- 不得依赖其他头文件间接包含所需声明。

## 4. 命名规范

命名应具有明确含义，并保持整个项目的一致性。

### 4.1 通用规则

- 避免使用没有实际意义的名称。
- 避免过度缩写。
- 避免使用容易产生歧义的名称。
- 同一概念在不同模块中应使用一致的名称。
- 避免与标准库函数、关键字及项目公共接口产生名称冲突。

### 4.2 变量和函数

推荐使用 `snake_case`：

```c
int token_count;
int parse_expression(void);
void initialize_lexer(void);
```

函数名称应体现动作或行为。

变量名称应体现所保存的数据或状态。

### 4.3 类型名称

结构体、枚举和类型定义应遵循项目统一的命名风格。

例如：

```c
typedef struct Token {
    int type;
    const char *text;
} Token;

typedef enum TokenType {
    TOKEN_IDENTIFIER,
    TOKEN_NUMBER,
    TOKEN_STRING
} TokenType;
```

不得在不同模块中随意混用多种类型命名方式。

### 4.4 宏和常量

预处理宏使用大写字母和下划线：

```c
#define MAX_TOKEN_LENGTH 256
#define DEFAULT_BUFFER_SIZE 4096
```

宏名称应具有明确含义。

避免定义容易产生副作用的函数式宏。对于复杂表达式或需要类型检查的操作，优先使用函数或 `static inline` 函数。

## 5. 代码格式

本节所有规则的规范来源是仓库根的 `.clang-format`。
这里解释这些设置是什么意思、为什么这样选，但不覆盖配置本身：
**本节与配置文件冲突时，以配置文件为准，本节即为缺陷**。
门禁是 `python tools/format.py --check`，用法与排除文件见 §9。

### 5.1 缩进

- 使用 4 个空格缩进（`IndentWidth: 4`、`TabWidth: 4`）。
- 不使用 Tab 进行代码缩进（`UseTab: Never`）。
- 同一代码块保持缩进一致。
- 不得混合使用不同缩进风格。

续行缩进由格式化器决定，不手工对齐：
`AlignAfterOpenBracket: Align` 让实参在左括号后对齐，
无法对齐的续行用 4 空格悬挂缩进。不要用空格把东西「对整齐」
——下一次跑 `format.py` 就会挪回去。

### 5.2 大括号

左大括号跟在语句或函数签名同一行（`BreakBeforeBraces: Attach`）。
统一采用如下风格：

```c
if (condition) {
    do_something();
} else {
    do_something_else();
}
```

单语句体也使用大括号（`readability-braces-around-statements`，
并把 `ShortStatementLines` 设为 1，使单行结构体也保留大括号）：

```c
if (condition) {
    do_something();
}
```

函数定义同样使用该风格：

```c
int parse_token(void) {
    return 0;
}
```

本项目任何地方都不使用「左大括号单独占一行」的写法（Allman 风格）。

### 5.3 空格

- 二元运算符与赋值运算符两侧添加空格。
- 逗号后、`for` 头内的分号后各添加一个空格。
- 关键字与左括号之间添加一个空格（`if (`、`while (`、`return (`）。
- 函数名称与参数列表之间不添加空格（`parse_token(`）。
- 星号贴变量名而不是贴类型（`PointerAlignment: Right`）：
  写 `TokVec *tv`，不写 `TokVec* tv`。
- 类型转换表达式应保持清晰：`(Tok *)realloc(...)`，即类型转换后留一个空格。

例如：

```c
int result = left + right;

if (result > 0) {
    process_result(result);
}
```

### 5.4 行长度

单行控制在 100 个字符以内（`ColumnLimit: 100`）。

超长由格式化器折行：实参表在逗号处断、
布尔链在运算符前断、长三目在条件后断。不要手工折行，
也不要插空格凑对齐——两者下一次都会被冲掉。

有两类东西格式化器折不掉，因此允许超限：
字符串字面量（其内容永远不会被改写，
长格式串只能留在一行）与单个不可分割的记号。
优先把长字符串拆成相邻字面量，而不是放任一行特别长。

不要为了满足行长度限制而破坏代码的可读性；
某段代码确实一行更清楚时，只要没超过上限，门禁不会反对。

### 5.5 注释

注释应说明代码的目的、约束和不明显的实现细节。

避免重复描述代码本身已经清楚表达的内容。

推荐：

```c
/*
 * Expand a macro invocation.
 *
 * Returns zero on success and a non-zero error code on failure.
 */
int expand_macro(Macro *macro);
```

对于复杂算法、特殊边界条件和非直观行为，应提供必要的解释。

## 6. 数据类型

### 6.1 基本类型

根据实际语义选择数据类型。

- 使用 `char` 表示字符或字节数据时，应明确其符号属性需求。
- 使用 `int` 表示一般整数运算。
- 使用 `size_t` 表示对象大小和数组索引。
- 使用 `ptrdiff_t` 表示指针差值。
- 使用 `<stdint.h>` 中的定宽整数类型表示具有明确位宽要求的数据。

例如：

```c
#include <stddef.h>
#include <stdint.h>

uint8_t opcode;
uint32_t instruction;
uint64_t address;
size_t buffer_size;
```

不得假定不同平台上的 `int`、`long` 和指针具有相同宽度。

### 6.2 定宽整数

涉及机器指令编码、文件格式和二进制数据时，应优先使用明确位宽的整数类型。

例如：

```c
uint8_t opcode;
uint16_t operand;
uint32_t displacement;
uint64_t address;
```

不得直接依赖宿主平台整数类型的宽度定义二进制文件格式。

### 6.3 布尔类型

使用 `<stdbool.h>` 提供的 `bool`、`true` 和 `false`。

```c
#include <stdbool.h>

bool is_valid = true;
```

除非存在明确的接口兼容性要求，否则不建议使用整数模拟布尔类型。

### 6.4 枚举类型

枚举用于表示有限的离散状态。

```c
typedef enum ParserStatus {
    PARSER_OK,
    PARSER_ERROR,
    PARSER_EOF
} ParserStatus;
```

应明确处理枚举的所有有效状态。

对于来自外部输入的枚举值，必须进行合法性检查。

## 7. 变量与内存管理

### 7.1 初始化

变量应在首次使用之前完成初始化。

优先采用定义时初始化：

```c
int token_count = 0;
char *buffer = NULL;
```

不得读取未初始化变量。

### 7.2 指针

- 指针变量应明确初始化。
- 使用指针之前应确认其有效性。
- 不得解引用空指针。
- 不得使用已经释放的内存。
- 不得返回局部自动变量的地址。
- 不得对无效指针进行运算。
- 不得重复释放同一块动态内存。

推荐：

```c
char *buffer = NULL;

buffer = malloc(buffer_size);

if (buffer == NULL)
{
    return ERROR_OUT_OF_MEMORY;
}
```

### 7.3 动态内存

动态内存必须遵循明确的所有权规则。

每个动态分配的对象都必须明确：

- 谁负责分配。
- 谁拥有该对象。
- 谁负责释放。
- 对象的有效生命周期。
- 是否允许多个模块共享访问。

必须保证：

- 不发生内存泄漏。
- 不发生重复释放。
- 不发生越界访问。
- 不发生释放后使用。
- 不发生不必要的内存复制。

使用 `realloc` 时，应通过临时指针接收返回值，避免分配失败时丢失原有指针。

```c
void *new_buffer = realloc(buffer, new_size);

if (new_buffer == NULL)
{
    /* The original buffer remains valid. */
    return ERROR_OUT_OF_MEMORY;
}

buffer = new_buffer;
```

### 7.4 缓冲区

所有缓冲区操作都必须考虑容量和边界条件。

必须检查：

- 缓冲区是否为空。
- 当前长度是否超过容量。
- 扩容计算是否可能发生整数溢出。
- 数据复制长度是否合法。
- 字符串是否需要额外的终止字符空间。

不得假设输入数据一定符合预期长度。

## 8. 函数设计

### 8.1 单一职责

一个函数应尽可能只负责一个明确的任务。

避免将词法分析、语法解析、宏展开和指令编码等不同职责混合在同一个函数中。

### 8.2 参数

函数参数应具有明确的输入和输出语义。

对于多个输出参数，应在接口设计中明确其用途。

对于大型结构体，视情况使用指针传递，避免不必要的数据复制。

### 8.3 返回值

函数必须具有明确的返回值语义。

- 成功和失败状态应能够区分。
- 不得忽略重要的返回值。函数返回状态码时，
  调用方要么检查它，要么说明此处为什么不可能失败。
- 同一模块只保留一种错误表示方式：要么直接返回状态码，
  要么「出参 + 状态码」，同一个函数不得两者并用。
- 返回指针的函数用 `NULL` 表示失败，
  并说明 `NULL` 的含义，包括结果的所有权归谁。
- 不得把失败编码进一个同时又是合法结果的值里（例如用 `-1` 同时表示「出错」
  和「答案就是 -1」）；改用出参或状态码。

## 9. 自动格式化与静态检查

在本仓库里，格式不是审美问题：一个配置文件说了算，一条命令实施，
提交门禁负责拦住不合规的代码。本节就是这条链路的操作手册。

### 9.1 配置

唯一的格式事实源是仓库根的 `.clang-format`，内容如下：

```yaml
Language: Cpp
BasedOnStyle: LLVM
IndentWidth: 4
TabWidth: 4
UseTab: Never
AlignAfterOpenBracket: Align
AccessModifierOffset: -4
ColumnLimit: 100
BreakBeforeBraces: Attach
PointerAlignment: Right
```

每项对应 §5 的一条规则：

| 配置项 | 取值 | 对应规则 |
| --- | --- | --- |
| `IndentWidth` / `TabWidth` / `UseTab` | 4 / 4 / Never | §5.1——只用空格，每级 4 个 |
| `AlignAfterOpenBracket` | `Align` | §5.1——实参在 `(` 之后对齐 |
| `AccessModifierOffset` | `-4` | §5.1——`public:` 等访问修饰符左移一级 |
| `BreakBeforeBraces` | `Attach` | §5.2——左大括号跟在语句同一行 |
| `PointerAlignment` | `Right` | §5.3——写 `TokVec *tv` |
| `ColumnLimit` | 100 | §5.4——行长度 |

未列出的项由 `BasedOnStyle: LLVM` 提供。
不要「保险起见」加配置：加一项就必须在 §5 里加对应规则，
改一个值就必须在同一个提交里改 §5。

**版本是有意义的。** 即便配置完全相同，不同 LLVM 版本的断行结果也不同，
基线是 clang-format 23.1.4，`.github/workflows/ci.yml` 也钉在这个版本上。
升级二进制要单独做一次「纯格式提交」：重跑 `python tools/format.py`，
把产生的差异当作格式变更单独评审，不要混进功能提交。

### 9.2 运行格式化

入口是 `tools/format.py`：它自己定位 clang-format，
固定用 `--style=file` 保证读到仓库配置，并跳过 §9.3 列出的文件。

| 命令 | 作用 |
| --- | --- |
| `python tools/format.py` | 就地重写全部受管文件。 |
| `python tools/format.py --check` | 只报告不合规文件并以退出码 1 结束，不写文件。 |
| `python tools/format.py --check --staged` | 同上，但只查已暂存的文件；提交钩子跑的就是这条。 |
| `python tools/format.py <paths>` | 同上，只处理指定文件。 |
| `python tools/format.py --tidy` | 改为跑 clang-tidy（§9.4）。 |

受管范围是 `src/` 与 `include/tatum/`
下被 git 跟踪的 C 源文件与头文件，减去 §9.3。

### 9.3 排除的文件

五个文件刻意不在格式化范围内：

| 文件 | 原因 |
| --- | --- |
| `src/diag_codes_table.h` | 由 `tests/gen_diag_codes.py` 生成，重排会让 `--check` 变红。 |
| `src/lang_cpu_tables.h` | 由 `tools/gen_cpu_tables.py` 生成，同上。 |
| `src/lang_insn_tables.h` | 由 `tools/gen_insn_tables.py` 生成，同上。 |
| `src/lang_asm_reserved.h` | 由 `tools/gen_nasm_unimplemented.py` 生成，同上。 |
| `src/nasm_use_pkgs.h` | 逐字内嵌 NASM 3.02 的 `macros/*.mac`，字节本身就是要求。 |

生成物只能改生成器再重新生成，不能手改，也不能交给格式化器。
新增生成头文件时，
要在加生成器的同一个提交里把它加进 `tools/format.py` 的 `EXCLUDE`。

### 9.4 静态检查

`.clang-tidy` 是分析基线：`clang-analyzer-*`、`bugprone-*`，
以及选定的 `cppcoreguidelines-*`（goto、未初始化变量、窄化转换、
C 风格转换、reinterpret/const 转换、成员初始化、切片）、
`google-*`（头文件里 using namespace、显式构造函数、readability 转换），
加上把代码推向 C11 写法的 `modernize-*` / `performance-*` / `readability-*`。
`WarningsAsErrors` 故意留空：结论是建议性的，
其中几条（尤其对定长指令表报的 `modernize-avoid-c-arrays`）机械照改反而是错的。

运行方式：

```sh
cmake -S . -B build -DCMAKE_EXPORT_COMPILE_COMMANDS=ON   # 只需配置一次，生成编译数据库
python tools/format.py --tidy
```

clang-tidy **不进提交钩子**：它需要编译数据库，
整树冷跑是分钟级而不是毫秒级。它是评审辅助——动手改过哪些文件就对哪些文件跑一次，
每条告警都当作「要回答的问题」，而不是「照做的命令」。

### 9.5 提交门禁与 CI

- `.githooks/pre-commit` 跑 `python tools/format.py --check --staged`：
  只查本次提交的文件，钩子因此保持秒级，也不会让没动过的文件挡住无关的工作。
- 本机没装 clang-format 时脚本退出码为 2，
  钩子把它降级为警告而不是拒绝提交；
  装好 LLVM 后补跑格式化即可，CI 仍会拦住。
- `.github/workflows/ci.yml` 用钉版 clang-format
  对全部受管文件跑一次 `--check`，本地绕过钩子也进不了不合规的代码。
- 用 `--no-verify` 绕过钩子属违规（`AGENTS.md` §8）。
  门禁红了就 `python tools/format.py` 再重新 `git add`；不要手改去迎合它，也不要关掉它。
