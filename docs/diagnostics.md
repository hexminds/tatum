---
title: 诊断错误码
doc_id: DIAGNOSTICS
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-21
category: quality
source_of_truth: false
---

# 诊断错误码

> 本文档由 `tests/gen_diag_codes.py` 从 `src/diag_codes.def` 自动生成，请勿手工编辑；新增或修改码时改数据文件后重新生成（`python tests/gen_diag_codes.py`）；CTest 用例 `diag_codes_check` 会强制校验码表与源码的一致性与本文同步。

## 1. 契约

诊断行的形态（ADR-0056 D2/D9）：

```text
<文件>:<行>:<列>: error[AS014]: <消息>
<文件>:<行>: error[AS014]: <消息>         # 行号已知、列号未知
tatum: error[CL005]: <消息>               # 无文件上下文的工具级诊断
```

级别固定为三级：`error`（出现即退出码 1）、`warning`（不影响退出码）、`note`（附注，如宏展开回溯链，不计数）。码一旦发布即不再改含义、不再复用；废弃只标注不删号。

**码是必需契约**（ADR-0056 D9）：不存在 `error: <消息>` 这种无码形态。`too many errors (limit N), stopping` 归 `CL016`——它由 `--max-errors` 选项触发，属选项生效导致的截断。

`warning` 与 `note` 可按码或按前缀抑制（`--suppress AS014`、`--suppress PP`；环境变量 `TATUM_SUPPRESS` 与配置文件 `"suppress"` 键同义，三来源取并集）。`error` **不可抑制**：指定 error 码会报 `CL017` 而不是静默失效。抑制是**完全丢弃**——不输出、不计入错误/警告计数（ADR-0057 D1/D4）。

## 2. 覆盖率

覆盖率是**门禁**（ADR-0056 D9）：`diag_codes_check` 要求 100%，任何未打码的调用点都会判红。当前进度：

| 指标 | 数值 |
| --- | --- |
| 诊断调用点总数 | 1997 |
| 已打码调用点 | 1997 |
| 覆盖率 | 100.0% |
| 已登记码 | 655 |
| 阶段前缀 | 17 / 17 |

调用点按**实际决定诊断内容的点**计数：既包括 `diag_*` 直接调用，也包括带 `code` 参数并把它透传给 `diag_*_c` 的格式化辅助出口的调用点（当前是 `lang_parser.c` 的 `fail`、`lang_exec.c` 的 `exec_fail`、`expr.c` 的 `perr`）。后者的调用点握着码字面量却不是 `diag_*` 调用，漏计会让覆盖率严重失真（TC-075 补入，分母 496 → 586）。

## 3. 码表

### CL — 命令行解析与配置

| 码 | 级别 | 含义 |
| --- | --- | --- |
| `CL001` | error | 枚举型选项的取值不在允许集合内（如 --format、--syntax、--comment、--whitespace、--show-config、--disasm-bits） |
| `CL002` | error | 字符型选项的取值非法（-p 的前缀字符、--comment 的注释起始符、-D 的宏名或值） |
| `CL003` | error | 数值型选项越界或非数字（--max-depth、--max-include、--max-rep、--max-errors） |
| `CL004` | error | 地址类选项无法解析（--base） |
| `CL005` | error | 同一选项被重复指定（如两个 -o、两个 --list） |
| `CL006` | error | 选项组合互斥（如 --config 与 --no-config、--list 与 --emit-asm） |
| `CL007` | error | 选项依赖的前置选项未满足或该方言不支持（--emit-doc 要求 --syntax=tatum、--no-preprocess 要求 --syntax=nasm|masm|asm86、从标准输入读入时 --dependencies 要求先给 -o） |
| `CL008` | error | 缺少必需的命令行参数（无输入文件、输出文件名或清单文件名称为空） |
| `CL009` | error | 给出多个输入文件 |
| `CL010` | error | 输出目标冲突（清单与产物指向同一路径、输入与输出是同一个文件） |
| `CL011` | error | 命令行选项语法错误（未知选项、选项缺参数、短选项组合非法） |
| `CL012` | error | 显式指定的配置文件无法打开 |
| `CL013` | error | 配置文件内容非法（语法错误或取值不合法） |
| `CL014` | error | 内部错误：出现未处理的分支（选项分发、未打码的诊断点） |
| `CL015` | error | 配置中的注释条目数量超过上限 |
| `CL016` | error | 错误条数达到 --max-errors 上限后停止上报（终止说明由诊断机制本身发出） |
| `CL017` | error | 抑制规格指向的码级别为 error（只允许抑制 warning 与 note） |
| `CL018` | error | 抑制规格非法（码或前缀未登记、长度不是 2 或 5、大小写不符） |
| `CL019` | error | 抑制规格条数超过上限 64 |
| `CL020` | note | --show-suppressed 的抑制统计汇总：丢弃了多少条、分别是哪些码 |
| `CL021` | error | 汇编时无法从标准输入派生输出文件名（不给 -o 时产物名由输入名推导） |
| `CL022` | error | -O 优化级别取值非法：只接受十进制整数或 x（-O0/-O1 已支持，按 NASM 三档编码） |
| `CL023` | error | -W/-w 警告选项规格非法：纯 enable、未知规格或规格不指向 warning |
| `CL024` | warning | 请求彩色输出但终端不支持 ANSI（控制台 VT 启用失败），已退回单色 |
| `CL025` | warning | .ttm 源文件使用了 --syntax=nasm|masm 方言（tatum 原生源通常不需要 NASM/MASM 方言），告警但不阻止编译 |
| `CL026` | error | --explain-bytes 的实参不是合法的十六进制字节串（token 只接受 1–2 位十六进制、可选 0x 前缀，空格或逗号分隔，至少一个字节） |
| `CL027` | error | --explain-bytes 解码一条指令后仍有剩余字节（每次只解释一条指令） |
| `CL028` | error | --explain 的内联文本没有恰好产出一条产生字节的语句（零条或多条） |
| `CL029` | error | --explain-bytes 的字节解不出任何已知指令形式（或 --explain 产出的字节无法往返解码） |
| `CL030` | error | --target-cpu 只能与 --report-isa 联用（审计报告的目标型号选项） |
| `CL031` | error | --target-cpu 的值不是 cpus.dat [cpu] 小节的型号名或别名 |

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
| `IO008` | error | input file exceeds --max-input-bytes limit (ADR-0301) |
| `IO009` | error | input line exceeds --max-line-bytes limit (ADR-0301) |

