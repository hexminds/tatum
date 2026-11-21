---
card_id: TC-083
title: 交互前端 tatum-dbg 的诊断打码（DB001–DB008，ADR-0058）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-21
related_adr: [ADR-0058, ADR-0056, ADR-0052]
related_task: [TC-082, TC-081]
related_inv: [INV-06, INV-07]
---

# TC-083 `tatum-dbg` 诊断打码

## 目标

把 `src/dbg.c` 的 21 处工具级裸 `fprintf(stderr, "tatum-dbg: …")` 收进诊断
系统，按语义拆成 8 个 `DB` 码，渲染成
`tatum-dbg: error[DB00x]: …`。这是 ADR-0056 D2「无码输出路径已删除」在
交互前端上的最后一块。

## 依据

- `docs/adr/0058-disassembler-dbg-diagnostics.md` D6、D8
- 现状实测：`src/dbg.c` 共 23 处 `fprintf(stderr`，其中 2 处在 `dbg_sink`
  渲染器内（合法），**21 处是需要打码的工具级消息**；`diag_codes.def` 里
  `DB` 前缀零码

## 变更级别与理由

L2：`tatum-dbg` 的 stderr 文案变化（用户可见接口，AGENTS.md §3「诊断」一条），
新增 8 个码。不改交互版式、不改退出码。

## 设计方案（编码前必填）

1. **改动点与文件**

   | 文件 | 改什么 |
   | --- | --- |
   | `src/dbg.c` | `dbg_sink` 加工具级分支；`main()` 顶部建 `Diag` 并绑定；21 处裸输出改 `diag_error_c("DBxxx", NULL, 0, …)` |
   | `src/diag_codes.def` | 追加 `DB001`–`DB008` |
   | `src/diag_codes_table.h` / `docs/diagnostics.md` | 重新生成 |
   | `docs/reference/tatum-dbg.md` | 输出形态与「退出码不由诊断驱动」 |
   | `tests/unit/test_dbg.c`（若无需新建） | 至少覆盖 DB008（未知命令）与 DB004（参数非法） |

2. **码与站点映射（21 处 → 8 个码）**

   | 码 | 站点（`dbg.c` 行号） | 触发 |
   | --- | --- | --- |
   | `DB001` | 146 | 会话输入行超过 `DBG_LINE_MAX`，整行丢弃 |
   | `DB002` | 306 | 汇编源码缓冲已满，该语句丢弃 |
   | `DB003` | 270 / 275 | 交互会话里输入了不允许的指令或伪指令（`bits`/`org` 一类，带 hint 与否两条文案） |
   | `DB004` | 355 / 363 / 419 / 427 / 465 / 490 | 命令参数取值非法（`U`/`D` 的十六进制地址与条数、`O` 的 origin、`B` 的位宽） |
   | `DB005` | 371 / 434 | 地址超出镜像范围（`U` / `D`） |
   | `DB006` | 510 / 515 / 520 | `W` 写文件失败（打不开、写失败、关闭失败） |
   | `DB007` | 592 / 597 / 605 / 616 / 631 | 启动选项非法（`-b`/`-o` 取值、未知选项、意外参数、`opt` 解析失败） |
   | `DB008` | 688 | 未知命令 |

   拆码的依据是「码绑定语义不绑调用点」（ADR-0056 D8）：`B` 的位宽非法与
   `U` 的地址非法都是「你给的参数不对」，一个 `DB004` 就够；而「地址超出
   镜像」（参数合法但越界）与「写文件失败」处置完全不同，必须分开。

3. **取向：形态与上下文**

   `dbg_sink` 增加一个分支，判定条件是「没有源位置」：

   ```c
   if (!file && line == 0) {
       fprintf(stderr, "tatum-dbg: %s[%s]: %s\n", label, code, message);
       return;
   }
   /* 其余分支不变：<dbg>:<会话序号>[:col]: <level>[<code>]: msg */
   ```

   工具级诊断按 `diag_error_c(code, NULL, 0, …)` 调用——`file == NULL`
   与 `line == 0` 同时成立是本分支的判据，不需要新参数。

   **`main()` 顶部先建 `Diag`**：`parse_args` 阶段的 5 处（`DB007`）发生在
   任何 `Dbg` 存在之前，若没有绑定上下文就会落到 `diag.c` 的默认 sink 上
   渲染成 `tatum: error[DB007]`——同一个进程两种前缀。因此：

   ```c
   static Diag g_diag;
   int main(...) {
       diag_init(&g_diag, dbg_sink, NULL);
       diag_set_max_errors(&g_diag, 0);   /* 交互会话不设上限 */
       diag_bind(&g_diag);
       ...
   }
   ```

   `max_errors` 必须显式设 0：交互会话里连打 21 条错命令就会被
   「too many errors」闸住，那是批处理前端的口径，不该管交互。

   `dbg_build` 现有的局部 `Diag` 保留（它每次重建都要设 `max_errors`），
   嵌套 `diag_bind`/`diag_unbind` 会正确恢复外层。

4. **兼容性与影响面**

   - 21 条消息**文本内容不变**，只在 `tatum-dbg: ` 之后插入 `error[DB00x]: `。
     凡是有 golden 或文档引用这些文案的地方同步更新。
   - 退出码不变：`main()` 会话结束仍 `return 0`，不查 `diag_error_count()`。
     这与批处理「error 出现即退 1」不同，要写进 `reference/tatum-dbg.md`。
   - `A`/`D`/`U`/`W` 的 stdout 与交互版式**一字不改**。
   - `DB` 码全部是 `error`，因此**不可抑制**（ADR-0057 D1）；交互会话没有
     配置入口，用不上抑制（见 ADR-0058 §6 条件 4）。

