---
card_id: TC-333
title: 文档门禁扩展到全子目录与自述一致性
level: L2
status: Done
owner: funnyddq
created: 2026-12-12
confirmed: 2026-12-12
completed: 2026-12-12
related_adr: [ADR-0232]
related_task: [D5]
related_inv: [INV-01]
---

# TC-333 文档门禁扩展到全子目录与自述一致性（ADR-0232 D5）

> **授权说明**：ADR-0232 已于 2026-12-12 获 funnyddq 明确批准（D1–D5 全部），
> 卡状态 `Confirmed`，可开工。

## 目标

`python tests/check_docs.py` 在现有检查之外，新增两类失败能力：① 任一
`docs/` 子目录的实际 `.md` 文件集与其登记清单不一致时报错（本次审计发现
的 `comparison/` 漏登 2 份即属此类）；② 索引自述与表格矛盾的固定断言
（「06 十份」与表格行数、索引中 `§N` 引用指向存在的章节）。改完后故意
删掉一份报告的登记行，门禁必须变红。

## 依据

- ADR-0232 D5：门禁覆盖全子目录 + 自述一致性断言，红阶段先有失败用例。
- `docs/00-index.md` 开头「登记边界」段：根目录 / `adr/` / `comparison/` /
  其余子目录各自的清单与核对方式（2026-12-12 L0 新增）。
- `tests/check_docs.py`：现有 `check_adr_index()`、`check_index_coverage()`、
  `check_links()`、`check_id_refs()`。
- `AGENTS.md` §8：不得放宽判据、不得为过测试删用例。

## 变更级别与理由

L2：验证矩阵调整（新增门禁检查项，改变哪些文档改动会红），按
`change-control.md` §1 属 L2；需 `Accepted` ADR（ADR-0232）与 `Confirmed` 卡。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `tests/check_docs.py`：新增 `check_subdir_coverage()` 与
  `check_index_selfstatements()`；在主流程按序调用；`--json` 统计字段增加
  两项计数。
- `tests/test_check_docs.py`（若已存在同名测试文件则用之，否则新建）：为
  两类新检查各写一条红阶段用例，构造临时 docs 树故意制造漏登记与自述矛盾。
- `docs/development-status.md`、`docs/development-log.md`：登记新检查项后
  的门禁计数变化。

### 2. 取向

- **子目录覆盖**：对每个受控子目录定义「清单提供者」——`adr/` 读
  `adr/README.md` 的 `](/<file>.md)` 链接；`comparison/` 读
  `comparison/README.md`；其余子目录（`process/`、`plan/`、`reference/`、
  `onboarding/`、`external-tools/`、`compatibility/`）读 `00-index.md`
  对应节。取「目录实际 `.md` 文件集 − 清单链接集」与反向差集，两边都须为空。
  `superpowers/` 按既有豁免跳过（§4 明确排除 frontmatter 要求）。
- **自述一致性**：实现为可证伪的窄断言，不做泛化的 `§N` 文本解析（文中
  `§2.5`/`§6` 等是跨文档引用，泛化判定会误报）。首版只放一条：
  `00-index.md` §1.1「06 为什么是 N 份文件」的中文数字 N = 06 表格行的
  `.md` 链接数（当前「十」= 10）。跨文档章节引用的目标存在性由既有
  `check_links()` 覆盖，不重复实现。断言写在 `check_self_claims()`，
  新增断言须同步加自检用例。
- **复用**：沿用现有 `Path`/正则/错误收集与 `--json` 输出，不引入新依赖
  （INV-05）；新增函数签名为 `(root: Path) -> tuple[int, list[str]]`，
  与现有 `check_*` 一致。
- **迁移顺序**：先实现检查并红，再在同一卡内补齐所有现存漏登记/矛盾使绿；
  不得先补后加检查。

### 3. 兼容性与影响面

- 不改任何受控文档的契约内容；只改门禁脚本与测试。
- `check_docs.py` 的退出码契约（通过 0 / 失败 1）与 stdout 摘要格式不变，
  新增检查项以同一错误列表呈现。
- 门禁变严后，当前恰好通过的其他子目录可能暴露未知漏登记；验收前必须
  跑全量并逐条处理，不允许通过改判据豁免。

### 4. 被否决的方案与理由

