---
title: tatum AI 协作契约
doc_id: AGENTS
version: 0.30
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
source_of_truth: false
---

# AGENTS.md — AI 协作契约

**本文件是任何 AI 协作者进入本仓库的第一份、也是强制的一份文档。**这里只放摘要与速查；权威定义见所链接的文档。冲突时按 §1 的顺序处理。

> **本机环境入口**：若本机存在 `.local/AGENTS.local.md`（已 gitignore），会话开始先读；`.local/` 下的主机篇（如 `ubuntu.md`、`silverfox.md`）按需读取，不整读。出处：`ADR-0313` / `TC-535`。

## 1. 优先级（冲突时从高到低）

```
docs/charter.md（范围 / 原则 / 不变量）
  > docs/adr/ 中 Accepted 的 ADR（决策与理由）
  > docs/requirements.md（需求与验收）
  > docs/high-level-design.md 与 docs/design-*.md 等低层设计文档（分层 / 契约 / 算法）
  > docs/traceability.md（追踪关系）
  > docs/plan/（进度与验收标准）
  > docs/process/（流程规则）
  > 代码与注释
  > 本文件（摘要）
```

发现任何层级不一致时，按 §10 处理，**不要自行「顺手统一」**。修改上述任一受控文档需走 [`docs/process/change-control.md`](docs/process/change-control.md)。

**文档双语口径**：`docs/` 根是英文事实源（站点 `/`），`docs/zh-Hans/` 是其中文译文镜像（站点 `/zh-Hans/`，手工维护）。上述优先级链的所有路径均指英文事实源；译文只供阅读，不参与事实源门禁（doc_id / ADR 编号唯一性、索引登记）。**中文镜像版本永远与英文源对齐**：改中文文档时直接复制英文源的 `version:`/`last_reviewed:`，不单独升版（`doc_version.py` 已豁免 `zh-Hans/`）。当前处于框架阶段——译文正文与事实源同为初始内容，英文正文逐批翻译替换；冲突时以英文事实源为准。仓库根 `README.md`（英文）与 `README.zh-Hans.md` 同为双语入口，英文为准。

**默认开发语言为英文**（funnyddq 2026-12-12 指令）：新增的代码与注释、开发文档、ADR、任务卡、交接记录、git 提交信息一律用英文书写。存量中文内容按 `docs/zh-Hans/` 作为译文保留，不追改；被翻译替换的英文文档取而代之成为事实源。本节与既有中文条款是规则说明，不是新内容语言选择的反例。

## 2. 每次任务前必做

1. 读本文件 + `.ai/STATUS.md` + `.ai/sessions/` 最新交接（`development-status.md` 仅里程碑更新、按需查）。
2. 按 [`docs/process/ai-workflow.md`](docs/process/ai-workflow.md) §3 的上下文加载矩阵读文档（≤ 6 份）。
3. 复述目标与关联 FR / INV / ADR；含糊处先提问，**不猜**。**技术选型**：先给背景+示例+≥2 方案优劣表（含被否决项），待用户决定；讨论、选择与理由记入 [技术选型](docs/technology-selection.md) + ADR。
4. 判定变更级别 L0–L3（§5）；L2/L3 标记「需 ADR」。
5. **先定设计方案，再建任务卡**（§2.1、[`docs/process/task-card.md`](docs/process/task-card.md)）；黄区及以上要等卡 `status: Confirmed` 之后才写实现代码。
6. 只改任务卡白名单内的文件；正确性相关任务先写失败测试（[`docs/process/tdd-policy.md`](docs/process/tdd-policy.md)）。
7. 按 §2.2 的验证矩阵执行验证；失败按 [`tdd-policy.md`](docs/process/tdd-policy.md) §8 处理。
8. 勾 DoD、同步文档与[技术选型](docs/technology-selection.md)（四要素+正反例；收口回填诊断与用例）、写交接并补 [`.ai/handoff-practices.md`](.ai/handoff-practices.md)（无则写「无」）、按 §9 提交；交互按 [`process/notification-protocol.md`](docs/process/notification-protocol.md) 三档执行（阻塞即问、需确认先问后动、仅告知收阶段报告）。
9. **已入库代码**真实缺陷一律记入 [`tracking/bug-log.md`](tracking/bug-log.md)（未修标 `Open`，已修标 `Fixed`）；未入库在改问题直接修，不登记。外部工具缺陷记 [`docs/reference/nasm-bugs.md`](docs/reference/nasm-bugs.md)（append-only）；交接只写 ID。

