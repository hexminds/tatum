---
title: 引入 --syntax=nasm：在预处理器之上提供 NASM 兼容语法
adr_id: ADR-0074
version: 0.29
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: true
---

# ADR-0074 引入 `--syntax=nasm`：在预处理器之上提供 NASM 兼容语法

- **状态**：Accepted（funnyddq 2026-11-23T01:26+08:00 选定「逐字节相同」+「`--syntax=nasm`」+「词法 + 基础伪指令先行」。新增语言方言，按 `process/change-control.md` §5 属 L2；默认方言不变，既有用例零迁移）
- **日期**：2026-11-23（v0.3：TC-109 收口 `struc` 一族，语料 71/71；v0.4：TC-118 由 ADR-0082 接管 `-f bin` 多节对齐；v0.5：TC-119 由 ADR-0083 接管 `default rel|abs`；v0.14：TC-128 补齐 `wrt ..gotoff/..got/..plt/..sym`，见 ADR-0092；v0.15：TC-129 补齐 ELF bind/visibility 与 Mach-O `private_extern`，见 ADR-0093；v0.20：TC-252 补登 P20 审计的 10 条候选，见 §4.2；v0.22：TC-293 补登方括号伪指令，见 §4.2；v0.23：TC-294 转正 7 个映射型，见 §4.2；v0.24：TC-297 转正 `[absolute]`，见 §4.2 与 ADR-0209；v0.25：TC-298 转正 `[list]`，见 §4.2 与 ADR-0210；v0.26：TC-299/300 转正 `[warning]`/`[map]`，见 §4.2 与 ADR-0211/0212）
- **影响范围**：`include/tatum/tatum.h`（`syntax` 字段）、`src/cli.c`（`--syntax`）、`src/lang_lexer.c`（NASM 词法）、`src/lang_asm.c`（`equ`、`section` 属性、裸内存默认宽度、`align` 填充、`struc` 一族、内存表达式的 NASM 口径）、`src/lang_run.c`（选项透传）、`tests/`
- **相关**：ADR-0070/0072（前端与流水线）、ADR-0069（引号与转义）、ADR-0068（收窄点与 critical）、ADR-0073（`times`/`$$`，NASM 写法的基础）

## 1. 背景

### 1.1 预处理器这一层已经与 NASM 语义等价

`--frontend=preproc` 对入库语料 libjpeg-turbo SIMD（71 个可独立汇编的文件）展开后交给 **NASM 3.02** 汇编，产物与「NASM 直接汇编原文件」逐字节相同，**71/71**（`docs/comparison/libjpeg-turbo-corpus-2026-11.md` §4）。也就是说 `%macro`/`%if`/`%assign`/`%include`/`%rep`、`%%` 局部标签、`..@N.name` 命名这一整套宏语义已经对上了。

### 1.2 汇编前端是另一门语言，语料 0/71

同一批文件直接交给 `--frontend=asm`（pp + lang），**0/71 通过**。错误高度集中（2026-11-23T01:10+08:00 实测，`--max-errors 200` 聚合）：

| 计数 | 码 | 消息骨架 | 根因 |
| --- | --- | --- | --- |
| 3559 | `LX004` | `unexpected character 'X'` | 其中 **3269 个是 `@`**：pp 产出的 `..@6.bs` 是 NASM 合法的标识符，lang 词法不认；另 290 个是注释里的非 ASCII 字节（`©`、`ä`） |
| 936 | `LX003` | `invalid numeric literal` | `1_000`、`$1234`、`0FFh`、`0b1010` 等 NASM 字面量形式 |
| 168 | `LX001` | `unterminated string literal` | **次生错误**：`; NASM doesn't ...` 里的撇号被当成开引号——lang 不认 `;` 注释 |
| 360 | `PP001` | `%elif without matching %if` | 只出现在 NASM 本身也编不过的 20 个片段文件上，不计入分母 |

同时用 51 条「同一段 NASM 写法」对照（`nasm -f bin` 与 `tatum -f bin` 各编一次）：**NASM 有效 46 条，Tatum 过 22 条，其中 21 条逐字节相同**。未过的 24 条分成四类：`;` 注释（4）、标识符字符集（3）、数字字面量（7）、伪指令与语法（`equ`、`section ... align=`、裸内存默认宽度、`align` 填充、`default rel`、`struc`、`[es:di]`、`short`）。

### 1.3 为什么不改默认语法