### LX — 词法与记号

| 码 | 级别 | 含义 |
| --- | --- | --- |
| `LX001` | error | 字符串字面量在行末或输入结束前没有闭合（preproc 与 lang 两个词法器共用） |
| `LX002` | error | 块注释没有闭合（preproc 与 lang 两个词法器共用） |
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
| `PA024` | error | #include 或 #import 缺少双引号路径字符串 |
| `PA025` | error | #import 路径之后出现非 as 记号、as 后缺标识符或别名后有多余记号 |
| `PA026` | error | 操作数参数类（reg/mem/imm）只允许用在 #macro 参数上 |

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
| `EX019` | error | 浮点值出现在只能求整数的地方（只允许数据初始化器） |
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
| `EX055` | error | 字符常量里的转义序列非法（未闭合、未知转义或 \x 后不是两位十六进制） |
| `EX056` | error | #include 或 #import 找不到目标文件、无法读取或路径为空 |
| `EX057` | error | #include 或 #import 嵌套层数超过 --max-include 上限 |
| `EX058` | note | #include 或 #import 的包含链回溯附注 |
| `EX059` | error | #import 省略别名时由文件名派生的默认别名不是合法标识符 |
| `EX060` | error | 检测到循环 #import（包括自导入与间接循环） |
| `EX061` | error | #import 导入的文件里出现非声明式语句（指令、数据、标签、节切换等） |
| `EX062` | error | #import 别名与当前作用域已有的别名、#const、#var、#expr 或 #macro 冲突 |
| `EX063` | error | 未知命名空间别名、未导出的成员或跨命名空间的传递访问（a::b::X） |
| `EX064` | error | reg 参数实参或默认值不是寄存器 |
| `EX065` | error | mem 参数实参或默认值不是内存操作数 |
| `EX066` | error | imm 参数实参或默认值不是立即数操作数 |
| `EX067` | error | 操作数谓词或自省内建函数的实参为空或含顶层逗号（如 is_reg()、op_size()） |
| `EX068` | error | IR 语句总数超过硬上限（#repeat 与宏展开失控） |
| `EX069` | error | 汇编期自省内建函数用在汇编上下文之外（如 #if __BITS__ == 64） |
| `EX070` | error | 自省内建函数用在当前汇编上下文不可用的位置（布局后内建只允许在 #assert，字符串值只允许在 #assert 的 == / != 里比较） |
| `EX071` | error | #assert 断言失败（条件为假） |
| `EX072` | error | #ident 用在 #macro 体之外（#ident 仅允许出现在宏体内部，#sym 可出现在顶层 #for 等位置） |
| `EX073` | error | #ident 或 #sym 的实参非法（空实参、首部件不是标识符、或部件既不是标识符也不是非负整数） |
| `EX074` | error | 编译期类型不匹配（字符串用在数值运算符/上下文、int 与 str 混用、内建函数实参类型错误） |
| `EX075` | error | substr(s, start, len) 的 start 或 len 越界 |
| `EX076` | error | 合成的标识符超过 255 字节、或编译期字符串超过 65536 字节 |
| `EX077` | error | 结构体字段的类型既不是内置宽度（byte、word、dword、qword、tword、oword）也不是已定义的结构体 |
| `EX078` | error | 同一个结构体里出现了重复的字段名 |
| `EX079` | error | 结构体包含自身（直接或间接的环） |
| `EX080` | error | align 的对齐值不是正的 2 的幂 |
| `EX081` | error | 宏层浮点常量表达式除以零或结果不是有限值（ADR-0278 D1） |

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
| `PP059` | error | %substr 缺少字符串或起始下标实参 |
| `PP060` | error | %substr 的首个实参不是字符串常量 |
| `PP061` | error | %substr 缺少起始下标表达式 |
| `PP062` | error | %substr 缺少长度表达式 |
| `PP063` | warning | %substr 的起始下标为 0，按 1 处理（NASM 静默同义） |
| `PP064` | warning | %substr 的起始下标越过串尾，结果为空串 |
| `PP065` | warning | %substr 的负长度使结果为空串 |
| `PP066` | error | %rep 缺少迭代次数表达式 |
| `PP067` | error | %rep 的迭代次数为负 |
| `PP068` | error | %rep 的迭代次数超过上限 |
| `PP069` | error | %endrep 找不到匹配的 %rep |
| `PP070` | error | 未知的预处理器指令 |
| `PP071` | error | 脚本用 %error 或 %fatal 主动报错（消息由脚本提供） |
| `PP072` | warning | 脚本用 %warning 主动告警（消息由脚本提供） |
| `PP073` | note | 宏展开的回溯附注（调用点或上一层展开位置） |
| `PP074` | note | %rep 迭代的回溯附注（本行来自哪一次迭代） |
| `PP075` | error | 字符串实参里的转义序列非法（%strlen/%substr/%str/%deftok 等共用；ADR-0069） |
| `PP076` | error | %[...] 宏间接引用缺少配对的 ] |
| `PP077` | error | %{A:B} 参数范围的端点越过当前实参个数（1..%0 或负索引） |
| `PP078` | error | %+N/%-N 的实参不是条件码 |
| `PP079` | error | 预处理器函数的实参个数不对 |
| `PP080` | error | 预处理器函数要求带引号的字符串实参 |
| `PP081` | error | %num() 的位数（0-255）或进制（2-64 或 -2/-8/-10/-16）越界 |
| `PP082` | error | %map() 的规格非法（宏名缺失或不存在 / 分组大小不是正整数 / 实参数与形参不符） |
| `PP083` | error | %limit() 的第二个实参必须是 current/reset/default/maximum |
| `PP084` | warning | %sel()/%cond()/%selbits() 的选择值越界，展开为空 |
| `PP085` | warning | %!NAME 引用的环境变量不存在，展开为空 |
| `PP086` | error | %line 的行号不是十进制整数 |
| `PP087` | error | %iffile/%isfile 的实参不是引号字符串 |
| `PP088` | error | %pragma limit 的值不是十进制整数 |
| `PP089` | warning | %iffile/%isfile 的多余实参被忽略 |
| `PP090` | error | %$name 引用的上下文栈为空（没有 %push） |
| `PP091` | error | %$name 的美元符号个数超过上下文栈深度 |
| `PP092` | error | %pop 的上下文名与栈顶不匹配（栈不变） |
| `PP093` | warning | 上下文名之后的多余记号被忽略 |
| `PP094` | error | %stacksize 缺少或非法的栈模型 |
| `PP095` | error | %arg/%local 的变量声明缺名字、缺冒号或缺类型 |
| `PP096` | error | %arg/%local 的类型不是尺寸名 |
| `PP097` | error | %local 需要当前上下文已用 %assign 定义 %$localsize |
| `PP098` | error | %use 或宏包能力谓词缺少包名 |
| `PP099` | error | 未知的标准宏包名 |
| `PP104` | error | %pragma 的格式设施不接受实参（如 %pragma macho subsections_via_symbols） |
| `PP100` | warning | %use 或宏包能力谓词的行尾多余记号被忽略 |
| `PP101` | error | 浮点转换函数的实参不是浮点常量或特殊记号 |
| `PP102` | error | ilog2e 的实参不是 2 的幂 |
| `PP103` | warning | ilog2w 或 ilog2cw 的实参不是 2 的幂 |
| `PP105` | note | 宏体诊断的定义处附注（指向产生或转交诊断的宏体行） |

