---
card_id: TC-073
title: 诊断分级与稳定错误码（机制 + CLI/IO 全量打码）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-21
related_adr: [ADR-0056]
related_task: [TC-071 延续 / 诊断质量持续项]
related_inv: [INV-06, INV-07]
---

# TC-073 诊断分级与稳定错误码

## 目标

把诊断从「格式稳定的散文」变成「可机器匹配的契约」：

1. 码空间 `<两字母前缀><三位序号>`（ADR-0056 D1），本批落 `CL`（命令行与
   配置）与 `IO`（文件读写与 OOM）两个前缀。
2. 分级常量上公共头（`TATUM_DIAG_NOTE/WARNING/ERROR`），值固定为
   `-1/0/1`，替换内部魔法数（D3）。
3. `TatumDiagSink` 增加 `code` 参数（D4）。
4. `src/cli.c` 的 43 处裸 `fprintf(stderr, "tatum: …")` 与 `outfile.c` 的
   6 处收进诊断系统（D5）。
5. 码表单一数据源 `src/diag_codes.def` + 生成物 `docs/diagnostics.md` +
   `gen_diag_codes.py --check` 门禁（D6）。

改完后：

- CLI 用法错误输出为 `tatum: error[CL005]: no input file`；配置错误为
  `config.jsonc:3: error[CL012]: …`（不带 `tatum: ` 前缀）。
- 退出码契约零变化：`0` 成功 / `1` 有错误诊断 / `2` 致命。
- 未打码的 387 个调用点**输出格式不变**（仍是 `error: msg`），门禁公布
  覆盖率。
- 完整 ctest 新增至少 1 条（码表门禁）并全绿。

## 依据

- `docs/adr/0056-diagnostic-codes.md`（D1–D8）
- `docs/syntax-v0.1.md` §8.4（诊断是多错误的、上限只约束错误）
- `docs/keywords.md` §7（`-o` 重复、前缀字符等用法错误的口径）
- `docs/09-operations.md` §7（退出码与 stderr 契约，INV-06/INV-07）
- 未完成事项：`docs/development-status.md` 的「诊断分级/错误码」待决项
- 上游：用户 2026-11-21 选定「诊断分级与错误码」，并以卡片确认
  「机制 + CLI/IO 全量」「`error[AS014]:` 格式」「CLI 一并收敛」

## 变更级别与理由

L2：语言可见行为（诊断输出格式）+ 公共 API 契约（`TatumDiagSink` 签名）
+ 新增生成物（`docs/diagnostics.md`）。三项都在 `adr/README.md` §1 的
「必须开 ADR」清单里，故先立 ADR-0056。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `include/tatum/tatum.h`：新增 `TATUM_DIAG_*` 三个宏；`TatumDiagSink`
     加 `const char *code` 参数并更新注释（`NULL` 表示未打码）。
   - `src/diag.h`：`DIAG_*` 改为引用公共常量；`DiagSink` 同步签名；新增
     `diag_error_c/diag_warn_c/diag_note_c` 及 `_at` 变体（码在前）。
   - `src/diag.c`：`emit/report` 透传 `code`；`default_sink` 渲染
     `file:line:col: error[CL005]: msg`，`code == NULL` 时退回旧格式
     `file:line:col: error: msg`；无文件上下文为 `tatum: error[CL005]: msg`。
   - `src/diag_codes.def`（新增）：`DIAG_CODE(码, 级别, 描述)` 逐行。
   - `src/cli.c`：43 处改走 `diag_error(NULL, 0, …)`（无文件上下文）；
     配置文件错误改走 `diag_error_at(file, line, 0, …)`，**去掉**手工拼的
     `tatum: ` 前缀。
   - `src/outfile.c`：6 处打 `IO` 码。
   - `src/diag.c` 的 `diag_oom`：打 `IO001`。
   - `src/preproc.c`：`(DiagSink)opt->diag_sink` 的 cast 随签名一起改。
   - `tests/unit/test_diag.c`、`test_directives.c`、`test_lang_asm.c`、
     `test_lang_disasm.c`、`test_lang_exec.c`、`test_lang_obj.c`（若有）：
     sink 签名同步。
   - `tests/gen_diag_codes.py`（新增）：生成 + `--check`，含自检。
   - `tests/golden/run_fail.cmake`：`EXPECT_ERRORS` 计数正则放宽为兼容
     `: error: ` 与 `: error[XX000]: `。