`syntax-v0.1.md` §1 把「现代、简洁、不受 MASM/NASM 传统语法束缚」写成了设计目标，`nasm-gap-analysis-2026-11.md` §2.4 也把裸内存默认宽度、`equ` 一类差异标为「既定设计，不做改动」。把默认方言改成 NASM 会让 280 条用例与全部文档示例失去意义，且失去 Tatum 自己的严格侧（未知转义、裸内存必须写宽度）。因此兼容必须以**显式方言**引入。

## 2. 决策

### D1 形态：`--syntax <tatum|nasm>`，默认 `tatum`

与 `--frontend` **正交**：`--syntax=nasm -E` 仍是取展开文本，`--syntax=nasm --frontend=asm` 才是「pp + NASM 语法汇编」。不新增前端取值，避免前端组合从 3 个变 4 个。默认值不变，既有源零迁移。

### D2 词法按 NASM 的字符表与数字规则复刻

以 NASM 3.02 源码为准（`include/nctype.h`、`nasmlib/nctype.c`、`asm/stdscan.c`、`nasmlib/readnum.c`），不按「看起来像」推断：

| 项 | NASM 规则 | 实现 |
| --- | --- | --- |
| 标识符首字符 | 字母、`_`、`.`、`@`、`?`，以及无 ctype 的非 ASCII 字节 | 同表 |
| 标识符后续 | 首字符集 + 数字 + `$`、`#`、`~` | 同表 |
| `..@N.name` | `.` 是 IDSTART，整串是一个标识符 | 以 `..` 开头时整串扫描（`..start` 同）；单个 `.name` 仍留作「`.` + 标识符」，交给既有的局部引用合并（`merge_local_refs`），不动既有语义 |
| `;` | 行注释（`stdscan` 遇 `;` 返回 EOS） | nasm 模式下行注释到行尾；Tatum 模式下 `;` 仍是同行语句分隔符 |
| 整数 | 前缀 `0x`/`0h`/`0b`/`0y`/`0o`/`0q`/`0d`/`0t` 与 `$`；后缀 `<字母>`；`_` 分隔符 | 按 `readnum` 的 `radix_letter` 表：`b/y`=2、`o/q`=8、`h/x`=16、`d/t`=10；前缀与后缀都出现时**取较大基数** |
| `$` 歧义 | `$` 后接数字 → 十六进制数；`$` 后接标识符字符 → 转义符号名；其余是 HERE | 同判据；`$$` 仍是 BASE |
| 浮点 | 含 `.`、`e±`、`p±` → 浮点记号 | 沿用现有 FLOAT 记号 |
| 非 ASCII | 非标点的非 ASCII 字节是标识符字符 | 同表（注释与字符串内部本就按字节跳过） |

### D3 基础伪指令与默认宽度按 NASM 语义

- **`equ`**：`name equ expr`，值是 **critical expression**（布局期求值，不能前向引用）。语义与 `#const` 同级，但只在本方言里出现；引用它得到纯数值，不产生重定位。
- **`section .name align=N [progbits|nobits]`**：NASM 用空格分隔的属性写法（Tatum 方言是 `section .name (align=N, ...)`）。对象格式下映射到既有的 `attr_align`/`type`/`flags`；flat binary 下 `align=` 暂不生效（记入 §4 风险）。
- **裸内存默认宽度**：`mov [eax], 1`、`add [eax], 1`、`inc [eax]` 一律按 **byte**（NASM 3.02 实测 `C6 00 01`、`80 00 01`、`FE 00`）。`push`/`call`/ `jmp` 一类没有「字节」解释的形式，按**模式默认宽度**（`d16` 在 16/32/64 位分别取 2/4/8），这条同时修掉 Tatum 现在 `bits 32` 下 `push [eax]` 发 `66 FF 30`（NASM 是 `FF 30`）的字节差。
- **`align`**：NASM 的 `ALIGN` 是宏，默认第二参数是 `nop`，即**填充字节 0x90**（数据段也一样，`alignb` 才是 0）。nasm 模式下 `align N` 填 0x90，`align N, db V` 与 `align N, V` 都接受。

### D4 判据：逐字节相同，不是「能编过」

TC-109 收口时（v0.3）的两个数：

- 入库语料 **71/71 与 `nasm -f elf32/elf64` 的 SHF_ALLOC PROGBITS 节字节相同**（91 个 `.asm` 里 NASM 自己也编不过 20 个，余下 71 个可独立汇编）。
- 语法矩阵 **58 条 NASM 有效、52 条逐字节相同**；余 6 条全部登记：5 条 `gap:`（Tatum 拒收，§4.2）+ 1 条 `diff:`（两侧都过但字节不同：`-f bin` 多节对齐，§4.1）。

