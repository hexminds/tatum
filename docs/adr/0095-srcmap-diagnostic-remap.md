---
title: 诊断位置的源映射（把 lang 阶段的行号换成源行）
adr_id: ADR-0095
version: 1.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: true
---

# ADR-0095 诊断位置的源映射（修 BUG-025）

- **状态**：Accepted（2026-11-25；本轮选项卡片未返回选择，按用户既有约定「卡片未被选 ≠ 拒绝」以**完整实现**推进，范围与下文 D1–D6 一致）
- **日期**：2026-11-25（TC-131）
- **影响范围**：`src/diag.{c,h}`（位置重映射钩子）、`src/lang_ir.{c,h}`
  （标记解析器）、`src/lang_exec.c`（只校验不再建表）、
  `src/lang_run.c`（建表前移 + 装钩子）、`tests/unit_tests.py` 与文档。
- **相关**：BUG-025（`.ai/bug-log.md`）、ADR-0063 D4（`LangSrcMap`）、
  ADR-0064（链串）、ADR-0071 D4（恒发 `%line`）、ADR-0072（默认
  `asm` 前端）、ADR-0057（抑制与统计）

## 1. 背景

默认前端是 `asm`（ADR-0072）：预处理器把展开结果写进内存中间流，中间流
**每行语句前都插一行 `%line <源行> "<文件>" ["<宏>"…]`**（ADR-0071 D4）。
于是中间流的行号大约是源行的两倍。

lang 侧把 `%line` 当位置指令消费（ADR-0063 D4），收进 `LangSrcMap`，
**但只有清单、符号表与 xref 查这张表**（`src/lang_asm.c` 的
`src_line_of()` / `src_in_macro()`），诊断出口一律直接把中间流行号当源行
打印。BUG-025 记录了这一点，当时的判断是「修它要单独一张卡」。

影响面不是边角：`--frontend=asm`（默认）下**所有** lang 阶段诊断的位置都
是错的——`AS…` 257 个码、`PA…` 23 个码、`EX…` 表达式码，以及
`%include` 进来文件的**文件归属**。

## 2. 实测事实（2026-11-25，HEAD `a076e5e`）

四个场景，探针在 `temp/srcmap/`（`ln3.asm`/`q3.asm`/`m.asm`+`inc/sub.asm`/
`mac.asm`）。

| # | 场景 | 源 | 中间流（`-E --line-markers`） | `--frontend=asm` 现状 | 真值 |
| --- | --- | --- | --- | --- | --- |
| 1 | exec（`AS198`） | 3 行，错在第 3 行 | `%line 1`/`section .text`/`%line 2`/`mov ax, bx`/`%line 3`/`mov [eax], 1` | `ln3.asm:6:1` | `ln3.asm:3:1` |
| 2 | parse（`PA011`） | 3 行，`mov eax, [1` 在第 2 行 | 同上形态 | `q3.asm:4:1` | `q3.asm:2:1` |
| 3 | `%include` 内错误 | `m.asm` 3 行，被包含的 `sub.asm` 只有 1 行 | `%line 1 "…/inc/sub.asm"`/`mov [eax], 1`/`%line 2 "…/m.asm"`/… | `m.asm:2:1` | `inc/sub.asm:1:1` |
| 4 | 宏体 | 6 行，宏体在第 2 行、调用在第 5 行 | `%line 5 "…/mac.asm" "m"`/`mov [eax], 1` | `mac.asm:4:5` | 见 §2.2 |

### 2.1 预处理器侧本来就是对的

同一份源、同一个错误，`PP…` 诊断报的是**源行**：

```
$ tatum --frontend=asm -f bin pp1.asm        # 第 3 行是孤立的 %endif
pp1.asm:3: error[PP001]: %endif without matching %if
```

pp 在自己的流里逐行跟着 `src_file/src_line` 走，从来没丢过位置。缺的只有
lang 侧。这也是「只在 `--frontend=asm` 下才看得见」的原因：
`--frontend=lang` 的输入没有标记，表是空的，行号恰好等于源行。

### 2.2 NASM 3.02 的口径：主位置落在**调用行**

```
$ nasm -f bin mac2.asm          # %macro m 0 / nosuchinsn / %endmacro … 第 5 行 m
mac2.asm:5: warning: label `nosuchinsn' alone on a line without a colon …
mac2.asm:2: ... from macro `m' defined here
```

主位置是**调用行**（5），随后一条附注指到**宏定义处**（2）。Tatum 的
标记里 `src_line` 存的正是调用行（`%line 5 "…" "m"`），所以「映射到
标记」天然与 NASM 的主位置一致。

### 2.3 标记表目前是执行期建的，parse 阶段还没有

`lang_srcmap_push()` 只在 `lang_exec.c` 的 `exec_src_marker()` 里调用。
而 lang 的阶段顺序是 **lex → parse → exec → asm**：场景 2 的 `PA011` 在
parse 阶段就报了，那时表还是空的。所以「只让诊断出口查表」并不能修掉
`PA…`——这是本 ADR 必须把建表前移的原因。