2. **取向**
   - `diag_*` 旧接口保留（无码），新增 `_c` 变体带码。这样 387 个未打码
     调用点零改动，D2 的「可选契约」在代码层也是显式的。
   - 码作为字符串字面量出现在调用点（`diag_error_c("CL005", …)`），不引入
     枚举：枚举要为未打码点编一个「无码」哨兵，且码表跨文件共享时容易漏
     更新头文件。字符串由门禁校验是否在 `.def` 中，等价且更省事。
   - `default_sink` 里码的渲染集中在一处，CLI 与库内共用，不各写一遍。
3. **兼容性与影响面**
   - 未打码诊断：字节级不变（含 `error: ` 后的空格）。
   - 已打码诊断：`error[CL005]: ` 替换 `error: `。
   - 配置文件错误：去掉 `tatum: ` 前缀，位置语义与源文件诊断统一。
   - 公共 API 破坏：仓库内 7 处 sink 定义同步；仓库外无消费者。
4. **被否决的方案与理由**
   - 码只进 message 字符串：库用户只能正则抠码（ADR-0056 §3）。
   - 每调用点一个唯一码：码表 437 条且大量语义重复（§3）。
   - 用枚举做码：未打码点的哨兵值、跨文件头同步成本高于字符串 + 门禁。
5. **验证方式**
   - 单测：`code == NULL` 与带码两种渲染各一例；`TATUM_DIAG_*` 与
     `DIAG_*` 取值一致。
   - Golden：CLI 用法错误断言完整前缀；配置错误断言无 `tatum: ` 前缀。
   - 门禁：`gen_diag_codes.py --check` 通过，并对四类违规各注入一次判红。
   - 回归：Debug + Release 完整 ctest；全量往返 `ok 2719 / bad 5` 不变。

## 允许改动的文件（白名单）

- `include/tatum/tatum.h`
- `src/diag.h`、`src/diag.c`、`src/diag_codes.def`（新增）
- `src/cli.c`、`src/outfile.c`、`src/preproc.c`（仅 sink cast 一行）
- `tests/CMakeLists.txt`（注册码表门禁）
- `tests/gen_diag_codes.py`（新增）
- `tests/golden/CMakeLists.txt`（新增/调整 CLI 契约用例）
- `tests/golden/run_fail.cmake`（计数正则放宽）
- `tests/test-cases.cmake`、`docs/test-cases.md`（生成物）
- `tests/unit/*.c`（仅 sink 签名同步，不改断言语义）
- `docs/diagnostics.md`（新增生成物）
- `docs/adr/0056-diagnostic-codes.md`、`docs/adr/README.md`
- `docs/syntax-v0.1.md`、`docs/keywords.md`、`docs/09-operations.md`
- `docs/guide-user-manual.md`（示例输出）
- `docs/testing.md`、`docs/08-security-privacy.md`（§7 诊断可追踪性）
- `docs/00-index.md`、`docs/development-status.md`、`docs/development-log.md`
- `.ai/task-cards/TC-073-diagnostic-codes.md`
- `.ai/sessions/SESSION-20261121-*.md`

## 明确禁止

- 不得改任何汇编/编码/解码行为；`src/lang_asm.c`、`lang_disasm.c` 的
  **逻辑**零改动（本批不给它们打码，属后续批次）。
- 不得改退出码取值（`0/1/2`）或 `--max-errors` 的语义。
- 不得给未打码调用点补「假码」凑覆盖率。
- 不得手改生成物 `docs/diagnostics.md`、`docs/test-cases.md`。
- 不得引入新依赖（生成器只用 Python 标准库）。

## 测试计划（先于实现填写）

- 新增用例：CTest `diag_codes_check` → `tests/gen_diag_codes.py --check`。
- 红阶段：先写 `.def` 与生成器，在**未实现渲染**时跑 golden 契约用例，
  预期因输出仍是 `tatum: no input file` 而失败；再实现渲染转绿。
- 门禁自检：`--self-test` 对四类违规（重复码 / 未登记码 / 僵尸码 /
  同码两级）各喂一份人造 `.def` + 源码，断言均判红。
- 失败路径：`code` 非法格式（如 `cl5`、`C0005`）应被门禁拒绝。

## 验收

- [x] 红阶段证据：`test_diag` 在补 `(void)code` 前报 C4113（参数列表不一致）；
      契约用例在实现前必红（`tatum: no input file` 不含码），实现后转绿
