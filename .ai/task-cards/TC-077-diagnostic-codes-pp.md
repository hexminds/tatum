---
card_id: TC-077
title: 诊断码推进第五批：PP 前缀清零（预处理器 109 处）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-21
related_adr: [ADR-0056]
related_task: [TC-073, TC-074, TC-075, TC-076 延续]
related_inv: [INV-06]
---

# TC-077 诊断码推进第五批：PP 前缀清零

## 目标

把预处理器（`src/preproc.c`）的 **109 个诊断调用点**一次清零，同时顺带收掉同
文件驱动层里 `IO`/`CL` 的 15 处（复用既有码 + 两个新 IO 码）：

| 前缀 | 调用点 | 码数 | 说明 |
| --- | --- | --- | --- |
| `PP` 预处理器 | 94 | 74 | 条件编译、宏定义/调用、`%local`、上下文栈、包含、字符串、`%rep`、派发、用户诊断、回溯附注 |
| `IO`（复用/新增） | 12 | 5 | `IO002`/`IO003`/`IO004`/`IO006`（新）/`IO007`（新） |
| `CL`（复用） | 3 | 3 | `CL002`/`CL007`/`CL010` 各扩一句描述 |
| 合计 | **109** | **74 + 2** | 码表 106 → **182** |

覆盖率 **180/586（30.7%）→ 289/586（49.3%）**；未打码前缀只剩 `AS`（297）、
`DS`、`DB`。

## 依据

- `docs/adr/0056-diagnostic-codes.md` D1（前缀按模块划分）、D2（可选契约）、
  D6（码表门禁）、D8（码绑定语义、按修复动作分族）
- 上游：TC-076 收口后用户在卡片中选择「PP（94 处）」

## 变更级别与理由

L2（语言可见行为：诊断行多出 `[码]`）。不新立 ADR：本批是 ADR-0056 D7 的第
五次执行。**但有一处对外行为变化需要记**：`%error`/`%warning` 是脚本自己发的
消息，打码后输出形如 `error[PP071]: <脚本消息>`，见方案第 4 条。

## 设计方案（编码前必填）

1. **分族判据（本批先定口径，再逐条赋码）**。同一个码必须同时满足三条：
   (a) 同一语法构造；(b) 同一修复动作；(c) 同一级别。据此：
   - 合并：`%elif`/`%else`/`%endif` 找不到 `%if` → `PP001`（同一构造：条件块，
     修复动作都是「补 `%if` 或删掉这条」）。
   - 合并：`%elif` 在 `%else` 之后、`%else` 重复 → `PP002`（同一构造里的顺序
     错误，修复动作都是「调整分支顺序」）。
   - 拆开：`%endmacro` 孤立 → `PP022`，`%endrep` 孤立 → `PP069`（不同块的结束
     指令，属不同构造；与 `PP001` 的区别是条件块只有一个构造）。
   - 拆开：形参表未终止 `PP016` / 宏调用实参表未终止 `PP034` / `%str` 实参表
     未终止 `PP035`（三个不同构造，虽然修复动作都是补右括号）。
   - 拆开：`SY` 式的级别差异同样适用——`%error` 与 `%warning` 必须两个码。
2. **文案 → 码的映射，不按行号**。109 处里有 18 组重复文案（`cannot write
   output file` 6 处、`macro expansion depth exceeds` 3 处……），重复文案在
   同级别下必然同义，用「(级别, 归一化文案) → 码」查表正好自动合并。
   唯一的例外是 `%s`：`handle_user_diag` 的 error 与 warning 两个出口文案相同、
   级别不同，靠级别键区分（`PP071` / `PP072`）。
3. **结构特征定位，不用行号**：一次性脚本 `temp/tc077_fill.py` 复用
   `temp/pp_survey.py` 的「抹注释 + 括号配对」定位器，dry-run 逐条打印
   `文件:行 <- 码 [原函数] 文案`，确认 109 条无遗漏后再 apply。插入后有两个
   必须做的收尾：续行缩进对齐到新左括号列（`tc077_align.py`，54 处）、
   超宽行折行（`tc077_wrap.py`，19 处，基线本来就有 2 行超宽）。
4. **用户主动诊断也给码**：`%error`/`%fatal` → `PP071`、`%warning` → `PP072`。
   理由：码表是「这条诊断是什么」的稳定标识（D1），脚本/CI 按码过滤时
   「这是我自己发的」与「tatum 发现的问题」必须可区分。代价是输出从
   `error: <msg>` 变成 `error[PP071]: <msg>`，由 D2 允许。
