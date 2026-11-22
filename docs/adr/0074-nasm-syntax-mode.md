---
title: 引入 --syntax=nasm：在预处理器之上提供 NASM 兼容语法
adr_id: ADR-0074
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-23
source_of_truth: true
---

# ADR-0074 引入 `--syntax=nasm`：在预处理器之上提供 NASM 兼容语法

- **状态**：Accepted（funnyddq 2026-11-23T01:26+08:00 选定「逐字节相同」+
  「`--syntax=nasm`」+「词法 + 基础伪指令先行」。新增语言方言，按
  `process/change-control.md` §5 属 L2；默认方言不变，既有 280 条用例零迁移）
- **日期**：2026-11-23
- **影响范围**：`include/tatum/tatum.h`（`syntax` 字段）、`src/cli.c`（`--syntax`）、
  `src/lang_lexer.c`（NASM 词法）、`src/lang_asm.c`（`equ`、`section` 属性、
  裸内存默认宽度、`align` 填充）、`src/lang_run.c`（选项透传）、`tests/`
- **相关**：ADR-0070/0072（前端与流水线）、ADR-0069（引号与转义）、
  ADR-0068（收窄点与 critical）、ADR-0073（`times`/`$$`，NASM 写法的基础）

## 1. 背景

### 1.1 预处理器这一层已经与 NASM 语义等价

`--frontend=preproc` 对入库语料 libjpeg-turbo SIMD（71 个可独立汇编的文件）
展开后交给 **NASM 3.02** 汇编，产物与「NASM 直接汇编原文件」逐字节相同，
**71/71**（`docs/comparison/libjpeg-turbo-corpus-2026-11.md` §4）。也就是说
`%macro`/`%if`/`%assign`/`%include`/`%rep`、`%%` 局部标签、`..@N.name` 命名
这一整套宏语义已经对上了。

### 1.2 汇编前端是另一门语言，语料 0/71

同一批文件直接交给 `--frontend=asm`（pp + lang），**0/71 通过**。错误高度集中
（2026-11-23T01:10+08:00 实测，`--max-errors 200` 聚合）：

| 计数 | 码 | 消息骨架 | 根因 |
| --- | --- | --- | --- |
| 3559 | `LX004` | `unexpected character 'X'` | 其中 **3269 个是 `@`**：pp 产出的 `..@6.bs` 是 NASM 合法的标识符，lang 词法不认；另 290 个是注释里的非 ASCII 字节（`©`、`ä`） |
| 936 | `LX003` | `invalid numeric literal` | `1_000`、`$1234`、`0FFh`、`0b1010` 等 NASM 字面量形式 |
| 168 | `LX001` | `unterminated string literal` | **次生错误**：`; NASM doesn't ...` 里的撇号被当成开引号——lang 不认 `;` 注释 |
| 360 | `PP001` | `%elif without matching %if` | 只出现在 NASM 本身也编不过的 20 个片段文件上，不计入分母 |

同时用 51 条「同一段 NASM 写法」对照（`nasm -f bin` 与 `tatum -f bin` 各编一次）：
**NASM 有效 46 条，tatum 过 22 条，其中 21 条逐字节相同**。未过的 24 条分成
四类：`;` 注释（4）、标识符字符集（3）、数字字面量（7）、伪指令与语法
（`equ`、`section ... align=`、裸内存默认宽度、`align` 填充、`default rel`、
`struc`、`[es:di]`、`short`）。

### 1.3 为什么不改默认语法

`syntax-v0.1.md` §1 把「现代、简洁、不受 MASM/NASM 传统语法束缚」写成了
设计目标，`nasm-gap-analysis-2026-11.md` §2.4 也把裸内存默认宽度、`equ`
一类差异标为「既定设计，不做改动」。把默认方言改成 NASM 会让 280 条用例
与全部文档示例失去意义，且失去 tatum 自己的严格侧（未知转义、裸内存必须
写宽度）。因此兼容必须以**显式方言**引入。

