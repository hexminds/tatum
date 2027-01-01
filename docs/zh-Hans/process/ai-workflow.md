---
title: AI 协作流程
doc_id: PROCESS-AI-WORKFLOW
version: 0.20
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
source_of_truth: true
---

# AI 协作流程

> **与 [`AGENTS.md`](../../AGENTS.md) 的关系**：[`AGENTS.md`](../../AGENTS.md) 是契约摘要（优先级、权限、分级、红线），本文件是**流程的操作展开**：任务生命周期、上下文加载、收尾动作。冲突以 [`AGENTS.md`](../../AGENTS.md) 为准；本文件不新增约束。验证矩阵在 [`../testing.md`](../testing.md) §1.1，完成判据在 [`definition-of-done.md`](definition-of-done.md)。[`AGENTS.md`](../../AGENTS.md) §2 指向本文件。

## 1. 角色与权限

本项目由单人（funnyddq）与 AI 协作完成，权限差异体现在「AI 能自己决定什么」：

角色代号、职责边界、阅读路径与决策权见 [`../roles.md`](../roles.md)；本节只保留 AI 的权限分级。

| 级别 | 可自主执行 | 必须先获得确认 |
| --- | --- | --- |
| 🟢 绿区 | 跑检查脚本、补测试、改文档措辞、格式整理、读代码与文档 | — |
| 🟡 黄区 | 在已批准的任务组内实现、内部重构、补数据行、写文档草稿 | 任务组范围或验收标准变更 |
| 🔴 红区 | 起草提案 | 改 [`AGENTS.md`](../../AGENTS.md) 红线、改语言可见行为、改公共 API/CLI 契约、改验证矩阵、删除文档、改生成物契约、git 历史操作 |

判断不清按高一级处理。红区动作无论是否已在计划中，都要先确认。

## 2. 任务生命周期

```
0. 读必读文档（§2.1、§3）
1. 复核上一轮交接记录（.ai/sessions/ 最新一份）
2. 复述目标与关联文档条款，含糊处先提问
3. 判定变更级别（change-control.md §1）
4. L2/L3 先补 ADR；L0/L1 可直接开工
5. **写设计方案 → 建任务卡**（task-card.md §2「设计方案」五要素）；
   黄区及以上卡 `Confirmed` 后才写实现代码；
   红区等确认
6. 实现：先写失败测试（核心代码），再写实现（tdd-policy.md）
7. 验证：按 `../testing.md` §1.1 的验证矩阵
8. 收尾：同步文档、写交接记录、报告测试结果（§5）
```

### 2.1 阶段零：新会话启动

每次新会话（尤其用户说「继续开发计划」时）按以下顺序开始，不得凭记忆跳过。
**唯一必读全文的文档是
[`docs/development-status.md`](../development-status.md)。**

阅读分级：

- **必读全文**：[`docs/development-status.md`](../development-status.md)（≤ 20 KB）、
  `.ai/sessions/` 最新一份（先从 [`INDEX.md`](../../.ai/sessions/INDEX.md) 找）。
- **按需定位**：[`.ai/handoff-practices.md`](../../.ai/handoff-practices.md)
  按主题给出实操陷阱的「症状 → 判据 → 权威出处」，动构建/测试/编码器/反汇编/对象格式/诊断/前端前只读对应节，
  不整读；[`docs/context-map.md`](../context-map.md)
  给出每份文档的章节 → 起始行 → 约体量，用它定位后只读 1–3 段。
  当前任务组见 [`docs/plan/roadmap.md`](../plan/roadmap.md)；
  编码细节见 [`docs/design-insn-tables.md`](../design-insn-tables.md)
  相关批次；语言行为见 [`docs/syntax-v0.1.md`](../syntax-v0.1.md)
  相关章；测试策略见
  [`docs/testing.md`](../testing.md) 相关小节。
- **禁止整读**：[`tracking/development-log.md`](../development-log.md)、
  [`docs/test-cases.md`](../test-cases.md)、`tests/test-cases.cmake`、
  `tools/insns.dat`、`src/lang_*_tables.h`、`docs/web/index.html`、
  Golden 文件、已归档计划，以及 `temp/`、`build/` 下的输出。用 `grep` 或检查脚本定位后按行号读取。
- **读取方式**：先查 `context-map.md`，再用 `Read` 的 `offset`/`limit`；
  单次 `Read` 建议不超过 150 行，超过 300 行的文档不得整读。
