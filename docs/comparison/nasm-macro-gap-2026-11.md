---
title: NASM 宏与预处理器能力差距（2026-11）
doc_id: COMPARE-NASM-MACRO-GAP
version: 0.11
status: Draft
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: false
---

# NASM 宏与预处理器能力差距（2026-11）

> **非权威报告。** 本文件是某一时点的取证快照，回答「当时量到了什么、凭什么
> 这么判」。当前行为以 `syntax-v0.1.md`、`macro-system.md`、代码与 `tests/`
> 为准；落地方案见 [`../plan/roadmap.md`](../plan/roadmap.md) §12 的 P16。
> 数字会随实现漂移，正文不含回归计数。

## 1. 一句话结论

按 NASM 3.02 手册第 5 章（预处理器）、第 6 章（标准宏）、第 7 章（标准宏包）
逐条建了**探针**（2026-11-23 已转正为 CTest 用例 `nasm_macro_matrix`，见 §2），
`--syntax=nasm` 下与 `nasm -f bin` 对比。下表是八个快照：**建档时**（130 条）、
**TC-111 后**（136 条）、**TC-112 后**（142 条）、**TC-113 后**（155 条）、
**TC-114 后**（161 条）、**TC-115 后**（172 条）、**TC-116 后**（176 条）、
**TC-117 后**（186 条）：

| 判定 | 建档时 | TC-111 | TC-112 | TC-113 | TC-114 后 | TC-115 后 | TC-116 后 | TC-117 后 | 含义 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| `same` | 38 | 63 | 77 | 117 | 129 | 146 | 166 | **183** | 两侧都过且逐字节相同 |
| `bytes_diff` | 18 | 13 | 13 | 13 | 13 | 13 | 0 | **0** | 两侧都过但**字节不同**（用户侧静默发生） |
| `gap` | 73 | 59 | 51 | 24 | 17 | 11 | 8 | **0** | NASM 过、Tatum 拒收 |
| `nasm_reject` | 1 | 1 | 1 | 1 | 2 | 2 | 2 | **3** | 两侧都拒（用例本身非法） |

TC-111 把**单行宏机制**与**字符串指令**两块清零（5.3 节 31 条 29 same、
5.4 节 7/7 same）。TC-113 把**预处理器函数**整块清零（5.5 节 39 条 39 same），
并顺带清掉 5.3 最后一条 `gap`（`a+` 贪婪形参）与 5.14 的 `%!ENV`。TC-114 把
**条件与杂项**清零（5.7 的 `%ifdirective`/`%iffile`、5.12 `%note`、5.13 三条
`%pragma`、5.14 `%line`），5.7 从 4 gap 降到 2（`%ifusable`/`%ifusing` 依赖
`%use`，随 TC-117）。TC-115 把**上下文栈与栈帧**清零（5.10 12/12、
5.11 7/7）。TC-116 把 **6.x 标准宏整块清零**（17/17 same，13 条静默 `diff`
与 3 条 `gap` 全部转正，另新增 4 条钉值用例），**`bytes_diff` 归零**。
TC-117 把最后 8 条 `gap` 全部转正：`%use`、六个内嵌宏包与能力谓词落地，
并补了 10 条功能用例（只验「包能加载」的用例不算数）。`gap` 与 `bytes_diff`
**双双归零**；新增的 1 条 `nasm_reject` 是未知包负例。

「文档与 NASM 不符」里的 **`struc NAME, base`** 已在 TC-116 修正
（ADR-0080 D6 勘误 ADR-0074 D8），详见 §6.1。

## 2. 取证环境与复跑

| 项 | 值 |
| --- | --- |
| NASM | 3.02（`nasm -v`：compiled on Jun 28 2026） |
| Tatum | 提交 `b77a94b`（TC-109 收口）的 Debug 二进制 |
| 判据产物 | `-f bin`，逐字节比对；不涉及重定位 |
| 取证探针 | [`tools/probes/nasm_macro_compat.py`](../../tools/probes/nasm_macro_compat.py) |
| 门禁用例 | [`tests/compare_nasm/nasm_macro_matrix.py`](../../tests/compare_nasm/nasm_macro_matrix.py)（CTest：`nasm_macro_matrix`） |

```sh
# 取证：报实际类别、不判定、恒退出 0
python tools/probes/nasm_macro_compat.py --tatum build/bin/Debug/tatum.exe
python tools/probes/nasm_macro_compat.py --tatum build/bin/Debug/tatum.exe \
    --sections 5.5 --filter fn-

# 门禁：与 EXPECT 表比对，不符即退出 1
python tests/compare_nasm/nasm_macro_matrix.py --tatum build/bin/Debug/tatum.exe
```