## 2. 决策

### D1 形态：`--syntax <tatum|nasm>`，默认 `tatum`

与 `--frontend` **正交**：`--syntax=nasm -E` 仍是取展开文本，
`--syntax=nasm --frontend=asm` 才是「pp + NASM 语法汇编」。不新增前端取值，
避免前端组合从 3 个变 4 个。默认值不变，既有源零迁移。

### D2 词法按 NASM 的字符表与数字规则复刻

以 NASM 3.02 源码为准（`include/nctype.h`、`nasmlib/nctype.c`、
`asm/stdscan.c`、`nasmlib/readnum.c`），不按「看起来像」推断：

| 项 | NASM 规则 | 实现 |
| --- | --- | --- |
| 标识符首字符 | 字母、`_`、`.`、`@`、`?`，以及无 ctype 的非 ASCII 字节 | 同表 |
| 标识符后续 | 首字符集 + 数字 + `$`、`#`、`~` | 同表 |
| `..@N.name` | `.` 是 IDSTART，整串是一个标识符 | 以 `..` 开头时整串扫描（`..start` 同）；单个 `.name` 仍留作「`.` + 标识符」，交给既有的局部引用合并（`merge_local_refs`），不动既有语义 |
| `;` | 行注释（`stdscan` 遇 `;` 返回 EOS） | nasm 模式下行注释到行尾；tatum 模式下 `;` 仍是同行语句分隔符 |
| 整数 | 前缀 `0x`/`0h`/`0b`/`0y`/`0o`/`0q`/`0d`/`0t` 与 `$`；后缀 `<字母>`；`_` 分隔符 | 按 `readnum` 的 `radix_letter` 表：`b/y`=2、`o/q`=8、`h/x`=16、`d/t`=10；前缀与后缀都出现时**取较大基数** |
| `$` 歧义 | `$` 后接数字 → 十六进制数；`$` 后接标识符字符 → 转义符号名；其余是 HERE | 同判据；`$$` 仍是 BASE |
| 浮点 | 含 `.`、`e±`、`p±` → 浮点记号 | 沿用现有 FLOAT 记号 |
| 非 ASCII | 非标点的非 ASCII 字节是标识符字符 | 同表（注释与字符串内部本就按字节跳过） |

### D3 基础伪指令与默认宽度按 NASM 语义

- **`equ`**：`name equ expr`，值是 **critical expression**（布局期求值，
  不能前向引用）。语义与 `#const` 同级，但只在本方言里出现；引用它得到纯
  数值，不产生重定位。
- **`section .name align=N [progbits|nobits]`**：NASM 用空格分隔的属性写法
  （tatum 方言是 `section .name (align=N, ...)`）。对象格式下映射到既有的
  `attr_align`/`type`/`flags`；flat binary 下 `align=` 暂不生效（记入 §4 风险）。
- **裸内存默认宽度**：`mov [eax], 1`、`add [eax], 1`、`inc [eax]` 一律按
  **byte**（NASM 3.02 实测 `C6 00 01`、`80 00 01`、`FE 00`）。`push`/`call`/
  `jmp` 一类没有「字节」解释的形式，按**模式默认宽度**（`d16` 在 16/32/64 位
  分别取 2/4/8），这条同时修掉 tatum 现在 `bits 32` 下 `push [eax]` 发
  `66 FF 30`（NASM 是 `FF 30`）的字节差。
- **`align`**：NASM 的 `ALIGN` 是宏，默认第二参数是 `nop`，即**填充字节
  0x90**（数据段也一样，`alignb` 才是 0）。nasm 模式下 `align N` 填 0x90，
  `align N, db V` 与 `align N, V` 都接受。

### D4 判据：逐字节相同，不是「能编过」

