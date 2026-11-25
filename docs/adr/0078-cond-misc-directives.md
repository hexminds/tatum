---
title: 条件与杂项指令补齐（`%ifdirective`/`%iffile`/`%note`/`%pragma`/`%line`）
adr_id: ADR-0078
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: true
---

# ADR-0078 条件与杂项指令补齐

- **状态**：Accepted（funnyddq 2026-11-23 在 `TC-114 条件与杂项（推荐）`
  选项上选定；判据沿用 ADR-0074 的「与 nasm 3.02 逐字节相同」。**无破坏性
  变更**：全部是新增指令/新条件种类，既有路径不动，唯一语义改动是
  `%limit(…, reset)` 不再跟随 current（见 D7））
- **日期**：2026-11-23（TC-114）
- **影响范围**：`src/preproc.c`（两张名字表、4 个新条件种类 + 4 个 `%is*()`、
  `%pragma`/`%line`/`%note` 处理、`%!` 引号形态、`%limit` 与 `%rep` 上限修正）、
  `src/preproc.h`（`PP.sane_empty`、`PP.line_off`/`line_inc`/`line_file`/
  `cur_path`）、`src/diag_codes.def`（`PP086`–`PP089`）
- **相关**：ADR-0077（预处理器函数）、ADR-0074（NASM 方言判据）、
  ADR-0070/0063（清单与 `src_file`/`src_line`、行标记）、ADR-0056（诊断码）

## 1. 背景

`nasm_macro_matrix` 剩 24 条 `gap` 里，5.7 / 5.12 / 5.13 / 5.14 共 10 条卡在
同一类原因：这些指令 Tatum 一条都没实现，全落在 `PP070 unknown directive`。
它们彼此无关，却共享一个前提——**判据只能靠实测**，因为手册在某些点上与
3.02 的实际行为不符（见 D2、D8）。

## 2. 决策

### D1 范围收窄：`%ifusable`/`%ifusing` 推迟到 TC-117

计划里本卡包含 `%ifusable`/`%isusable`/`%ifusing`/`%isusing`。实测否决：

- NASM 的标准宏包是**编进二进制的**（安装目录里没有任何 `*.mac`；`-I .`
  指向含 `zz.mac` 的目录，`%ifusable zz` 仍是 0），所以 `%ifusable fp` 只能
  靠内建表回答 1。
- Tatum 目前没有 `%use`。若本卡先答 1，用户按 `%ifusable fp` 放行的代码会在
  紧接着的 `%use fp` 上失败——**谎报能力**；若答 0，则与 NASM 字节不同，
  在矩阵里变成 `diff:`（比 `gap:` 更危险的静默差异）。
- 两条路都不可接受，故这两个谓词与 `%use` 一起在 TC-117 落地。

### D2 `%ifdirective` 回答的是 **Tatum 的能力**，不是 NASM 的表

手册 5.7.10 的定义是「当前版本 NASM 支持的预处理器指令 / 汇编指令 /
伪指令」。对 Tatum 就是「Tatum 支持的名字」。照抄 NASM 的表会让
`%ifdirective incbin` 返回 1 而 `incbin` 随后报 `AS121`——正是该指令要
避免的失败模式。

两张表的同步源：

| 表 | 同步源 |
| --- | --- |
| 预处理器指令（带 `%`） | `pp_directive_depth()` 的分派链、`COND_DIRS[]`、`exec_line()` 的 `%macro`/`%imacro`/`%rmacro`/`%irmacro`/`%rep` 分支、`strip_dnl()` 的 `%dnl` |
| 汇编伪指令（裸名） | `lang_asm.c` 的 `asm_body()` 分派链；`equ` 单独列出（它是 `name equ expr` 的第二个记号，不在分派链里） |