两个判据都可脚本复现（见 §5），且脚本自带防漂移：缺口补上而 `EXPECT` / `KNOWN_GAP` 没改就判失败。「能编过但字节不同」按缺陷处理。

### D5 分批：词法与基础伪指令 → `struc` 一族

TC-108 落地 D2 全部 + D3 全部；TC-109 落地 D8（`struc` 一族）。以下仍属后续，且必须在 §4.2 的偏离表里逐条登记，不得静默缺失：

- 无（TC-130 之后本列表清空）。`default rel|abs`、`[es:di]`、`incbin`、`-f bin` 多节对齐、`db`/`dw` 浮点、对象格式 `global sym:type`、`wrt ..gotpc`、`wrt ..gotoff/..got/..plt/..sym`、`-O`、`%pragma` 与对象格式的 ELF bind/visibility / Mach-O `private_extern`（TC-108…130）均已完成，移出本列表。

### D6 偏离与超集（明确保留）

- nasm 模式下 `//` 与 `/* */` **仍然接受**（Tatum 扩展，是超集，不影响 NASM 源码）；`;` 不再作语句分隔符。
- `global`/`extern` 仍要求对象格式（与 NASM 的 `-f bin` 行为一致：bin 下 NASM 也报错）。
- Tatum 方言的严格侧（未知转义报错、裸内存必须写宽度）**只在 Tatum 模式**生效；nasm 模式按 NASM 行为放行。
- `struc` 的名字**不进符号表**（Tatum 没有绝对段，成员落在 equ 常量表里，见 §4.4）。`-l` 的符号区与 ELF `.symtab` 里没有 `NAME` / `NAME.member` / `NAME_size`；节字节不受影响。

### D7 诊断沿用既有码

方言差异只改变「什么算合法」，不改变「报错怎么报」：词法仍用 `LX001`–`LX004`、汇编仍用 `AS…`。`equ` 的前向引用复用 `AS012`（undefined symbol）——这正是 NASM 的 `symbol not defined` 语义。

例外只有一处：TC-109 为 `struc` 一族新增 **`AS244`–`AS247`** 四个码（结构名缺失/配对、`at`/`iend` 越界与负补零、嵌套、结构内发字节）。理由与 ADR-0056 一致——「同一片语义有四种失败方式」时挤进一个码会让抑制表与文档都失去分辨力。

### D8 `struc` 一族按标准宏的真实展开复刻

`struc`/`endstruc`/`istruc`/`at`/`iend` 在 NASM 里不是内置指令，是 `macros/standard.mac` 里的标准宏。以 `nasm -e` 的展开为准（`-e` 是**唯一**可靠依据，别按「看起来像什么」推断）：

```
struc NAME   →  [absolute 0] + `NAME:`
.member res* →  推进绝对偏移
endstruc     →  `NAME_size equ ($-NAME)` + 恢复**进入时具名**的节
istruc NAME  →  `%$strucname = NAME`、`%$strucstart = $`
at m, stmt   →  `times (m - NAME) - ($ - strucstart) db 0` + `stmt`
iend         →  `times NAME_size - ($ - strucstart) db 0`
```

三条从实测得出的硬约束：

1. **`struc` 只收一个参数**。3.02 的宏是 `%imacro struc 1`，`%1` 贪婪吞掉其余记号：`struc p 4` 展开成标签 `p 4:`，随后 `p_size` 未定义。故 `struc NAME base` 这种写法在 NASM 里根本不是特性，Tatum 报 `AS244`。
2. **`endstruc` 恢复的是「进入时具名的节」**，不是「进入时的绝对段」。实测：在 `section .data` 里定义 struc，之后的数据仍落 `.data`（`11 12 13 14 aa 04 00 00 00 22` 这类字节只有这条口径才对）。
3. **嵌套不可用**，理由与处置见 §4.4。

Tatum 没有绝对段，改用已有的 `equ` 常量表实现：成员值是纯数值，求值器不用改，`dd NAME.member` 与 `[ebx + NAME.member]` 照旧。代价是这些名字不进符号表（D6 的最后一条）。

## 3. 替代方案

