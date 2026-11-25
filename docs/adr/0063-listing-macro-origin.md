---
title: 清单标注宏展开来源（位置通道：`%line` 携带宏名）
adr_id: ADR-0063
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: true
---

# ADR-0063 清单标注宏展开来源

- **状态**：Accepted（funnyddq 2026-11-21 在「下一步」卡片中选「宏展开标注
  『来自宏』」，随后在方案卡片中选「**给 `%line` 加第三字段**」与「**语句 +
  符号表 + xref 一起切**」；属黄区——同时改 `-l` 的生成物契约与 preproc 的
  `%line` 产物契约，按 `process/change-control.md` §1 是 L2，要 ADR + 任务卡）
- **日期**：2026-11-21
- **影响范围**：`src/preproc.c`（`mark_output_line()` 与 `TraceFrame`）、
  `src/lang_asm.c`（位置指令消费、`LstRec` 源位置、清单渲染、符号表与 xref
  的行号）、`src/lang_lexer.c`（若 `%` 需要单独识别）、
  `tests/golden/expected/{line_markers,rep_line_markers}.txt`、
  `tests/unit/test_lang_asm.c`、`docs/syntax-v0.1.md` §9.7、
  `docs/keywords.md`（`%line` 契约）、`docs/05-high-level-design.md` §预处理器、
  `docs/guide-user-manual.md` 与 `.tex`、`docs/03-requirements.md`、
  `docs/07-traceability.md`
- **前置**：ADR-0028（清单符号表与 xref，§5 把这条列在「不覆盖」）、
  ADR-0060（清单加节的先例）、ADR-0062（`行:列` 读法，本 ADR 复用）

## 1. 背景与问题

ADR-0028 §5 的三项「不覆盖」里，统计信息由 ADR-0060 清掉、精确到列由
ADR-0062 清掉，只剩这一项。它被搁置两年的真实原因不是「要不要标」，而是
**两段式管道没有位置通道**。四条实测（`tatum 0.1.0`，Release）：

**① 清单的行号是 `.pp` 行号，不是源行号。**

```asm
; m.asm（8 行）
1  %macro two 0
2      db 1
3      db 2
4  %endmacro
5  bits 16
6  start:
7      two
8      db 3
```

preproc 产物 5 行（宏已展开），清单于是说 `db 1` 在第 3 行：

```
    1  0000                           bits 16
    2  0000                           start:
    3  0000  01                       db 1        <- 源里是第 2 行（宏体），调用点在第 7 行
    4  0001  02                       db 2
    5  0002  03                       db 3
```

**② `%line` 里没有宏名。** `tatum --line-markers m.asm` 的产物是：

```
%line 5 "m.asm"
bits 16
%line 6 "m.asm"
start:
%line 7 "m.asm"
    db 1
    db 2
%line 8 "m.asm"
    db 3
```

宏体两行共用一个 `%line 7`（最外层调用点），**宏名整个丢了**。嵌套时更糊：
`outer` 体内调 `inner`，三行全落 `%line 9`：

```
%line 9 "n.asm"
    db 1
    db 9
```

**③ `%line` 的产物 lang 前端根本不认。**

```
$ tatum --line-markers -o m.pp m.asm && tatum --frontend lang -o m.bin m.pp
m.pp:1:1: error[AS165]: expected label, directive or instruction, got '%'
（每个标记一条，共 4 条，退出码 1）
```

也就是说 `--line-markers` 目前只能给人看、**不能喂回自家下游**。任何「通过
中间文本传位置」的方案都必须先补这一环，否则标了也读不到。

**④ 数据已经在预处理器手里。** `TraceFrame`（`src/preproc.c`）本来就带完整
调用链：

```c
typedef struct TraceFrame {
    struct TraceFrame *prev;
    const char *name;  /* 宏名；%rep 帧不使用 */
    const char *file;  int line;  int col;
    int iteration;     /* > 0 表示 %rep 帧 */
    bool single;       /* true：单行宏展开 */
} TraceFrame;
```

诊断的 `PP073`/`PP074` 回溯就是拿它逐帧输出的。发射处
`mark_output_line()` 只要读 `pp->trace` 顶帧就能同时拿到宏名与调用点，
**不需要新收集任何信息**。

## 2. 决策

### D1 通道：走中间文本内联标记，不走旁文件

理由集中在「同一行调用两个宏」与「管道」两件事：旁文件必须用 `.pp` 行号
做键，一旦用户编辑 `.pp` 或走 `|` 管道（stdin 没有旁文件）就整份错位；内联
标记跟着文本走，天然对齐。否决理由见 §3。

### D2 标记语法：给 `%line` 追加**第三个字段**（宏名），前两个字段一个字节不动