## 3. 决策

### D1 唯一关口：在 `diag` 的 `report()` 里做位置重映射

**不动 400 多个调用点。** `AS…`/`PA…`/`EX…`/`OB…` 的调用点全都写
`diag_*_c_at(CODE, a->file, line, col, …)`，逐个改成「先查表再上报」既
不可能对齐，也必然漏改。改为在 `src/diag.c` 的 `report()` 入口加一层
**线程局部的位置重映射钩子**：

```c
/* 位置重映射：在诊断上报前将 (file, line, col) 就地换成源坐标；
 * 不映射就把原值留回去（没有返回值——调用方从不需要知道映没映）。 */
typedef void (*DiagRemapFn)(void *user, const char **file, int *line, int *col);
void diag_set_remap(DiagRemapFn fn, void *user);
```

形态照抄既有的 `diag_set_trace()`（同样的线程局部、同样的「谁装谁清」）。
`report()` 在归一化码之后、抑制判定之前调用它——抑制按码判定、与位置
无关，但这保证 `report_limit()`（`CL016`）与 sink 拿到的是同一份坐标。

### D2 建表前移：`lang_lex` 之后、`lang_parse` 之前，用记号流建一次

在 `lang_run_stream()` 里，`lang_lex` 成功后立刻按行扫一遍记号、建出
`ir.srcmap`，然后才 parse：

```
lang_lex → [建 srcmap] → 装 remap 钩子 → lang_parse → lang_exec → lang_asm_assemble
```

扫描口径：把**连续同 `line` 的记号**当作一行；行首是 `%` + 标识符 `line`
的就是标记（与 `is_src_marker()` 同一判据）。标记行一定独占一行（pp 写出
的形态如此），所以不需要完整的语句切分。

`lang_exec.c` 的 `exec_src_marker()` **保留校验、主流程不再 push**：表只建
一次，不留两份真相。`lang_ir_init()` 因此要提前到 parse 之前调用。

**但 exec 要能兜底**：`lang_exec()` 还有别的调用方（C 单测、`lang_run_image`、
嵌入式），它们的输入可能没有 `lang_run` 那一趟。契约定为「`lang_exec()` 产出
的 IR **总带位置表**」——入口判 `ir->srcmap.n == 0`，为空就由 exec 在遇到
标记时照旧 push（`Exec.own_srcmap`）。这条兜底是实测逼出来的：去掉 exec 的
push 后 `test_lang_asm` 的 17 处清单断言全红（`; tatum listing for <test>`
丢掉了 `(source src.asm)` 与行尾的 `; <- %m`），因为那些用例直接调 exec。

### D3 标记解析抽成一个共享函数，只有一份语法

新增 `lang_srcmark_parse()`（放 `src/lang_ir.{c,h}`，因为 `LangSrcMap`
就在那里）——输入一段记号切片，输出 `{src_line, file, chain, in_macro}`
或一条**现成的错误文案**与出错记号下标：

```c
typedef enum {
    LANG_SRCMARK_NOT_MARKER = 0, /* 不是标记语句 */
    LANG_SRCMARK_OK,
    LANG_SRCMARK_BAD            /* 是标记但形态不对，err 里有文案 */
} LangSrcMarkStatus;

LangSrcMarkStatus lang_srcmark_parse(const LangTok *v, size_t n,
                                     LangPool *pool, LangSrcMark *out,
                                     size_t *bad_idx, SBuf *err);
```

`exec_src_marker()` 拿到 `BAD` 就 `exec_fail(…, "AS240", "%s", err.data)`，
**八条 `AS240` 文案逐字不变**（`malformed source marker: …`）；建表提前
阶段拿到 `BAD` 就**停止建表**（后面不再映射），把报错留给 exec——它才是
诊断的合法出口。这样「解析器只解析、文案只写一遍、码只在 exec 发」。

### D4 位置口径

- `file`/`line` 取标记里的值（`mark->file` 是 pp 写下的原样路径，含
  `%include` 的解析后路径）——**场景 3 的文件归属错误一并修掉**。
- **列**：`in_macro == false` 时保留（顶层 `%rep` 的列号在源里有意义）；
  `in_macro == true` 时置 0（不打印列号）——主位置已落在调用行，那个列号
  指的是宏体里的一段缩进，印出来只会误导。
- 表为空（`--frontend=lang` 的普通输入、`--emit-asm` 之外的直喂场景）、
  标记行号 ≤ 0（如 `AS238` 的「不收敛」无位置）、或目标行在某条不可解析
  标记之后 → **不映射**，原样上报。

### D5 `chain` 不参与诊断（有意留白）

标记里的链串（`%m <- @2`）继续只给清单用。理由：NASM 的附注指向**宏定义
行**，而 Tatum 的链里只有名字、没有定义位置——照着链串印一条
`expanded from %m` 只会得到一个指向调用行的重复行，信息量为零。真要做，
得先把定义位置塞进标记（改 `%line` 的第三字段语义），那是另一张卡。

