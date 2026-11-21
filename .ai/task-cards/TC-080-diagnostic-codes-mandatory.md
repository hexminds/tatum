---
card_id: TC-080
title: 诊断码收紧 D2：码从「可选契约」变为「必需」，删除无码输出路径
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-21
related_adr: [ADR-0056]
related_task: [TC-073, TC-074, TC-075, TC-076, TC-077, TC-078, TC-079 延续]
related_inv: [INV-06]
---

# TC-080 诊断码收紧 D2：码从「可选契约」变为「必需」

## 目标

TC-079 打完后全仓覆盖率 **586/586 = 100%**，ADR-0056 §6 复审触发条件 1
（「全部前缀打完码」）达成。本卡把 D2 的**可选契约**收紧为**必需契约**：

1. 删除 6 个无码接口（`diag_error`/`diag_warn`/`diag_note` 及三个 `_at`），
   内部只剩带码出口；
2. `default_sink` 删掉无码分支，渲染路径从 8 条收敛到 4 条；
3. `too many errors (limit N), stopping` 补码 `CL016`——它是**唯一**残留的
   无码诊断；
4. `gen_diag_codes.py` 把「覆盖率 100%」从**展示指标**升级为**硬门禁**。

## 依据

- `docs/adr/0056-diagnostic-codes.md` D1 / D2 / D6 / D8 / §6 条件 1
- 上游：TC-079 收口后用户指令「开卡，继续」

## 变更级别与理由

L2。用户可见行为：**不再存在 `error: message` 形态的诊断**（全部带
`[码]`），`too many errors` 也带码。内部 API 变更（`src/diag.h` 是内部头，
公共头 `TatumDiagSink` 的 `code` 参数语义从「可 NULL」变「非 NULL」）。
ADR-0056 升 **0.1 → 0.2**（修订 D2、新增 D9、条件 1 标记已触发）。

## 设计方案（编码前必填）

1. **`too many errors` 归 `CL016`，不新立 `DG` 前缀。**
   该条由 `--max-errors` 选项触发，语义是「选项生效导致截断」而非输入问题，
   归 `CL`（命令行解析与配置）站得住。为一个终止说明新增第 12 个前缀，
   成本高于收益——D1 的前缀表在 ADR、`gen_diag_codes.py` 的 `PREFIXES` 与
   多份文档里都有副本，且码「永不删号」会让这个极罕见的码永久占位。

2. **`CL014` 兼作兜底码。** `report()` 入口加：

   ```c
   if (!code) {
       /* D9：码是必需契约；走到这里说明有新调用点漏改。 */
       code = "CL014";
   }
   ```

   `CL014` 原义「内部错误：选项表与分发逻辑不一致」，扩描述为「内部错误：
   出现未处理的分支（选项分发、未打码的诊断点）」。兜底**不静默**：静态
   门禁（第 4 条）抓漏网，运行时兜底保证不退回无码形态。

3. **`default_sink` 单路径。** 四个分支只按 file/line/col 存在性分：

   | 上下文 | 渲染 |
   | --- | --- |
   | file + col | `file:line:col: error[CODE]: msg` |
   | file + line | `file:line: error[CODE]: msg` |
   | file 无 line | `file: error[CODE]: msg` |
   | 无 file | `tatum: error[CODE]: msg` |

4. **覆盖率升级为门禁。** 新增纯函数 `validate_coverage(stats)`，`--check`
   与生成模式都调用；不等即判红并打印缺口条数。`--self-test` 增加一例
   （注入 1 处无码调用），用例数 5 → 6。

5. **测试同步。** `tests/unit/test_diag.c` 的 25 处调用改带码（沿用已登记的
   `CL005`/`IO002`/`CL008` 等）；删除「旧接口不带码」断言，改为断言
   `last_code` **恒非空**。

6. **golden 正则收紧。** `tests/golden/run_fail.cmake` 的 `EXPECT_ERRORS`
   计数从 `: error(\[码\])?: ` 改为 `: error\[码\]: `——这是收紧后可验证的
   收益：任何退回无码形态的回归都会在 golden 层判红。

