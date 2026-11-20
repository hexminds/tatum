---
card_id: TC-075
title: 诊断码推进第三批：三个格式化辅助出口（fail / exec_fail / perr）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-21
related_adr: [ADR-0056]
related_task: [TC-073, TC-074 延续]
related_inv: [INV-06]
---

# TC-075 诊断码推进第三批：三个格式化辅助出口

## 目标

把 TC-074 明确跳过的三个「格式化辅助出口」收进码体系，行为零变化（除诊断行
多出 `[码]`）：

| 出口 | 文件 | 调用点 | 新码 |
| --- | --- | --- | --- |
| `fail()` | `src/lang_parser.c` | 31 | `PA004`–`PA023`（20） |
| `exec_fail()` | `src/lang_exec.c` | 52 | `EX016`–`EX054`（39） |
| `perr()` | `src/expr.c` | 7 | 复用 `EX012`/`EX013` + 新增 3 |

改完后覆盖率分母与分子同时变化（见设计方案 2）：**77/496（15.5%）→
170/586（29.0%）**，码表 41 → 100 条，`PA`/`EX` 两个前缀**清零未打码点**。

## 依据

- `docs/adr/0056-diagnostic-codes.md` D2（可选契约，按前缀分批）、D7（其余模块
  按批推进）、D8（码绑定语义、按修复动作分族）
- `TC-074` 的范围边界：本批就是那张卡里写明「留给下一批」的结构性改动
- 上游：用户 2026-11-21 指令「继续错误码的开发」（接 TC-074 收口后的下一步）

## 变更级别与理由

L2（语言可见行为：诊断行多出 `[码]`）。**不新立 ADR**：码空间、可选契约与
推进方式已由 ADR-0056 D1/D2/D7/D8 定死，本卡只是按前缀执行。任务卡即授权。

## 设计方案（编码前必填）

### 1. 签名与传码方式

三个辅助出口都是「位置 + 格式串 + 变参」，共承载 90 个调用点，逐个改成
`diag_*_c` 不可能（调用点不直接握着 diag 调用）。做法是**给出口加一个 `code`
参数，摆在格式串之前**，出口内部转发到 `diag_error_c(_at)`：

```c
static bool fail(const Parser *p, const LangTok *t, const char *code,
                 const char *fmt, ...);
static bool exec_fail(Exec *ex, int line, int col, const char *code,
                      const char *fmt, ...);
static void perr(Parser *p, int line, const char *code, const char *msg);
```

调用点变成 `fail(p, cur(p), "PA004", "expected '%s'", text)`。`code` 为字符串
字面量（与既有直接调用点同风格，不引入枚举）。**出口不再保留无码分支**：
这三个出口的每个调用点本批都要给码，留 `code` 可为 `NULL` 的路径等于留一条
永不执行的分支（D2 的可选性由「哪些文件打了码」体现，不由单点体现）。

### 2. 覆盖率口径修正（本批的必要连带）

`tests/gen_diag_codes.py` 的分子/分母都靠 `diag_*(` 的正则计数。这 90 个调用点
**调的是辅助出口而不是 `diag_*`**，此前一直没被计入分母（496 里只有出口内部
那 3 处）。若不动口径，本批打完覆盖率只会从 77 涨到 80，与实际进展严重不符。

修正：扫描器识别「带 `code` 参数并把 `code` 透传给 `diag_*_c` 的静态函数」，
把它们的调用点计入总数与已打码数。判据用结构特征（定义体里出现
`diag_(error|warn|note)_c` 且形参含 `const char *code`），不写死函数名，
以免下次新增出口要改脚本。分母 496 → 586 的增量就是这 90 处，逐项可核对。

`docs/diagnostics.md` §2 的说明文字同步点明口径（生成器里改，不手改文档）。

### 3. 码族划分（D8：按修复动作分族）

`PA` 新增 20 条：`PA004` 期望标点/关键字、`PA005` 语句后多余记号、
`PA006` 表达式后多余记号、`PA007` 期望 `','` 或 `')'`、`PA008` 期望 `','`
或 `']'`、`PA009` 参数表未闭合、`PA010` 序列未闭合、`PA011` 块缺 `'}'`、
`PA012` 默认值为空、`PA013` 期望参数名、`PA014` 可变参数带类或默认值、
`PA015` 无默认值参数跟在有默认值参数之后、`PA016` 可变参数不在末尾、
`PA017` 未知参数类、`PA018` 期望序列元素、`PA019` 期望标识符、
`PA020` 缺 `'in'`、`PA021` `'#'` 后缺指令名、`PA022` 未知指令、
`PA023` 多余的 `'}'`。

`EX` 新增 39 条：重复定义、非编译期值、执行期字面量无法解析、浮点/字符串/
`'$'` 的位置限制、内部不支持的构造、展开深度、`defined()/is_macro()` 实参形态、
缺实参、标识符类参数、语句类参数两处、未定义函数、`#expr`/宏实参个数、
`#expr` 可变参数、记号替换、`#local` 五类、实参表形态、循环上限、`#repeat`
负次数、`#for` 零步长与迭代对象、赋值两类、嵌套宏、`#break`/`#continue`/
`#return` 位置、表达式意外结束、括号未闭合、条件表达式缺 `':'`。

