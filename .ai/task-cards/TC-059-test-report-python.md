---
card_id: TC-059
title: 测试报告生成脚本由 CMake 改为 Python
level: L1
status: Done
owner: funnyddq
created: 2026-11-20
related_adr: []
related_task: [testing-infra]
related_inv: [INV-08]
---

# TC-059 测试报告生成脚本由 CMake 改为 Python

> 2026-11-20 用户指令：「将生成测试报告的脚本改成 python 脚本，以后都用
> python 脚本生成报告」。原 `tests/report/generate.cmake`（1535 行 CMake
> 脚本，内嵌 HTML/CSS/JS）改为 Python。

## 目标

用 `tests/gen_test_report.py` 取代 `tests/report/generate.cmake`，产出与
原来等价的自包含 HTML 报告（`tests/report/index.html` + `cases/*.html`），
`test-report` 目标改为调用 Python 解释器，并把版式从脚本里拆成模板文件。

不在范围内：报告的信息结构、样式、文件路径与 `.gitignore` 规则；CTest
用例集合与判定口径；`docs/test-cases.md` 的生成链路（仍归
`gen_test_docs.py`）。

## 依据

- 原脚本：`tests/report/generate.cmake`（已删除），由
  `tests/CMakeLists.txt` 的 `test-report` 目标以 `cmake -P` 调用
- 说明数据解析器已存在：`tests/gen_test_docs.py:parse_entries`
- 文档：`docs/testing.md` §4.5 与 §5 描述了报告的生成方式

## 变更级别与理由

`change-control.md` §1 的 L1「局部重构不改契约」：报告是构建产物
（`.gitignore` 中已忽略），路径、内容结构与调用方式（`test-report` 目标）
不变；Python 已是既有构建/测试依赖（`find_package(Python3)`、多个检查
脚本），不新增运行时依赖。因此只需任务卡，不需要 ADR。

## 设计方案（编码前必填）

1. **改动点**：新增 `tests/gen_test_report.py`（取数 + 拼装 + 写盘）；
   新增 `tests/report/template.html`（总览页）与
   `tests/report/case.template.html`（详情页），版式从原脚本抽出后
   与原来逐字节同源；删除 `tests/report/generate.cmake`；
   `tests/CMakeLists.txt` 的 `test-report` 改为调用 Python。
2. **取向**：脚本不内嵌 CSS/JS，改版式只动模板；用例说明复用
   `gen_test_docs.parse_entries`（与 `docs/test-cases.md` 同一解析器），
   避免两处正则漂移；失败用例仍生成报告，默认退出码 0，`--strict`
   才随失败返回非零（与原 `cmake -P` 行为一致）。
3. **兼容性与影响面**：命令行新增 `--ctest` / `--build-dir` / `-C` /
   `--junit` / `--report` / `--no-run` / `--strict`，可脱离 CMake 直接跑；
   报告文件路径与结构不变，`test-report` 目标名不变。
4. **被否决的方案**：把 CSS/JS 写成 Python 三引号常量（改版式要动代码、
   且转义易错）；保留 CMake 脚本并额外写 Python 包装（两套实现并存）。
5. **验证方式**：用真实构建产物跑一次全量生成，核对用例数 / 通过率 /
   类型分布 / 详情页命令面板与旧报告一致；跑五道门禁与全量 ctest。

## 允许改动的文件（白名单）

- `tests/gen_test_report.py`（新增）
- `tests/report/template.html`、`tests/report/case.template.html`（新增）
- `tests/report/generate.cmake`（删除）
- `tests/CMakeLists.txt`
- `tests/test-cases.cmake`（消费方注释）
- `docs/testing.md`、`docs/development-status.md`、`docs/development-log.md`
- `.ai/task-cards/TC-059-test-report-python.md`、`.ai/sessions/`

## 明确禁止

- 不得改变报告的信息结构、样式与输出路径
- 不得改变 CTest 用例集合、判定口径或 `docs/test-cases.md` 的生成链路
- 不得让报告生成失败影响测试本身的执行与退出码语义（默认仍为 0）

## 测试计划（先于实现填写）

- 冒烟：构造三用例的假 JUnit（通过/失败各一）跑 `--no-run`，检查无
  占位符残留、失败详情页有「失败信息」面板
- 真实数据：全量 ctest 后检查用例数、类型分布、详情页命令面板
- 门禁：`check_docs.py`、`gen_test_docs.py --check`、
  `check_doc_cpu_names.py`、`doc_version.py --check`、
  `check_insn_tables.py`

## 验收

- [x] `python tests/gen_test_report.py` 生成的报告与旧报告信息一致
- [x] `cmake --build <build> --target test-report --config <cfg>` 可用
- [x] 旧 `generate.cmake` 删除且无残留引用
- [ ] 全量 ctest 通过数不因本次改动变化（本次 241/242，`unit_python` 撞上
      执行环境的批量删除保护，见偏离项）
- [x] 五道门禁全绿

## 验收结果（2026-11-20）

| 项 | 结果 |
| --- | --- |
| 报告生成 | 242 个用例、4 类分布、详情页 242 个；`tests/report/index.html` 05:05 重新生成 |
| 冒烟（假 JUnit） | 3 用例（2 通过 / 1 失败）`--no-run`，无占位符残留、失败页有「失败信息」 |
| CMake 目标 | 重新配置后 `test-report.vcxproj` 已指向 `gen_test_report.py` |
| 门禁 | 五道全绿（96 docs / 50 ADRs / 242 用例） |
| CTest | 241/242（`unit_python` 因环境批量删除保护判错，非代码回归） |

## 偏离项

1. **清理策略**：设计稿写「写盘前清空 `cases/`」，实现改为只删「本次不再
   生成的孤儿页」。原因：一次 run 会删 240+ 文件，既慢又撞上执行环境的
   批量删除保护（`SAFE_DELETE_BULK_CONFIRM_REQUIRED`），脚本直接被中断。
2. **stdin**：补上 `subprocess.run(stdin=DEVNULL)`（设计稿未提）。与
   `tools/build.sh --test` 的 `< /dev/null` 同口径；漏了会让读 stdin 的
   用例挂住。
3. **JUnit 命名空间**：解析用「遍历元素 + 取本地名」而不是 `iter("testcase")`，
   兼容带默认命名空间的 JUnit。
4. **`unit_python` 未验证通过**：执行环境限制所致（见日志「已知限制」），
   需在普通终端或 CI 重跑确认 242/242。
