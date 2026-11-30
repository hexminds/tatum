---
title: 协作流程与外部贡献
doc_id: ONBOARDING-WORKFLOW
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# 协作流程与外部贡献

> 本文给新人一条可执行主线。变更分级、任务卡、DoR/DoD、TDD 与提交的
> 权威分别在 `docs/process/*` 与 `AGENTS.md`；冲突时以它们为准。
> 外部开发者先读 §9 的许可边界，再决定能不能执行本文命令。

## 1. 先选角色

| 角色 | 你负责 | 不负责 |
| --- | --- | --- |
| `OWNER` | 范围、L3 批准、发布、外部授权 | 日常实现细节 |
| `A`（AI Agent） | 在授权范围内读、改、验证、报告 | 自行接受 L3、自行提交/推送 |
| `ARCH` | 架构不变量、跨模块设计、ADR 评审 | 单独接受 L3 |
| `D` | 实现、修缺陷、补测试、同步文档 | 越过任务卡白名单 |
| `T` | 用例、对拍、回归、测试报告 | 改产品行为来让测试通过 |
| `REV`/`SEC` | 代码/文档评审、安全边界 | 代替 OWNER 做范围决策 |
| `DOC` | 文档框架、术语、版本、索引 | 改生成物源头之外的内容 |
| `REL` | 构建、发布、回滚、部署 | 未经授权推送/发布 |

完整职责与决策权见 [`../roles.md`](../roles.md)。

## 2. 一条主线

```text
读状态 → 复述目标 → 判 L0–L3 → L2/L3 先写 ADR → 写设计方案
→ 建任务卡 → Confirmed 后实现（先失败测试）→ 按验证矩阵验证
→ 同步文档 → 交接 → 提交（获授权后）
```

每一步的停止条件：

- 目标说不清「改完后哪条命令的哪段输出会变」：停，向 `OWNER` 确认。
- 级别判不清：按高一级处理。
- 没有 `Confirmed` 卡（黄区及以上）：停，不写实现代码。
- 发现两份文档冲突：按 `AGENTS.md` §10 停手记录，不自行统一。

## 3. 变更分级：用例子判断

| 级别 | 典型改动 | 例子 | 需要什么 |
| --- | --- | --- | --- |
| L0 | 文档措辞、注释、格式、补测试 | 修正 `02-glossary.md` 的错别字；补一条不改变行为的断言 | 任务卡可省略；升版 + 文档门禁 |
| L1 | 内部实现细节、纯数据行、局部重构不改契约 | 在 `tools/insns.dat` 补一条已核对的数据行；把工具脚本移入子目录 | 任务卡；不需要 ADR |
| L2 | 语言可见行为、公共 API/CLI、诊断文案、生成物契约、验证矩阵 | 改 `tatum --help` 的选项名；改一条诊断文案；改生成物格式 | **Accepted ADR + Confirmed 卡** |
| L3 | `AGENTS.md` 红线、架构不变量、项目定位/Non-goals、文档框架本身 | 改「不生成可执行文件」的 Non-goal；改 00–09 编号规则 | **ADR + OWNER 明确批准** |

判断不清按高一级。完整触发清单见
[`../process/change-control.md`](../process/change-control.md) §1。

### 3.1 L0 例子：修正一个术语错别字

```sh
# 1. 定位
rg -n "指令形式|变体" docs/02-glossary.md

# 2. 只改一处，不顺手重构
#    编辑 docs/02-glossary.md

# 3. 正文有改动必须升版
python tests/doc_version.py --bump docs/02-glossary.md

# 4. 跑门禁
python tests/check_docs.py
python tests/gen_test_docs.py --check
python tests/doc_version.py --check

# 5. 自查 diff；不要自行提交，除非已获提交授权
git diff -- docs/02-glossary.md
```

预期：三条门禁都 OK；diff 只有目标段落和 `version` 一行。

### 3.2 L1 例子：补一条指令数据行

先读 [`../guide-add-instruction.md`](../guide-add-instruction.md)，
确认编码来源（SDM 章节或 NASM/iced-x86 对照）、`isa` 门控与 Golden
期望，再开卡。典型命令：

```sh
# 1. 改数据源，不改生成物
#    tools/insns.dat

# 2. 重新生成
python tools/gen_insn_tables.py

# 3. 检查生成物与数据源一致
python tests/check_insn_tables.py

# 4. 跑对拍与相关 Golden
ctest --test-dir build -C Debug -R "nasm_diff|iced_check|golden" --output-on-failure

# 5. 文档/用例索引同步
python tests/gen_test_docs.py --check
```

