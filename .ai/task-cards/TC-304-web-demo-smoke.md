---
card_id: TC-304
title: 网页演示器无头冒烟接入 CTest
level: L1
status: Confirmed
owner: funnyddq
created: 2026-12-10
confirmed: 2026-12-10
related_adr: -（测试自动化，不改语言行为与公共 CLI 契约）
related_task: development-status 的「唯一真人工项：网站演示器」
related_inv: [INV-01, INV-08]
---

# TC-304 网页演示器无头冒烟接入 CTest

## 目标

1. 把已有的无头浏览器冒烟 `website/scripts/demo-smoke.mjs` 注册为 CTest
   用例 `web_demo_smoke`，让演示器的 10 个交互示例进入常规回归。
2. 依赖缺失时按跳过处理，不把环境问题算成失败：Node < 22（无内建
   `WebSocket`）或找不到 Chrome/Edge 时以 **77** 退出（CTest
   `SKIP_RETURN_CODE`）；断言失败仍以 **1** 退出。
3. 订正 `docs/testing.md` §4.4 与 `docs/development-status.md` 中「演示器
   不进 CTest / 唯一真人工项」的表述。

## 依据

- 演示器冒烟本体：`website/scripts/demo-smoke.mjs`（零第三方依赖，
  用 Node 22+ 的 `fetch`/`WebSocket` 驱动本机 Chrome/Edge 的 CDP）。
- 既有跳过模式：`tests/lexer_diff/diff_lexer_dfa.py`（Node 缺失时 77）
  与 `tests/CMakeLists.txt` 的 `SKIP_RETURN_CODE 77`。
- 用例说明同步：`tests/gen_test_docs.py` 要求 `test-cases.cmake` 与
  注册的 CTest 用例双向一致（多写一条也会失败）。

## 变更级别与理由

L1：只增加测试注册与脚本的环境缺失出口，不改语言行为、公共 CLI
契约、生成物或验证矩阵；不需要 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `website/scripts/demo-smoke.mjs`：`findBrowser()` 找不到浏览器时
     返回 `null`（不再抛异常）；入口先检查 `WebSocket` 是否为函数，
     两种情况都打印跳过原因并 `process.exit(77)`；更新文件头用法说明。
   - `tests/CMakeLists.txt`：在 `Python3_Interpreter_FOUND` 块内用
     `find_program(TATUM_DEMO_NODE NAMES node nodejs)` 找 Node；找到则
     `add_test(NAME web_demo_smoke COMMAND <node> website/scripts/demo-smoke.mjs)`，
     设置 `SKIP_RETURN_CODE 77`、`TIMEOUT 300`；未找到时仍注册同名用例，
     命令改为 `Python3 -c "...; sys.exit(77)"` 并打印跳过原因。
   - `tests/test-cases.cmake`：新增 `web_demo_smoke` 条目（GROUP
     「检查脚本」），随后重新生成 `docs/test-cases.md`。
   - `docs/testing.md` §4.4、`docs/development-status.md`、
     `docs/development-log.md`、`.ai/sessions/`、本卡。

2. **取向**：测试注册放在已有的 Python 块内，保持「外部工具在脚本/注册处
   自检、缺失即 77」的既有口径；示例、断言与截图逻辑全部复用演示器现有
   实现，不在 CMake 里复制业务判据。

3. **兼容性与影响面**：不新增/删除 CTest 用例名以外的契约；CTest 总数
   287→288；`docs/web/**` 页面与演示器数据零改动；无 Node 或有 Node 但无
   浏览器的机器上表现为 SKIP 77，不产生失败。

4. **被否决的方案与理由**：
   - **未找到 Node 就不注册**：`gen_test_docs.py --check` 要求
     `test-cases.cmake` 与注册集合双向一致，不注册会让同一份数据文件在
     无 Node 机器上被判定「写了说明但未注册」。
   - **直接 `add_test(COMMAND node ...)` 依赖 PATH**：Node 缺失时 CTest
     报失败而非跳过，违背「环境缺失不算失败」。
   - **在 CMake 里内联断言**：重复演示器逻辑，且 Node 语法无法在 CMake
     中执行；判据必须留在 `demo-smoke.mjs`。

5. **验证方式**：`node website/scripts/demo-smoke.mjs` 直跑 10/10 PASS
   （本机 msedge.exe）；`ctest -R web_demo_smoke` 为 Passed；Debug 与
   Release 全量各 **288/288**；`check_docs`、`gen_test_docs --check`、
   `doc_version --check`、`check_context_budget.py`、`git diff --check`。