刻意**合并**的三组（同修复动作）：`#expr` 的 `at least` 与 `a..b` 两种实参
个数文案共用 `EX029`；`loop iteration count` 与 `repeat count exceeds` 共用
`EX042`；`unsupported expression/statement/parameter class` 共用 `EX022`
（三者都是「内部构造没实现」，从用户侧无可修正动作）。刻意**拆开**的两组：
`PA005`/`PA006`（语句后 vs 表达式后多余记号）、`PA007`/`PA008`（`)` vs `]`）。

`EX012`/`EX013` 的描述去掉「preproc 侧尚未打码」的注记——本批 `perr` 收口后
两侧都带码，描述要跟着改（码含义不变）。

### 4. 验证方式

- `gen_diag_codes.py --check`：码表 100 条、覆盖率 167/586、僵尸/未登记/同码
  多级三项仍判红（`--self-test` 5/5）。
- 完整 Debug + Release ctest（249 条不变：本批不加用例，改的是既有失败路径的
  输出前缀）。
- 全量往返 `ok 2719 / bad 5` 不变（诊断不影响编码）。
- `lexer_dfa_diff` 不涉及（它比的是 `lexer.c`/`lang_lexer.c`）。

## 允许改动的文件（白名单）

- `src/diag_codes.def`
- `src/lang_parser.c`、`src/lang_exec.c`、`src/expr.c`（仅签名与传码）
- `tests/gen_diag_codes.py`（覆盖率口径 + 说明文字）
- `docs/diagnostics.md`（生成物）
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/task-cards/TC-075-diagnostic-codes-helper-exits.md`
- `.ai/sessions/SESSION-20261121-04.md`

## 明确禁止

- 不得改任何诊断文案、级别或退出码——本批只加码。
- 不得改 `src/lang_asm.c` / `src/preproc.c` / `src/lang_obj.c` 等其余前缀
  （`AS`/`PP`/`SY`/`OB` 留后续批次）。
- 不得把辅助出口的 `code` 做成可选（`NULL`）分支凑兼容。
- 不得手改 `docs/diagnostics.md`。

## 测试计划（先于实现填写）

- 先给三个出口加参数、**不传码**（传 `NULL`）编译一次，确认 90 个调用点全部
  被编译器点名（这是「调用点一处不漏」的机械证据）。
- 再按表逐个填码，`gen_diag_codes.py --check` 逐条报「未登记的码」直到码表
  与调用点对齐。
- 红/绿证据：把 `PA007` 故意写错成 `PA009`，门禁应报级别或未登记冲突（同码
  多级/未登记），改回后转绿。
- 回归：Debug + Release 各 249 条；`diag_codes_check`；五道门禁 +
  `doc_version --check`。

## 验收

- [x] `gen_diag_codes.py --check` 绿，码表 41 → **100**，覆盖率
      **77/496 → 170/586（29.0%）**
- [x] 三个出口的 90 个调用点全部带码，`PA`/`EX` 无未打码点
- [x] Debug + Release 完整 ctest 全绿（各 249/249）
- [x] 无新增编译警告（Debug / Release 均 0）
- [x] 受控文档升版（本轮 `+0.1`）
- [x] 提交信息含 type 前缀与编号锚点

## 实际改动 / 偏离项（完成后填写）

**改动清单**

- `src/{lang_parser,lang_exec,expr}.c`：三个出口加 `const char *code` 参数并转
  `diag_error_c(_at)`；90 个调用点按「归一化文案 → 码」的一次性脚本
  （`temp/add_codes_helper_exits.py`，dry-run 逐条打印）填码。
- `src/diag_codes.def`：新增 59 个码（`PA004`–`PA023`、`EX016`–`EX054`），
  码表 41 → 100；`EX012`/`EX013` 描述去掉「preproc 侧尚未打码」的注记。
- `tests/gen_diag_codes.py`：覆盖率口径纳入「带 `code` 参数并透传给
  `diag_*_c` 的静态函数」的调用点（结构特征识别，不写死函数名）；§2 说明
  文字同步；生成物重生成。
- `docs/diagnostics.md`（生成物）、`docs/development-status.md`、
  `docs/development-log.md`、本卡、`.ai/sessions/SESSION-20261121-04.md`。

**红/绿证据**

- 红：只改签名不传码，MSVC 报 C2198 把 90 个调用点逐条点名（31/52/7 与脚本
  计数一致），确认无遗漏后才填码。
- 绿：`gen_diag_codes --check` `OK 100 个码 / 170/586`；`--self-test` 5/5；
  手工抽查 `EX016`/`EX049`/`PA007`/`PA002` 四条输出符合预期；
  Debug + Release 各 **249/249**；五道文档门禁 + `doc_version --check` 全绿。

**与设计方案的差异**

1. 调用点数按 **90** 计（31/52/7），不是卡里沿用的 93——那 93 把三个出口的
   定义行也算了进去；本批以编译器点名与脚本计数双重确认。
2. 覆盖率终值 170 而非预估的 167：三个出口内部刚打码的 `diag_*_c` 自身也
   是打码调用点（+3）。
3. 分母口径改动比方案里写的更彻底：不是「额外加一列」，而是在同一张表里
   按结构特征识别出口，避免出现「直接调用点」与「出口调用点」两套数字
   各说各话。

**未解决问题**：`SY`/`OB`（7 处）→ `PP`（94）→ `AS`（296，最大头）→
`DS`/`DB`；按码抑制仍未做。
