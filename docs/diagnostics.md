---
title: 诊断错误码
doc_id: DIAGNOSTICS
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-21
source_of_truth: false
---

# 诊断错误码

> 本文档由 `tests/gen_diag_codes.py` 从 `src/diag_codes.def` 自动生成，请勿手工编辑。
> 新增或修改码时改数据文件后重新生成（`python tests/gen_diag_codes.py`）；
> CTest 用例 `diag_codes_check` 会强制校验码表与源码的一致性与本文同步。

## 1. 契约

诊断行的形态（ADR-0056 D2）：

```text
<文件>:<行>:<列>: error[AS014]: <消息>      # 已打码
<文件>:<行>:<列>: error: <消息>             # 尚未打码，格式与打码前一致
tatum: error[CL005]: <消息>                 # 无文件上下文的工具级诊断
```

级别固定为三级：`error`（出现即退出码 1）、`warning`（不影响退出码）、
`note`（附注，如宏展开回溯链，不计数）。码一旦发布即不再改含义、不再
复用；废弃只标注不删号。

`too many errors (limit N), stopping` 这条终止说明**不带码**：它描述诊断
机制本身（错误条数已达 `--max-errors` 上限），不属于任何模块。

## 2. 覆盖率

码是可选契约，按模块分批推进（ADR-0056 D2/D7）。当前进度：

| 指标 | 数值 |
| --- | --- |
| 诊断调用点总数 | 586 |
| 已打码调用点 | 289 |
| 覆盖率 | 49.3% |
| 已登记码 | 182 |
| 阶段前缀 | 8 / 11 |

未打码的诊断按 `error: <消息>` 输出，用户可见格式与打码前完全一致。

调用点按**实际决定诊断内容的点**计数：既包括 `diag_*` 直接调用，也包括
带 `code` 参数并把它透传给 `diag_*_c` 的格式化辅助出口的调用点（当前是
`lang_parser.c` 的 `fail`、`lang_exec.c` 的 `exec_fail`、`expr.c` 的
`perr`）。后者的调用点握着码字面量却不是 `diag_*` 调用，漏计会让覆盖率
严重失真（TC-075 补入，分母 496 → 586）。

## 3. 码表

### CL — 命令行解析与配置

| 码 | 级别 | 含义 |
| --- | --- | --- |
| `CL001` | error | 枚举型选项的取值不在允许集合内（如 --format、--frontend、--comment、--whitespace、--show-config、--disasm-bits） |
| `CL002` | error | 字符型选项的取值非法（-p 的前缀字符、--comment 的注释起始符、-D 的宏名） |
| `CL003` | error | 数值型选项越界或非数字（--max-depth、--max-include、--max-rep、--max-errors） |
| `CL004` | error | 地址类选项无法解析（--base） |
| `CL005` | error | 同一选项被重复指定（如两个 -o、两个 --list） |
| `CL006` | error | 选项组合互斥（如 --config 与 --no-config、--list 与 --emit-asm） |
| `CL007` | error | 选项依赖的前置选项未满足或该前端不支持（--emit-asm 要求 --frontend=lang、--dependencies 之于 lang 前端、从标准输入读入时 --dependencies 要求先给 -o） |
| `CL008` | error | 缺少必需的命令行参数（无输入文件、输出文件名或清单文件名称为空） |
| `CL009` | error | 给出多个输入文件 |
| `CL010` | error | 输出目标冲突（清单与产物指向同一路径、输入与输出是同一个文件） |
| `CL011` | error | 命令行选项语法错误（未知选项、选项缺参数、短选项组合非法） |
| `CL012` | error | 显式指定的配置文件无法打开 |
| `CL013` | error | 配置文件内容非法（语法错误或取值不合法） |
| `CL014` | error | 内部错误：选项表与分发逻辑不一致，出现未处理的选项 |
| `CL015` | error | 配置中的注释条目数量超过上限 |

### IO — 文件读写与内存

| 码 | 级别 | 含义 |
| --- | --- | --- |
| `IO001` | error | 内存分配失败（致命，立即以退出码 2 终止） |
| `IO002` | error | 写入标准输出失败 |
| `IO003` | error | 无法创建或打开输出文件 |
| `IO004` | error | 写入输出文件失败 |
| `IO005` | error | 读取输入文件失败（已打开但读取出错） |
| `IO006` | error | 无法打开输入文件 |
| `IO007` | error | 无法创建临时文件 |