5. **验证方式**

   - **单测**（`test_dbg.c`，必要时新建并注册进 `tests/test-cases.cmake`）：
     喂 `x\nQ\n` 断言 stderr 出现 `tatum-dbg: error[DB008]: unknown command 'x'`；
     喂 `u zz\nQ\n` 断言 `DB004`；喂 `d 100\nQ\n`（org 0 且镜像为空）
     断言 `DB005`。期望值来源：本文第 2 项映射表。
   - **契约级**：`tatum-dbg -b 12 < /dev/null` 断言 `DB007` 且 rc=2
     （启动参数错误仍退 2，与现状一致）。
   - **门禁**：第 7 条（裸 stderr 只在 `*_sink` 内）落地后，`dbg.c` 只剩
     `dbg_sink` 的 3 处渲染，判绿；`diag_codes_check --check` `OK 437`。
   - **回归**：Debug + Release 完整 ctest；`A`/`D`/`U`/`W` 的 stdout 不变。

6. **文档**：`reference/tatum-dbg.md`（输出形态 + 退出码口径）、
   `diagnostics.md`（生成）、`09-operations.md` §7、`adr/README.md`（ADR-0058）、
   `development-status.md`、`development-log.md`。

## 验收标准

- [x] 21 处裸 `fprintf` 全部改码，`dbg.c` 只剩 `dbg_sink` 内的渲染
- [x] 8 个 `DB` 码各至少一个站点；码表 429 → **437**（与 TC-082 合并计）
- [x] `parse_args` 阶段的错误也渲染 `tatum-dbg: error[DB007]:`（不是 `tatum:`）
- [x] 交互会话不因错误条数被 `CL016` 闸住（`diag_init` 默认 `max_errors = 0`）
- [x] `A`/`D`/`U`/`W` 的 stdout 逐字节不变；退出码不变
- [x] 门禁第 7 条对 `dbg.c` 判绿（已接入 `main()`）；`--self-test` 8/8
- [x] Debug + Release 完整 ctest 全绿（各 **260/260**）；两配置 0 警告
- [x] 受控文档升版；`reference/tatum-dbg.md` 同步输出形态（0.5 → 0.6）
- [x] 提交信息含 type 前缀与编号锚点

## 实际改动 / 偏离项（完成后填写）

**落地与设计一致**：21 处 → 8 码（`DB001`×1 / `DB002`×1 / `DB003`×2 /
`DB004`×6 / `DB005`×2 / `DB006`×3 / `DB007`×5 / `DB008`×1，合计 21）；
`dbg_sink` 加工具级分支；`main()` 顶部 `diag_init` + `diag_bind`；
门禁第 7 条接入 `main()` 判红；`reference/tatum-dbg.md` 加形态表。

**偏离 3 处**：

1. **不新建 `tests/unit/test_dbg.c`**，用已注册的 `unit_dbg`
   （`tests/unit_tests_dbg.py`，27 项黑盒）扩到 **30 项**。该套件本来就逐行
   比对 stdout/stderr，再造一份 C 单测得把交互循环在进程内跑起来，成本远大于
   收益；新增三组断言覆盖 `DB001`/`DB004`/`DB005`/`DB006`/`DB007`/`DB008`。
2. **不额外调 `diag_set_max_errors(&g_diag, 0)`**：`diag_init` 的默认就是 0
   （不限制），显式再调一次反而像在覆盖什么。已在 `main()` 上方注释说明
   「交互不设上限是刻意的，与 `TATUM_DEFAULT_MAX_ERRORS` 的批处理口径不同」。
3. **`DB002` 没有单测**：构造 1 MiB 会话源码需要上千次全量重汇编（每提交
   一行就重跑 lex→parse→exec→assemble），代价分钟级。它与 `DB001` 共用同一
   条 sink 路径，靠人工验证。

**顺带修的一处**：`reference/tatum-dbg.md` 里会话内错误的例子原先写
`<dbg>:1:9: error: value 74565 out of range for mov`——那是打码前的形态，
改成实测的 `error[AS023]`，并补了「两种诊断形态」对照表与 `DB` 码清单。

**验证结果**：

- `unit_dbg` 27 → **30** 项（`tool_diagnostics_carry_codes` /
  `startup_option_errors_carry_codes` / `write_failure_carries_code`）。
- 码表 429 → **437**、覆盖率 601 → **622/622**；`--self-test` 8/8。
- 第 7 条门禁判绿：`dbg.c` 只剩 `dbg_sink` 的 3 处、
  `disasm_cmd.c` 只剩 `disasm_sink` 的 3 处。
- `A`/`D`/`U`/`W` 的 stdout 逐字节不变（30 项黑盒全过即为证）。
- CTest **260**，Debug 与 Release 全量均通过；两配置 0 警告。
- 门禁：`check_docs`（111 docs / 58 ADRs / 1833 id refs）、`doc_version`、
  `gen_test_docs`、`check_insn_tables`、`check_doc_cpu_names` 全绿。

**未解决问题**：`DB` 全是 `error`，按 ADR-0057 D1 不可抑制；交互会话没有
配置入口，也用不上抑制（ADR-0058 §6 条件 4）。ADR-0056 D2 的「无码输出
路径已删除」至此在两个前端上都成立。