**用例表只有一份**：`nasm_macro_matrix.py` 的 `CASES`（186 条，按手册章节
分组），探针 import 它、换个口径复跑同一张表。判定表 `EXPECT` 也在矩阵里——
探针刻意不判定，这样缺口修好之后可以先看「实际变成什么」再决定改标签。

每条用例独立目录、`-o` 落到临时目录；需要伴生文件（`%include`/`%incbin`）
的用例由用例表自带，需要环境变量的两条由脚本固定 `PROBE_ENV=hi`。

> 2026-11-23 已转正（TC-110）：门禁进 CTest，全部用例按实际类别登记，
> Debug 下 `nasm_macro_matrix` 用时约 4.3 s。后续每卡结束时把对应行从
> `gap:`/`diff:` 删掉（变 `same`），忘了改标签门禁会红。TC-111 一次删掉了
> 19 条登记项（并新增 6 条用例）。

## 3. 判定口径

沿用 ADR-0074 D4 的「逐字节相同」，但探针多分出一档，因为**缺口有两种危险
程度**：

- `gap`（Tatum 报错）是**响亮的失败**：用户立刻知道不支持，能换写法。
- `bytes_diff`（两侧都过、字节不同）是**静默的错**：源码里 `%?` 原样落进产物，
  汇编器一声不响。本报告把 `bytes_diff` 全部列在 §7，它们优先修。

`nasm_reject` 表示用例写错或该写法本就非法——这类不算缺口，但要确认「Tatum
也拒」才算行为一致（本批 1 条：`%define F` 与 `%define F(x)` 同名混用，NASM
报 `pp-macro-def-param-single`，Tatum 报未定义符号，**报错时机不同**，见 §6.3）。

## 4. 总账（按手册章节）

> 下表是**建档时**（130 条）的快照。TC-111 收口后 5.3 变 31 条 / 29 same /
> 0 diff / 1 gap、5.4 变 7 条 / 7 same、5.7 变 9 条 / 5 same。TC-112 后
> 5.6 变 25 条 / 25 same。TC-113 后 5.5 变 39 条 / 39 same、5.3 变
> 31 条 / 31 same、5.14 变 2 条 / 1 same / 1 gap。**TC-114 后 5.7 变 11 条 /
> 9 same / 2 gap、5.12 1 条 / 1 same、5.13 变 6 条 / 5 same / 1 nasm_err、
> 5.14 变 3 条 / 3 same**（新增 6 条钉口径的用例、删 7 条登记项）。**TC-115
> 后 5.10 变 12 条 / 12 same、5.11 变 7 条 / 7 same**（新增 11 条钉口径的
> 用例、删 6 条登记项）。**TC-116 后 6.x 变 21 条 / 21 same**（新增 4 条
> 钉值用例、删 16 条登记项）；**TC-117 后 7.x 变 14 条 / 14 same**（六包
> 加载 + 六包功能 + 包宏名 + 未知包负例），5.7 变 13 条 / 13 same，合计
> **186 条 183 same / 0 diff / 0 gap / 3 nasm_err**，`diff` 与 `gap` 均归零。
> 逐条现状以
> `nasm_macro_matrix.py` 的 `CASES` + `EXPECT` 为准（本报告是快照，
> 不当真相）。

| 章节 | 主题 | 用例 | same | gap | diff | reject |
| --- | --- | --- | --- | --- | --- | --- |
| 5.1 | 展开次序（续行、注释折叠） | 2 | 2 | 0 | 0 | 0 |
| 5.3 | 单行宏 | 27 | 10 | 12 | 4 | 1 |
| 5.4 | 字符串操作指令 | 7 | 3 | 3 | 1 | 0 |
| 5.5 | 预处理器函数 | 26 | 1 | 25 | 0 | 0 |
| 5.6 | 多行宏参数规格 | 19 | 11 | 8 | 0 | 0 |
| 5.7 | 条件汇编 | 7 | 3 | 4 | 0 | 0 |
| 5.8 | `%rep` | 2 | 2 | 0 | 0 | 0 |
| 5.9 | 文件与依赖 | 3 | 3 | 0 | 0 | 0 |
| 5.10 | 上下文栈 | 6 | 2 | 4 | 0 | 0 |
| 5.11 | 栈帧指令 | 2 | 0 | 2 | 0 | 0 |
| 5.12 | 用户诊断 | 1 | 0 | 1 | 0 | 0 |
| 5.13 | `%pragma` | 3 | 0 | 3 | 0 | 0 |
| 5.14 | `%line` / `%!ENV` | 2 | 0 | 2 | 0 | 0 |
| 6 | 标准宏（TC-116 后） | 21 | 21 | 0 | 0 | 0 |
| 7 | 标准宏包 | 6 | 0 | 6 | 0 | 0 |