### LX — 词法与记号

| 码 | 级别 | 含义 |
| --- | --- | --- |
| `LX001` | error | 字符串字面量在行末或输入结束前没有闭合（两个前端的词法共用） |
| `LX002` | error | 块注释没有闭合（两个前端的词法共用） |
| `LX003` | error | 数值字面量非法（进制前缀后无数字、出现非法数字字符或尾随标识符字符） |
| `LX004` | error | 出现不能构成任何记号的字符 |

### PA — 语法

| 码 | 级别 | 含义 |
| --- | --- | --- |
| `PA001` | error | 输入为空：记号流里没有任何语句 |
| `PA002` | error | 该位置期望一个表达式 |
| `PA003` | error | 该位置期望一条语句 |
| `PA004` | error | 该位置期望特定的标点或关键字 |
| `PA005` | error | 一条语句结束后还有多余的记号 |
| `PA006` | error | 一个表达式结束后还有多余的记号 |
| `PA007` | error | 期望逗号或右括号（参数表、调用或分组的收尾） |
| `PA008` | error | 期望逗号或右方括号（序列字面量的收尾） |
| `PA009` | error | 宏参数表在换行或输入结束前没有闭合 |
| `PA010` | error | 序列字面量在换行或输入结束前没有闭合 |
| `PA011` | error | 块没有闭合：左花括号之后直到输入结束都没等到右花括号 |
| `PA012` | error | 宏参数的默认值为空（等号之后没有记号） |
| `PA013` | error | 期望参数名却得到别的记号 |
| `PA014` | error | 可变参数同时写了类或默认值 |
| `PA015` | error | 有默认值的参数之后又出现没有默认值的参数 |
| `PA016` | error | 可变参数不在参数表末尾 |
| `PA017` | error | 未知的参数类名 |
| `PA018` | error | 序列字面量里期望一个元素 |
| `PA019` | error | 期望标识符（名字、参数名、局部名或 for 变量） |
| `PA020` | error | for 语句里缺 in 关键字 |
| `PA021` | error | 井号之后缺指令名 |
| `PA022` | error | 未知的井号指令名 |
| `PA023` | error | 块外出现多余的右花括号 |

### EX — 执行、求值与宏展开