### AS — 汇编与编码

| 码 | 级别 | 含义 |
| --- | --- | --- |
| `AS001` | error | 标签名与寄存器同名（该标签定义后永远引用不到） |
| `AS002` | error | 标签名与尺寸前缀同名（该标签定义后永远引用不到） |
| `AS003` | error | 局部标签前面没有非局部标签 |
| `AS004` | error | 字符串字面量里的转义序列未终止 |
| `AS005` | error | 字符串字面量里的 \x 转义没有十六进制数字 |
| `AS006` | error | 字符串字面量里的转义序列不认识 |
| `AS007` | error | 字符串字面量只能用于 db |
| `AS008` | error | 空字符常量 |
| `AS009` | error | 字符常量超过 8 字节 |
| `AS010` | error | 整数字面量非法 |
| `AS011` | error | 浮点字面量只能用于 float/double 初值 |
| `AS012` | error | 未定义符号 |
| `AS013` | error | 汇编操作数里不支持函数调用 |
| `AS014` | error | 不支持该表达式（内部构造未实现） |
| `AS015` | error | 符号引用不能与该运算符一起使用 |
| `AS016` | error | 表达式里的符号引用过多 |
| `AS017` | error | 两个符号相减要求二者定义在同一节 |
| `AS018` | error | 不支持符号引用的求和 |
| `AS019` | error | 不支持的符号引用组合 |
| `AS020` | error | 当前目标格式没有 8/16 位重定位（COFF 与 Mach-O 只支持 32/64 位） |
| `AS021` | error | Mach-O（macho64）不接受 32 位绝对重定位 |
| `AS022` | error | 32 位目标格式没有 64 位重定位（dq sym 无法表达） |
| `AS023` | error | 初值超出字段位宽 |
| `AS024` | error | 操作数列表里有空操作数（多余逗号） |
| `AS025` | error | 局部标签引用前面没有非局部标签 |
| `AS026` | error | 地址比例因子必须是常量 |
| `AS027` | error | 地址比例因子只能是 1、2、3、4、5、8 或 9 |
| `AS028` | error | 空的内存操作数 |
| `AS029` | error | 段超越必须写在方括号外（es:[...]） |
| `AS030` | error | rel 只在 64 位模式下可用 |
| `AS031` | error | rel 后面缺地址表达式 |
| `AS032` | error | rel 不能与寄存器一起用 |
| `AS033` | error | abs 后面缺地址表达式 |
| `AS034` | error | abs 不能与寄存器一起用 |
| `AS035` | error | 内存操作数不完整 |
| `AS036` | error | 内存操作数里不支持的寄存器表达式 |
| `AS037` | error | 地址寄存器不能取负 |
| `AS038` | error | 内存操作数里的寄存器过多 |
| `AS039` | error | 段寄存器不能作地址寄存器 |
| `AS040` | error | 64 位模式不支持 16 位寻址 |
| `AS041` | error | 地址寄存器必须是 32 或 64 位通用寄存器 |
| `AS042` | error | 该模式下不能用 64 位地址寄存器 |
| `AS043` | error | 16 位模式的地址寄存器只能是 bx、bp、si 或 di |
| `AS044` | error | 16 位寻址不支持比例变址 |
| `AS045` | error | 该寄存器在 16 位模式下不可用 |
| `AS046` | error | 该模式的地址寄存器必须是 16 或 32 位通用寄存器 |
| `AS047` | error | rsp/r12 不能作变址寄存器 |
| `AS048` | error | 带基址时地址比例因子只能是 1、2、4、8 |
| `AS049` | error | 同一内存操作数里的地址寄存器必须同宽 |
| `AS050` | error | esp/rsp 不能在内存操作数里出现两次 |
| `AS051` | error | 16 位地址组合非法（只允许 bx、bp、si、di 及其两两组合） |
| `AS052` | error | 带基址或变址时不能用符号位移 |
| `AS053` | error | 缺操作数 |
| `AS054` | error | strict 后面必须跟 byte/word/dword/qword |
| `AS055` | error | 尺寸前缀需要内存操作数 |
| `AS056` | error | 该段超越在 64 位模式下无效（只识别 fs: 与 gs:） |
| `AS057` | error | 段超越需要内存操作数 |
| `AS058` | error | far 需要内存操作数或 <segment>:<offset> |
| `AS059` | error | strict 需要立即数操作数 |
| `AS060` | error | 内存操作数未终止（缺右方括号） |
| `AS061` | error | 内存操作数后面还有多余记号 |
| `AS062` | error | x87 寄存器写法非法 |
| `AS063` | error | x87 栈寄存器序号必须是 0..7 |
| `AS064` | error | 寄存器操作数后面还有多余记号 |
| `AS065` | error | 64 位模式不支持远指针 |
| `AS066` | error | 远指针要写成 <segment>:<offset> |
| `AS067` | error | 远指针的段必须是常量（标签的值是地址而非段选择子） |
| `AS068` | error | 装饰器未终止（缺右花括号） |
| `AS069` | error | 重复的 {z} 装饰器 |
| `AS070` | error | 广播装饰器非法或重复 |
| `AS071` | error | 重复的掩码装饰器 |
| `AS072` | error | {k0} 不能作掩码 |
| `AS073` | error | 重复的舍入装饰器 |
| `AS074` | error | 不认识的装饰器 |
| `AS075` | error | {z} 必须与 {k1}..{k7} 一起用 |
| `AS076` | error | 16 位地址值超出 16 位 |
| `AS077` | error | disp16 位移越界 |
| `AS078` | error | 32 位地址值超出 32 位 |
| `AS079` | error | disp8 位移越界 |
| `AS080` | error | disp32 位移越界 |
| `AS081` | error | 指令的操作数个数不符 |
| `AS082` | error | 该指令需要 80286 及以上（8086 上没有 0F 前缀指令） |
| `AS083` | error | 该指令需要的特性未由当前 cpu 启用 |
| `AS084` | error | 该寄存器需要 80386 及以上 |
| `AS085` | error | 该寄存器需要的特性未由当前 cpu 启用 |
| `AS086` | error | bits 缺少值 |
| `AS087` | error | bits 只接受一个值 |
| `AS088` | error | bits 需要数值（16、32 或 64） |
| `AS089` | error | 不支持的位宽（只支持 16、32、64） |
| `AS090` | error | 该位宽需要纯二进制输出 |
| `AS091` | error | 该输出格式要求 bits 64 |
| `AS092` | error | 该输出格式要求 bits 32 |
| `AS093` | error | cpu 缺少名字 |
| `AS094` | error | 不认识的 cpu 名 |
| `AS095` | error | 该 cpu 不能执行该位宽的代码 |
| `AS096` | error | 该指令需要 8 位立即数操作数 |
| `AS097` | error | 操作数必须是 x87 栈寄存器 |
| `AS098` | error | 操作数必须是 st(0) |
| `AS099` | error | 操作数必须是 ax |
| `AS100` | error | 操作数必须是 cl |
| `AS101` | error | 操作数必须是 al |
| `AS102` | error | 操作数必须是立即数 |
| `AS103` | error | 操作数必须是内存操作数 |
| `AS104` | error | 操作数必须是 xmm 或 ymm 寄存器或内存操作数 |
| `AS105` | error | 操作数必须是指定位宽的通用寄存器 |
| `AS106` | error | 操作数必须是 16/32/64 位通用寄存器 |
| `AS107` | error | 操作数必须是 xmm 寄存器或内存操作数 |
| `AS108` | error | 操作数必须是指定向量宽度的寄存器（xmm/ymm/zmm） |
| `AS109` | error | 操作数必须是 xmm、ymm 或 zmm 寄存器 |
| `AS110` | error | 操作数必须是掩码寄存器 |
| `AS111` | error | 操作数必须是段寄存器（es、cs、ss 或 ds） |
| `AS112` | error | 操作数必须是控制寄存器（cr0、cr2-cr4 或 cr8） |
| `AS113` | error | 操作数必须是调试寄存器（dr0-dr7） |
| `AS114` | error | 操作数必须是测试寄存器（tr3-tr7） |
| `AS115` | error | 操作数必须是 mm 寄存器或指定位宽的内存操作数 |
| `AS116` | error | 操作数必须是带向量变址的内存操作数（VSIB） |
| `AS117` | error | 操作数必须是 <segment>:<offset> 远指针 |
| `AS118` | error | 操作数必须是 xmm 或 ymm 寄存器 |
| `AS119` | error | 该指令需要操作数尺寸（补 byte/word/dword/qword） |
| `AS120` | error | 操作数尺寸不匹配 |
| `AS121` | error | 不支持的指令 |
| `AS122` | error | 装饰器必须跟在操作数后 |
| `AS123` | error | 装饰器里有意外记号 |
| `AS124` | error | 只有舍入或 SAE 装饰器可以单独出现 |
| `AS125` | error | 操作数过多 |
| `AS126` | error | 不能在 nobits 节里生成数据 |
| `AS127` | error | 该指示字至少需要一个操作数 |
| `AS128` | error | 该指示字需要计数 |
| `AS129` | error | 计数必须是常量表达式 |
| `AS130` | error | 计数为负 |
| `AS131` | error | 计数过大 |
| `AS132` | error | align 缺少对齐值 |
| `AS133` | error | align 最多两个操作数 |
| `AS134` | error | 对齐值必须是常量的 2 的幂 |
| `AS135` | error | 对齐值必须是正的 2 的幂 |
| `AS136` | error | align 的填充值超出字节范围 |
| `AS137` | error | float/double 初值里不能用符号引用 |
| `AS138` | error | 浮点常量超出 float 范围 |
| `AS139` | error | 浮点常量超出 double 范围 |
| `AS140` | error | org 需要纯二进制输出 |
| `AS141` | error | org 重复 |
| `AS142` | error | org 必须是第一条汇编语句 |
| `AS143` | error | org 缺少表达式 |
| `AS144` | error | org 需要常量表达式 |
| `AS145` | error | section 的 progbits 与 nobits 互斥 |
| `AS146` | error | 不认识的节属性 |
| `AS147` | error | 节对齐必须是正的 2 的幂 |
| `AS148` | error | 重复的节属性 |
| `AS149` | error | section 缺少名字 |
| `AS150` | error | 节属性需要对象格式 |
| `AS151` | error | 节属性列表未终止 |
| `AS152` | error | 节属性后面还有多余记号 |
| `AS153` | error | 节名后面还有多余记号 |
| `AS154` | error | 该节的属性已经声明过 |
| `AS155` | error | 该指示字需要对象格式 |
| `AS156` | error | 该指示字需要符号名列表 |
| `AS157` | error | type 需要对象格式 |
| `AS158` | error | type 需要符号名与类型 |
| `AS159` | error | 不认识的符号类型（只支持 function 与 object） |
| `AS160` | error | 符号已经有类型 |
| `AS161` | error | 符号同时声明为 global 与 extern |
| `AS162` | error | global 符号没有定义 |
| `AS163` | error | extern 符号在本文件里也有定义 |
| `AS164` | error | type 标记的符号没有定义 |
| `AS165` | error | 这里的语句既不是标签、指示字，也不是指令（tatum 方言下的 '%' 指令请改用 '#' 元指令或 --syntax=nasm） |
| `AS166` | error | 高字节寄存器不能与 REX 前缀共存（该形式需要 REX） |
| `AS167` | error | RIP 相对位移越界 |
| `AS168` | error | 64 位字符串指令在该位宽下不可用 |
| `AS169` | error | 该指令不能加 lock |
| `AS170` | error | lock 需要内存目的操作数 |
| `AS171` | error | 该段前缀只在 16 与 32 位模式下可用 |
| `AS172` | error | 该指令的 ES 段不能超越（唯一的内存访问是 ES:[DI]） |
| `AS173` | error | 指令已有显式操作数，段超越要写在操作数上（%s:[...]） |
| `AS174` | error | 该指令没有隐式内存访问，不能加段前缀 |
| `AS175` | error | 该前缀只用于不带操作数的字符串指令 |
| `AS176` | error | 该前缀不能与该指令一起用 |
| `AS177` | error | 8 位立即数里不能用符号引用 |
| `AS178` | error | 累加器必须是 al、ax 或 eax |
| `AS179` | error | 该指令的 32 位操作数需要 80386 及以上 |
| `AS180` | error | 端口寄存器必须是 dx |
| `AS181` | error | 端口操作数必须是 dx 或 8 位立即数 |
| `AS182` | error | 该指令需要内存操作数 |
| `AS183` | error | 该形式要求 16 位寄存器或内存操作数 |
| `AS184` | error | 该形式的寄存器位宽不符（16 位，或 allow_wide 时 16/32/64 位） |
| `AS185` | error | 该模式下不能用 64 位操作数 |
| `AS186` | error | xmm/ymm 16–31 只能用 EVEX 形式编码 |
| `AS187` | error | VEX 寄存器编码非法 |
| `AS188` | error | 该指令需要掩码寄存器 |
| `AS189` | error | 该指令要求 xmm 或 ymm 寄存器或内存操作数 |
| `AS190` | error | 该指令要求通用寄存器或内存操作数 |
| `AS191` | error | 该指令要求寄存器或内存操作数 |
| `AS192` | error | EVEX 寄存器编码非法 |
| `AS193` | error | 该指令要求 xmm、ymm 或 zmm 寄存器或内存操作数 |
| `AS194` | error | ModRM 寄存器编码非法 |
| `AS195` | error | 该指令要求 mm 寄存器 |
| `AS196` | error | 64 位模式下的远指针不能用 word 偏移 |
| `AS197` | error | 远指针的 qword 形式需要 64 位模式 |
| `AS198` | error | 该指令需要操作数尺寸（补 byte/word/dword/qword） |
| `AS199` | error | 该指令的立即数不能用符号引用 |
| `AS200` | error | 64 位操作数的立即数只能符号扩展到 32 位 |
| `AS201` | error | 移位次数越界 |
| `AS202` | error | 该指令在 64 位模式下不可用 |
| `AS203` | error | 该指令只在 64 位模式下可用 |
| `AS204` | error | 该 cpu 上条件分支要用 rel16 需要 386 及以上 |
| `AS205` | error | 分支目标越界 |
| `AS206` | error | 远指针的段或偏移超出 16 位 |
| `AS207` | error | 远指针的偏移超出 32 位 |
| `AS208` | error | 绝对地址（moffs）形式需要常量偏移 |
| `AS209` | error | 偏移超出该位宽的绝对地址形式 |
| `AS210` | error | 栈帧大小超出 16 位立即数 |
| `AS211` | error | far 只对远指针操作数有效，该操作数没有 far 形式 |
| `AS212` | error | 该寄存器在该位宽下不可用 |
| `AS213` | error | 该指令不接受掩码或广播装饰器 |
| `AS214` | error | VVVV 源必须是 xmm、ymm 或 zmm 寄存器 |
| `AS215` | error | 掩码目的操作数不能再加 {z} |
| `AS216` | error | 掩码装饰器只能用于目的操作数 |
| `AS217` | error | 内存目的操作数不能加 {z} |
| `AS218` | error | 舍入装饰器只能用于目的操作数 |
| `AS219` | error | 广播装饰器只能用于源操作数 |
| `AS220` | error | VSIB 指令没有 vvvv 源 |
| `AS221` | error | 该指令不能加 {z} |
| `AS222` | error | 该指令不接受内嵌舍入 |
| `AS223` | error | 该指令不接受单独的 {sae} |
| `AS224` | error | 内嵌舍入只支持 512 位或标量形式 |
| `AS225` | error | 内嵌舍入要求源是寄存器 |
| `AS226` | error | 内嵌舍入不能配内存目的操作数 |
| `AS227` | error | 广播比例与该向量宽度、元素大小不匹配 |
| `AS228` | error | 每条指令最多一个段超越 |
| `AS229` | error | 该段寄存器没有对应的前缀 |
| `AS230` | error | 32 位寻址需要 80386 及以上 |
| `AS231` | error | 广播比例非法（EVEX） |
| `AS232` | error | 没有与该 strict 位宽匹配的立即数形式 |
| `AS233` | error | 装饰器只对 EVEX 形式有效，该指令没有 EVEX 形式 |
| `AS234` | error | 该指令在该位宽下不可用 |
| `AS235` | error | 该操作数必须是指定位宽的内存操作数（显式尺寸不符） |
| `AS236` | error | 该前缀后面必须跟一条指令 |
| `AS237` | error | 该前缀不能跟在另一个指令前缀之后 |
| `AS238` | error | 分支松弛不收敛（内部错误） |
| `AS239` | error | 数据伪指令的 trunc(…) 构造用法不对（必须占满整个操作数、恰好一个数值参数） |
| `AS240` | error | 源位置标记 %line 用法不对（形如 %line <行> "<文件>" ["<宏名>"]） |
| `AS241` | warning | 数值超出字段位宽并按截断写出（仅 --number-overflow warn） |
| `AS242` | error | times 的计数或 body 不可用（布局期不可求值、body 带标签或属于位置类伪指令、嵌套 times） |
| `AS243` | error | times 的重复次数为负或超过 --max-rep 上限 |
| `AS244` | error | struc 与 istruc 需要结构名（endstruc 与 iend 需要配对的 struc 与 istruc） |
| `AS245` | error | at 或 iend 不在 istruc 之内、成员名不在当前结构里、或补零数为负 |
| `AS246` | error | struc 不允许嵌套（NASM 的 endstruc 恢复外层具名节，嵌套语义不可用） |
| `AS247` | error | struc 定义里出现会产出字节的语句（绝对偏移上下文只允许标签、equ 与 res 系列） |
| `AS248` | error | sectalign 的对齐值缺失、非常量或不是 2 的正幂 |
| `AS249` | error | NASM default 伪指令缺少参数或含不支持参数（只接受 rel/abs） |
| `AS250` | error | NASM incbin 需要字符串文件名、1 至 3 个参数，skip/count 必须是数值表达式 |
| `AS251` | error | NASM incbin 的 skip/count 必须是布局期可求值的非负整数 |
| `AS252` | error | NASM incbin 打不开或读不出指定文件 |
| `AS253` | error | binary output format does not support special symbol types or common variables |
| `AS254` | error | db/dw 浮点字面量无法解析（仅 NASM 方言的 8/16 位浮点） |
| `AS255` | error | unsupported special symbol type in NASM global/extern declaration |
| `AS256` | error | NASM wrt 修饰不可用：特殊符号不支持、输出格式非 ELF，或字段宽度不是 32 位 |
| `AS257` | error | 同一符号声明了两个不同的特殊属性（bind/visibility/private_extern 与类型词不可混用） |
| `AS258` | error | 目的寄存器选择的地址尺寸与内存操作数的地址寄存器不一致 |
| `AS259` | error | NASM {vex} 前缀不能用于该指令或位置 |
| `AS260` | error | ASM86 子集不支持的语句/修饰词 |
| `AS261` | error | ASM86 SEGMENT 必须是 `SEGMENT AT <常量段落>` |
| `AS262` | error | ASM86 绝对段的初始化区间重叠或超出 ROM 窗口 |
| `AS263` | error | ASM86 ROM 参数非法（尺寸非 2 的幂、DUP 计数为负等） |
| `AS264` | error | APX 扩展通用寄存器不能用作内存基址或变址 |
| `AS265` | error | `{nf}` 要求该指令形式能抑制标志写入 |
| `AS266` | error | `{evex}` 要求该助记符存在 EVEX 编码形式 |
| `AS267` | error | `{rex2}` 要求该助记符在同样操作数个数下存在 REX2 编码形式 |
| `AS268` | error | `{rex2}` 不能与 `{vex}`、`{evex}` 或 `{nf}` 同时使用 |
| `AS269` | error | 扩展通用寄存器（r16–r31）要求该指令存在 APX REX2 形式 |
| `AS270` | error | `{rex2}` 只能在 64 位模式下使用 |
| `AS271` | error | `{dfv=...}` 里的标志名非法（只允许 cf/zf/sf/of） |
| `AS272` | error | `{dfv=...}` 只能作为 ccmp/ctest 的第一个操作数 |
| `AS273` | error | ccmp/ctest 缺少默认标志值（`{dfv=...}` 或 0..15 常量） |
| `AS274` | error | ccmp/ctest 的默认标志值超出 0..15 |
| `AS275` | error | dt/do/dy/dz 不接受整数初值（NASM 要求浮点或字符串） |
| `AS276` | error | dy/dz 没有 256/512 位浮点格式（NASM 同样拒绝浮点初值） |
| `AS277` | error | 方括号伪指令非法（']' 后有残留、空括号或未识别） |
| `AS278` | error | absolute 空间声明非法（缺少或非常量基址、嵌套在 struc 内） |
| `AS279` | error | absolute 空间内不能发射数据或指令 |
| `AS280` | error | [list] 参数非法（须以 '+' 或 '-' 开头） |
| `AS281` | error | 64 位模式下不支持 32 位操作数尺寸（栈操作数只能 16/64） |
| `AS282` | error | MASM 子集不支持的语句或修饰词（ADR-0217 首批白名单之外） |
| `AS283` | error | `-f omf` 只接受 bits 16 或 bits 32 |
| `AS284` | error | `group` 声明无效（非 nasm+omf、成员未知/重复、组重名） |
| `AS285` | error | `common` 声明无效（非 nasm+omf、size/align 越界、与 global/extern 冲突） |
| `AS286` | error | MASM 的 `.ERR` 族伪指令按条件触发（消息由源提供，ADR-0231 D3） |
| `AS287` | error | MASM 预处理构造非法（`MACRO`/`ENDM`/`REPT`/`IF` 的配对、签名与位置，ADR-0231 D3） |
| `AS288` | error | MASM 条件表达式不是常量或无法求值（ADR-0231 D3） |
| `AS289` | error | `reflect` 需要两个标签操作数（个数不对或不是标签名，ADR-0251） |
| `AS290` | error | `reflect` 的标签未在本目标中定义（未定义或不是标签） |
| `AS291` | error | `reflect` 的操作数声明为 extern，未在本目标中定义 |
| `AS292` | error | `reflect` 的起始与结束标签不在同一节 |
| `AS293` | error | `reflect` 的结束标签位于起始标签之前 |
| `AS294` | error | `reflect` 的输出格式不支持（仅 -f bin / elf64 / win64） |
| `AS295` | error | section 名称非法（语法 ^\.?[A-Za-z_][A-Za-z0-9_]*(\.[A-Za-z0-9_]+)*$） |
| `AS296` | error | 浮点常量表达式除以零（ADR-0278 D1） |
| `AS297` | error | 浮点常量表达式使用了不支持的运算符或非数值操作数（ADR-0278 D1） |
| `AS298` | error | 浮点常量表达式的结果不是有限值或目标宽度装不下（ADR-0278 D1） |
| `AS299` | error | COMDAT 节属性需要 --syntax=tatum 与 win32/win64 对象格式（ADR-0278 D2） |
| `AS300` | error | COMDAT 节声明无效（未知选择值、leader 或 assoc 不满足规则，ADR-0278 D2） |
| `AS301` | error | 调用帧信息指令无效（.cfi_* 只在 NASM 方言的 ELF 对象输出下可用，且必须在 .cfi_startproc 与 .cfi_endproc 之间成对出现，ADR-0282 D2） |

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
| `OB004` | error | OMF 目标文件构造失败（段长或符号偏移超过 16 位或名字超过 255 字节） |