- **A 新增 `--frontend=nasm`**：一条命令直达，但前端取值从 3 变 4，`--frontend` 与 `-E`/`-a` 的互斥矩阵要整体重写，文档与用例的组合也翻倍。正交开关代价更小，且 `--syntax=nasm -E` 这种组合天然可用。
- **B 直接把默认方言改成 NASM**：见 §1.3，破坏既有语义与全部示例。
- **C 写一个 `.asm` → Tatum 方言的源码转换器**：转换器要自己实现宏展开后的全部语法差异，等于第二套前端，且转换后再报错的行号与原文件对不上。

## 4. 风险与已知偏离

### 4.1 风险

- **`;` 的语义切换**：nasm 模式下 `db 1; db 2` 变成「一条语句 + 注释」。这是 NASM 的真实语义，但对习惯了 Tatum 同行分隔符的人是行为变化——只能靠 `--syntax` 的显式选择隔离。
- **`..@N.name` 与 `..start`**：整串扫描后，`#for i in 0..5` 里的 `..` 仍是运算符（后面跟数字，不是标识符字符），但 `0..foo` 这种写法不再成立；nasm 模式不支持 `#for` 区间即可，不视为回归。
- **flat binary 的 `section align=` 已按 NASM 语义生效**（TC-118 / ADR-0082）：仅 `--syntax=nasm -f bin` 下按节属性对齐、零填充，空节与 nobits 节不写文件；Tatum 方言的紧排与对象格式字节不变。
- **`-f bin` 多节拼接的 `diff:bin-section-align` 已消除**（TC-118）。例：`.text` 里 1 字节 + `.data` 里 1 字节，两侧都出 `11 00 00 00 aa`；矩阵保留显式对齐、节序、`org`、空节与 `.bss` 正例防漂移。
- **逐字节相同是长尾**：语法接受只是第一步，编码偏好（`mov eax, ebx` 取 `8B C3` 而非 `89 D8`）、`align` 填充、`push [mem]` 的模式默认宽度、重定位加数口径都会造成字节差。判据仍是「语料 + 矩阵两个脚本全绿」，不承诺任意 NASM 源。

### 4.2 明确未做（逐条登记，不得静默缺失）

以下各项在 nasm 方言下**按 NASM 语义报错**（或照编但与 NASM 有字节差，单独标出），不假装支持。状态以 2026-11-24（TC-127 收口）实测为准；2026-12-02 由 TC-252 补登 P20 审计的 10 条候选；2026-12-10 由 TC-293 补登方括号伪指令；同日 TC-294 转正其中 7 个映射型，TC-297 转正 `[absolute]`。