先说**已经稳的**（不必再动）：续行与注释折叠、`%define`/`%xdefine` 的基本形态
与 `!`/`&` 修饰符、`%assign`/`%undef`、`%defstr`/`%deftok`、`%+` 连接、
`%rep`（含嵌套与 `%exitrep`）、`%include`/`%pathsearch`/`%depend`、
`%macro` 重载与 `%%label`、默认参数 `%macro d 1-2 9`、`%0`/`%00`、
`%rotate`（含负值）、`%1%2` 参数连接、`.nolist`、`%unmacro`、`%exitmacro`、
条件汇编全部既有变体（`%if`/`%ifdef`/`%ifidn(i)`/`%ifnum`/`%ifstr`/`%iftoken`/
`%ifempty`/`%ifctx`/`%ifenv`/`%ifmacro` 加 `%elif*`）、`%push`/`%pop`/`%repl`、
`align N, db 0x90`、`%str()` 函数。

## 5. 逐块缺口

### 5.1 单行宏机制（5.3，16 条）

> **2026-11-23 已收口（TC-111 / ADR-0075）**：本表 12 条 `gap` + 4 条 `diff`
> 全部转 `same`（`=expr` 由表达式层面的 `=` 比较解决，`a+` 仍缺，卡在
> `%count`）。保留原表作为建档快照。

| 特性 | NASM | Tatum 现状 | 判定 |
| --- | --- | --- | --- |
| 参数修饰符 `=expr`（展开后求值） | `%define V(a) a=1+2` → `3` | `AS…PA006 unexpected token '='` | gap |
| 参数修饰符 `+`（贪婪） | `%define G(a+)` 收全部实参 | `PP018 expected ',' or ')'` | gap |
| `%[...]` 宏间接引用 | 先展开再拼接，`%[foo_%[name]]` | 原样残留 → `PA002` | gap |
| `%?`（调用时的宏名） | 单行/多行宏体内都展开 | 原样输出 `%?` | **diff** |
| `%??`（声明时的名字） | 同上 | 原样输出 `%??` | **diff** |
| `%*?` / `%*??` | 同上（2.15.04 起） | 原样输出 | **diff** |
| `%defalias` / `%idefalias` / `%undefalias` / `%aliases off` / `%ifdefalias` | 宏别名（可指向已删宏） | `PP070 unknown directive` | gap |
| `%,` 条件逗号 | 后随展开非空才出逗号 | `PA002` | gap |
| `%clear`（含 `%clear defalias`） | 清空宏表 | `PP070` | gap |
| `%idefstr` / `%ideftok` | `i` 变体 | `PP070` | gap |

`!`（不剥空白）与 `&`（转字符串）**已实现且逐字节相同**——`%define S(a) %str(a!)`
与 `%str(a&)` 两条实测一致。注意 `macro-system.md` §9 把「单行宏体内 `%?` 无
特殊含义」写成设计限制，但 NASM 支持，且现状是**静默错字节**，见 §6.2。

### 5.2 字符串指令（5.4，4 条）

> **2026-11-23 已收口（TC-111）**：逗号可选、缺省长度 1、负长度、`start ≤ 0`
> 当 1、越界空串全部对齐 NASM，5.4 现在 7/7 `same`。

| 特性 | NASM | Tatum 现状 | 判定 |
| --- | --- | --- | --- |
| `%strcat`/`%substr` 的逗号**可选** | `%strcat s "ab" "cd"` 合法 | `PP058`/`PP060` 要求逗号 | gap（严格） |
| `%substr` 缺省长度 | 指令版缺省 **1**（`"abcdef", 3` → `"c"`） | 取「到末尾」→ `"cdef"` | **diff** |
| `%substr` 负长度 | `-2` = 到倒数第二字符之前 | `PP065 negative length` | gap |

带逗号的写法（`%substr s "abcdef", 2, 3`）两侧一致，所以这不是「没实现」，
是**参数切分口径**与 NASM 不同。

### 5.3 预处理器函数（5.5，25 条）

> **2026-11-23 已收口（TC-113 / ADR-0077）**：本表 25 条 `gap` 全部转
> `same`，5.5 节现在 39 条 39 `same`。除了 25 个函数本身，本卡还量出并修掉
> 三处**静默**偏差：`%map` 依赖的 `%define f(&x)` 形参修饰符（`&` 是「转
> 引号字符串」不是「要求展开」）、`%ifnum` 不认 `+`/`-` 号、以及不实现
> `%!NAME` 会让 `%strlen(%!X)` 把名字当文本数长度。保留原表作为建档快照。