### DS — 反汇编

| 码 | 级别 | 含义 |
| --- | --- | --- |
| `DS001` | warning | 反汇编时没有任何指令形式匹配这段字节（这段可能根本不是代码） |
| `DS002` | warning | 反汇编时剩余字节不足以构成一条完整指令（输入被截断或起点不对） |
| `DS003` | warning | 反汇编时只有前缀字节而没有操作码 |
| `DS004` | warning | 反汇编解码成功但 Tatum 汇编不回相同字节（二进制来自别的汇编器） |
| `DS005` | warning | 反汇编结束时的汇总：多少字节留作数据、各类各多少条 |

### DB — 交互式前端 tatum-dbg

| 码 | 级别 | 含义 |
| --- | --- | --- |
| `DB001` | error | 会话输入行超过长度上限，整行被丢弃 |
| `DB002` | error | 会话源码缓冲已达上限，该语句未被采纳 |
| `DB003` | error | 交互会话里输入了不允许的指令或伪指令（bits/org 一类要改用命令） |
| `DB004` | error | 交互命令的参数取值非法（地址、条数、起点、位宽） |
| `DB005` | error | 地址超出当前镜像范围 |
| `DB006` | error | W 命令写文件失败（打不开、写失败或关闭失败） |
| `DB007` | error | tatum-dbg 启动选项非法 |
| `DB008` | error | 未知的交互命令 |
| `DB009` | error | tatum-dbg 主题文件打不开或内容非法（含行号） |
| `DB010` | warning | tatum-dbg 请求彩色输出但终端不支持 ANSI，已退回单色 |
| `DB011` | warning | 粘贴内容超过会话待提交队列上限，超出的行已整行丢弃 |
| `DB012` | error | 机器码执行被拒绝（白名单外操作码、指令截断、非 16 位模式或 CPU 已停机） |
| `DB013` | error | G 连续执行超过步数上限，已停下以免交互会话挂死 |