```
%line <行> "<文件>"              ; 不在宏体内（现状，保持不变）
%line <行> "<文件>" "<宏名>"     ; 该行来自宏体，位置是最外层调用点
```

`<宏名>` 取**最内层**帧的 `name`，`<行>` 取**最外层**帧的 `line`——前者回答
「谁生成的」，后者回答「在哪调用」。两个字段拼起来才是读者要的信息。

不带引号的写法保留原义：现有两份 golden（`line_markers`、`rep_line_markers`）
的标记行**不需要改**，新增字段只出现在宏展开处。

发射侧比想象的还省事：宏体行执行时传给 `exec_line()` 的 `file`/`line_no`
本来就**已经是调用点**（`__LINE__` 的口径就是「宏体行沿用调用点行号」），所以
`<行>` 两个参数原样可用，缺的只有名字——而 `pp->trace` 顶帧就有。`%rep` 帧
（`iteration > 0`）不是宏，取名字时要**跳过它、沿 `prev` 往上找最近的非 `%rep`
帧**。

### D3 `%line` 的去重键必须带上宏名

现在的去重键是 `(文件, 行号)`。同一行调用两个宏时（`    two three` → 五条
输出行，全在同一源行），第二个宏的展开**不会发光标**，于是整段被算到第一个
宏头上。键改成 `(文件, 行号, 宏名)` 即可；代价是这行会多出一条 `%line`，
不影响语义。

### D4 lang 侧把 `%line` 当**位置指令**消费

在语句分派点识别 `%line`，解析成「当前源位置」状态（file/line/macro），
**不产生语句、不进 `stmts` 统计、不写字节、不进清单的语句行**。这一条同时
把上面 ③ 的 `AS165` 修掉——`--line-markers` 的产物从此可以喂回 lang，
这是本 ADR 的副产品，也是它值得做的另一半理由。

手写 `%line` 享受同样待遇（`%` 不是合法标识符字符，与既有语句不冲突），
语义按「声明此后的源位置」定义，写进 `keywords.md`。

> **补注（TC-131 / ADR-0095，2026-11-25）**：本决策当初只把表接到了清单、
> 符号表与 xref，**诊断出口没查表**——默认前端报的行号都是中间流行号
> （BUG-025）。ADR-0095 把表前移到 parse 之前并在 `diag` 的 `report()` 里
> 查一次，诊断从此也报源坐标；`AS240` 的解析与文案同时收进
> `lang_srcmark_parse()`。

### D5 清单呈现：行号列换成源行，宏体行尾标出来源

```
; tatum listing for m3.pp (source m.asm)
    1  0000                           bits 16
    2  0000                           start:
    7  0000  01                       db 1        ; <- %two
    7  0001  02                       db 2        ; <- %two
    8  0002  03                       db 3
```

- 左列行号 = **源行号**（宏体行给调用点行号，与 `__LINE__` 一致）；
- 表头补 `(source <文件>)`，两套行号并存时读者才知道自己在看哪一份；
- 行尾 `; <- %<宏名>` 只对宏体行出现，宽度不参与对齐计算（清单是给人看的，
  末列追加不影响前面的列）。

### D6 符号表与 xref 的行号一并切到源坐标

否则同一个清单里两套坐标（语句行给源行、xref 给 `.pp` 行），互相指不上。
`LstRec` 与 `XrefRec` 各记一份「源位置」，渲染时用源位置。

**列号在宏体内没有源意义**（列是展开文本里的列），所以宏体内的引用位置
**只到行**（`9` 而不是 `9:5`）。ADR-0062 的 `行:列` 格式因此变成「宏外有列、
宏内只有行」——这是本 ADR 明确的取舍，写进 `syntax` §9.7。

### D7 无标记时不提示、只让表头如实反映

第一版草案想在「输入里一条 `%line` 都没有」时给表头加提示行。**否决**：默认
两段式流程（不加 `--line-markers`）就是没有标记，于是**每一份既有清单 golden
都会多一行**，而这一行对「本来就没宏」的输入是纯噪声。表头已经写了
`; tatum listing for <输入文件>`，读者看得见自己在看 `.pp`；再加提示的收益
抵不上全量 golden 的改动面。

取而代之：**有标记时**表头补 `(source <源文件>)`，无标记时一行不动。文档
（`guide-user-manual` 的 `-l` 一节）明写「要看源行位置，preproc 那一步要加
`--line-markers`」。

### D8 不新增命令行开关

`-l` 的行为由输入决定（有标记走源坐标、无标记走 `.pp` 坐标 + 提示），不引入
`--listing-source-positions` 一类开关。与 ADR-0028 D1 / ADR-0060 / ADR-0062
同一取舍：能用输入表达的事不加开关。

## 3. 备选与否决