## 允许改动的文件（白名单）

- `website/scripts/demo-smoke.mjs`
- `tests/CMakeLists.txt`、`tests/test-cases.cmake`、`docs/test-cases.md`
  （生成物，由 `python tests/gen_test_docs.py` 重新生成）
- `docs/testing.md`、`docs/development-status.md`、`docs/development-log.md`
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡

## 明确禁止

- 改 `docs/web/**` 的页面、示例或期望数据；把 `docs/web/tests` 旧语料
  接进本用例（与演示器无关，且与 `tests/golden` 已漂移）。
- 让断言失败以 77 退出，或让环境缺失以非 0/77 退出。
- 手改 `docs/test-cases.md`；绕过 `gen_test_docs --check`。
- 未获提交授权前 git commit/push。

## 测试计划

- 直接运行：`node website/scripts/demo-smoke.mjs` → 10/10 PASS，rc=0。
- 用例级：`ctest --test-dir build -C Debug -R web_demo_smoke
  --output-on-failure` → Passed。
- 全量：Debug 与 Release 各 288/288。
- 文档门禁：`python tests/check_docs.py --selftest`、
  `python tests/gen_test_docs.py --check`、`python tests/doc_version.py
  --check`、`python tools/check_context_budget.py`。
- 卫生：`git diff --check`。

## 验收

- [x] `demo-smoke.mjs` 在 Node < 22 或无浏览器时 77，断言失败仍 1
- [x] `web_demo_smoke` 注册、Passed，CTest 总数 288
- [x] 演示器示例与断言逻辑零改动（页面实际 10 条）
- [x] 受控文档已升版并同步
- [x] 未获提交授权前不 git commit/push

## 需要同步的文档

- [x] `docs/testing.md` §4.4（已纳入 CTest、SKIP 77 条件；0.37→0.38）
- [x] `docs/development-status.md`（CTest 287→288、人工项表述；2.206→2.207）
- [x] `docs/development-log.md`（编年条目；0.392→0.393）
- [x] `.ai/handoff-practices.md`（依赖外部工具的用例注册口径）、交接记录

## 实际改动 / 偏离项（完成后填写）

**实际改动**

- `website/scripts/demo-smoke.mjs`：`findBrowser()` 未找到浏览器时返回
  `null`；入口先检查内建 `WebSocket`（Node 22+），与浏览器缺失一并打印
  原因并 `process.exit(77)`；断言失败仍 `process.exitCode = 1`；文件头补
  退出码说明。
- `tests/CMakeLists.txt`：Python 块内 `find_program(TATUM_DEMO_NODE NAMES
  node nodejs)`，用单次 `add_test(NAME web_demo_smoke COMMAND ...)` 注册；
  找到 Node 时直接运行演示器脚本，未找到时以 Python `-c` 打印原因并
  `sys.exit(77)`；`SKIP_RETURN_CODE 77`、`TIMEOUT 300`。
- `tests/test-cases.cmake`：新增 `web_demo_smoke`（GROUP 检查脚本）；
  `python tests/gen_test_docs.py` 重生成 `docs/test-cases.md`（289 条，
  含只读扫描到的 `fuzz_short`）。
- 文档：`testing.md` §4.4、`development-status.md` 计数与人工项、
  `development-log.md` 编年、`.ai/handoff-practices.md` §2、
  `.ai/sessions/SESSION-20261210-11.md`、本卡。

**偏离项**

- 注册方式在实现中调整：设计原写「if/else 各 `add_test`」，首次运行
  `test_docs_sync` 报「CMakeLists 中注册了同名用例」，因为
  `gen_test_docs.py` 静态扫描 `add_test` 不执行条件分支。改为先设
  `TATUM_DEMO_SMOKE_CMD` 列表、只调用一次 `add_test`，语义与跳过行为不变。
- 无其他白名单外改动；`docs/web/**` 零改动。

**验收勾选**

- [x] `node website/scripts/demo-smoke.mjs` 10/10 PASS，rc=0（msedge.exe）
- [x] `ctest -R web_demo_smoke` Passed（Debug，约 4–5 s）
- [x] Debug 全量 288/288；Release 全量 288/288
- [x] `check_docs.py --selftest`、`gen_test_docs.py --check`、
      `doc_version.py --check`、`check_context_budget.py` 全过；
      `git diff --check` 无输出
- [x] 未提交（未获授权）