- [x] 绿阶段：Debug + Release 完整 ctest 各 **249/249**（246 → 249）
- [x] `gen_diag_codes.py --check` 绿，`--self-test` 5/5（四类违规 + 正例）
- [x] 覆盖率写入 `docs/diagnostics.md`：**49/496（9.9%）**
- [x] 生成物已重新生成（`gen_test_docs.py --check`：249 个用例）
- [x] 受控文档升版且本卡只做一轮 `+0.1`
- [x] 提交信息含 type 前缀与编号锚点
- [x] 无新增编译警告（Debug / Release 均 0）

## 需要同步的文档

- [x] `docs/diagnostics.md`（新增，生成物）
- [x] `docs/adr/0056-diagnostic-codes.md` + `docs/adr/README.md` 索引行
- [x] `docs/syntax-v0.1.md` §8.4（码与分级）
- [x] `docs/keywords.md` §7.3（用法错误的诊断形态，新增小节）
- [x] `docs/09-operations.md` §7（退出码与 stderr 契约）
- [x] `docs/guide-user-manual.md` §2.1（退出码与诊断形态）
- [x] `docs/testing.md` §1.1 矩阵行 + §4.2 `NO_CASE` + §4.4 脚本说明
- [x] `docs/00-index.md`（文档地图与生成物两处登记）
- [x] `docs/development-status.md`、`docs/development-log.md`、`plan/roadmap.md` §12
- [x] `.ai/sessions/SESSION-20261121-02.md`
- [x] `docs/08-security-privacy.md` 无需改动：`diagnostics.md` §5 讲的是终端
      注入与 T-07 控制字符转义（不在本批范围），与错误码无关；白名单此条
      系设计时的误记

## 实际改动 / 偏离项（完成后填写）

**改动清单**

- `include/tatum/tatum.h`：新增 `TATUM_DIAG_NOTE/WARNING/ERROR`（值与旧魔法数
  一致）；`TatumDiagSink` 增加 `const char *code` 参数。
- `src/diag.h`/`src/diag.c`：`DIAG_*` 改为引用公共常量；新增
  `diag_{error,warn,note}_c(_at)` 与 `diag_tool_error_c`；`default_sink` 渲染
  `error[CL005]:`，新增「有文件无行号」分支；`diag_oom` 打 `IO001`。
- `src/diag_codes.def`（新增）：19 个码（`CL001`–`CL015`、`IO001`–`IO004`）。
- `src/cli.c`：43 处裸 `fprintf` 全部改走诊断（脚本批量 + dry-run 复核），
  配置错误去掉 `tatum: ` 前缀。
- `src/outfile.c`：6 处打 `IO002`/`IO003`/`IO004`。
- `src/dbg.c`：`dbg_sink` 同步签名并在码存在时渲染 `[码]`。
- `tests/unit/` 9 个文件 + `tests/unit/nasm_macros/test_nasm_macros.c`：sink
  签名同步（`(void)code`），`test_diag.c` 额外捕获 `last_code` 并新增 4 组断言。
- `tests/gen_diag_codes.py`（新增）：生成 + `--check` + `--self-test`。
- `tests/golden/CMakeLists.txt`：新增 `golden_cli_no_input_code`、
  `golden_cli_config_error_code`；`tests/golden/run_fail.cmake`：`EXPECT_ERRORS`
  正则兼容带码形态 + 新增 `NO_CASE`。
- `tests/CMakeLists.txt`：注册 `diag_codes_check`；`tests/test-cases.cmake` 登记
  3 条新用例，`docs/test-cases.md` 重生成（249）。
- `docs/diagnostics.md`（新增生成物）、`docs/00-index.md`（两处登记）。

**红/绿证据**

- 红：`test_diag` 在漏改 `test_nasm_macros.c` 时 `/W4` 报 C4113；`test_diag`
  首轮在第 183 行报 `8 != 9`（我自己数错了新增的 error 条数），改正后通过。
- 绿：Debug / Release 各 249/249；`--self-test` 5/5；`--check` `OK 19 个码 /
  49/496`；五道门禁 + `doc_version --check` 全绿。

**与设计方案的差异**

1. 多加了 `golden_cli_config_error_code` 的 `FAIL_REGULAR_EXPRESSION`：正向
   匹配只能证明「带了码」，证不了「`tatum: ` 前缀真的去掉了」。
2. `run_fail.cmake` 新增 `NO_CASE` 参数——原驱动总追加 `CASE`，表达不了
   「缺输入文件」。
3. `src/dbg.c` 顺手渲染码（签名变更的必然连带），当前实际输出零变化。

**未解决问题**：9 个前缀 387 处未打码；按码抑制未做；`diag_codes.def` 的
「废弃码保留」规则只有文字约定，脚本暂不支持 `deprecated` 标记。