失败时先判断是数据行错、生成器错还是对拍标签过期；不要手改
`src/lang_insn_tables.h` 或把已知差异留在 `EXPECT` 标签里。

### 3.3 L2 例子：改一条用户可见诊断

顺序不能反：

1. 写 ADR（`docs/adr/NNNN-*.md`），说明现状、选项、取舍、影响面、
   迁移与验证；状态先 `Proposed`，获 `OWNER` 批准后改 `Accepted`。
2. 开任务卡，白名单只列要改的文件。
3. 先写失败测试（Golden 或断言），确认失败原因是「旧文案」而不是环境。
4. 改实现与文档，重生成 Golden/诊断表，跑完整 Debug/Release CTest。
5. 同步 `docs/diagnostics.md`、`guide-*`、`09-operations.md` 等受影响文档。

没有 ADR 就改诊断文案，属于越级。

## 4. 任务卡：授权边界

黄区及以上改动必须有一张
`.ai/task-cards/TC-<三位>-<slug>.md`，且 `status: Confirmed`。最小例子：

```markdown
---
card_id: TC-181
title: 修正 glossary 的术语错别字
level: L0
status: Confirmed
owner: funnyddq
created: 2026-11-30
related_adr: []
related_task: []
related_inv: [INV-01]
---

# TC-181 修正 glossary 的术语错别字

## 目标
把 `02-glossary.md` §2 的「变体」改为「指令形式」，不改语义。

## 依据
- 用户指令（日期）
- `AGENTS.md` §7 术语红线

## 变更级别与理由
L0：只改措辞，不改行为、契约或生成物。

## 设计方案
1. 改动点与文件：`docs/02-glossary.md` 一处措辞。
2. 取向：采用术语表既有名称，不新增术语。
3. 兼容性：无 API/CLI/生成物影响。
4. 被否决方案：新增同义词条目（会造成第二套叫法）。
5. 验证：`check_docs.py`、`doc_version.py --check`。

## 允许改动的文件（白名单）
- `docs/02-glossary.md`

## 测试计划
纯文档；用三条文档门禁回归。

## 验收
- [ ] 措辞与术语表一致
- [ ] `check_docs.py` OK
- [ ] `doc_version.py --check` OK
```

模板与字段解释见 [`../process/task-card.md`](../process/task-card.md)。

## 5. DoR：开工前六问

| # | 条件 | 自检问题 |
| --- | --- | --- |
| 1 | 目标可判定 | 改完后哪条命令的哪段输出会变？ |
| 2 | 范围有边界 | 这次**不做**什么？ |
| 3 | 依据可查 | 规范章节 / ADR / 代码路径在哪？ |
| 4 | 验证方式已定 | 哪个 CTest 用例、检查脚本或外部工具？ |
| 5 | 授权级别已定 | L0/L1/L2/L3？L2/L3 的 ADR/批准在哪？ |
| 6 | 上下文已加载 | 必读文档与最新交接读完了吗？ |

六项任一不满足，先补齐或提问，不猜。详见
[`../process/definition-of-ready.md`](../process/definition-of-ready.md)。

## 6. TDD：红 → 绿 → 重构

正确性相关改动（编码器、词法、解析器、执行器、数据行）必须先看到
**预期失败**：

```sh
# 1. 红：新增/修改用例，期望新行为
ctest --test-dir build -C Debug -R <新用例名> --output-on-failure

# 预期：失败信息指出“实际旧行为 vs 期望新行为”，
# 不是找不到文件、缺 NASM、路径错等环境失败。

# 2. 绿：改实现，只改任务卡白名单
ctest --test-dir build -C Debug -R <新用例名> --output-on-failure

# 3. 回归：相关模块 + 全量
ctest --test-dir build -C Debug --output-on-failure
```

若红阶段失败原因是环境（缺工具、路径、权限），先修环境；不得把环境
失败当成红阶段。豁免与判定见
[`../process/tdd-policy.md`](../process/tdd-policy.md)。

## 7. 验证矩阵：改什么跑什么

| 变更类型 | 除构建外的必做验证 |
| --- | --- |
| 纯文档/注释 | 相关文档门禁；不重跑构建与 CTest |
| 指令数据行/编码表 | 重新生成 + `check_insn_tables.py` + `nasm_diff`/`iced_check` + 完整 Debug/Release CTest |
| 编码器/词法/解析器/执行器 | 失败测试 + 模块测试 + 完整 Debug/Release CTest |
| 配置项/默认值/合并逻辑 | `--show-config` Golden + 优先级测试 + 文档同步 |
| 词法 DFA/语料/生成器 | `check_lexer_dfa.py` + C/JS 差分 + `--dump-tokens` Golden |
| 新增/修改 CTest | `tests/test-cases.cmake` + 重生成 `docs/test-cases.md` + `--check` |
| CLI 选项/诊断/退出码 | 成功/失败路径 Golden + stdout/stderr/rc 契约 + 文档同步 |

