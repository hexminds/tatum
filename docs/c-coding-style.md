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
- `-pedantic-errors`、`-Wconversion`、`-Wshadow` 等更严格选项可作为
  提交前的本地检查；当前尚未纳入项目构建。启用前必须先消化全部新增
  警告，并在各平台完成构建验证后再更新构建配置。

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

### 5.1 缩进

- 使用 4 个空格缩进。
- 不使用 Tab 进行代码缩进。
- 同一代码块保持缩进一致。
- 不得混合使用不同缩进风格。

### 5.2 大括号

统一采用如下风格：

```c
if (condition) {
    do_something();
} else {
    do_something_else();
}
```

单个if语句也使用大括号：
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

### 5.3 空格

- 运算符两侧应添加空格。
- 逗号后添加一个空格。
- 关键字与左括号之间添加一个空格。
- 函数名称与参数列表之间不添加空格。
- 类型转换表达式应保持清晰。

例如：

```c
int result = left + right;

if (result > 0)
{
    process_result(result);
}
```

### 5.4 行长度

建议单行代码长度控制在 100～120 个字符以内。

对于复杂表达式、函数参数列表和条件判断，应适当换行。

不要为了满足行长度限制而破坏代码的可读性。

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
- 不得忽略重要的