手册 5.5 列了 26 个函数（NASM 2.16 起）。建档时 Tatum **只实现了 `%str()`**，
其余 25 个全部落在表达式解析器的 `PA002`：

- **数值/转换**：`%abs` `%eval` `%hex` `%num` `%chr` `%ord`
- **字符串**：`%strlen` `%substr` `%strcat` `%hs2b` `%b2hs` `%tok`
- **列表**：`%count` `%sel` `%find` `%findi` `%map` `%cond` `%null` `%selbits`
- **环境/文件**：`%env` `%pathsearch` `%realpath` `%depend` `%limit`
- **谓词族 `%is*()`**：`%isdef` `%isid` `%isnum` `%isstr` `%istoken` `%isempty`
  `%isctx` `%isenv` `%ismacro` `%isidn` …（建档时报 `EX008 unexpected token`）

注意这是**两套东西**：`%strlen`/`%substr`/`%strcat` 既有**指令形式**（5.4，已实
现），又有**函数形式**（5.5），两者的缺省参数不同（`%substr()` 缺省长度是
`-1`，指令版是 `1`）。

### 5.4 多行宏参数规格（5.6，8 条）

> **2026-11-23 已收口（TC-112 / ADR-0076）**：本表 8 条 `gap` 全部转
> `same`。另外量出一处矩阵没覆盖的偏差——带默认值时 `%0` 的口径
> 是「补齐后个数」，Tatum 原先是「传入个数」——一并改掉，5.6 节现在
> 25 条 25 `same`。保留原表作为建档快照。

| 特性 | NASM | Tatum 现状 | 判定 |
| --- | --- | --- | --- |
| 贪婪参数 `%macro g 1+` | 多余实参连逗号并入末位 | `PP015` | gap |
| 参数范围 `%{x:y}` | 支持反序 `%{3:2}`、负数 `%{-1:-1}` | `PA002` | gap |
| 上限无穷 `%macro d 1-* 9` | `*` = 无上限 | `PP012`（只认 `MIN-MAX`） | gap |
| 条件码参数 `%+1` / `%-1` | 校验 / 取反条件码 | `AS121 'j1'` / `PA002` | gap |

`.nolist`、默认参数、`%0`、`%00`、`%rotate`、`%unmacro`、`%exitmacro` 均已一致。

### 5.5 条件与杂项指令（5.7 / 5.12 / 5.13 / 5.14，16 条）

> **2026-11-23 已收口（TC-114 / ADR-0078）**：除 `%ifusable`/`%ifusing` 外
> 全部转 `same`。TC-113 顺带落地过两项：`%!NAME`（5.14.2，本来会让
> `%strlen(%!X)` 静默错字节）与 `%ifnum` 的正负号口径。

| 特性 | 建档时 | 现在 |
| --- | --- | --- |
| `%ifdirective`（测指令/伪指令是否存在） | `PP070` | `same`（回答 Tatum 自己的能力，见 ADR-0078 D2） |
| `%iffile`（文件可读） | `PP070` | `same`（必须引号串、不搜 include 路径） |
| `%ifusable` / `%ifusing`（宏包可用/已用） | `PP070` | `same`（TC-117：`usable` 看包表、`using` 看加载状态） |
| `%note`（只进清单文件） | `PP070` | `same`（只进预处理清单，汇编清单不渲染） |
| `%pragma`（`ignore`/`preproc`/`limit`/`asm`/`list`/`output`…） | `PP070` | `same`（未知命名空间静默；`limit` 生效） |
| `%line n[+m] [file]` | `PP070` | `same`（只改报告） |
| `%is*()` 的对应项（`%isdirective`/`%isfile`/…） | `PA002` | `same`（另加 4 条函数形态） |
| `%!ENV`（读环境变量） | `PA002` | `same`，并支持引号串变量名（`%!"A.B"`） |

`%ifdirective` 与 NASM 的差异**不是缺口**：它回答的是「本实现支持什么」，
所以 `align`/`struc` 族 Tatum 答 1（NASM 答 0，那边是 stdmac 宏）、
`%use` 从 TC-117 起答 1（两边一致），`dt`/`incbin` 仍答 0（未实现）。
完整对照表在 ADR-0078 D2（该表的 `%use` 行是当时快照）。

### 5.6 上下文栈与栈帧（5.10 / 5.11，6 条，TC-115 已清零）

`%push`/`%pop`/`%repl`/`%ifctx` 早在 P4 就在，但**上下文局部名字**一直缺，
于是这组指令只能当「给 `%ifctx` 打标签」用。TC-115 补齐后（ADR-0079）：