入库语料 **71/71 与 `nasm -f elf32/elf64` 的 SHF_ALLOC PROGBITS 节字节相同**，
且语法矩阵 **46/46 逐字节相同**。两个判据都可脚本复现（见 §5）。
「能编过但字节不同」按缺陷处理。

### D5 分批：本批只做词法与基础伪指令

本 ADR 之后的 TC-108 落地 D2 全部 + D3 全部。以下留给后续卡，且必须在本
文件 §4 的偏离表里逐条登记，不得静默缺失：

- `incbin`、`struc/endstruc/istruc/at/iend`、`default rel|abs`、`short`/`near`
  /`far` 分支尺寸提示、`[es:di]` 括号内段超越、`common`/`static`、
  `wrt ..gotpc` 一类 ELF 修饰、`-O` 择优级别、`%pragma`。

### D6 偏离与超集（明确保留）

- nasm 模式下 `//` 与 `/* */` **仍然接受**（tatum 扩展，是超集，不影响 NASM
  源码）；`;` 不再作语句分隔符。
- `global`/`extern` 仍要求对象格式（与 NASM 的 `-f bin` 行为一致：bin 下
  NASM 也报错）。
- tatum 方言的严格侧（未知转义报错、裸内存必须写宽度）**只在 tatum 模式**
  生效；nasm 模式按 NASM 行为放行。

### D7 诊断沿用既有码

不新增诊断码：词法仍用 `LX001`–`LX004`、汇编仍用 `AS…`。方言差异只改变
「什么算合法」，不改变「报错怎么报」。`equ` 的前向引用复用 `AS012`
（undefined symbol）——这正是 NASM 的 `symbol not defined` 语义。

## 3. 替代方案

- **A 新增 `--frontend=nasm`**：一条命令直达，但前端取值从 3 变 4，
  `--frontend` 与 `-E`/`-a` 的互斥矩阵要整体重写，文档与用例的组合也翻倍。
  正交开关代价更小，且 `--syntax=nasm -E` 这种组合天然可用。
- **B 直接把默认方言改成 NASM**：见 §1.3，破坏既有语义与全部示例。
- **C 写一个 `.asm` → tatum 方言的源码转换器**：转换器要自己实现宏展开后的
  全部语法差异，等于第二套前端，且转换后再报错的行号与原文件对不上。

## 4. 风险与已知偏离

### 4.1 风险

- **`;` 的语义切换**：nasm 模式下 `db 1; db 2` 变成「一条语句 + 注释」。
  这是 NASM 的真实语义，但对习惯了 tatum 同行分隔符的人是行为变化——只能
  靠 `--syntax` 的显式选择隔离。
- **`..@N.name` 与 `..start`**：整串扫描后，`#for i in 0..5` 里的 `..`
  仍是运算符（后面跟数字，不是标识符字符），但 `0..foo` 这种写法不再成立；
  nasm 模式不支持 `#for` 区间即可，不视为回归。
- **flat binary 的 `section align=` 暂不生效**：会与 NASM 产生字节差。语料
  全是对象格式，不受影响；一旦有人用 `-f bin` + `section align=16`，必须
  先补这一项。
- **逐字节相同是长尾**：语法接受只是第一步，编码偏好（`mov eax, ebx` 取
  `8B C3` 而非 `89 D8`）、`align` 填充、`push [mem]` 的模式默认宽度、
  重定位加数口径都会造成字节差。判据仍是「语料 + 矩阵两个脚本全绿」，
  不承诺任意 NASM 源。

### 4.2 明确未做（逐条登记，不得静默缺失）

以下各项在 nasm 方言下**按 NASM 语义报错**，不假装支持。前四项是本批
（TC-108）之外的后续卡，其余是长尾。