5. **顺带收掉驱动层 15 处**（本不在 `PP` 范围，但同文件、只剩这些）：
   - 复用 `IO002`（写标准输出失败）、`IO003`（打开输出文件失败）、`IO004`
     （写输出文件失败）——三处文案与既有码一一对上，不新立。
   - 新增 `IO006`（无法打开输入文件）：`IO005` 是「已打开但读取出错」，
     语义不同不能混。
   - 新增 `IO007`（无法创建临时文件）：临时文件是中间产物，修复动作是查
     临时目录/磁盘，与「打开输出文件」不同。
   - 复用 `CL002`（`-D` 的宏名非法）／`CL007`（从 stdin 读入时 `--dependencies`
     要求先给 `-o`）／`CL010`（输入输出是同一文件）。三条描述各扩一句。
6. **测试影响**：`tests/unit_tests.py` 的 `test_fail_location` 断言
   `…:1:1: error: unknown directive`，打码后必然不匹配——改为连码一起钉住
   （`error\[PP070\]`）。其余 golden 失败用例只匹配消息正文，不受影响；
   `test_diag.c` 的端到端断言只看 `last_msg`/`last_line`，不看 `code`。

## 验收标准

- [x] `PP` 前缀零未打码点；`preproc.c` 全文件零未打码点
- [x] `gen_diag_codes.py --check` 绿，码表 106 → **182**，覆盖率
      **180/586 → 289/586（49.3%）**；`--self-test` 5/5
- [x] `PP` 段每码都至少有一个调用点（无僵尸码），描述无 ASCII 逗号
- [x] Debug + Release 完整 ctest 全绿（各 249/249）
- [x] 无新增编译警告（Debug / Release 均 0）；`src/preproc.c` 无 >84 列行
- [x] 受控文档升版（本轮 `+0.1`）
- [ ] 提交信息含 type 前缀与编号锚点

## 实际改动 / 偏离项（完成后填写）

**改动清单**

- `src/preproc.c`：109 处诊断调用点全部打码（94 处 `PP` + 15 处 `IO`/`CL`）。
- `src/diag_codes.def`：新增 74 个 `PP` 码、新增 `IO006`/`IO007`、扩
  `CL002`/`CL007`/`CL010` 的描述；码表 106 → **182**。
- `tests/unit_tests.py`：`test_fail_location` 断言改为钉住 `error[PP070]`。
- `tests/golden/CMakeLists.txt`：同一条断言的 CTest 侧同步改。
- `tests/golden/run_fail.cmake`：末尾转发从 `cmake -E echo` 改为 `message()`
  （见下方「顺带修的基础设施问题」）。
- `docs/diagnostics.md`（生成物）、`docs/development-status.md`、
  `docs/development-log.md`、本卡、`.ai/sessions/SESSION-20261121-06.md`。

**红/绿证据**

- 红：`unit_tests.py -k fail_location` 报「正则未匹配」，实际输出
  `...:1:1: error[PP070]: unknown directive '%bogus'`——证明码已进二进制、
  且在位置与消息之间。
- 绿：`diag_codes --check` `OK 182 个码 / 289/586`；`--self-test` 5/5；
  Debug / Release 各 **249/249**；五道文档门禁 + `doc_version` 全绿。

**顺带修的基础设施问题（本批计划外）**

`run_fail.cmake` 用 `execute_process(COMMAND cmake -E echo "${stderr}")` 把整段
stderr 当成一个命令行参数转发给 ctest。`golden_fail_rmacro_depth` 的 257 行
回溯链有 25 KB，每行加 7 字节的 `[PP073]` 后越过 Windows 命令行长度上限，
`execute_process` **静默失败**，CTest 报「正则未找到」而 `Output` 段为空。
改成 `message("${stderr}")`。若不修，本批会被误判成「诊断丢了」。

**与设计方案的差异**

1. 原计划「94 处归 `PP`」，实际 `PP` 侧 94 处、驱动层 15 处，与卡的目标表
   一致；码数是 74 而非预估的 75（`PP002` 合并了两处顺序错误）。
2. 新增了 `IO007`（无法创建临时文件），方案里预估为「归 `IO003` 扩描述」；
   实际拆开——临时文件的修复动作是查临时目录/磁盘，与「打开输出文件」不同。
3. 用户诊断（`%error`/`%warning`）确定给码，方案第 4 条已论证。

**未解决问题**：`AS`（297，最大头）→ `DS`/`DB`；按码抑制仍未做。