| 项 | NASM 行为 | 当前 Tatum | 后续 |
| --- | --- | --- | --- |
| `default rel` / `default abs` | 切换 `[sym]` 的默认寻址 | 已按 ADR-0083 实现 | TC-119 完成，矩阵保留回切/覆盖正例 |
| `[es:di]` 括号内段超越 | 接受 | 已按 ADR-0084 在 `--syntax=nasm` 下支持；默认方言仍报 `AS029` | TC-120 完成，矩阵保留 disp/32 位/远间接/`les` 正例与错位、冲突反例 |
| 64 位 `[es:rbx]` 等 | 照发前缀（硬件忽略） | `AS056`（长模式只认 `fs:`/`gs:`） | 维持 ADR-0031 D5；矩阵登记为 `gap` |
| `incbin` | 读入外部文件的字节 | 已按 ADR-0085 在 `--syntax=nasm` 下支持；默认方言仍报 `AS121` | TC-121 完成；`-M` 不含被嵌文件（登记偏离） |
| `global sym:function`（对象格式） | ELF 收 function/data/object/notype，COFF 只收 function，Mach-O 拒 | 已按 ADR-0089 在 `--syntax=nasm` + 对象格式下接受，复用 ADR-0046 的 TypeDecl | TC-125 完成；`-f bin` 下带类型两侧都拒，矩阵仍为 `nasm_err` |
| ELF `weak`/`hidden`/`protected`/`internal`/`default`/`gnu_ifunc` | 改符号绑定或可见性 | 已按 ADR-0093 在 `--syntax=nasm` + `elf32`/`elf64` 下支持：`weak`→`STB_WEAK`、可见性→`st_other`、`gnu_ifunc`→`STT_GNU_IFUNC`；COFF 仍 `AS255` | TC-129 完成；一个符号只允许一个特殊词，异词报 `AS257` |
| Mach-O `private_extern` | 置 `N_PEXT` | 已按 ADR-0093 在 `--syntax=nasm` + `macho32`/`macho64` 下支持：已定义符号置 `N_PEXT`，未定义的 extern 不置（复刻 NASM） | TC-129 完成；其余格式/词仍 `AS255` |
| `global sym` 于 `-f bin` | 接受无类型声明、不产字节；带类型在符号定义处报错 | 已按 ADR-0086 在 `--syntax=nasm -f bin` 下接受无类型形式；默认方言仍 `AS155` | TC-122 完成；带类型在声明处即报 `AS253`（登记为 gap） |
| `db`/`dw` 的 8/16 位浮点字面量 | `db 1.5`→`3c`、`dw 1.5`→`00 3e`（exp4/mant3 与 exp5/mant10） | 已按 ADR-0087/0088 在 `--syntax=nasm` 下支持；默认方言仍报 `AS011` | TC-123 完成；TC-124 把舍入改为 round-half-even 后中点值与 NASM 逐字节相同、矩阵 diff 归零 |
| `-f bin` 多节对齐填充 | 按节对齐（默认 4）后拼接 | 已按 ADR-0082 对齐 | TC-118 完成，矩阵保留正例防漂移 |
| `wrt ..gotpc` | ELF32 `R_386_GOTPC` / ELF64 `R_X86_64_GOTPC32`，PC 相对用 `R_X86_64_GOTPCREL` | 已按 ADR-0090 在 `--syntax=nasm` + `elf32`/`elf64` 下支持；默认方言仍 `PA006` | TC-126 完成，单测与 ELF32 结构对拍钉住字段/加数 |
| `wrt ..gotoff`/`..got`/`..plt`/`..sym` | 其他 PIC 修饰 | 已按 ADR-0092 在 `--syntax=nasm` + `elf32`/`elf64` 下支持：类型/符号/字段口径与 NASM 对齐，不合法组合报 `AS256` | TC-128 完成；ELF32 `..plt` 局部与 `sym+4`、ELF32 `dq` 配本族修饰登记为 gap |
| `wrt ..gotpc` 的窄字段 | NASM 也接受 `db`/`dw`/`mov r64`，把 32 位重定位写进 1/2/8 字节字段 | `AS256`（只接受 32 位字段） | 有意偏离：NASM 侧产出坏对象（ADR-0090 D6） |
| `-O` 择优级别 | `-O0`…`-Ox` 影响编码择优 | 已按 ADR-0091/ADR-0213 接受 `-O<level>` 并按三档编码：`-O2`+（含 `-Ox`、`-O3`…`-O10`）与不带 `-O` 的产物逐字节相同；`-O0` 不缩符号扩展 imm8、`mov r64` 只走 movabs、`jmp` 恒近而 `jcc` 可短；`-O1` 缩 imm8、`jmp`/`jcc` 都恒近 | TC-127 / TC-301 完成，矩阵 `opt-o0-*`/`opt-o1-*` 两侧同档逐字节相同 |
| `%pragma` | 预处理层伪指令；`macho` 命名空间的 `subsections_via_symbols` 会改产物 | 已按 ADR-0078 D5 接受 `ignore`/`preproc`/`limit`（其余命名空间静默）；`macho` 的 `subsections_via_symbols` 按 ADR-0094 落头 flags `0x2000` 并**关闭跳转短形择优**（所有 `jmp`/`jcc` 走近形），与 `--syntax` 正交 | TC-130 完成；`no_dead_strip`（3.02 恒报错）与空 `%pragma macho`（3.02 崩溃）登记为 gap，见 ADR-0094 D5 |
| `bswap ax` | 接受，编成 `86 C4`（`xchg al, ah` 的等价编码；SDM 的 16 位 BSWAP 结果未定义） | `AS105`（只收 `gpr32`/`gpr64`） | 有意偏离：不做 16 位等价编码择优（TC-252） |
| `cvtsi2sd`/`cvtsi2ss`/`fiadd`/`ficom`/`vcvtsi2sd`/`vcvtsi2ss` 的裸内存 | 按操作数缺省宽度接受（`cvtsi2sd xmm0, [eax]`=`67 F2 0F 2A 00`） | `AS119`（要求显式 `dword`/`qword`/`word`） | 有意偏离：与「裸内存必须显式宽度」同口径（TC-252） |
| `jmpe` | 接受，编成 `66 0F 00 F0`（IA64 指令） | `AS121` | 超范围：x86 目标不含 IA64（TC-252） |
| `lea eax, 1` | 把立即数当地址表达式，编成 `8D 04 25 01 00 00 00` | `AS103`（要求内存操作数） | 有意偏离：`lea` 的源操作数按语法必须是内存（TC-252） |
| `movabs eax, 1` | 当 `mov` 别名，编成 `B8 01 00 00 00` | `AS105`（只收 `r64,imm64`） | 有意偏离：`movabs` 只保留 Intel 的 64 位形式（TC-252） |
| 方括号伪指令 `[bits]`/`[org]`/`[section]`/`[global]`/`[extern]`/`[cpu]`/`[default]` | 接受（NASM 的旧式伪指令写法，与不带方括号的写法等价） | 已按 ADR-0208 在 `--syntax=nasm` 下支持（TC-294） | 完成；矩阵 `bracket-*` 正例逐字节相同 |
| 方括号伪指令 `[absolute]` | 接受（进入绝对空间；标签成为绝对常量、`res*` 推进偏移、发字节报错） | 已按 ADR-0209 在 `--syntax=nasm` 下支持（TC-297），方括号与裸写两种形式 | 完成；矩阵 `bracket-absolute-*` 正例逐字节相同、非法写法两侧拒绝 |
| 方括号伪指令 `[list]` | 接受（`+`/`-` 控制后续行是否进入 `-l` 清单，只看参数首字符） | 已按 ADR-0210 在 `--syntax=nasm` 下支持（TC-298） | 完成；矩阵 `bracket-list-*` 正例逐字节相同、缺参/坏参两侧拒绝 |
| 方括号伪指令 `[warning]` | 接受（`±all`/`±class`、`error=class` 调整越界策略） | 已按 ADR-0211 在 `--syntax=nasm` 下支持（TC-299） | 完成；`all`/`number-overflow` 映射到 `AS241`/`AS023`，未知类别静默忽略 |
| 方括号伪指令 `[map]` | 接受（摘要/完整映射写 stdout 或文件） | 已按 ADR-0212 在 `--syntax=nasm` 下支持（TC-300） | 完成；矩阵 `bracket-map*` 只比字节，映射文本由单元用例锁定；首行为 `tatum Map file` |
| `[absolute]` 标签在对象格式里是绝对值符号 | 产出 `*ABS*`（ELF `SHN_ABS`）符号，`global` 可用 | 按 `equ` 常量处理，不进符号表；`global`/`type` 指向它时报 `AS162`/`AS164` | 登记偏离（ADR-0209 D6）：数值用法与 bin 产物逐字节相同，不承诺对象符号与重定位 |

