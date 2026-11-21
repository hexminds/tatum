---
title: 诊断分级与稳定错误码
doc_id: ADR-0056
adr_id: ADR-0056
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-21
source_of_truth: true
---

# ADR-0056 诊断分级与稳定错误码

- 状态：Accepted（2026-11-21，范围与格式经用户卡片确认；同日 TC-080 按
  §6 条件 1 触发复审，D2 收紧为必需契约并新增 D9）
- 相关：`syntax-v0.1.md` §8.4、`keywords.md` §7、`09-operations.md` §7、
  `guide-user-manual.md`、`include/tatum/tatum.h` 的 `TatumDiagSink`、
  `testing.md` §1.1、TC-073
- 上游：用户 2026-11-21 指令「继续开发」并选定「诊断分级与错误码」

## 1. 背景

诊断的**形态**早就稳定（`file:line:col: error: message`，INV-06 要求带源
位置），但有三处结构性缺口：

1. **没有稳定码**。用户与脚本只能匹配英文文案子串，文案一改就断。项目
   自己已经吃过这个亏：TC-071 订正一条措辞就牵动了 golden 与文档的多处
   文本断言。
2. **分级不是契约**。`diag.h` 与公共头里的级别是 `-1 / 0 / 1` 三个魔法数，
   公共头只有散文注释，没有命名常量；`TatumDiagSink` 的 `level` 参数因此
   只能靠调用方记住哪个数字对应哪一级。
3. **CLI 完全在诊断系统之外**。`src/cli.c` 有 43 处裸
   `fprintf(stderr, "tatum: …")`：无级别标记、无码、与库内诊断两套格式。
   配置文件错误更特别——手工拼成 `tatum: <file>:<line>: error: msg`，
   把一个「文件相关」的诊断伪装成「工具自身」的诊断。

现状规模（实测）：`diag_error/warn/note` 共 437 个调用点，其中
`lang_asm.c` 296、`preproc.c` 94，其余 10 个文件合计 47。

## 2. 决策

**D1 码由「两字母阶段前缀 + 三位序号」构成，共 5 字符，全大写。**

| 前缀 | 归属 | 前缀 | 归属 |
| --- | --- | --- | --- |
| `CL` | 命令行解析与配置 | `PP` | 预处理器 |
| `IO` | 文件读写、临时文件、内存分配失败 | `AS` | 汇编与编码 |
| `LX` | 词法与记号 | `SY` | 符号表 |
| `PA` | 语法 | `OB` | 目标文件写出 |
| `EX` | 执行、求值与宏展开 | `DS` | 反汇编 |
| `DB` | 交互式前端 `tatum-dbg` | | |

前缀按**产生诊断的模块**划分，不按用户视角的功能划分——排障时「哪个
模块报的」比「用户以为在做什么」更有用。序号在各自前缀内从 `001` 连续
分配，**永不复用**：废弃的码保留在码表里并标注「已废弃」，不删号。

**D2 码是必需契约，无码输出路径已删除。**（TC-080 收紧，原为「可选契约」）

`error[AS014]: message` 是**唯一**形态。初版把码定为可选，是为了按模块
分七批推进（TC-073…079）而不破坏既有 golden；TC-079 打完后覆盖率达到
586/586 = 100%，§6 条件 1 达成，于是 TC-080 执行收紧：

- 删除 `diag_error`/`diag_warn`/`diag_note` 及三个 `_at` 旧接口，
  内部只剩 `_c` 系列；
- `default_sink` 删掉无码分支，渲染收敛为四条（见 D9）；
- 覆盖率从「公布指标」升为 `diag_codes_check` 的**硬门禁**：任何未打码的
  调用点判红；
- 唯一残留的无码诊断 `too many errors (limit N), stopping` 归 `CL016`。

**D8 的粒度要求在这一版仍成立**：码绑定语义而非调用点，宁可先拆细。

**D3 分级上升为公共契约，值固定不变。**

`include/tatum/tatum.h` 新增三个常量，值就是现有的 `-1 / 0 / 1`，语义固定：

```c
#define TATUM_DIAG_NOTE    (-1)  /* 附注：宏展开回溯链等，不计入计数 */
#define TATUM_DIAG_WARNING   0   /* 警告：不改变退出码 */
#define TATUM_DIAG_ERROR     1   /* 错误：出现即退出码 1 */
```

内部 `diag.h` 的 `DIAG_*` 改为引用这三个常量，不再各写一份。退出码口径
不变：`0` 成功、`1` 有错误诊断、`2` 致命（用法错误或 OOM，见
`keywords.md` §7 与 `09-operations.md` §7）。