**参数只看第一个记号**，多余记号静默忽略（实测 `%ifdirective %define x` → 1，
`%ifdirective x %define` → 0，两者都无告警）。引号字符串先解码再判
（`%ifdirective "%ifndef"` 与 `%ifdirective %ifndef` 等价）。手册说有
`[db]` 方括号形式，**实测 3.02 不认**（`%ifdirective [bits]` → 0），故不做。

与 NASM 3.02 的已知差异（照 Tatum 表回答的必然结果，逐条实测）：

| 名字 | Tatum | NASM 3.02 | 原因 |
| --- | --- | --- | --- |
| `align`、`struc`、`endstruc`、`istruc`、`at`、`iend` | 1 | 0 | NASM 里是 stdmac 宏，不是伪指令 |
| `double` | 1 | 0 | NASM 的 `double` 是 `dq` 的别名宏 |
| `type` | 1 | 0 | NASM 的 `type` 只在 obj 格式下存在 |
| `times` | 0 | 0 | 两边都当语句前缀，不算伪指令 |
| `dt`、`do`、`dy`、`dz`、`rest`、`reso`、`resy`、`resz` | 0 | 1 | Tatum 未实现这些宽度 |
| `incbin`、`sectalign`、`default`、`common`、`absolute`、`static`、`segment`、`import` | 0 | 1 | Tatum 未实现 |
| `%use` | 0 | 1 | Tatum 未实现 `%use`（TC-117） |

### D3 `%iffile` 只按给定路径找，不搜索 include 路径

手册 5.7.12 明说「The include path is *not* searched」，实测一致。实参**必须
是引号字符串**（三种引号都认，裸词报 `%iffile' expects a file name`）；
多余记号告警 `PP089` 后被忽略；目录不算文件（`%iffile "sub/"` → 0）。

### D4 `%note` 只进清单

手册 5.12：`%note` 只往清单里写一行，控制台与错误输出都没有。实测：不给
`-l` 时完全无输出；消息不加引号时单行宏会被展开（`%note val is W` →
`note: val is 42`）。

Tatum 的实现：消息走与 `%error`/`%warning` **同一条渲染路径**（宏展开 +
`pp_render`），然后追加到 `pp->listing`——即 `-l` 且前端为 `preproc` 时的
预处理清单。整个消息恰好是一个字符串常量时按字符串语义取文本（NASM 的
清单里是 `note: plain` 而不是 `note: "plain"`）。汇编清单（`asm`/`lang` 前端的 `-l`）不渲染 note 行：那份清单由
`lang_asm.c` 从 IR 逐语句生成，PP 与它之间没有通道，为一条装饰性输出开
IR 侧信道不值当。**记为已知偏离**，将来若要补，走 `LangAsmOptions` 加一条
note 表。

### D5 `%pragma` 的未知命名空间一律静默忽略

手册 5.13 明确「an unknown `%pragma` directive is not an error」（实测
`%pragma nosuchns ns`、`%pragma ignore whatever` 都没有任何输出）。这与
Tatum 其它「未知即报错」的口径相反，但照抄——`%pragma` 的定位就是
**前向兼容的开关面**。

已实现的命名空间：

| 命名空间 | 行为 |
| --- | --- |
| `ignore` | 无条件忽略 |
| `preproc` | `sane_empty_expansion` 只记账，不改行为（见下） |
| `limit` | `<键> <值>` 设置当前值；键只认 `rep`/`macro-levels`/`include`，未知键静默忽略；值非十进制整数报 `PP088` |
| 其它（`asm`/`list`/`output`/`debug`/格式名…） | 接受并忽略 |

`%pragma preproc sane_empty_expansion` 在 NASM 里只关掉「无花括号空实参」的
历史兼容告警（实测：同一份源码加不加它，字节完全一致，只少一条
`pp-macro-params-legacy` 警告）。Tatum 的多行宏实参切分（ADR-0076）只有一种
口径、也不发那条告警，故该 pragma 只记账。

### D6 `%line n[+m] [file]` 只影响报告