7. **文档同步。** `09-operations.md` §7、`guide-user-manual.md`、
   `syntax-v0.1.md` §8.4、`testing.md` §1.1、`include/tatum/tatum.h` 注释；
   `docs/diagnostics.md` 与 `tests/report/cases/test_diag.html` 重新生成。

8. **顺手修 `src/cli.c:532` 的 `;;`**（TC-079 折行脚本的残留空语句）。

## 验收标准

- [x] `src/` 与 `tests/` 零无码 `diag_*` 调用；6 个旧接口声明与实现全部删除
- [x] `default_sink` 不再有 `if (code)` 分支；`too many errors` 渲染带 `[CL016]`
- [x] `gen_diag_codes.py --check` 绿且打印 `586/586`；人为注入 1 处无码调用
      时判红（`--self-test` 覆盖该路径，6/6）
- [x] `run_fail.cmake` 正则只认带码形态，golden 全绿
- [x] Debug + Release 完整 ctest 全绿（各 249/249）；两配置 0 警告
- [x] 受控文档升版；ADR-0056 到 0.2；`adr/README.md` 同步
- [x] 提交信息含 type 前缀与编号锚点

## 实际改动 / 偏离项（完成后填写）

**改动清单**

- `src/diag.h` / `src/diag.c`：删除 `diag_error`/`diag_warn`/`diag_note` 与
  三个 `_at` 变体；`default_sink` 收敛为四条渲染路径；`report_limit` 改发
  `CL016`；`report()` 入口对 `NULL` 码兜底 `CL014`。
- `src/diag_codes.def`：新增 `CL016`，`CL014` 描述扩为「内部错误：出现未
  处理的分支（选项分发、未打码的诊断点）」。码表 420 → **421**。
- `src/cli.c`：修掉 TC-079 折行脚本留下的 `;;` 空语句。
- `include/tatum/tatum.h`：`code` 参数语义改为「恒不为 NULL」。
- `tests/unit/test_diag.c`：25 处调用改带码；`Capture` 增 `missing_code`
  计数并断言为 0；新增 `CL016` 断言。断言数 83 → **86**。
- `tests/gen_diag_codes.py`：新增 `validate_coverage()`（生成模式与
  `--check` 都判红）；`--self-test` 5 → **6** 项；生成文档的契约段重写。
- `tests/golden/run_fail.cmake`：`EXPECT_ERRORS` 正则收紧为只认
  `: error[CODE]: `。
- `docs/diagnostics.md`（生成物）、`docs/adr/0056-…`（0.1 → 0.2，D2 改写 +
  新增 D9 + §6 条件 1 标记）、`docs/adr/README.md`、`docs/09-operations.md`、
  `docs/guide-user-manual.md`、`docs/syntax-v0.1.md`、`docs/testing.md`、
  `docs/development-status.md`、`docs/development-log.md`。
- 记忆：`MEMORY.md` 拆分出 `diag-codes.md`/`env-build.md`/`frontend-rules.md`
  三份明细（16.3 KB → 6.8 KB，解决注入截断）。

**红/绿证据**

- 绿：`gen_diag_codes --check` `OK 421 个码 / 586/586`；`--self-test` 6/6；
  Debug / Release 各 **249/249**；`test_diag` 86 checks（两配置）；五道
  文档门禁 + `doc_version` 全绿。
- 实测渲染：`error[AS012]: undefined symbol 'bogus1'`（普通诊断）与
  `error[CL016]: too many errors (limit 2), stopping`（终止说明）。

**与设计方案的差异**

1. 卡里「断言 `last_code` 恒非空」实际落在 `capture_sink` 的 `missing_code`
   计数器上——比逐处 `CHECK_STR` 更能覆盖所有上报路径，且不会因新增用例
   忘了补断言而失效。
2. 计划外多做了一项：`docs/development-status.md` 的「关键数字」表长期
   停留在 TC-074 口径（诊断码写 41 个 / 77-496、`test_lang_disasm` 1500、
   ID 引用 1742），本批按实测一起校正（421 / 586-586 / 1572 / 1755）。

**未解决问题**：`DS`/`DB` 零调用点；码抑制（ADR-0056 §6 条件 3）仍未做，
需新立 ADR。