由此产生一个有意的差异：宏体里的错误，Tatum 只给
`mac.asm:5:5: error[AS198]: …`，没有 NASM 的 `... from macro 'm' defined
here` 那一行。登记为 gap（§6）。

> 2026-11-25 补记：这条 gap 已由 **TC-134 / ADR-0098** 补齐。做法不是
> 复用链串，而是在 `%line` 链字段之后追加可选的 `#def "<宏名>" "<定义文件>"
> "<定义行>"` 三元组（inner→outer），由 `lang_srcmark_parse()` 唯一解析；
> pp 阶段沿回溯帧直接发新码 `PP105`。D5 原本「链串不参与诊断」的约束
> 保持不变——链串仍只给清单用，`#def` 是独立后缀。

### D6 作用范围只到「管线里的中间流」，`LX…` 不覆盖

`--frontend=asm` / `-a`（默认）被修；`--frontend=lang` 喂普通源时表为空
→ 行为零变化；喂 `--line-markers` 产物时按标记走（ADR-0063 D4 的副产品
本来就该如此）。

**`LX…`（词法，4 个码）不在本卡范围**：词法在表建好之前跑。这在默认
流水线里几乎不可达——pp 自己的词法已经在**源行**上报了未闭合字符串/注释
（`PP` 侧实测 `pp1.asm:3`），lang 词法要出错得是 pp 输出了畸形文本，那
是 Tatum 的缺陷而不是位置问题。登记为 gap（§6）。

> 2026-11-25 补记：这条 gap 已由 **TC-133 / ADR-0097** 补齐——lex 前用
> `quiet` 静默试扫建早表，让 `LX001`–`LX004` 也报源坐标；正式表与钩子
> 切换点仍按本 ADR D1/D2 不变。preproc 侧 `src/lexer.c` 不在那张卡范围。

## 4. 被否决的方案

| 方案 | 否决理由 |
| --- | --- |
| A. 逐个调用点改成先查表 | 400+ 处、四个码族，必然漏改；清单路径已有映射，等于两份真相 |
| B. 只修 exec/asm 阶段（不动 parse） | `PA…` 仍错（实测 4:1 vs 2:1），留下一半同样的缺陷 |
| C. 在 `lang_run` 里按**文本**扫 `%line` | 文本扫描会把 `%if 0` 块、宏体里的标记当真；记号流判据与 exec 完全一致，没有这个风险 |
| D. 让 pp 直接交接映射表（旁路） | `--frontend=lang` 直接吃 `.pp` 的路径就失去映射；还要改两段接口 |
| E. 表按行号插值补齐 | 宏体多行共享一个标记（ADR-0063 D3/D4 已定案），插值会造出假行号 |
| F. 顺带把链串印成 note | 需要新码、新文案，且与 NASM 的「定义处」附注不等价（D5） |

## 5. 负面后果

- **用户可见的行号全变**：所有 `--frontend=asm` 的 `AS…`/`PA…`/`EX…`
  位置会从「2×源行」变成源行，`%include` 的错误从主文件名变成被包含
  文件名。旧日志与旧脚本里抄下来的行号对不上——这正是修复本身。
- `temp/nasm_err_lines.py` 那类「先 `-E` 落 `.pp`、再 `--frontend=lang`」
  的两段走法可以简化为一段；本卡只记录，不改脚本。
- 每进程多一趟对记号的线性扫描（O(记号数)），与词法同量级。
- exec 不再 push 标记：若建表阶段与 exec 的判据漂移，清单会跟着变。用
  共享解析器 + 单测（同一份输入比 `-l` 与诊断位置）把这条钉住。
- `diag_reset()` 一并清除重映射钩子（双保险），`lang_run_stream()` /
  `lang_run_image()` 的每个出口显式清除——库内连跑两次不会串味，装配之后
  的 `CL…`/`IO…` 诊断也不会被误映射。
- 「诊断调用点」这个门禁指标从 **801 掉到 793**：`exec_src_marker()` 里 8 条
  `exec_fail(… "AS240" …)` 折成了 1 条。码数不变（490），覆盖率仍 100%。

## 6. 复审触发条件

- `LX…` 位置错误已由 TC-133 / ADR-0097 补齐；若 preproc 侧
  `src/lexer.c` 的 `LX001`/`LX002` 也要改口径，另开卡，不在本 ADR 范围。
- 宏体诊断的「定义处」附注已由 TC-134 / ADR-0098 补齐；若 NASM 后续
  改变附注文案、顺序或触发条件（例如给单行宏也附注），重审 ADR-0098，
  不在本 ADR 范围。
- `%line` 增加新字段或新形态（重审 D3 的解析器与建表停止规则；`#def`
  后缀本身已由 ADR-0098 D3 登记）。