| 码 | 级别 | 含义 |
| --- | --- | --- |
| `EX001` | error | 数值字面量里出现与进制不符的数字字符 |
| `EX002` | error | 数值字面量超出 64 位范围 |
| `EX003` | error | 数值字面量只有进制前缀而没有数字 |
| `EX004` | error | 表达式里使用了非单引号形式的字符常量 |
| `EX005` | error | 字符常量为空（两个单引号之间没有内容） |
| `EX006` | error | 字符常量超过 8 字节 |
| `EX007` | error | 表达式引用了未定义的标识符 |
| `EX008` | error | 表达式里出现不该在此处的记号 |
| `EX009` | error | 表达式解析完毕后还有多余的记号 |
| `EX010` | error | 表达式为空 |
| `EX011` | error | 移位计数不在 0..63 之间（求值器与表达式解析共用） |
| `EX012` | error | 除数为零（求值器与 preproc 的表达式解析共用） |
| `EX013` | error | 除法结果溢出（INT64_MIN 除以 -1，求值器与 preproc 的表达式解析共用） |
| `EX014` | error | 表达式里出现不支持的运算符 |
| `EX015` | note | 宏或 #expr 展开的回溯链附注（不计入错误/警告计数） |
| `EX016` | error | 同一作用域内重复定义名字（#const、#var、#local 或参数） |
| `EX017` | error | 引用的名字不是编译期整数（例如指向记号列表或语句的绑定） |
| `EX018` | error | 整数字面量在执行期重新解析失败（数字字符与进制不符或超出 64 位，见 EX001–EX002） |
| `EX019` | error | 浮点字面量出现在只能求整数的地方（只允许数据初始化器） |
| `EX020` | error | 字符串字面量被当作编译期数值使用 |
| `EX021` | error | 当前语句地址（美元符）出现在非汇编上下文 |
| `EX022` | error | 内部尚未实现或不该出现的构造（表达式、语句或参数类） |
| `EX023` | error | 宏或 #expr 的展开深度超过 --max-depth |
| `EX024` | error | defined() 或 is_macro() 的实参不是一个标识符 |
| `EX025` | error | 调用宏或 #expr 时缺少必需实参 |
| `EX026` | error | 标识符类参数收到非标识符实参 |
| `EX027` | error | 语句类参数被用在表达式里（只能在语句位置展开） |
| `EX028` | error | 调用了未定义的 #expr 函数 |
| `EX029` | error | #expr 调用的实参个数与形参不符 |
| `EX030` | error | #expr 不支持可变参数 |
| `EX031` | error | 语句类参数在语句里再次展开 |
| `EX032` | error | 该名字不能作为记号替换（不可替换的绑定） |
| `EX033` | error | #local 的名字与宏参数重名 |
| `EX034` | error | 同一宏里重复声明了同名 #local |
| `EX035` | error | #local 名字在声明之前被使用 |
| `EX036` | error | #local 名字越出声明所在的块 |
| `EX037` | error | 宏调用的实参表形态非法（多出的尾部逗号等） |
| `EX038` | error | 实参表里逗号之后没有实参 |
| `EX039` | error | 宏调用的实参个数与形参不符 |
| `EX040` | error | #local 出现在 #macro 之外 |
| `EX041` | error | #local 使用了宏里没有声明的名字 |
| `EX042` | error | 循环次数超过 --max-rep（while、#repeat、#for 共用） |
| `EX043` | error | #repeat 的次数为负 |
| `EX044` | error | #for 的步长为零 |
| `EX045` | error | #for 的迭代对象不是记号列表或区间 |
| `EX046` | error | 赋值给未定义的名字 |
| `EX047` | error | 名字不可赋值（常量或非整数绑定） |
| `EX048` | error | 宏体里又定义 #macro |
| `EX049` | error | #break 出现在循环之外 |
| `EX050` | error | #continue 出现在循环之外 |
| `EX051` | error | #return 出现在 #macro 之外 |
| `EX052` | error | 表达式意外结束（缺操作数） |
| `EX053` | error | 表达式里的括号没有闭合 |
| `EX054` | error | 条件表达式缺冒号（问号之后没有冒号） |

### PP — 预处理器