| 特性 | TC-115 前 | TC-115 后 |
| --- | --- | --- |
| `%$name` 上下文局部标签 | `PP070 unknown directive '%$val'` | 标识符 `..@<序号>.val`（12/12 `same`） |
| `%$$name` 外层上下文名 | `PP070` | 按 `$` 个数上溯 N 层 |
| `%define %$localmac` / `%assign %$x` | `PP008` | 落到本层命名空间，**大小写敏感** |
| `%pop name`（名字不匹配报错） | `PP045 %pop takes no arguments` | 大小写不敏感比较，不匹配**不弹栈**（`PP092`） |
| `%stacksize` / `%arg` / `%local NAME:SIZE` | `PP070` / `PP008` | 照抄 NASM 的 `case PP_STACKSIZE/PP_ARG/PP_LOCAL` |

保留一条**有意偏离**：`%local foo`（无冒号）在 NASM 3.02 是语法错（宏局部
标签只认 `%%foo`），Tatum 仍按宏局部标签处理；带冒号的 `%local t:dword`
才是 TASM 局部变量。另外 `%local` 只认 `%assign` 形态的 `%$localsize`
（NASM 会展开再求值，`%define %$localsize 8` 也能用），报 `PP097`。

### 5.7 标准宏（第 6 章，21 条；TC-116 已清零）

建档时 13 个矩阵用例全部走 `%ifdef` 的假分支，**静默错字节**（不是报错）：
Tatum 只有自有方言的 `__FILE__`、`__LINE__`、`__COUNTER__`，都不带
`__?…?__` 拼写。TC-116 实现了 27 个名字（13 个矩阵名 + 日期/UTC 变体、
`PTR`、`LIST_OPTIONS_DEFAULT`、版本细分、`SECTALIGN_ALIGN_UPDATES_SECTION`），
并新增 `__?FILE?__`/`OUTPUT_FORMAT`/`SECT`/数值族的钉值用例。

有意偏离（都记在 ADR-0080 §4）：`-E` 下 Tatum 的 `BITS`/`PTR` 反映 `[bits]`
而 NASM 恒 16；`FILE` 用反引号串（`db` 字节同，`%defstr` 文本不同）；
版本族报**方言兼容级别 3.02**而非 Tatum 自身版本；`NASM_LIMITS` 与 `%limit`
同源报 Tatum 自己的极限名；不支持 `[default]`，`DEFAULT` 恒报默认串。

另三项也已转正：

| 特性 | NASM 3.02 | Tatum（TC-116 后） |
| --- | --- | --- |
| `struc NAME, base` | 宏签名 `1-2`，第二参数必须带逗号 | 同；成员偏移 = base + 累加，`pt_size` = 4 |
| `alignb N` | 等价 `resb` 补齐，填 0 | 同；struc 内只推进绝对偏移 |
| `sectalign N`（含 `on`/`off`） | 单调改节对齐；`on/off` 是宏开关 | 同；非法值报 `AS248` |

`align N, db 0x90` 仍一致。

### 5.8 标准宏包（第 7 章，TC-117 已清零）

建档时 `%use` 未实现（`PP070`），六个包全部不可用：`altreg`（别名寄存器）、
`smartalign`（更聪明的 `ALIGN` + `ALIGNMODE`）、`fp`（`float8/16/32/64`、
`Inf`/`NaN`/`bf16`）、`ifunc`（`ilog2*`）、`masm`（`PTR`/`SEGMENT`/`PROC`/
`TBYTE`/`FLAT`/`OFFSET`）、`vtern`（`VPTERNLOG` 立即数助手）。

**2026-11-23 已修（TC-117 / ADR-0081）**：六个包编进二进制，按 NASM 的包名
查表加载；能力谓词按包表/加载状态判定。7.x 现有 14 条用例：6 条加载、
6 条功能、1 条 `__?USE…?__` 宏名探测、1 条未知包负例，全部与 NASM 一致。
落地时还顺带补了三处前置缺口——相邻 `%[...]` 粘贴、预处理器里的 `$`/`$$`
替换、`..@N.name` 局部标号在 Tatum 方言的整记号扫描（§2.4 / D9–D11）。

## 6. 三处「文档与实现不符」

### 6.1 `struc NAME, base`：手册与 ADR 冲突，ADR 错

- 手册 6.14.1：「`STRUC` 接受 1 或 2 个参数……第二个（可选）是结构的**基础
  偏移量**」，例子 `struc mytype, -40`。
- NASM 3.02 实测：`struc pt, -40` + `.x resd 1` → `pt`/`pt.x` 都是 **-40**、
  `pt_size` = 4，`nasm -e` 展开是 `[absolute -40]` + `pt:`。