`[error]` 是 NASM 的用户错误触发伪指令，本身就会让汇编失败（NASM 3.02 实测 `rc=1`），
因此不列入本表；它不属于「NASM 接受而 tatum 拒绝」的缺口。

已从本表移出（本版完成）：`struc`/`endstruc`/`istruc`/`at`/`iend`（TC-109，D8，实现口径与偏离见 §4.4）、`default rel|abs`（TC-119，ADR-0083）、`[es:di]` 括号内段超越（TC-120，ADR-0084；64 位 `es:` 等前缀的拒绝仍在上表单列）、`incbin`（TC-121，ADR-0085；支持 1–3 参数，`-M` 依赖不含被嵌文件）、`-f bin` 无类型 `global`/`extern`（TC-122，ADR-0086；带类型在声明处即报 `AS253`）、`db`/`dw` 浮点（TC-123/TC-124，ADR-0087/0088；舍入为 round-half-even，上界中点 clamp 到 maxfinite，中点值与 NASM 逐字节相同）、`wrt ..gotpc`（TC-126，ADR-0090；非 PC 相对字段与 PC 相对 `GOTPCREL` 分别落地，窄字段偏离与同族修饰仍在表内单列）、`wrt ..gotoff`/`..got`/`..plt`/`..sym`（TC-128，ADR-0092；类型/符号/加数按 NASM 实测对齐，`..plt` 统一要求 PC 相对 32 位与 extern/`global`，ELF32 的局部/常量偏移形式登记 gap）、`-O` 择优级别（TC-127，ADR-0091；≥2 接受且不改变产物；`-O0`/`-O1` 已由 TC-301 / ADR-0213 补齐三档编码）、`%pragma` 的格式设施（TC-130，ADR-0094；macho 的 `subsections_via_symbols` 落 `MH_SUBSECTIONS_VIA_SYMBOLS` 并关闭跳转短形择优，其余命名空间维持 ADR-0078 D5 的口径）、`vcmpeq_oq*` 的 k 目标形式（TC-254，ADR-0191；`eq_oq` 只接受掩码目的，VEX 形式继续 `AS121`）、`[list]`（TC-298，ADR-0210；只控制清单可见性，目标字节不变）、`[warning]` 与 `[map]`（TC-299/300，ADR-0211/0212；前者只调越界策略，后者只增映射产物）。