| 码 | 级别 | 含义 |
| --- | --- | --- |
| `PP001` | error | 条件指令 %elif/%else/%endif 找不到匹配的 %if |
| `PP002` | error | 分支指令顺序错误（%else 之后又出现 %elif 或 %else） |
| `PP003` | error | 条件块未以 %endif 结束 |
| `PP004` | error | 条件指令缺少可求值的表达式 |
| `PP005` | error | 条件指令需要一个宏名 |
| `PP006` | error | %ifctx 或 %ifenv 需要一个上下文名或环境变量名 |
| `PP007` | error | %ifidn 或 %ifidni 需要两个用逗号分隔的参数 |
| `PP008` | error | 指令后缺少宏名（%define/%defstr/%str/%strcat/%undef/%unmacro） |
| `PP009` | error | %macro 定义缺少名字或参数个数 |
| `PP010` | error | %macro 的参数个数不是十进制数 |
| `PP011` | error | %macro 的参数个数超过上限 |
| `PP012` | error | %macro 的参数范围不是 MIN-MAX 形式 |
| `PP013` | error | %macro 的参数范围非法（下限大于上限） |
| `PP014` | error | 默认值个数多于参数个数 |
| `PP015` | error | 参数个数之后出现多余记号 |
| `PP016` | error | 参数表未以右括号结束 |
| `PP017` | error | 参数表里期望一个参数名 |
| `PP018` | error | 参数表里期望逗号或右括号 |
| `PP019` | error | 宏的参数名重复 |
| `PP020` | error | 参数引用 %1 一类的序号越界 |
| `PP021` | error | 块未以对应结束指令闭合（%macro 缺 %endmacro、%rep 缺 %endrep） |
| `PP022` | error | %endmacro 找不到匹配的 %macro |
| `PP023` | warning | 宏被重定义 |
| `PP024` | error | 宏重载的参数区间与既有定义重叠 |
| `PP025` | error | 重载必须与既有定义保持相同的大小写敏感性 |
| `PP026` | warning | %unmacro 的目标不是已定义的多行宏 |
| `PP027` | warning | 字符常量被折叠为整数（应改用 %define 定义字符串宏） |
| `PP028` | error | 调用的宏未定义 |
| `PP029` | error | 宏调用的实参个数不符 |
| `PP030` | error | 宏调用的实参个数不落在任何重载的区间内 |
| `PP031` | error | 没有重载接受该实参个数 |
| `PP032` | error | 递归调用宏需要先用 %rmacro 声明 |
| `PP033` | error | 宏展开深度超过上限（疑似无限递归） |
| `PP034` | error | 宏调用的实参表未以右括号结束 |
| `PP035` | error | %str 的实参表未终止 |
| `PP036` | error | %local 出现在多行宏之外 |
| `PP037` | error | %local 未给出任何名字 |
| `PP038` | error | %local 的实参不是标识符 |
| `PP039` | error | 局部名在本次宏调用中重复声明 |
| `PP040` | error | %rotate 出现在多行宏之外 |
| `PP041` | error | %rotate 缺少旋转次数 |
| `PP042` | error | %exitmacro 出现在多行宏之外 |
| `PP043` | error | %exitrep 出现在 %rep 之外 |
| `PP044` | error | %push 需要一个上下文名 |
| `PP045` | error | %pop 不接受参数 |
| `PP046` | error | %pop 找不到匹配的 %push |
| `PP047` | error | %repl 需要一个上下文名 |
| `PP048` | error | %repl 找不到匹配的 %push |
| `PP049` | error | 预处理器内部栈扩容失败（内存不足） |
| `PP050` | error | %include 或 %pathsearch 需要带引号的文件名 |
| `PP051` | error | %include 的嵌套层数超过上限 |
| `PP052` | error | 被包含的文件找不到 |
| `PP053` | error | 依赖输出引用的文件找不到 |
| `PP054` | error | %pathsearch 需要一个宏名和一个带引号的文件名 |
| `PP055` | error | %pathsearch 指定的文件找不到 |
| `PP056` | error | %str 或 %defstr 的实参不是字符串常量 |
| `PP057` | error | %strcat 至少需要一个字符串常量 |
| `PP058` | error | %strcat 的某个实参不是字符串常量 |
| `PP059` | error | %substr 需要字符串、起始下标与可选的长度三个实参 |
| `PP060` | error | %substr 缺少字符串常量实参 |
| `PP061` | error | %substr 缺少起始下标表达式 |
| `PP062` | error | %substr 缺少长度表达式 |
| `PP063` | error | %substr 的起始下标为 0（下标从 1 开始） |
| `PP064` | error | %substr 的起始下标越界 |
| `PP065` | error | %substr 的长度为负 |
| `PP066` | error | %rep 缺少迭代次数表达式 |
| `PP067` | error | %rep 的迭代次数为负 |
| `PP068` | error | %rep 的迭代次数超过上限 |
| `PP069` | error | %endrep 找不到匹配的 %rep |
| `PP070` | error | 未知的预处理器指令 |
| `PP071` | error | 脚本用 %error 或 %fatal 主动报错（消息由脚本提供） |
| `PP072` | warning | 脚本用 %warning 主动告警（消息由脚本提供） |
| `PP073` | note | 宏展开的回溯附注（调用点或上一层展开位置） |
| `PP074` | note | %rep 迭代的回溯附注（本行来自哪一次迭代） |

### SY — 符号表

| 码 | 级别 | 含义 |
| --- | --- | --- |
| `SY001` | error | 同一张符号表里重复定义同名符号 |
| `SY002` | note | 重复定义时附注前一次定义的位置（不计入错误/警告计数） |

### OB — 目标文件写出

| 码 | 级别 | 含义 |
| --- | --- | --- |
| `OB001` | error | 目标格式没有对应的重定位类型（内部类型无法映射为 ELF32/COFF/Mach-O 的重定位） |
| `OB002` | error | 重定位的偏移超出节区末尾（回填会越界） |
| `OB003` | error | 节区名超过目标格式的长度上限（Mach-O 的段/节名上限） |