- ADR-0074 D8 与 TC-109 卡写的是「`struc` 只收一个参数（`%imacro struc 1`，
  `%1` 贪婪）」。这个结论是从**无逗号写法** `struc p 4` 的失败推出来的，
  结论本身错。

影响：矩阵用例 `struc-with-base` 用的是 `struc p 4`（无逗号），两侧都拒——
**用例合法，但它掩盖了「有逗号形式也没实现」这一个缺口**。
**2026-11-23 已修（TC-116 / ADR-0080 D6）**：`struc NAME, <expr>` 落地，
无逗号形式仍拒；ADR-0074 D8 由 ADR-0080 勘误。

### 6.2 `%?`/`%??` 在单行宏体里：设计限制与 NASM 行为相反（已勘误）

`macro-system.md` §9 写「`%?`/`%??`/`%00` 只在多行宏体中有特殊含义」，但 NASM
5.3.5 明确它们在任何宏体内都有效（`%?` = 调用时宏名、`%??` = 声明时名字，
大小写不敏感宏下两者可不同）。建档时现状是**原样输出**，属静默错字节。
**2026-11-23 已修（TC-111）**：单行宏体里按「调用拼写 / 声明拼写」展开，
`%*?`/`%*??` 同义；`macro-system.md` §9 那条限制已勘误为「仅 `%00` 仍限
多行宏」。

### 6.3 三处小口径差异

- `%define F` 与 `%define F(x)` 同名混用：NASM 在**定义时**报
  `pp-macro-def-param-single`，Tatum 在**使用时**报未定义符号。两者都失败，
  但诊断时机与码不同，登记为「已一致，不一致的只是报错位置」。
- `%substr` 缺省长度：见 §5.2（指令版 1 / 函数版 -1，Tatum 曾统一取「到末尾」）。
  **已修（TC-111）**：指令版按 1；函数版仍属 TC-113。
- `%strcat`/`%substr` 逗号：见 §5.2。**已修（TC-111）**。

### 6.4 三处未进矩阵的对齐差异（TC-112 量出）

写 TC-112 的卡时对拍发现，另有三处差异**不在 142 条用例覆盖范围内**，
按「登记而不假装没有」处理，暂不修：

| 差异 | NASM 3.02 | Tatum | 影响面 |
| --- | --- | --- | --- |
| 多行宏调用的**尾随空实参** | 丢弃并告警（`dropping trailing empty parameter`）：`r 1,` 是 **1** 个实参 | 保留空实参 → `%0` 差 1 | 只在写尾随逗号的调用上；会连带 `%{A:B}` 越界判定 |
| `%unmacro`/`%unimacro` 的计数 | 按 `min-max` 定位具体重载，签名不匹配则什么都不删（静默） | 按名删**全部**重载，未命中告警 | 同名多重载时删多了 |
| `%macro d 1 9`（精确形参后跟默认值） | 接受并告警 `too many default macro parameters`（默认值无效） | 报 `PP015` 拒绝 | 只在写错规格时；NASM 是告警、Tatum 是错误 |

前两条属于「调用侧/删除侧」的语义，改动面比参数规格大（要动 `split_args`
与 `ms_remove` 的契约），留到后续卡；第三条若要改，得给 `PP015` 找到新的
使用点（删码会破坏「前缀内无空洞」）。

## 6.5 三处矩阵没覆盖的静默差异（TC-113 量出）

写 TC-113 的对拍用例时撞出来的，都不在原 130 条探针里，且都是「两侧都过、
结果不同」这一类：

| 差异 | NASM 3.02 | Tatum（修前） | 结论 |
| --- | --- | --- | --- |
| `%define f(&x)` 的 `&` | 实参**展开后转引号字符串**（已是字符串则再引一次），`&&` 不重复引 | `PP017` 拒绝形参列表 | 修（ADR-0077 D9）：手册 5.5.14 的 `%map` 例子就靠它，按「只是要求展开」实现会静默出数值而不是字符串 |
| `%ifnum -12` / `%isnum(-12)` | `1`（手册 5.7.7：可带 `+`/`-` 号的整数常量） | `0`（`-12` 是 `-` + `12` 两个记号，`CA_NUM` 要求恰好一个） | 修（ADR-0077 D11）：`%if`/`%elif`/`%isnum` 三条路径同时受益 |
| `%strlen(%!PROBE_ENV)` | `2`（`%!NAME` 取环境变量值并切记号） | TC-113 前是 `PA002`（响亮），实现 `%strlen` 后变成把 `%!PROBE_ENV` 当文本数出 `11`（**静默**） | 修（ADR-0077 D12）：落地 `%!NAME` 基本形态，`%!{...}` 留给 TC-114 |