### LK — 链接器 tatum-link

| 码 | 级别 | 含义 |
| --- | --- | --- |
| `LK001` | error | 链接器没有输入目标文件 |
| `LK002` | error | 目标文件无法读取或不是合法 COFF |
| `LK003` | error | 目标文件机器类型既不是 AMD64 也不是 I386 |
| `LK004` | error | 符号重复定义 |
| `LK005` | error | 未定义符号（对象、导入 DLL 或静态库均未提供） |
| `LK006` | error | 导入 DLL 打不开或不是 PE |
| `LK007` | error | DLL 导出表损坏或转发目标无法解析 |
| `LK008` | error | 不支持的重定位/节特性或地址越界 |
| `LK009` | error | tatum-link 命令行选项非法 |
| `LK010` | error | 入口符号未找到或未定义 |
| `LK011` | error | 输出文件打不开或写入失败 |
| `LK012` | error | 目标文件不是合法的 ELF64/ELF32 x86 ET_REL（节表、符号表或重定位表损坏也计入） |
| `LK013` | error | 输入的 COFF 与 ELF 目标文件混用 |
| `LK014` | error | ELF 的 -l 库找不到（动态库与静态归档均无）或不是合法的 ELF 动态库 |
| `LK015` | error | 已加载的 ELF 动态库里找不到所需的导出符号 |
| `LK016` | error | 不支持的 ELF 重定位类型（GOT 系列等） |
| `LK017` | error | 不支持的导入符号（数据导入仅限 ELF64 GOTPCREL/PE __imp_/Mach-O data；TLS 不可导入） |
| `LK018` | error | 目标文件不是合法的 Mach-O 64/32 x86 MH_OBJECT（头、加载命令、节表或符号表损坏也计入） |
| `LK019` | error | Mach-O 动态库打不开或不是合法的 Mach-O 64 x86-64 动态库 |
| `LK020` | error | 已加载的 Mach-O 动态库里找不到所需的导出符号 |
| `LK021` | error | 不支持的 Mach-O 重定位类型或重定位字段非法 |
| `LK022` | error | Mach-O 可执行布局、dyld 绑定信息或 ad-hoc 代码签名构造失败 |
| `LK023` | error | 同一次链接混用了 16/32 位或 32/64 位目标文件 |
| `LK024` | error | OMF 记录损坏（长度、校验和或索引越界） |
| `LK025` | error | 不支持的 OMF 记录或属性（4 GByte 段、far COMDEF、THREAD、32 位模块中的 16 位节或未登记的 LOC 等） |
| `LK026` | error | 不支持的 FIXUPP 形态（外部/绝对 frame、thread、组目标配非段基址、32 位基址带目标位移）或跨段近引用 |
| `LK027` | error | MZ/COM/OMF 布局失败（段、入口、栈越界或组结构无效） |
| `LK028` | error | `.COM` 约束不满足（多段或入口超过 64 KiB） |
| `LK029` | error | 静态库打不开或不是合法归档（归档头、成员头、索引或长名表损坏） |
| `LK030` | error | 静态库成员不是与目标格式匹配的目标文件 |
| `LK031` | error | 链接脚本打不开或存在语法错误（报告脚本路径与行号） |
| `LK032` | error | 链接脚本语义错误（ENTRY/SECTIONS 重复或缺失、输出节重复、表达式未定义符号或除零、ALIGN 非法、输入节未被脚本规则覆盖、PROGBITS 与 NOBITS 混用、--keep-section 名称未放入同名输出节或边界符号词干冲突） |
| `LK033` | error | 链接脚本布局冲突（显式 VMA 未对齐、VMA 或 LMA 区间重叠、节内 `. =` 回退） |
| `LK034` | error | 导出定义无效（.def 语法错误、导出名或序号非法或重复、转发导出、--export/--def 目标冲突或 --soname 非法） |
| `LK035` | error | -shared/-pie 输出中不支持的重定位类型（无法表达为动态重定位，含 -shared 中的本地执行 TLS 重定位） |