**D4 `TatumDiagSink` 增加一个 `code` 参数。**

```c
typedef void (*TatumDiagSink)(void *user, int level, const char *code,
                              const char *file, int line, int col,
                              const char *message);
```

`code` 恒不为 `NULL`——D2 收紧后码是必需契约，sink 实现可无条件下标。
放在 `level` 之后、`file` 之前：级别与码都是「这条诊断是什么」，位置与
消息是「在哪里、说了什么」，分组顺序即语义顺序。

这是**破坏性 API 变更**。理由是不接受「让库用户从 message 里正则抠码」——
那等于把 D1 的稳定性建立在字符串格式上，正是本节开头列的缺口 1。项目
版本为 `0.1.0` 且无 `SOVERSION` 承诺（`CMakeLists.txt`），破坏成本可接受。

**D5 CLI 诊断收进诊断系统，两级格式统一。**

- 无文件上下文（选项与用法错误）：`tatum: error[CL005]: no input file`
- 有文件上下文（配置文件错误）：`config.jsonc:3: error[CL012]: …`

即**去掉配置文件错误上手工加的 `tatum: ` 前缀**。这与「源文件诊断不带
工具名前缀」的既有规则一致，也让「有位置」与「无位置」两种形态各自纯粹。
退出码不变（用法错误仍为 `2`，配置文件语法错误仍为 `1`）。

**D6 码表是一份 X-macro 数据源，码表文档是生成物。**

`src/diag_codes.def` 是唯一真源，每行 `DIAG_CODE(码, 级别, 描述)`；
`tests/gen_diag_codes.py` 生成 `docs/diagnostics.md`，`--check` 校验：

1. 码格式合法、同前缀内无重复、无空洞（废弃码除外）；
2. 源码里出现的码都在 `.def` 中（防手滑写错码）；
3. `.def` 中的码至少被一个调用点使用（防僵尸码）；
4. 一个码只对应一个级别（防同码两种级别让脚本失效）；
5. `docs/diagnostics.md` 与 `.def` 一致（生成物同步）。

**D7 码按前缀分七批推进（已完成）。**

首批 `CL`（43 处）+ `IO`（`outfile.c` 6 处 + `diag_oom`）≈ 50 个调用点、
约 25 个码。这是唯一一个**完全绕过诊断系统**的部分，收敛它本身是架构整改，
收益最直接。此后 `LX`+`PA` → `EX` → 辅助出口 → `SY`+`OB` → `PP` → `AS`
两批，TC-079 打完全部 586 个调用点。

**D8 码绑定语义，不绑定调用点。**

同一含义在多个分支各写一遍（例如「重复的 `-o`」在短选项与长选项两处
检查）共用一个码。反之，**同一段文案在不同语义下必须拆码**——尤其当
修复动作不同时（「操作数尺寸不匹配」与「操作数类型不支持」不能因为
文案相似就共用）。

**D9 收紧后的形态：无码接口删除、`CL014` 兼作兜底、覆盖率成为门禁。**

1. **删除旧接口**。`diag_error`/`diag_warn`/`diag_note` 与三个 `_at`
   变体从 `src/diag.h` 与 `src/diag.c` 一并删除；`tests/unit/test_diag.c`
   全部改用 `_c` 系列，并统计 `code == NULL` 的次数断言为 0。
2. **`default_sink` 只剩四条渲染路径**（按 file/line/col 的存在性分）：

   | 上下文 | 渲染 |
   | --- | --- |
   | file + 列号 | `file:line:col: error[CODE]: msg` |
   | file + 行号 | `file:line: error[CODE]: msg` |
   | file 无行号 | `file: error[CODE]: msg` |
   | 无 file | `tatum: error[CODE]: msg` |

3. **`too many errors (limit N), stopping` 归 `CL016`，不新立 `DG`
   前缀**：它由 `--max-errors` 选项触发，属「选项生效导致截断」，归命令行
   与配置前缀站得住；为一个终止说明新增第 12 个前缀，要同步前缀表的多份
   副本，还要按「永不删号」永久占位，成本高于收益。
4. **`CL014` 兼作兜底码**。`report()` 入口 `if (!code) code = "CL014";`，
   义为「内部错误：出现未处理的分支」。兜底**不静默**：静态门禁抓漏网，
   运行时兜底保证不退回无码形态。兜底命中即代码缺陷，不是可接受状态。