| 备选 | 否决理由 |
| --- | --- |
| **A2：新增独立标记 `%origin "<宏名>"`**（`%line` 一个字节不动） | 要配对发射与清除：宏体结束那一行必须补一条清除标记，否则「同一行调用两个宏」与「宏调用后紧跟同行语句」两种情形会把归属带错。`%line` 自带重置语义（每条 `%line` 都是新的位置边界），少一类状态机错误 |
| **B：旁文件映射**（`--origin-map`，lang 另加 `--origin-map` 读入） | 键是 `.pp` 行号，`.pp` 一旦被编辑/过滤就整份错位；走 `\|` 管道时没有旁文件；用户要多传一个参数、错误配置时静默错位。唯一优点是 `.pp` 字节不变，但 D2 已经保证现有 `%line` 行不变 |
| **C：只修行号、不标宏名** | 解决了 ①③ 但没解决「这条是谁生成的」；本卡的立项理由（ADR-0028 §5 的那一项）正是宏名 |
| **D：合流成单前端**（一次调用里 preproc + lang 共享内存） | 能彻底绕开文件通道，但要改管线契约（`%` 指令在 lang 侧仍要能识别）、改 CLI、改一大批文档与测试；收益与 B 相同而成本大一个数量级。**留作独立议题**，不在本 ADR 范围 |
| **E：直接把 `.pp` 行号改成源行号（写进 `.pp` 的行序）** | 就是「展开后仍保持源行序」，要求输出行数=源行数，宏体多行/`%rep` 展开做不到 |

## 4. 后果

**正面**

- 清单在有宏的输入上第一次给出**可用的行号**（现在给的是 `.pp` 行号）；
- 「这条语句是哪个宏生成的、在哪调用」可查，排错不必回头读展开产物；
- `--line-markers` 的产物可以喂回 lang 前端，修掉一个既有自洽性缺口；
- `TraceFrame` 已有数据，preproc 侧改动很小。

**负面**

- `%line` 的产物契约变了（多一个可选字段），`keywords.md` §`%line`、
  `05-high-level-design.md`、`language-spec.md` 的相关描述要改；
- 两份 golden（`line_markers`、`rep_line_markers`）在宏展开处要多出字段，
  需重生成并逐行核对；
- 清单的 `line` 列与符号表/xref 的口径同时变，是一批**跨三处**的行号改动，
  回归面比 ADR-0062 大（那次只动 xref 一节）；
- 宏体内引用只能到行、没有列（D6 的取舍）。

## 5. 仍然不覆盖

- **宏体内的列号**（D6）：列在展开文本里没有源意义。
- **完整展开链**（`%inner ← %outer ← 调用点`）：只给最内层名字与最外层位置。
  链要占表宽，且大多数情况一层就够；需要时再分段（`; xref` 那种附录更合适）。
- **`%rep` 迭代序号**：`TraceFrame.iteration` 已有，但清单不显示「第几次迭代」。
- **`%emit-asm` / `tatum-dbg` 的同类标注**：本 ADR 只覆盖 `-l`。
- **源码文本回流**（清单显示宏体原始文本而非展开文本）：展开文本才是编码的
  对象，显示原文会与字节对不上。

## 6. 依据

- `src/preproc.c`：`TraceFrame`（宏名 + 调用点 + `%rep` 标记）、`pp_diag_trace()`
  （既有消费者）、`mark_output_line()`（3 个调用点：空行、行首标签链后的多行
  宏调用、普通语句）、`--line-markers` 的实现与 golden
  `cases/line_markers.tasm`、`cases/rep_line_markers.tasm`。
- `src/lang_asm.c`：`LstRec`（当前只有 `line`，无文件/宏）、`AS165` 的发射点
  （语句分派点，`%` 在这里被拒）、`render_listing()`、`render_listing_symbols()`。
- `docs/keywords.md` §`--line-markers`：现在写的是「源位置变化时插入
  `%line <行号> "<文件>"`」，本 ADR 给它补第三个字段。
- 实测记录见 §1 的四段输出（`m.asm` / `n.asm`，Release 构建）。

## 7. 验证计划（落地时）

1. `line_markers` / `rep_line_markers` 两份 golden 重生成，diff 只允许出现在
   宏展开处的标记行（多出第三字段）；
2. `test_lang_asm`：`%line` 消费（有标记 → 清单行号=源行；无标记 → `.pp` 行
   + 提示行）；宏体行尾 `; <- %名`；同行两宏（D3）的归属；嵌套取最内层名 +
   最外层位置；`%rep` 体内的位置；
3. `test_preproc`（或对应单测）：`%line` 第三字段的发射与去重键；
4. 端到端：`tatum --line-markers -o x.pp a.asm && tatum --frontend lang -l x.lst
   x.pp` 产出带源坐标的清单（现在这条命令直接 `AS165`）；
5. Debug/Release ctest 各 262（或增加后的总数）；七道门禁全绿。