### AR — 归档工具 tatum-ar

| 码 | 级别 | 含义 |
| --- | --- | --- |
| `AR001` | error | tatum-ar 命令行选项或子命令非法 |
| `AR002` | error | 输入目标文件打不开或不是合法 OMF/COFF/ELF64/Mach-O 目标文件 |
| `AR003` | error | 归档文件打不开或写入失败 |
| `AR004` | error | 归档文件打不开或不是合法归档（全局头、成员头或长名表损坏） |
| `AR005` | error | 同一归档内出现重复的成员名 |
| `AR006` | error | 同一归档内出现跨成员的重复公共符号 |
| `AR007` | error | 成员名不是安全的文件名或提取文件写入失败 |
| `AR008` | error | 归档中找不到指定的成员，或同一归档混放了不同格式（OMF/COFF/ELF64/Mach-O）的成员 |

### DC — 文档注释

| 码 | 级别 | 含义 |
| --- | --- | --- |
| `DC001` | warning | lang 文档注释没有绑定到一个可文档化声明 |
| `DC002` | warning | lang 文档注释的 @param 名字未声明或类别与声明不一致 |
| `DC003` | warning | lang 文档注释的 @return 用在了没有返回值的声明上（如 #macro） |

### NM — 符号检查工具 tatum-nm