- **体积门禁**：`python tools/check_context_budget.py`（已在
  pre-commit 注册）限制 status ≤ 20 KB、单份交接 ≤ 8 KB、
  单张任务卡 ≤ 24 KB、`AGENTS.md` ≤ 16 KB。
  超限说明该写进历史（`../../../tracking/development-log.md`）而不是堆在快照里。

```sh
grep -nE '^## |^### ' docs/plan/roadmap.md
grep -nE '^## ' tracking/development-log.md | tail -10
python tools/check_context_budget.py
```

十步（外加第 0 步硬门禁）：

0. **量启动成本**：`python tools/check_context_budget.py --boot`。
   它按「AGENTS.md + status 全文 + 最新交接」
   估算 token；合计超过 20,000 时脚本退出码为 1。
   **超限时先把数字报告给用户，再决定是否继续**——不要默默开工，也不要自行删文档瘦身。
1. **读当前状态**：[`development-status.md`](../development-status.md)——确认阶段、最近
   5 条、下一步建议与未完成事项；
   更早的历史用 `grep` 定位 `../../../tracking/development-log.md`，不整读。
2. **读计划范围**：[`plan/roadmap.md`](../plan/roadmap.md)
   的对应任务组 —— 确认纳入范围、依赖与验收标准；
   风险见 [`plan/risks.md`](../plan/risks.md)。
3. **读技术依据（只读相关章节）**：编码/类型词/元组 →
   [`design-insn-tables.md`](../design-insn-tables.md)；
   语言行为 → [`syntax-v0.1.md`](../syntax-v0.1.md)；
   独立计划 → `plan/archive/<plan>.md`；测试策略 → [`testing.md`](../testing.md)。
4. **检查工作区**：`git status` 应干净；
   有未提交改动先确认归属，不得覆盖；
   `git log --oneline -10` 确认上一批提交。
5. **建立基线**：按 [`operations.md`](../operations.md)
   §2 的命令构建 Debug 并跑完整 ctest；
   未全绿不得开始新功能。输出重定向到 `temp/`，只看摘要或失败尾部。
6. **明确范围**：需求不明确或涉及语言设计时先向用户确认；
   多步骤任务先写计划。
7. **开发**：按 [`AGENTS.md`](../../AGENTS.md) §2.2
   与 [`tdd-policy.md`](tdd-policy.md) 执行；
   指令数据必须经 NASM + iced-x86 双核对；新增配置必须同时更新默认值、合并逻辑、文档与测试。
8. **收尾**：[`../../../tracking/development-log.md`](../development-log.md) 追加本批记录，
   整体重写 [`development-status.md`](../development-status.md)，
   同步设计/规范文档；跑 Debug 与 Release 全套测试（纯文档除外，
   见 [`../testing.md`](../testing.md) §1.1），
   核对 [`definition-of-done.md`](definition-of-done.md)。
9. **提交**：检查 `git diff` 无无关改动；提交信息带 type 前缀与编号锚点；
   提交授权见 [`AGENTS.md`](../../AGENTS.md) §9。
10. **报告**：按 [`definition-of-done.md`](definition-of-done.md) §7 输出；
    确认每个遗留问题已写入 status 的「未完成事项」表与 log 对应条目。

已完成批次以 [`../../../tracking/development-log.md`](../development-log.md)、
[`development-status.md`](../development-status.md)
与 git 历史为准，不得重复实施或凭记忆判断其未完成。

### 2.2 阶段一至五

| 阶段 | 要点 |
| --- | --- |
| 一、理解任务 | 读相关源码、设计文档与现有测试；明确需求与预期行为；确定修改范围 |
| 二、设计方案 | 产物是任务卡「设计方案」小节：改动点与文件、取向、兼容性影响、被否决方案、验证方式；涉及语言设计先定语义与语法 |
| 三、实施修改 | 小规模、可验证的改动；遵循现有风格；避免无关重构；新增或更新用例 |
| 四、构建与测试 | 必要构建 → 相关测试 → 完整套件（纯文档除外）→ 分析失败 → 必要时跨平台验证。**强制步骤，不得跳过** |
| 五、检查与报告 | 核对变更无无关修改；文档与实现一致；生成物已重生成并通过检查；更新 log 与 status；按 [`definition-of-done.md`](definition-of-done.md) §7 如实报告 |

## 3. 上下文加载矩阵

按任务类型决定读什么，避免整读大文件（[`../index.md`](../index.md)
§1.4 与 §2.1 禁止整读生成物与大型数据文件）。

