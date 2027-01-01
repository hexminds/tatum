---
title: "阶段 P29 开发计划：OS 内核与 Ring-3 Shell 联合交付 —— Tatum 侧支持与协调"
doc_id: PLAN-P29
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
category: plan
source_of_truth: true
---

# 阶段 P29 开发计划：OS 内核与 Ring-3 Shell 联合交付 —— Tatum 侧支持与协调

> **受众**：支持 `tatum` × `matum` 联合阶段（交付 x86-64 OS 内核与 Ring-3 命令行 Shell）的任何人类或 AI 贡献者。**权威规则**：始终遵循 [`AGENTS.md`](../../AGENTS.md)（所有新增代码/注释/ADR/任务卡/交接/提交用英语；L2 代码前须有 `Proposed → Accepted` 的 ADR；黄区代码前须有 `Confirmed` 任务卡；TDD 先红后绿；完整 Debug/Release `ctest` 与提交前门禁）。**范围说明**：本计划是 **tatum 侧的支持与协调计划**。OS/Shell 工作本身归 `matum` 所有，并在其自己的计划（`matum/documents/plan/os-kernel-plan.md`，`doc_id: OS_KERNEL_PLAN`）中拆分；本文件不复述那些切片，而是记录 `tatum` 如何支持、举证并守护它们。

---

## 1. 目标与联合阶段对齐（`matum` T-19c – T-22b）

阶段 P28（见 [`p28-os-kernel-toolchain.md`](./p28-os-kernel-toolchain.md)）关闭了构建实用 x86-64 裸机 OS 内核与独立 Ring-3 命令行 Shell 所需的五个具体工具链缺口。P28 已完成。阶段 P29 在两个仓库从“工具链启用”进入**联合交付**时启动：`matum` 编写内核/Shell 代码并运行 Bochs 验收套件；`tatum` 支持该工作而不拥有它。

联合阶段的分工：

| 侧 | 拥有 | **不**拥有 |
| --- | --- | --- |
| `matum` | OS 内核 + Ring-3 Shell 源码、编译器/目标行为、Bochs 验收、它自己的 ADR/任务卡 | `tatum` 工具链内部 |
| `tatum` | 工具链缺口接收与交付、跨仓库回执、下游消费回归、`tatum` 文档/状态同步 | OS/Shell 代码、`matum` 文件（`matum/.ai/inbox/` 备注除外） |

**联合阶段的交付物**：一个 x86-64 内核引导进入能运行用户 ELF64 程序的 Ring-3 Shell，其依赖的每一项 `tatum` 能力都在 `tatum` 侧得到核对、举证与回归守护。

### 1.1 `matum` 切片 ↔ `tatum` 能力核对

下面的矩阵把每个 `matum` 切片（来自 `matum/documents/plan/os-kernel-plan.md` §3）映射到它所依赖的 `tatum` 能力、其证据以及当前 `tatum` 状态。保持其最新；`matum` 切片变更或 `tatum` 能力变更都更新此表。`TC-NNN` 编号仅作为证据引用（不受文档门禁校验）。