| 项 | NASM 行为 | 当前 tatum | 后续 |
| --- | --- | --- | --- |
| `struc`/`endstruc`/`istruc`/`at`/`iend` | 结构体定义与实例化，字段是绝对偏移 | `AS121`/`AS003`（成员被当成孤立局部标签） | **TC-109**（语料 2 个文件的唯一阻塞项） |
| `default rel` / `default abs` | 切换 `[sym]` 的默认寻址 | `AS121`（被当指令） | TC-109 一并 |
| `global sym:function` 于 `-f bin` | 接受（只影响符号类型） | `AS155`（`global` 要求对象格式） | TC-109 评估 |
| `[es:di]` 括号内段超越 | 接受 | `A## 6. 实现记录

实现落在 TC-108，代码集中在三个文件：`src/cli.c`（`--syntax`）、
`src/lang_lexer.c`（NASM 词法）、`src/lang_asm.c`（本 ADR 的绝大部分语义）。

### 6.1 与词法相关（D2）

- `LangLexOptions.nasm` 开关；标识符字符表、`;` 行注释、`..@N.name` 整串
  扫描、`readnum` 的进制前后缀与 `_` 分隔符、`$` 的三义判定。
- 非 ASCII 字节按 NASM 的 ctype 处理（tatum 模式仍报 `LX004`）。

### 6.2 与伪指令和编码相关（D3）

| 行为 | 落点 | 判据 |
| --- | --- | --- |
| `equ` 常量表 | `asm_equ_find` | 值不产生重定位 |
| `section .n align=` | 属性解析 | 对象格式对齐正确 |
| 裸内存默认 byte / 模式默认宽度 | 形式选择 | `mov [eax],1`=`C6 00 01` |
| 立即数宽度声明（`decl_w`） | `insn_imm_selectable` | `add eax,dword 1`=`83 C0 01` |
| `short`/`near`（`br_dist`） | `emit_branch_form` | `jz near`=`0F 84` |
| 括号分组与乘法分配 | `strip_outer_parens` / `nasm_distribute_mem` | `[esi+(eax-1)*1]`=`8A 54 06 FF` |
| NOTBASE 的 base/index 互换 | `parse_mem_flat` 循环末尾 | `[eax*1+esi]`=`8A 14 06` |
| VEX 可省略操作数 | `enc_insn_db` | `vpor ymm0,ymm1` 与三操作数同字节 |
| 本地近分支内联 | 第二趟分支发射 | 同节 `jz near .l` 无重定位 |
| 无基址绝对地址 rm=101 | `encode_mem` | `[sym]` 7 字节 |
| 局部符号的重定位加数 | `eval_write`（`pc_rel` 参数） | 语料 `bytes_diff` 归零 |
| 整型数据伪指令的浮点字面量 | `emit_data_value` + `eval_float_bits` | `dd 1.5`=`00 00 C0 3F` |
| `align N` 填 `0x90` | `asm_align` | 与 NASM 逐字节 |
| 孤立局部标签、`rep` 不作标签 | `asm_labels` | jchuff/jcsample 实测 |

### 6.3 覆盖（2026-11-23 实测，Debug 二进制）

- 语料 `tests/corpus/libjpeg-turbo-simd`：91 个文件里 nasm 自身编不过 20 个，
  可独立汇编 71 个，**69 个与 NASM 逐字节相同**（起点 0/71）；余 2 个
  （`simd/{i386,x86_64}/jchuff-sse2.asm`）只差 `struc`，见 §4.2。
- 语法矩阵 51 条：NASM 有效 46 条，tatum **42 条逐字节相同**（起点 22/46）；
  余 4 条正是 §4.2 表里的 `global` 于 `-f bin`、`default rel`、`struc`、
  `[es:di]`。
- 默认方言零回归：Debug 全量 CTest **280/280**、`tests/unit_tests.py` 238 条
  全绿；五道文档门禁全绿。

### 6.4 顺带纠正的文档

`guide-user-manual.md` §2.2 的 `--frontend` 缺省值仍写 `preproc`（ADR-0072
之后应为 `asm`），本次一并订正。