### 2.1 编码前必须定好设计方案（硬约束）

**没有写进任务卡「设计方案」一节的改动，不得写实现代码。** 这是 [`process/definition-of-ready.md`](docs/process/definition-of-ready.md) 六项条件的落地形式，也是本项目最容易漏的一条：跳过方案的改动往往不是写错代码，而是做错了事（补数据行 vs 改形式模型、改实现 vs 改规范）。

方案至少写清五项，缺一项即视为没有方案：

1. **改动点与文件**：每个文件改什么，一句话一个文件。
2. **取向**：数据结构 / 接口 / 编码路径 / 段内偏移与重定位怎么定；复用哪个模块、新增在哪一层。
3. **兼容性与影响面**：会不会改到既有字节、公共 API、CLI 契约或生成物；会的话影响哪些既有 Golden。
4. **被否决的方案与理由**：至少一条。没有备选的方案不是方案。
5. **验证方式**：用例名 + 期望值来源（SDM 表号 / NASM / iced-x86 / 手工推导）。

L2/L3 必须先有 `Accepted` 的 ADR，卡内方案只写实现取向。实现与方案不符时**先改方案**并在卡末「偏离项」记录，不得按实现回填让两者看起来一致。

### 2.2 验证矩阵速查（权威出处：[`docs/testing.md`](docs/testing.md) §1.1）

| 变更类型 | 除构建外的必做验证 |
| --- | --- |
| 纯文档/注释（不涉生成物与测试） | 相关文档检查；不重跑构建与 ctest |
| 指令数据行/编码表 | 重新生成 + `check_insn_tables.py` + `tests/compare_nasm/nasm_diff.py`（入库对拍矩阵）+ NASM/iced-x86 逐字节核对 + 完整 Debug/Release ctest |
| 编码器/词法/解析器/执行器核心代码 | 先写失败测试 + 模块测试 + 完整 Debug/Release ctest |
| 配置项/默认值/合并逻辑 | `--show-config` Golden + 优先级测试 + 文档同步 |
| 词法 DFA/语料/生成器 | `check_lexer_dfa.py` + C/JS 差分 + `--dump-tokens` Golden |
| 新增/修改 CTest 用例 | 更新 `tests/test-cases.cmake` + 重生成 [`docs/test-cases.md`](docs/test-cases.md) 并 `--check` |
| CLI 选项/诊断/退出码 | 成功与失败路径 Golden + stdout/stderr/rc 契约测试 + 文档同步 |

流程速查：[`dev-test-playbook.md`](docs/process/dev-test-playbook.md)；入口 `python tools/verify.py`（`--docs-only`、`--gates-only`、`--only`、`--fast`、默认 T3、`--force`）。**两段式收口**：代码冻结后跑 **1 次** T3（写入 `.verify_stamp.json`）；Handoff 补文档后只跑 `--gates-only`（或命中指纹 `[SKIP]`），免重跑全量。改代码/测试/生成物/配置即非纯文档（[`testing.md`](docs/testing.md) §1.1）。

**对拍脚本必须入库、必须随编码改动运行。** 两路并列：`tests/compare_nasm/nasm_diff.py`（CTest: `nasm_diff_8086`，与 NASM 比字节，缺 NASM 时 SKIP 77）与 `tests/compare_nasm/iced_check.py`（CTest: `iced_check_8086`，用 iced-x86 反汇编自己的产物，缺包时 SKIP 77）；它按脚本内 `EXPECT` 表的标签判定每例该「逐字节相同」还是「已知缺口」。缺口修掉要同步改标签，否则用例失败——不许把已知差异留在标签里当既成事实。判责口径：字节差先按对应位宽用 iced-x86 解码，不默认 NASM 那侧对（NASM 自身有缺陷，见 [`docs/reference/nasm-bugs.md`](docs/reference/nasm-bugs.md) BUG-015）。

## 3. 硬约束速查（完整版 [`docs/charter.md`](docs/charter.md) §5）

| ID | 一句话 |
| --- | --- |
| INV-01 | 规范、实现、测试对同一行为的描述一致 |
| INV-02 | 生成物不得手改，只能重新生成（ADR-0003） |
| INV-03 | 指令行为由数据表驱动，不硬编码在 C 代码里（ADR-0001） |
| INV-04 | 形式匹配按行序首匹配，行序属于语义（ADR-0002） |
| INV-05 | 构建只依赖 C11 标准库与 CMake；脚本只依赖 Python 3 标准库 |
| INV-06 | 每条诊断必须带源位置（文件、行、列） |
| INV-07 | CLI 选项名、stdout/stderr 分流与退出码属于公开契约 |
| INV-08 | 同一份源码在 Windows / Linux / macOS 产出相同字节 |