| `matum` 切片（阶段） | 依赖的 `tatum` 能力 | 证据 | 状态 |
| --- | --- | --- | --- |
| **T-19c** 函数指针（阶段 1） | 指令表中已存在的间接 `call r/m64` 编码 | — | 可用（无 `tatum` 变更） |
| **T-19d** 独立堆钩子（阶段 1） | `--target=x64-freestanding` 链接契约 + 链接器边界符号 | TC-391 / ADR-0245 | 可用 |
| **T-19e** 高半区 / ELF64 独立链接（阶段 1） | `--image-base` / `--lma-base` VMA/LMA 拆分；边界符号；`--oformat=binary` + `--section-first`；ELF64 `.symtab`/DWARF | TC-382 / ADR-0240；TC-391 / ADR-0245；TC-392 / ADR-0246；TC-393 / ADR-0247 | **已交付** —— 2026-12-18 已发回执（`matum/.ai/inbox/2026-12-18-tatum-t19e-highhalf-link-reply.md`） |
| **T-20a** 异常跳板（阶段 2） | `lidt`、`iretq`、`mov cr*` | TC-378（`iretq`） | 可用 |
| **T-20b** 物理页框分配器（阶段 2） | 边界符号 + 平铺二进制输出 | TC-391 / ADR-0245；TC-392 / ADR-0246 | 已交付 |
| **T-20c** 动态 VMM + 内核堆（阶段 2） | `invlpg`、`mov cr3`、边界符号 | — | 可用 |
| **T-21a** 定时器 / APIC（阶段 3） | MMIO 加载/存储与端口 I/O | — | 可用 |
| **T-21b** 内核线程 / 抢占式调度（阶段 3） | 上下文切换指令（`push`/`pop`/`mov cr3`）、`lock` 原子 | — | 可用 |
| **T-21c** TSS + Ring-3 + `syscall`/`sysret`（阶段 3） | `sysretq`、`syscall`、`wrmsr`/`rdmsr`、`swapgs`、`ltr`、`lgdt` | TC-390（`sysretq`） | 可用（P28-M1） |
| **T-22a** PCI 枚举 / 块驱动（阶段 4） | 端口 I/O（`in`/`out`） | — | 可用 |
| **T-22b** 文件系统 + ELF64 加载器 + Shell 扩展（阶段 4） | ELF64 用户程序产出、`.a` 静态归档、`.symtab` | TC-394 / ADR-0248；TC-393 / ADR-0247 | 已交付 |

**核对备注。** `matum` 自己的跨仓库表（`os-kernel-plan.md` §4）仍把高半区 / ELF64 独立链接器请求（其 `T-19e`）列为*待处理*。阶段 P26-M2 加上 P28-M2/M3/M4 已经交付该能力，因此在 2026-12-18（`TC-395` / P29-M1）`tatum` 向 `matum/.ai/inbox/2026-12-18-tatum-t19e-highhalf-link-reply.md` 发送了完成回执，请 `matum` 翻转那一行。在 `matum` 确认之前，这仍是一个未决的跨仓库不一致，按 [`AGENTS.md`](../../AGENTS.md) §10 处理；`tatum` 不得在 `.ai/inbox/` 之外编辑 `matum/`。

#### 1.1.1 下游链接形态覆盖（P29-M2 审计）

按 §3.2，矩阵所依赖的每一种链接形态都对照现有 e2e/单元套件审计并记录结论。**已覆盖** = 已有断言触及该形态；**不适用** = 该形态无法表达（见下方偏差备注）。

| 链接形态 | 结论 | 测试证据 |
| --- | --- | --- |
| 高半区 / 低半区 VMA 基址（`--image-base`） | 已覆盖 | `tests/link/elf64_e2e.py`（`bare.asm`）、`tests/unit/test_link_elf.c` `test_lma_split` |
| 平铺二进制 + 偏移 0 处 `--section-first .multiboot` | 已覆盖 | `tests/link/bin_e2e.py`（单个 `.o`，低基址） |
| 边界符号（`_end` / `__bss_start` / `__bss_end` / `__image_start`） | 已覆盖 | `tests/link/elf64_e2e.py`（TC-391）、`tests/unit/test_link_elf.c` `test_boundary_symbols` |
| ELF64 `.symtab` / `.strtab` + DWARF 透传 | 已覆盖 | `tests/link/elf64_e2e.py`（TC-393）、`tests/unit/test_link_elf.c` `test_elf64_emit_debug` |
| ELF64 `.a` 成员拉取 | 已覆盖 | `tests/link/ar_e2e.py`（TC-394）、`tests/unit/test_link_elf.c` `test_elf_archive_pull` |
| 多 `.o` + 高半区 + `.multiboot` 优先 + 边界符号，合并形态 | **已覆盖（新增）** | `tests/link/bin_e2e.py`（TC-396 / P29-M2） |
| 平铺二进制同时从 `.a` 拉取成员 | **不适用** | 不可能：`--oformat=binary` 以 `LK009` 拒绝 `-l`（ADR-0246 D2） |