### 4.3 内存表达式的 NASM 口径（TC-109 顺带校准）

`struc` 成员把「常量 + 符号 + 寄存器」的混合表达式推到极限，四处的 NASM 行为与直觉不同，全部按实测改写，并在矩阵里各有一条用例：

- **括号只是分组**（`asm/eval.c` 的 `expr6` 里 `case '('` 直接返回内层）。`(eax - 16)` 与 `eax - 16` 等价；但 `a - (b + 4)` ≠ `a - b + 4`，减号后面的括号组必须**递归分配**而不是删括号（`[eax - (128 + 4)]` NASM 出 `8D A0 7C FF FF FF`，删括号会错成 `8D 60 84`）。
- **`[dword rdi - 2]` 强制 disp32**：括号内的 `dword` 是**地址尺寸**声明，不是操作数宽度（`lea rdi, [dword rdi - 2]` 即使 -2 装得进 disp8 也发 disp32）。
- **两个无比例寄存器同在时，base = 名字字典序小的那个**。NASM 在 `add_vectors` 里给同类型项相加置 `EAH_SUMMED`（`asm/eval.c`），此后 `parse_mref` 遍历按类型排好序的表达式向量、第一个无比例 GPR 当 base；实测 `[rbx+r9]`→base=r9、`[r10+r8]`→base=r10、`[esi+edi]`→base=edi，与编码号、与 `regs.dat` 的枚举顺序都不一致（`regs.dat` 本身是字母序，所以 64 位下看起来像按枚举序）。`esp`/`rsp` 例外：作不了变址，恒当 base。
- **系数为 0 的项不算引用**：`[tbl + (m - m)]` 里 `(m - m)` 消成 0 之后不应再报「sum of symbol references」（`AS018`）。

### 4.4 `struc` 一族的实现口径与偏离（D8）

实现（`src/lang_asm.c` 的 `asm_struc`/`asm_endstruc`/`asm_istruc`/`asm_at`/ `asm_iend`）：

- 不引「绝对段」，用 `equ` 常量表承载 `NAME` / `NAME.member` / `NAME_size`；`define_label()` 在 `struc` 上下文里改写成 `asm_equ_set(off)`，语法的三个标签分支（`name:`、`.name:`、无冒号局部标签）共用同一个入口。
- `asm_res` 在 `struc` 上下文里只推进偏移计数器，不进任何节。
- `endstruc` 恢复 `a->cur`（进入时具名的节）并定义 `NAME_size`。
- `at`/`iend` 按成员偏移与 `NAME_size` 补零，再交给 `asm_body` 走正常发射。

三处**有意偏离**：

1. **成员名不进符号表**：`-l` 的符号区与 ELF `.symtab` 里没有 `NAME.member`。NASM 用绝对符号表示它们，Tatum 用 equ 常量。节字节不受影响（判据只看 `SHF_ALLOC PROGBITS`），但符号表对比会有差。要补需引入绝对符号类别，属另一张卡的规模。
2. **嵌套 `struc` 拒收（`AS246`）**。NASM 的 `endstruc` 恢复的是**具名的节**，内层 `endstruc` 会把当前空间从绝对段拽回该节，于是外层 `NAME_size` 变成「节偏移 − 0」，
   内层之后写的 `.member` 也落进真实节、且归属仍是内层名字（宏上下文没有 `%pop`）。实测 `struc outer / .x resd 1 /struc inner / .y resd 1 / endstruc / endstruc`：
   `.text` 空时 `outer_size = 0`，`.data` 已有 1 字节时 `outer_size = 1`。这是宏实现的副产物而非可用语义，复刻它等于把 bug 固化，故直接拒收并在矩阵里登记 `gap:struc-nested`（nasm 通过、Tatum 拒收）。
3. **`struc NAME base` 不存在**：见 D8 第 1 条，Tatum 报 `AS244`。

## 5. 判据脚本与防漂移

两个常设脚本，都在 CTest 里（找不到 `nasm` 记 SKIP，不当失败）：