5. **覆盖率升级为门禁**。`gen_diag_codes.py` 新增纯函数
   `validate_coverage(stats)`，`--check` 与生成模式都调用；
   `--self-test` 增加「缺一处必须判红」用例（5 → 6 项）。
6. **golden 计数正则收紧**。`tests/golden/run_fail.cmake` 的
   `EXPECT_ERRORS` 从 `: error(\[码\])?: ` 改为只认带码形态——收紧之后，
   这个正则本身就成了「无码形态回归」的探测点。

## 3. 备选与否决

| 方案 | 否决理由 |
| --- | --- |
| 码只拼进 `message` 字符串，不改 sink 签名 | 零 API 破坏，但库用户只能正则抠码；把「稳定标识」降级成「字符串约定」，与缺口 1 的成因同类 |
| 每个调用点一个唯一码（437 个） | 码表膨胀到四百余条，且大量码彼此语义重复；NASM 的 `MERR_*` 也是按类别而非按调用点 |
| 用 `__LINE__` / `__COUNTER__` 自动派生码 | 编辑一行代码就会改变对外码，与「稳定」直接矛盾 |
| 码按用户功能分区（如 `SYNTAX`/`CODEGEN`） | 排障时需要的是「哪个模块」，且功能分区会让跨模块的同一含义四处分散 |
| CLI 保留裸 `fprintf`，只给库内诊断打码 | 最面向用户的 43 条诊断仍然无级别无码，「分级」在最关键处缺位；且两套格式长期并存必然漂移 |
| 给 CLI 单独一套 `CLI: error: …` 格式 | 等于承认两套诊断体系；CLI 与库内本应共用 sink 与计数 |

## 4. 后果

- **可见行为变化**：CLI 用法错误的输出从 `tatum: no input file` 变成
  `tatum: error[CL005]: no input file`；配置文件错误去掉 `tatum: ` 前缀。
  TC-080 收紧后**不再存在 `error: message` 形态**，`too many errors` 也带
  `[CL016]`。`guide-user-manual.md`、`09-operations.md`、`syntax-v0.1.md`
  与 `testing.md` 的相应表述已同步。
- **公共 API 破坏**：`TatumDiagSink` 签名变化。仓库内 7 个 sink 实现点
  （`preproc.c` 的 cast、6 个单测文件）同步修改；仓库外无消费者。
  `code` 参数的语义在 TC-080 后从「可 NULL」变「非 NULL」，但签名未再变。
- `run_fail.cmake` 的 `EXPECT_ERRORS` 计数正则先放宽、TC-080 再收紧为只认
  带码形态：放宽是为了分批推进时不集中爆红，收紧是因为已无第二种形态。
- 新增 `docs/diagnostics.md`（生成物，登记进 `00-index.md`）与一条 CTest
  门禁用例。
- 码表将成为**对外承诺**：一旦发布，码的含义不再改变，废弃走「保留 +
  标注」而非删除。因此 D8 的粒度判断必须一次做对，宁可先拆细。

## 5. 验证

- **机制级**：单测覆盖带码渲染的四种上下文（file+列 / file+行 / file 无
  行 / 无 file），并统计 `code == NULL` 的次数恒为 0；`TATUM_DIAG_*`
  常量值与内部枚举一致。
- **契约级**：CLI Golden 断言 `tatum: error[CL005]: no input file` 完整
  前缀；配置错误断言 `: error[CL0xx]: ` 且**不带** `tatum: ` 前缀。
- **门禁级**：`gen_diag_codes.py --check` 通过；注入四种违规（重复码、
  未登记码、僵尸码、同码两级）各判红一次。
- **回归级**：Debug + Release 完整 ctest 全绿；全量往返数字不变。

## 6. 复审触发条件

1. ~~全部前缀打完码~~：已由 TC-079 达成（586/586 = 100%），TC-080 按本条件
   完成收紧——D2 改为必需契约、旧无码接口与 `default_sink` 无码分支删除、
   覆盖率成为门禁，落地细节见 D9。后续若新增前缀，同样按必需契约起手，
   不再走「先可选、后收紧」的两段式。
2. 出现需要「同一码两种级别」的真实场景：重新评估 D8 的「一个码一个
   级别」，或将级别从码表移到码的实例上。
3. 用户要求按码抑制（`--no-warn-AS014` 一类）：本 ADR 不含抑制机制，
   届时要新立 ADR 说明抑制的作用域（单文件 / 全局 / 配置项）与交互。
4. 发布 1.0：码表进入弃用策略（`docs/diagnostics.md` 需标注稳定性承诺
   的生效版本）。