**偏差备注（P29-M2，`AGENTS.md` §10）。** §3.2 的问题陈述把“……并从 `.a` 拉取成员”列为需守护的形态之一。该组合**在结构上不可达**：平铺二进制拒绝 `-l` / 动态导入（`LK009`，ADR-0246 D2），而 `.a` 成员只能通过 `-l` 拉取。因此合并夹具守护该形态中所有可表达的部分（多 `.o` 高半区 + `.multiboot` 优先 + 边界符号），`.a` 拉取方面仍由上面 ELF64 `.a` 的 e2e/单元测试单独覆盖。按 `AGENTS.md` §10 记录于此，而非静默丢弃。

### 1.2 非目标

- `tatum` 内无 OS 内核或 Shell 代码（那是 `matum` 的交付物）。
- **除非** `matum/.ai/inbox/` 请求开启一个批次（然后 L2 + `Accepted` ADR；见 §3.3），否则无新增指令编码、链接器特性、CLI 选项或输出格式变更。
- 不改 P28 默认输出；保持现有逐字节行为。
- 除在 `matum/.ai/inbox/` 创建交接备注外，不编辑 `matum/` 下任何文件（[`AGENTS.md`](../../AGENTS.md) §6）。

---

## 2. 批次执行顺序与依赖

```mermaid
flowchart LR
    M1["P29-M1: Reconciliation & receipts (L0)"] --> M2["P29-M2: Downstream regression guard (L0/L1)"]
    M2 --> M3["P29-M3: Gap intake & standby protocol (L0)"]
```

| 批次 | 级别 | 需 ADR | 建议顺序 | 主要模块 |
| --- | :---: | :---: | :---: | --- |
| **P29-M1** | L0 | 否 | 1 | `docs/plan/p29-os-kernel-shell-support.md`、`matum/.ai/inbox/`（仅新备注） |
| **P29-M2** | L0/L1 | 否（除非提出新 CLI） | 2 | `tests/link/elf64_e2e.py`、`tests/link/ar_e2e.py`、`tests/unit/test_link_elf.c` |
| **P29-M3** | L0 | 否 | 3 | `docs/plan/p29-os-kernel-shell-support.md` |

需要新工具链特性的 `matum` 收件箱请求**不是**上面三个批次之一：它按 §3.3 分流，并在任何实现之前成为一个新的 `P29-Mxx` 批次（L1 任务卡或 L2 ADR + 任务卡）。

---

## 3. 详细批次规格（AI 交接就绪）

### P29-M1：跨仓库能力核对与完成回执（L0）

- **问题**：P28 交付了当前 `matum` OS 计划请求的每一项能力，但 `matum` 的跨仓库表
  （`os-kernel-plan.md` §4）仍把高半区 / 独立链接器请求列为待处理，且尚未写回任何完成回执。
  放任不管会成为跨仓库不一致（`AGENTS.md` §10）。
- **范围**：
  1. 维护 §1.1 作为核对矩阵；每当 `matum` 切片或 `tatum` 能力变更时更正它。
  2. 对每个已满足的 `matum` 请求（首先是 `T-19e` 高半区 / ELF64 独立链接），按契约的五段格式
     （事实 → 证据 → 请求 → 验收建议 → 回执方式）向 `matum/.ai/inbox/` 写一份简明完成回执。证据
     引用 `TC-382` / ADR-0240 与 P28-M2/M3/M4（`TC-391`–`TC-393`，ADR-0245–0247），带路径/行锚点。
  3. 回答落在 `tatum` 工具链范围内的任何开放 `matum` 收件箱请求。
- **交付物**：`matum/.ai/inbox/` 下的回执备注 + 更新后的 §1.1。
- **验证**：
  - `python tests/check_docs.py` 与 `python tests/doc_version.py --check`。
  - 回执包含全部五段与精确的 TC/ADR 锚点；不在 `matum/.ai/inbox/` 之外创建或修改任何文件。

### P29-M2：下游消费回归守护（L0 / L1）

- **问题**：P28 的 e2e 测试逐个特性验证，但未必覆盖 `matum` 实际消费的精确组合——一个多 `.o`
  裸机链接，它同时是高半区、平铺二进制、`.multiboot` 优先、引用边界符号，并从 `.a` 拉取成员。
  回归可能通过 `tatum` 的逐特性测试，却破坏 `matum` 的真实链接形态。