| 任务类型 | 必读 | 按需 |
| --- | --- | --- |
| 任何任务（起点） | [`AGENTS.md`](../../AGENTS.md)、[`docs/development-status.md`](../development-status.md)、`.ai/sessions/` 最新 | [`docs/context-map.md`](../context-map.md)、[`docs/index.md`](../index.md) |
| 新增指令（第一层） | [`AGENTS.md`](../../AGENTS.md) §2.2–§3、[`docs/guide-add-instruction.md`](../guide-add-instruction.md)、[`docs/design-insn-tables.md`](../design-insn-tables.md) §2 | [`docs/syntax-v0.1.md`](../syntax-v0.1.md) §9 |
| 新编码种类（第三层） | 上者 + [`docs/high-level-design.md`](../high-level-design.md) 相关模块 + `src/lang_asm.c` 匹配/发射路径 | 相关 ADR |
| 词法 / 语法 / 宏 | [`docs/macro-system.md`](../macro-system.md) 或 [`docs/syntax-v0.1.md`](../syntax-v0.1.md) 对应章节 | [`docs/high-level-design.md`](../high-level-design.md) §2–§3 |
| 文档批次 | [`../index.md`](../index.md) §1.4、[`../testing.md`](../testing.md) §1.1、[`../index.md`](../index.md) §1 | [`docs/index.md`](../index.md)、相关文档 |
| 配置 / CLI | [`docs/keywords.md`](../keywords.md) 第 7 节、[`docs/testing.md`](../testing.md) 的 Golden 说明 | `src/opts.c` |
| 构建 / 跨平台 | [`../operations.md`](../operations.md) §2、[`../high-level-design.md`](../high-level-design.md) §7、[`docs/operations.md`](../operations.md)、[`docs/testing.md`](../testing.md) | `.gitattributes`、`CMakeLists.txt` |

读取上限：单轮任务开工前读的文档不超过 6 份；
需要更多时先说明理由。

## 4. 定位命令（避免整读）

```sh
grep -nE '^## |^### ' docs/design-insn-tables.md   # 看章节结构
sed -n 'START,ENDp' docs/syntax-v0.1.md            # 只读相关区间
grep -n 'avx512' tools/insns.dat | head            # 定位数据行
```

大文件（`tests/test-cases.cmake`、[`docs/test-cases.md`](../test-cases.md)、
`tools/insns.dat`、`src/lang_*tables.h`）只允许用 `grep` 或检查脚本访问，不整读。

## 5. 收尾动作

每轮结束前必须完成（[`definition-of-done.md`](definition-of-done.md)）：

1. `git diff` 无无关修改。
2. 按 [`../testing.md`](../testing.md) §1.1 跑完检查；
   报告格式见 [`definition-of-done.md`](definition-of-done.md) §7。
3. 生成物已重新生成（涉及时）。
4. [`docs/development-status.md`](../development-status.md)
   的状态、下一步、未完成事项已更新。
5. [`tracking/development-log.md`](../development-log.md) 追加本批条目。
6. 写 `.ai/sessions/` 交接记录（[`session-handoff.md`](session-handoff.md)）。
7. 发现并修复的缺陷登记到 [`tracking/bug-log.md`](../../tracking/bug-log.md)；
   NASM 等外部工具自身的缺陷登记到 [`reference/nasm-bugs.md`](../reference/nasm-bugs.md)。
8. 触及风险项的，更新 [`plan/risks.md`](../plan/risks.md)
   的状态（[`risks.md`](../plan/risks.md) §3）。
9. 把本轮新增的可复用实操陷阱同步到
   [`.ai/handoff-practices.md`](../../.ai/handoff-practices.md)
   （[`session-handoff.md`](session-handoff.md)
   §4 模板有对应勾选）；没有新增写「无」。
   这是跨 AI 的交接入口——只写进工具本机私有记忆不算完成。

## 6. 反模式（发现即停）

- 没读代码/文档就断言功能存在或已完成。
- 没构建、没测试就声称完成；伪造测试记录。
- 为了让测试通过而改预期值、删用例、放宽判据。
- 手改生成物。
- 把遗留问题留在聊天里，不写进 status/log。
- 一次改动顺手重构无关模块。
- 在 `insns.dat` 里插入数据行时不确认行序（见 ADR-0002）。
- 默认动作当成已获授权（见
  [`notification-protocol.md`](notification-protocol.md) §2）。
