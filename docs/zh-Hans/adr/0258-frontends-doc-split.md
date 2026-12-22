---
title: "把输出/CLI 与三前端契约从 syntax-v0.1 拆出到 design-frontends.md（L2）"
adr_id: ADR-0258
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-21
category: decision
source_of_truth: false
---

# ADR-0258 把输出/CLI 与三前端契约从 `syntax-v0.1.md` 拆出到 `design-frontends.md`（L2）

- **状态**：Accepted（2026-12-21）
- **日期**：2026-12-21
- **范围**：仅文档 —— 把 `syntax-v0.1.md` §9.5（输出与 CLI，含 §9.5.1 Listing Format、§9.5.2 Preprocessor Listing Format、§9.5.3 `--syntax=nasm`、§9.5.4 `--syntax=asm86|masm`）移入新的低层设计文档 `docs/design-frontends.md`，按当前实现重写三前端架构节，并重排随后的两节（§9.6 指令编码 → §9.5、§9.7 当前限制 → §9.6），包括跨仓库与中文镜像的每个交叉引用。无源码、CLI、编码器或发射字节变更。

- **相关**：ADR-0071（asm 管道 = 内存中 preproc + lang）、ADR-0072（asm 曾是默认前端，回退到 `lang`）、ADR-0070（预处理器列表）、ADR-0074 / ADR-0162 / ADR-0217（`--syntax` 方言）、ADR-0241（lang `#include`/`#import`/`-M`）。

## 1. 背景与问题

`syntax-v0.1.md` §9 是「lang 前端」章，但其 §9.5 标题是「Output and CLI」。标题已不再匹配内容或实现：该节已长成完整的跨前端面 —— 三个前端（`preproc` / `lang` / `asm`）、输出格式选择、`-O` 编码级别、`-g` 调试信息、`-W` 警告提升、`--syntax` 方言、`-l` 列表与两种列表格式。该面是共享的「如何驱动 tatum 及其发射什么」契约，而非 `lang` 语言规范。

随之有两个问题。第一，§9.5 是本章最大单节（约 240 行），其「Output and CLI」标题低估了它：寻找前端分发（`preproc` → `lang` → `asm`）或列表格式的读者须知道它们住在「lang 前端 §9.5」下。第二，前端架构被文档化为 CLI 选项的扁平要点列表，而实现有真实结构 —— 单一入口按 `opt->frontend` 分发，及内存中两阶段管道 —— 散文从未陈述。

章重排是机械后果：一旦 §9.5 被抽出，其后的两节（§9.6 指令编码、§9.7 当前限制）必须上移一位，使章保持连续编号。

## 2. 决策

创建 `docs/design-frontends.md` 作为第 12 份低层设计文档。它拥有两件事：

1. **新 §1「前端架构」** 对照实现书写：三个前端、`tatum_run_file()` / `tatum_run_stream()` 入口点、`preproc.c` 对 `opt->frontend` 的分发，及 `run_pipeline()`（asm = 先 preproc 再 lang 于内存 `SBuf` 之上，行标记始终开启，`%pragma` 状态在栈上传）。
2. **迁移的 §9.5 内容** 作为 §2「Output and CLI」，重编号 §9.5.1→§2.1、§9.5.2→§2.2、§9.5.3→§2.3、§9.5.4→§2.4。散文逐字搬移；唯一改动是节号与指向 §9.5.x 的内部交叉引用。

然后重排 `syntax-v0.1.md` §9.6 → §9.5 与 §9.7 → §9.6，并按此映射重写全仓库每个交叉引用：

| 原始引用 | 新引用 |
| --- | --- |
| `syntax` §9.5 / §9.5.1–9.5.4（Output and CLI） | `frontends` §2 / §2.1–§2.4（`design-frontends.md`） |
| `syntax` §9.6（Instruction Encoding） | `syntax` §9.5 |
| `syntax` §9.7（Current Limitations） | `syntax` §9.6 |

### D1 新文档 `design-frontends.md`

- `doc_id: DESIGN-FRONTENDS`、`status: Accepted`、`category: design`、`source_of_truth: true`（它现拥有输出/CLI 与前端契约，正如 `design-insn-tables.md` 拥有编码表）。
- §1 描述三前端与分发/管道结构；§2 是迁移的输出与 CLI 面。

### D2 `syntax-v0.1.md` 章重排

- 整体删除 §9.5（Output and CLI）；它现住 `design-frontends.md` §2。
- 重编号 `### 9.6 Instruction Encoding` → `### 9.5 Instruction Encoding`。
- 重编号 `### 9.7 Current Limitations` → `### 9.6 Current Limitations`。
- 重写内部引用：「See §9.5」（诊断提升注）与「(see 9.5)」（输出格式注）指向 `design-frontends.md` §2；「(see 9.6)」（装饰器与分支松弛注）变「(see 9.5)」；「remaining gaps in 9.7」变「remaining gaps in 9.6」。

### D3 交叉引用同步

把 §1 映射表应用到每个引用 §9.5/§9.6/§9.7 的文件，含中文镜像（`docs/zh-Hans/`）、`tests/unit/test_lang_asm.c` 源注释、`docs/traceability.md`（新增 `frontends` 缩写）、`docs/index.md`（12 份低层设计文档）、`docs/plan/roadmap.md`、`docs/plan/risks.md`、`docs/keywords.md`、`docs/guide-user-manual.md`、`docs/design-insn-tables.md`、`docs/external-tools/nasm-bugs.md` 与重新生成的 `docs/context-map.md`。

## 3. 替代方案

### 拒绝：把 §9.5 留在原处仅改标题

仅改标题「Output and CLI」无法修复底层失配 —— 该节是跨前端的，非 lang 特定，且仍是埋在 lang 章里的 240 行。「tatum 发射什么、我如何驱动它」契约是指令表与对象文件的同级，而非语言规范的子节。

### 拒绝：把 §9.5 拆到多个文档

CLI 面与两种列表格式紧密耦合（列表由产生它的前端定义），`--syntax` 由共享预处理器加逐方言表定义。一份文档拥有整个面，使交叉引用指向单一目标，避免三份相互引用的新文件。

### 拒绝：保持节号不变并在缺口中引用 §9.6/§9.7

缺 §9.5 而 §9.6/§9.7 在的章不是有效编号，「为什么没有 §9.5」的问题会反复出现。重排是一次性机械成本。

## 4. 负面影响

- 一次性 churn：全仓库（及中文镜像）每个 `§9.5/§9.6/§9.7` 引用在同一提交中改变。映射机械但面广；陈旧引用退化为断链或错误节指针，这正是为什么该变更在带 grep 门禁的单次原子提交中完成。
- 收藏 `syntax-v0.1.md` §9.5 书签的读者现须看 `design-frontends.md` §2，§9.6/§9.7 书签上移一位。
- 新文档在一定程度上重复 `keywords.md` §7（CLI 参考）的角色；`keywords.md` 仍是逐选项参考，`design-frontends.md` 是规范契约，二者须保持一致（`keywords.md` 与其他设计文档间已存在同样拆分）。

## 5. 复审触发条件

- 若新增第四个前端，或 `asm` 管道新增第三阶段（§1 分发描述需新分支），重开。
- 若列表格式在汇编/预处理拆分之外新增第三类（§2.1/§2.2 拆分需 §2.5），重开。
- 若 `--syntax` 新增第五个方言值，或某方言被冻结/移除（§2.3/§2.4 相应改变），重开。