| 脚本 | 用例数 | 判据 | 登记机制 |
| --- | --- | --- | --- |
| `tests/compare_nasm/nasm_syntax_matrix.py` | 2200 条写法 | `-f bin` 产物逐字节相同 | `EXPECT` 表的 `gap:` / `diff:` 标签 |
| `tools/corpus/nasm_syntax_corpus.py` | 语料 71 个 eligible | `-f elf32/elf64` 的 `SHF_ALLOC PROGBITS` 节字节相同 | `KNOWN_GAP`（路径 → 原因） |

两者都刻意做成**防漂移**：缺口补上而登记没改就判失败。`diff:` 这个标签是 TC-109 新加的——它表示「两侧都过但字节不同」，比 `gap:` 更危险，因为它在用户侧静默发生而不是拒收；此前这种偏差无处登记，只能混进 `same` 里假装通过。

矩阵的用例覆盖 D2（词法）、D3（基础伪指令）、D8（`struc` 一族），外加 §4.2 表里的每一项未做项各一条。语料脚本只统计 `nasm` 自己编得过的文件（91 个里 20 个编不过，多为片段或依赖未定义的外部条件）。

## 6. 实现记录

实现分两张卡：TC-108（词法 + 基础伪指令）与 TC-109（`struc` 一族）。代码集中在四个文件：`src/cli.c`（`--syntax`）、`src/lang_lexer.c`（NASM 词法）、`src/lang_asm.c`（本 ADR 的绝大部分语义）、`src/diag_codes.def`（`AS244`–`AS247`）。

### 6.1 与词法相关（D2）

- `LangLexOptions.nasm` 开关；标识符字符表、`;` 行注释、`..@N.name` 整串扫描、`readnum` 的进制前后缀与 `_` 分隔符、`$` 的三义判定。
- 非 ASCII 字节按 NASM 的 ctype 处理（Tatum 模式仍报 `LX004`）。

### 6.2 与伪指令和编码相关（D3）

| 行为 | 落点 | 判据 |
| --- | --- | --- |
| `equ` 常量表 | `asm_equ_find` | 值不产生重定位 |
| `section .n align=` | 属性解析 | 对象格式对齐正确 |
| 裸内存默认 byte / 模式默认宽度 | 形式选择 | `mov [eax],1`=`C6 00 01` |
| 立即数宽度声明（`decl_w`） | `insn_imm_selectable` | `add eax,dword 1`=`83 C0 01`；`push imm` 例外，声明是操作数尺寸（ADR-0214：`push word 1`=`66 6A 01`） |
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
| `struc` 一族（D8） | `asm_struc`/`asm_endstruc`/`asm_istruc`/`asm_at`/`asm_iend` | 语料 71/71；矩阵 `struc*` 5 条逐字节相同 |
| `struc` 上下文的标签与 `res*` | `define_label` / `asm_res`（`struc_depth` 分支） | `resd 1` 只推进偏移、不进节 |
| SUMMED 后的 base/index 归属 | `mem_analyze`（`nconst >= 2` 分支） | `[rbx+r9]`/`[esi+edi]` 与 NASM 同字节 |
| 括号内 `dword` 强制 disp32 | `Operand.addr_force32` | `lea rdi,[dword rdi - 2]` 6 字节 |
| 零系数项不参与引用计数 | `refs_merge` 合并后过滤 | `[tbl + (m - m)]` 不再报 `AS018` |
| 重定位符号口径（本文件定义 → 节符号） | `eval_write` | `global tbl` 的引用与 NASM 同 4 字节 |

### 6.3 覆盖（2026-11-23 TC-109 收口，Debug 二进制）

- 语料 `tests/corpus/libjpeg-turbo-simd`：91 个文件里 nasm 自身编不过 20 个，可独立汇编 71 个，**71 个全部与 NASM 逐字节相同**（`KNOWN_GAP` 已清空；起点 0/71，TC-108 收口时 69/71）。
- 语法矩阵 67 条：NASM 有效 58 条，Tatum **52 条逐字节相同**；余 6 条全部登记（5 条 `gap:`：`default rel`、`global` 于 `-f bin` 的引用口径、`[es:di]`、`incbin`、嵌套 `struc`；1 条 `diff:`：`-f bin` 多节对齐）。
- 默认方言零回归：Debug 与 Release 全量 CTest、`tests/unit_tests.py` 全绿（`TestNasmSyntax` 由 21 条增到 33 条）；五道文档门禁全绿。


### 6.4 顺带纠正的文档

`guide-user-manual.md` §2.2 的 `--frontend` 缺省值仍写 `preproc`（ADR-0072 之后应为 `asm`），本次一并订正。