以下三条与 INV 同等效力，出处分散但不可协商：

- **生成物**：清单与检查脚本见 [`docs/index.md`](docs/index.md) §1.4；只改源头，重新生成并跑 `--check`，不得手改产物。
- **配置**：改任一配置项必须同四处一起改——内置默认值、合并逻辑（命令行 > 配置文件 > 默认）、文档（[`keywords.md`](docs/keywords.md) §7）、测试（`--show-config` Golden 与优先级用例）。
- **诊断**：文案与格式是用户可见接口，改它必须同步 Golden 与文档。

## 4. 权限三级

| 级别 | 可自主 | 必须先获得确认 |
| --- | --- | --- |
| 🟢 绿区 | 跑检查、补测试、改文档措辞、格式整理、读代码与文档 | — |
| 🟡 黄区 | 在已批准任务组内实现、内部重构、补数据行、写文档草稿 | **事前确认任务卡**；任务组范围或验收标准变更 |
| 🔴 红区 | 仅可起草草稿 | 改本文件红线、改语言可见行为、改公共 API/CLI 契约、改验证矩阵、删除文档、改生成物契约、Git 历史操作 |

判断不清按高一级处理。红区动作无论是否已在计划中，都要先确认。

## 5. 变更分级速查（完整触发清单 [`docs/process/change-control.md`](docs/process/change-control.md) §1）

| 级别 | 触发 | ADR |
| --- | --- | --- |
| L0 | 修 bug（符合既有定义）、注释、格式、补测试、文档措辞 | 否 |
| L1 | 内部实现细节、`insns.dat` 第一层纯数据行、局部重构不改契约、计划内任务顺序 | 否（任务卡即可） |
| L2 | 语言可见行为、公共 API/CLI 契约、新编码种类、生成物契约、新增运行时依赖、验证矩阵调整 | **必需** |
| L3 | 本文件红线、架构不变量、项目定位与非目标、文档框架本身 | **必需 + funnyddq 批准** |

判断不清按高一级。级别决定「要不要 ADR 与任务卡」，跑哪些验证看 §2.2。

## 6. 单一事实源速查

| 事实 | 唯一出处 |
| --- | --- |
| 范围 / 原则 / 不变量 | [`docs/charter.md`](docs/charter.md) |
| 术语含义 | [`docs/glossary.md`](docs/glossary.md) |
| 需求与验收 | [`docs/requirements.md`](docs/requirements.md) |
| 决策理由 | `docs/adr/*`（仅 Accepted 具有约束力） |
| 技术选型与暂不引入 | [`docs/technology-selection.md`](docs/technology-selection.md) |
| 分层、模块职责、公共 API 与诊断 | [`docs/high-level-design.md`](docs/high-level-design.md) |
| 语言行为 / 宏语义 / 关键字 / 指令表 / 目标文件 | [`docs/syntax-v0.1.md`](docs/syntax-v0.1.md)、[`macro-system.md`](docs/macro-system.md)、[`keywords.md`](docs/keywords.md)、[`design-insn-tables.md`](docs/design-insn-tables.md)、[`design-object-files.md`](docs/design-object-files.md)、[`language-specification.md`](docs/language-specification.md) |
| 追踪关系 | [`docs/traceability.md`](docs/traceability.md) |
| 安全边界与威胁模型 | [`docs/security-privacy.md`](docs/security-privacy.md) |
| 构建命令、环境限制、跨平台约定 | [`docs/operations.md`](docs/operations.md)（跨平台另见 [`high-level-design.md`](docs/high-level-design.md) §7） |
| 验证矩阵与测试策略 | [`docs/testing.md`](docs/testing.md) §1.1 |
| 文档地图与阅读顺序 | [`docs/index.md`](docs/index.md) |
| 文档写作约定（中文折行） | [`docs/index.md`](docs/index.md) §5 |
| 生成物与生成器 | [`docs/index.md`](docs/index.md) §1.4 |
| 当前状态 | [`docs/development-status.md`](docs/development-status.md) |
| 历史事实 | [`tracking/development-log.md`](tracking/development-log.md)（append-only） |
| 任务授权与设计方案 | `tracking/task-cards/*` |
| 缺陷记录 | [`tracking/bug-log.md`](tracking/bug-log.md)（本仓代码）/ [`docs/reference/nasm-bugs.md`](docs/reference/nasm-bugs.md)（NASM 等外部工具） |