第二条尤其值得记：**它一直是对的假象**——矩阵里没有带符号的 `%ifnum` 用例，
单测也没有，于是「`%ifnum` 已支持」这个结论在 2026-11-23 之前从未被验证过。

## 7. 为什么先修 `bytes_diff`

18 条 `bytes_diff` 里 13 条是标准宏（TC-111 修掉 4 条 `%?` 族与 1 条 `%substr` 后，只剩这 13 条；**TC-116 已清零**）（`%ifdef __?LINE?__` 走到假分支——因为
宏不存在，不报错，**静默换分支**），4 条是 `%?`/`%??`/`%*?`/`%*??`（拼进产物
的字节是 `%?` 三个字符），1 条是 `%substr` 缺省长度。

这类问题的共同点：**用户拿不到任何信号**。而 `gap` 至少会红。所以批次顺序上
把「先建矩阵把 91 条钉成登记项」放在最前（TC-110），单行宏机制紧随
（TC-111），而不是从体量最大的预处理器函数开刀。

## 8. 开发计划

八张卡，一张一提交，验收统一为「宏矩阵对应行由 `gap:`/`diff:` 转 `same`」。
卡号连续、不复用；每卡开工前按 `process/definition-of-ready.md` 就绪。

| 卡 | 范围 | 手册 | 依赖 | 主要落点 |
| --- | --- | --- | --- | --- |
| **TC-110** | **宏矩阵转正**（**已完成 2026-11-23**）：`tests/compare_nasm/nasm_macro_matrix.py` 带 `EXPECT` 表与 `--filter`/`--sections`，注册 CTest `nasm_macro_matrix`，91 条缺口逐条登记为 `gap:`/`diff:`；探针改为复用同一张用例表 | — | 无 | `tests/compare_nasm/`、`tests/test-cases.cmake` |
| **TC-111** | 单行宏机制（**已完成 2026-11-23**）：`%[...]`、`%?`/`%??`/`%*?`/`%*??`、`%,`、`%clear`、`%defalias` 家族、`%idefstr`/`%ideftok`、`=`/`<>` 比较、`%strcat`/`%substr` 的逗号与缺省/负长度、`f()` 一空实参。`a+` 贪婪修饰符转 TC-112（其矩阵用例卡在 `%count`，属 TC-113） | 5.3、5.4 | 110 | `src/preproc.c`、`src/macro.c`、`src/expr.c`、`src/lang_parser.c` |
| **TC-112** | 多行宏参数规格（**已完成 2026-11-23**）：`1+` 贪婪、`1-*` 无上界、`%{A:B}`/`%{A}` 范围、`%+N`/`%-N` 条件码、`%unimacro`，并修正默认值补齐下的 `%0` 口径（破坏性）。5.6 节 25 条 25 same | 5.6 | 111 | `src/preproc.c`、`src/preproc.h`、`src/macro.{h,c}` |
| **TC-113** | 预处理器函数（**已完成 2026-11-23**）：25 个函数 + `%is*()` 谓词族（`%eval`/`%hex`/`%num`/`%str`/`%chr`/`%ord`/`%abs`/`%count`/`%sel`/`%find`/`%map`/`%cond`/`%null`/`%selbits`/`%substr()`/`%strlen()`/`%strcat()`/`%hs2b`/`%b2hs`/`%tok`/`%env`/`%pathsearch`/`%realpath`/`%depend`/`%limit`）。5.5 节 39 条 39 same | 5.5 | 111 | `src/preproc.c`（新函数分派表） |
| **TC-114** | 条件与杂项（**已完成 2026-11-23**）：`%ifdirective`/`%iffile` 及 `%is*()` 对应项、`%note`、`%pragma`（含 `limit`）、`%line`、`%!` 引号形态。**`%ifusable`/`%ifusing` 移交 TC-117**（没有 `%use` 时答 1 是谎报能力、答 0 是静默 diff，ADR-0078 D1） | 5.7、5.12–5.14 | 110 | `src/preproc.c` |
| **TC-115** | **已完成**（ADR-0079）：`%$`/`%$$` 标签与宏、`%pop name`、匿名上下文、`%stacksize`/`%arg`/`%local NAME:SIZE` | 5.10、5.11 | 111 | `src/preproc.c` |
| **TC-116** | **已完成**（ADR-0080）：27 个 `__?…?__` + 日期时间族 + **`struc NAME, base` 修正**、`alignb`、`sectalign`；6.x 17/17 same，`diff` 清零 | 6.1–6.15 | 111 | `src/preproc.c`、`src/lang_asm.c`、`src/diag_codes.def` |
| **TC-117** | **已完成（ADR-0081）**：标准宏包（第 7 章）——`%use` + `altreg`/`smartalign`/`fp`/`ifunc`/`masm`/`vtern`，以及**随 `%use` 一起才能成立的 `%ifusable`/`%ifusing`/`%isusable`/`%isusing`**；7.x 14/14、`gap` 归零 | 7.1–7.6 | 112、113、114 | `src/preproc.c`、`src/nasm_use_pkgs.h`、`src/lang_lexer.c` |