- **范围**：
  1. 对照 §1.1 的形态审计 `tests/link/elf64_e2e.py`、`tests/link/ar_e2e.py`、
     `tests/unit/test_link_elf.c`（及 PE 对应项）；逐形态记录“已覆盖”或“缺口”。
  2. **仅当**某形态未覆盖时，新增一个合并夹具（仅测试；无 CLI 变更），以该形态链接一个代表性
     裸机内核镜像并断言文档化的字节级与重定位属性。
  3. 不新增 CLI 选项、不改任何输出默认值。
- **交付物**：记录在 §1.1 的覆盖结论 + 至多一个新夹具（若存在缺口）。
- **验证**：
  - 完整 Debug & Release `ctest --test-dir build -C <Config> -E "^web_demo_smoke$" --output-on-failure`。
  - `tests/link/*_e2e.py` 全绿；`tests/compare_nasm/nasm_diff.py` 与 `iced_check.py` 不受影响
    （无编码变更）。

### P29-M3：工具链缺口接收与待命批次协议（L0）

- **问题**：`matum` 的 T-21/T-22 工作可能暴露新的工具链缺口。没有定义的接收路径，这类请求
  就有被临时处理的风险（临时代码，或直接编辑 `matum/`）。
- **范围**：
  1. 在本节记录接收路径：`matum/.ai/inbox/` 请求 → `tatum` 分流（分类 L0/L1/L2）→ L1 任务卡，
     或 L2 `Accepted` ADR + 任务卡 → 新的编号 `P29-Mxx` 批次 → 回执给 `matum`。
  2. 维护一份待命候选清单（如下），列出可能但未确认的缺口。在请求到来前**不**启动任何项；
     禁止投机性编码或链接器工作（`AGENTS.md` §8）。
- **待命候选**（示例；仅在请求时开启）：若 `matum` 遇到缺失编码，则补充特权/OS 指令；若驱动 /
  `.init_array` 表放置需要，则跟进轻量链接脚本或 `--keep-section`（按 ADR-0246 D5 推迟）；`matum`
  为 `T-22b` 所需的任何新 `.a` 或加载器特性。
- **交付物**：本节（协议 + 候选清单）。
- **验证**：`python tests/check_docs.py`；候选清单在请求存在前不携带任何已提交的批次编号。

---

## 4. 跨 AI 交接与执行协议

任何 AI 会话接手下一个未完成的 P29 批次都必须遵循以下确切步骤：

1. **启动序列**（`AGENTS.md` §2）：运行 `python tools/check_context_budget.py --boot`；读
   `docs/development-status.md` + 最新 `.ai/sessions/SESSION-*.md` + 本计划。
2. **代码前授权**：
   - **P29-M1–M3（L0/L1）**：英文任务卡（`tracking/task-cards/TC-xxxx-p29-*.md`，`status: Draft` →
     确认 → `Confirmed`）即可。
   - 由 `matum` 请求开启的新工具链特性属 **L2**：写 C 代码前需要英文 ADR（`status: Proposed` →
     确认 → `Accepted`）与匹配的 `Confirmed` 任务卡。
3. **TDD 与验证矩阵**（`AGENTS.md` §2.2）：先写失败测试（记录红相）；在任务卡白名单内实现；用
   `python tools/format.py` 格式化；按变更类型运行门禁（对 M2 为完整 Debug & Release `ctest`）。
4. **文档同步与提交**：更新 `docs/plan/roadmap.md`、`docs/development-status.md` 与
   `tracking/development-log.md`；受控文档版本只增一次（`python tests/doc_version.py --bump ...`）；
   运行 `python tools/gen_ai_index.py`；写 `.ai/sessions/SESSION-*.md`；验证所有提交前门禁。
   **无明确授权不提交**（`AGENTS.md` §9）。
5. **与 `matum` 的跨仓库协调**：除 `matum/.ai/inbox/` 下的新备注外，绝不编辑 `matum/` 内文件
   （`AGENTS.md` §6）。回执与请求使用五段格式（事实 → 证据 → 请求 → 验收建议 → 回执方式）并
   引用精确路径 / 行 / 提交 ID。