运行数字（用例数、形式数、检查项数）只在 [`development-status.md`](docs/development-status.md) 维护，必须由命令实测，不得凭记忆填写。

> **工具私有记忆非事实源**：`.workbuddy/` 仅为本机私有上下文，跨 AI 事实必须落在 `docs/` 或 `.ai/`。
>
> **跨 AI 接手要点**统一写进 [`.ai/handoff-practices.md`](.ai/handoff-practices.md)：它是「症状 → 判据 → 权威出处」的排障索引，不是事实源；每轮交接同步，新学到的坑先补它再写交接记录，不写进工具本机私有记忆便算完成。
>
> **不改它库，跨仓需求走交接单**：本仓之外的一切仓对本会话**只读**（可读文件、可跑只读命令，不得编辑/新建/删除/改名，不得 `git add`/`commit`）。**唯一例外：允许在对方 `.ai/inbox/` 下新建交接单**，约束是只增不删、不改对方已有文件、不动该目录外任何路径。交接单按「事实 → 依据（路径/行号/提交号）→ 请求事项 → 验收建议 → 回执方式」五段写；对方处理完删除来单。同仓并发工作线同样适用：先发 `.ai/inbox/`，不直接改。

## 7. 术语红线

只能用 [`docs/glossary.md`](docs/glossary.md) 里的名称。常见误用：把「指令形式」说成「变体」、把「门控」说成「CPU 检查」、把「记号」说成「符号」、把「Golden」说成「基准」、把「门禁」说成「校验」、把「生成物」说成「自动文件」、把「单一事实源」说成「主文档」。需要新术语 → 先加术语表（L2，需 ADR）。

## 8. 绝对禁止

- 黄区及以上无任务卡、或无设计方案就写实现代码；改动白名单外的文件。
- 不读代码 / 文档 / 测试就断言功能存在或已完成。
- 为通过测试更新 Golden、放宽判据、删用例、跳过测试；伪造测试记录或结果。
- 手改生成物而不重新生成并跑对应 `--check`。
- 引入 [`technology-selection.md`](docs/technology-selection.md) §5 暂不引入清单里的依赖；把 NASM 等外部汇编器的行为当成本项目的设计标准。
- 关闭警告、降低警告级别掩盖问题；为过测试绕过功能逻辑。
- 覆盖用户未提交的修改；做与任务无关的改动或重构。
- 未获 §9 授权就提交、推送，或执行破坏性 Git 操作（`reset --hard`、`push --force`）。
- 把遗留问题留在对话里，不写进 status / log。
- 未提交就二次升级文档版本，或用 `--no-verify` 绕过钩子。
- 自行把 ADR 状态改为 Accepted，或删除任何受控文档。
- 跳过会话交接记录，或交接记录不写卡号。

## 9. 提交规范

```
<type>(<scope>): <编号锚点> <描述>
```

`type`：feat | fix | perf | refactor | test | docs | build | ci | chore | style | revert。`scope`：lang-asm | lexer | parser | expr | macro | cli | obj | diag | docs | build | tests。正文空行后用 bullet 展开改了什么、验证结果与核对方式；编号锚点（TC-x / ADR-x / INV-xx / 版本变化）必填。提交信息的描述与正文默认用英文（见 §1「默认开发语言为英文」）。

**提交授权**（原 §11.4）仅来自：用户当次明确要求，或用户已批准的计划中明确写有「每批一个提交 / 每批次以独立提交结束」。未获授权不得提交，授权仅限该计划范围。

改 C/H 文件终验前先跑 `python tools/format.py <files>`（`verify.py` 门禁已内置检查）。提交前过 `.githooks/pre-commit`。**授权提交直通**：回复「提交」且代码/测试未改时直接 `git add` + `git commit`，**禁再跑** `verify.py`/ctest。钩子：`git config core.hooksPath .githooks`。受控文档先升版（[`document-versioning.md`](docs/process/document-versioning.md)）。格式见 [`c-coding-style.md`](docs/c-coding-style.md) §9。索引与 `.ai/STATUS.md` 用 `python tools/gen_ai_index.py` 生成。

## 10. 发现不一致时

1. 停止实现。
2. 记录「偏离项」到当前交接记录（`.ai/sessions/`），涉及任务卡的同步写进卡的「实际改动 / 偏离项」。
3. 说明冲突的两个出处、你判断的优先级、建议动作（补 ADR / 修文档 / 回滚代码）。
4. 等人工决策。**不要自行选择一边改掉，让「看起来一致」。**