权威表在 [`../testing.md`](../testing.md) §1.1。

## 8. 收尾、提交与评审

### 8.1 收尾清单

- [ ] `git diff` 只含任务卡白名单内的文件；
- [ ] 测试红→绿记录、失败输出与通过输出都在；
- [ ] 生成物已重新生成并通过对应 `--check`；
- [ ] 受控文档已升版，`doc_version.py --check` 通过；
- [ ] `development-status.md`、`development-log.md`、交接记录已更新；
- [ ] 缺陷已登记 `.ai/bug-log.md`（如有）。

### 8.2 提交格式

```text
<type>(<scope>): <编号锚点> <描述>
```

例：

```text
fix(lang-asm): TC-181 修正 mov 立即数编码
docs(onboarding): TC-180 新增入门手册与 30 天 tutorial
```

正文空行后用 bullet 写：改了什么、验证结果、核对方式。`type` 取
`feat`/`fix`/`perf`/`refactor`/`test`/`docs`/`build`/`ci`/`chore`
等；编号锚点（TC/ADR）必填。

### 8.3 分支与推送

- 内部默认在 `master` 上工作，一批改动一个提交；批与批之间保持线性。
- 需要对比实验才开分支（`exp/<主题>-<变体>`），合回后删除。
- **提交/推送授权只来自用户当次明确要求或已批准计划**；未获授权不得
  提交或推送。`master` 永不 `push --force`。
- 提交前钩子会跑文档门禁；失败必须修内容，不得 `--no-verify`。

详见 [`../process/branching-strategy.md`](../process/branching-strategy.md)。

### 8.4 评审看什么

1. 目标与任务卡是否一致，白名单外有没有改动；
2. 失败测试是否真的先红，判据是不是行为而不是环境；
3. 生成物是否只从源头生成，`--check` 是否通过；
4. 文档、Golden、诊断、CLI 契约是否同步；
5. 有没有把 NASM 行为当设计标准、有没有放宽判据。

## 9. 外部贡献：先许可，后流程

Tatum 是**专有软件**，根目录 [`LICENSE`](../../LICENSE) 是唯一授权依据：

1. **默认只读**：未获书面授权，只能阅读与备份，不得克隆后构建用于
   生产、复制代码到其它项目、分发或再许可。
2. **贡献条款**：`LICENSE` §3 规定，主动提交的贡献按该文件条款处理，
   并授予版权持有人使用、修改、分发与再许可的权利；但**没有公开的
   CLA/DCO/Issue 模板/PR 流程**。
3. **先联系**：外部开发者若要提交代码或文档，先通过 Hexminds
   Corporation 公布的联系方式取得书面授权，约定范围、分支、评审与
   署名方式；不要直接向 `master` 推送。
4. **不提交无权内容**：第三方代码、语料、二进制、生成物、客户数据、
   密钥与个人信息一律不要放进 PR/Issue。
5. **安全问题**：不要公开披露未修复漏洞；先私下联系版权持有人。

获授权后的最短路径：

```text
读 CONTRIBUTING.md → 确认授权范围 → 按 02 的 L0/L1 流程开卡
→ 在约定分支实现 → 跑验证矩阵 → 提交给约定评审人
```

未获授权时的合法路径：阅读文档、在授权范围内提问、报告文档错别字
（不附代码）。不要因为「GitHub 能点 Fork」就认为许可允许贡献。

## 10. 报告缺陷的最小信息

```text
版本 / 提交：
平台：Windows 11 / Ubuntu 24.04 / macOS ...
命令：
输入（最小 .asm）：
期望：
实际：
退出码 / stdout / stderr：
是否稳定复现：
```

不要只写「汇编报错」；没有最小输入与期望输出，维护者无法判断是缺陷、
用法问题还是环境问题。

## 11. 本页完成标准

- [ ] 能用自己的话解释 L0–L3，并给出一个例子；
- [ ] 能写出一张含五要素的任务卡；
- [ ] 能说清红阶段失败与环境失败的区别；
- [ ] 能按验证矩阵选出自己改动要跑的命令；
- [ ] 能说清内部提交授权与外部许可边界。

下一步：[`03-codebase-tour.md`](./03-codebase-tour.md)。