- **只加检查、不追溯补齐**：门禁上线即红，CI 长期红灯会诱导他人关闭检查，
  违反 `AGENTS.md` §8「不得关闭警告/放宽判据」。
- **通用 Markdown AST 解析自述**：需引入第三方包，违反 INV-05；且「七份/十份」
  这类数字矛盾用显式断言表即可判定，AST 收益不抵成本。
- **把全子目录登记都搬进 `00-index.md` 一张大表**：会让本已 25 KB 的地图
  继续膨胀，与 `check_context_budget.py` 的加载预算目标相反；分层下钻 + 双向
  差集已能发现漂移。

### 5. 验证方式

- 红阶段：`python tests/test_check_docs.py`，预期 2 条新用例失败（漏登记、
  自述矛盾各 1）；记录命令与失败数。
- 绿阶段：同命令通过；`python tests/check_docs.py` 输出新的检查项计数且 0 error。
- 回归：故意在 `docs/comparison/` 增加一份临时报告但不登记，确认门禁红；
  删除临时文件后恢复绿。
- 门禁：`doc_version.py --check`、`check_context_budget.py --boot`。

## 允许改动的文件（白名单）

- `tests/check_docs.py`
- `tests/test_check_docs.py`（若不存在则新建自测入口）
- `docs/development-status.md`、`docs/development-log.md`（数字同步）
- `.ai/sessions/`、本卡

## 明确禁止

- 不得为通过测试放宽既有判据、删除既有检查或加豁免白名单。
- 不得手改任何生成物；不得改 ADR-0232 正文。
- 通用禁止项见 `AGENTS.md` §8。

## 测试计划（先于实现填写）

- 新增/修改测试：临时 docs 树 + `check_docs.py` 子进程调用。
- 红阶段命令与预期失败：`python tests/test_check_docs.py`，2 条新用例失败。
- 失败路径：子目录多一份文件、少一份文件、清单链接指向不存在文件、
  索引自述份数与表格行数不符、`§N` 指向不存在章节。

## 验收

- [ ] 红阶段：先写测试并看到失败（记录命令 + 失败数）
- [ ] 绿阶段：实现后相关测试全绿（记录命令 + 通过数）
- [ ] 按 `AGENTS.md` §2.2「CLI 选项/诊断」「新增/修改 CTest 用例」行执行完整验证
- [ ] 生成物已重新生成并通过检查脚本
- [ ] 受控文档已升版且本卡只做一轮 `+0.1`
- [ ] 提交信息含 type 前缀与编号锚点
- [ ] 无新增编译警告

## 需要同步的文档

- [ ] `docs/development-status.md`（门禁检查项数）
- [ ] `docs/development-log.md`（编年条目）
- [ ] `docs/adr/README.md`（ADR-0232 状态与承接关系）

## 实际改动 / 偏离项（完成后填写）

- 改动：`tests/check_docs.py` 新增 `check_subdir_coverage()`（8 个受控子目录
  的实际文件集 vs 清单链接集双向差集）与 `check_self_claims()`（06 自述份数
  vs 表格链接数）；接入 `run()` 的 stats（`subdir`/`claims`）；fixture 增补
  `comparison/` 与 06 表格行；`--selftest` 增加 2 类注入用例、计数改 12。
- 偏离 1：卡里原写「新建 `tests/test_check_docs.py`」，实际复用脚本内建
  `_selftest()` 注入机制（项目既有惯例，无需新增测试文件）。理由：同一校验
  入口、临时目录隔离、退出码语义一致，避免两套 runner。
- 偏离 2：卡里原写「§N 引用指向存在章节」断言，实际只实现 06 份数断言。
  理由：`§2.5`/`§6` 等是跨文档引用（syntax-v0.1/AGENTS），泛化解析会误报；
  跨文档目标存在性由既有 `check_links()` 覆盖，不重复实现。两者均在实现前
  改了本卡方案，非按实现回填。
- 红阶段：`python tests/check_docs.py --selftest` → `selftest: 2 个失败`
  （子目录报告未登记、索引自述份数与表格不符），rc=1。
- 绿阶段：同命令 → `selftest: OK (12 类错误均被检出)`，rc=0；
  `python tests/check_docs.py` → OK，305 docs / 232 ADR / 0 错误。
- 未解决：无。