`n` 是 `%line` **自己这一行**的行号，其后每行加 `m`（缺省 1）；实测
`%line 100+2` 让第 3、4、5 行报 102/104/106，`%line 0` 合法（报 1/2/…）。
文件名可为引号串，之后的内容忽略（手册明说）。`+5` 这种只有增量没有基数的
写法报错（`%line' expects a line number` → 本实现 `PP086`）。

实现是 `PP` 上的三个字段（`line_off`/`line_inc`/`line_file`）：报告行号 =
物理行号 + `line_off`，偏移每行加 `line_inc - 1`；`pp_do_stream()` 进出时
清零与还原，所以 `%include` 进新文件自然重置——条件块不跨文件，`%line` 的
作用域同理。另加 `PP.cur_path`：**`%include` 的相对搜索仍按真实文件路径**，
不跟着 `%line` 的显示名走。

一个已知边界：汇编清单（`asm` 前端的 `-l`）会按 `%line` 显示新行号与新
文件名（实测 `; source fake.asm` + `8`），但 **`asm` 前端的诊断行号仍不受
`%line` 影响**——那条路径按中间流行号报错，就是 BUG-025（`LangSrcMap` 只给
清单用、诊断出口不查表）。修 BUG-025 时 `%line` 会自动补齐到诊断上，本卡
不去动它。

### D7 `%limit` 的 current/reset 分开，maximum 改为 4294967295

TC-113 时没有 `%pragma limit`，`current` 与 `reset` 同值。实测 NASM：

```
%pragma limit rep 3
%limit(rep)            → 3
%limit(rep,reset)      → 1000000     ← 回到编译期默认，不是当前值
%limit(rep,maximum)    → 4294967295  ← 不是 INT64_MAX
```

故 `current` 读活动值，`reset`/`default` 都读编译期默认，`maximum` 改为
`0xffffffff`。`%pragma limit rep 0` 表示**无上限**（实测 `%rep 2` 通过），
故 `%rep` 的校验改成「上限为 0 时不比较」。

### D8 `%!` 后面可以跟引号字符串，没有 `{}` 形态

手册 5.7.13 提到「变量名含非标识符字符时必须写成引号串」，指向 5.14.2。
实测 `%!"TATUM.X"` 与 `%!'TATUM.X'` 都被当作变量名解析，而 `%!{TATUM.X}`
被**原样输出**后在表达式层报错——3.02 没有花括号形态。故本卡落地的是
「`%!` + 引号串」，并纠正 roadmap/比对报告里 `%!{...}` 的措辞。

### D9 新增诊断码

| 码 | 级别 | 含义 |
| --- | --- | --- |
| `PP086` | error | `%line` 的行号不是十进制整数 |
| `PP087` | error | `%iffile`/`%isnfile` 的实参不是引号字符串 |
| `PP088` | error | `%pragma limit` 的值不是十进制整数 |
| `PP089` | warning | `%iffile`/`%isfile` 的多余实参被忽略 |

## 3. 后果

- 5.7 节 `ifdirective`/`iffile`、5.12 `note`、5.13 三条 `pragma`、5.14
  `line-directive` 共 **7 条**转 `same`；`ifusable`/`ifusing` 留给 TC-117。
- 宏矩阵 155 条 117 same / 13 diff / 24 gap / 1 nasm_err → **161 条
  129 same / 13 diff / 17 gap / 2 nasm_err**，新增 6 条钉口径的用例
  （`ifdirective-bare`、`iffile-quotes`、`pragma-limit-enforced`、
  `pragma-limit-zero`、`pragma-unknown`、`line-inc-name`）。
- `%limit(rep,maximum)` 由 `INT64_MAX` 改为 `4294967295`：这是**唯一**的
  可见行为变化，方向是向 NASM 靠拢。
- 风险点：名字表与分派链会漂移（两张表手工同步）。缓解：`%ifdirective` 的
  单元测试对每类名字各钉一条，且报告里记着两表的同步源。