| 码 | 级别 | 含义 |
| --- | --- | --- |
| `NM001` | error | tatum-nm 命令行选项非法 |
| `NM002` | error | 输入文件打不开或读取失败 |
| `NM003` | error | Invalid x86 ELF, COFF, Mach-O or OMF relocatable object |
| `NM004` | error | 不支持的架构或文件类型（非 x86 或非重定位目标，含 Mach-O） |

### OD — 目标文件转储工具 tatum-objdump

| 码 | 级别 | 含义 |
| --- | --- | --- |
| `OD001` | error | tatum-objdump 命令行选项非法（未知选项、缺参数、--bits/--base/--color 取值非法） |
| `OD002` | error | 没有给出任何输入文件 |
| `OD003` | error | 选项组合互斥（--disassemble-section 与 --disassemble-all 同时出现） |
| `OD004` | error | 输入文件打不开 |
| `OD005` | note | 未识别容器格式时按平坦二进制读取并继续 |
| `OD006` | error | 输入文件为空或读取失败 |
| `OD007` | error | 不是可识别的目标文件或容器格式（内部兜底分支，命令行上通常由 OD005 的平坦二进制回退覆盖） |
| `OD008` | error | 头部、节表或加载命令被截断或指向文件之外 |
| `OD009` | error | 节数、符号数或表偏移超出支持上限，或表位于文件之外 |
| `OD010` | error | OMF 记录结构非法（截断、索引越界、LIDATA 嵌套过深或越界、FIXUPP 目标非法） |
| `OD011` | error | 归档文件结构损坏（全局头、成员头或成员长度非法） |
| `OD012` | error | 遇到不支持的特性（fat Mach-O、OMF 线程与绝对 fixup、未知记录类型） |

### OC — Object rewriting tool tatum-objcopy

| 码 | 级别 | 含义 |
| --- | --- | --- |
| `OC001` | error | invalid tatum-objcopy command-line option or argument value |
| `OC002` | error | missing input file argument |
| `OC003` | error | conflicting or invalid option combination |
| `OC004` | error | cannot open input or auxiliary file |
| `OC005` | error | cannot open or write output file |
| `OC006` | error | input file is empty or cannot be read |
| `OC007` | error | unrecognized or invalid object format |
| `OC008` | error | malformed or truncated object header or section table |
| `OC009` | error | section not found or section operation failed |
| `OC010` | error | unsupported target format or cross-format conversion |
| `OC011` | error | malformed archive or unsupported container feature |
| `OC012` | error | symbol or relocation table consistency error during rewrite |