### 8.1 各卡的完成判据

除「矩阵行转 `same`」外，每卡都要：

1. `unit_tests.py` 补正例 + 负例（新诊断码要能触发）；
2. 新诊断码进 `diag_codes.def`（`PP…` 继续往后，本文档不预占号）并重生成
   `diagnostics.md`；
3. 默认方言（不带 `--syntax=nasm`）零回归——凡会影响通用路径的改动（如
   `%substr` 缺省长度）必须在 Tatum 方言下保持原语义，或在 ADR 里写明是有意统一；
4. `macro-system.md` 同步（§9 的「已知限制」会随着 `%?`、`%set` 等落地而缩小）；
5. `syntax-v0.1.md` §9.5.3 的「尚未支持」清单逐项划掉。

### 8.2 建议的落地顺序与理由

```
TC-110（判据） → TC-111（静默错字节） → TC-112（多行宏参数，已完成）
      → TC-113（已完成） → TC-114（已完成） → TC-115（已完成） → TC-116（已完成） → TC-117（已完成）
```

- **110 必须最先**：没有 EXPECT 表，后续七卡每改一处都可能把别的行从 `same`
  改成 `diff` 而无人察觉。
- **111 第二**：18 条静默错字节里有 17 条在这一卡。
- **113 可并行**：它只碰函数分派，与 111/112 的宏引擎改动互不重叠；若想缩短
  反馈周期，可与 112 互换。
- **116 里的 `struc` 修正**要单独占一个提交并在 ADR-0074 补勘误——它是**已发布
  结论的否定**，不能混在「新增标准宏」里静默改掉。
- **117 最后**：落地后确认 `fp` 依赖的是 `floatize` 内建 token（本卡随包补齐），
  不是 TC-116 的普通 `__?float32?__`；`smartalign` 依赖相邻 `%[...]` 与
  `$`/`$$` 的预处理期求值；`masm` 里的 `default rel` 只在包加载时被吞掉，
  用户侧仍未实现（§4.2 的原判断保留为历史记录，结论由 ADR-0081 取代）。

## 9. 明确不做与延后

| 项 | 处置 | 理由 |
| --- | --- | --- |
| `%stacksize`/`%arg`/`%local` | **TC-115 已做**（ADR-0079），但只做名字与偏移、不生成代码 | MASM 时代栈帧辅助，真实 NASM 源码里罕见；NASM 自己也不生成 `enter`/`leave` |
| `%map()` 的 `:group` 分组、`%num()` 的 base 2–64 全字符集、`%limit()` 的 `current/reset/default/maximum` | TC-113 先做默认参数，其余按需 | 长尾；先保证带默认参数的形态逐字节相同 |
| `%pragma` 的 `output`/`debug`/其余格式名命名空间 | 只做「未知 pragma 不报错」+ `preproc`/`limit`/`list`/`asm`；Mach-O 的 `subsections_via_symbols` 由 **TC-130 / ADR-0094** 补齐（改头 flags 与跳转短形择优），其余会牵动后端的格式名 pragma（`gprefix` 等）仍不做 | 宏兼容性已与这些命名空间无关；只有确实改产物的 pragma 才值得单独排卡 |
| `__?PASS?__` 的 0/3 取值 | 只做 1/2（预备遍/最终遍） | 手册自己写「尽可能避免使用」；`-M`/`-E` 语义另属前端问题 |
| `masm` 包的 `SEGMENT`/`PROC` 全套 | 只做 `PTR`/`FLAT`/`OFFSET`/`TBYTE`/`END`/`ST(0)` | 段/过程语法是另一套汇编方言，`%use masm` 的定位是「吃机器生成代码」 |

## 10. 失效条件

本报告的结论在下列任一情况发生时作废，需重跑探针重写：

- NASM 升级到 3.03+（`%limit()` 的取值集合、`%ifdirective` 的配平规则都在变）；
- `src/preproc.c` 的函数分派或宏引擎被重构；
- 上表任一张卡落地——那时对应行应已转 `same`，报告只留作历史取证。
