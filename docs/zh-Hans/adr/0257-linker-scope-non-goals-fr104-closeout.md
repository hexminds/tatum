---
title: "宣告剩余 tatum-link 边界项为非目标并关闭 FR-104（L2）"
adr_id: ADR-0257
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-21
category: decision
source_of_truth: false
---

# ADR-0257 宣告剩余 tatum-link 边界项为非目标并关闭 FR-104（L2）

- **状态**：Accepted（2026-12-21）
- **日期**：2026-12-21
- **范围**：仅文档 —— `docs/requirements.md`（FR-104 状态）、`docs/traceability.md`（FR-104 追溯）、`docs/development-status.md`（Open Items 行）。无源码、CLI、编码器或发射字节变更。
- **相关**：ADR-0219（链接器引入，D5 五阶段交付）、ADR-0229（OMF 远指针 `LOC=11`/`LOC=3`）、ADR-0230（32 位段基址 `LOC=13`）、ADR-0042（带理由与重估触发条件正式拒绝边界项的先例）、ADR-0238（COFF `.lib` 归档）、ADR-0248（ELF64 静态归档）、ADR-0254（`q`/`s` 归档子命令，`u` 被拒）。

## 1. 背景与问题

FR-104（`tatum-link`）把其验收定义为 ADR-0219 D5 五阶段交付：PE32+/PE32、ELF64/ELF32、Mach-O 64/32 与 OMF 16/32。五阶段全部落地并经 Debug/Release CTest 矩阵演练。然而 `requirements.md` 仍把 FR-104 标为「In progress」，`traceability.md` 仍记「remaining stages per ADR-0219 D5」。

并无缺失的 D5 阶段。那些措辞指向的是每个源 ADR 注册为**复审触发条件**（「暂不做；若有消费者再重开」）的边界项集合，这也正是 `design-linker.md` §17 的权威「Not doing」列表。仅因这些项而保持 FR-104「In progress」歪曲了需求验收：它们中没有任何一项曾是 FR-104 的 D5 标准。

`development-status.md` 的 Open Items 行「16-bit OMF extensions」还额外漂移了：它列了六项，但其中三项已解决、一项属 FR-105（`tatum-ar`）而非 FR-104：

| Open Items 条目 | 实际状态 |
| --- | --- |
| `u`/`q`/`s` | FR-105（`tatum-ar`）。`u` 被拒（ADR-0227、ADR-0254）；`q`（快速追加）与 `s`（重建索引）已实现（ADR-0254） |
| COFF/ELF/Mach-O 成员 | FR-105（`tatum-ar`）。COFF `.lib` 完成（ADR-0238）；ELF64 `.a` 完成（ADR-0248）；仅 Mach-O 剩余 |

## 2. 决策

依 ADR-0042 先例（带理由与触发条件的正式拒绝，而非开放式「in progress」），把四个残留 `tatum-link` 边界项宣告为当前范围的**非目标**，每项带记录理由与重估触发条件。在此基础上，FR-104 由其 D5 验收满足并关闭为 **Implemented**。同一 Open Items 行中的 `tatum-ar` 边界项属 FR-105 领域，在文档同步中另行更正（见 §4）。

### D1 4 GByte 段

- **拒绝**：单个 4 GiB 或更大的输出段。链接器的位置计数器与重定位算术是 32 位的，OMF 32 位路径已拒绝它们。当前无消费者发射或面向这样的段。
- **触发**：当消费者需要单个 ≥ 4 GiB 的段时重开（需要 64 位位置计数器遍）。

### D2 组基址 `LOC=13`

- **拒绝**：带组目标的 OMF FIXUPP `LOC=13`（组基址变体）及 16 位模块中的 `LOC=13`。段基址 `LOC=13`（32 位段基址，ADR-0230）已实现；组基址变体报 `LK026`/`LK025`。当前无消费者发射组相对 32 位基址修正。
- **触发**：当 OMF 消费者需要 `group` 相对 32 位段基址修正或 16 位 `LOC=13` 时重开。

### D3 `LOC=5/6` 加载器解析

- **拒绝**：OMF FIXUPP 位置类型 5 与 6，其中值在加载时由 OS 加载器修补。PE/ELF/Mach-O 重定位模型与 OMF MZ/COM 不使用加载器解析修正。
- **触发**：当 DOS/OS2 消费者发射加载器解析修正时重开。

### D4 LE/LX/PharLap 输出

- **拒绝**：16/32 位 DOS 扩展器可执行格式（Linear Executable、32 位 Linear Executable、PharLap）。无消费者的利基旧格式；OMF MZ/`.COM` 加 32 位 OMF → PE32 已覆盖 16/32 位需求。
- **触发**：当消费者面向 OS/2、VxD 或 PharLap 扩展器时重开。

## 3. 被拒选项

| 选项 | 理由 |
| --- | --- |
| 保持 FR-104「In progress」直到全部四个边界项交付 | 歪曲验收：四者均不在 FR-104 的 D5 标准内；它把准确状态无限期阻塞在投机工作上 |
| 把四项标为「deferred」而无决策记录 | 不留审计线索；项目正式记录拒绝（ADR-0042）而非隐含 |
| 现在实现四项 | 每项都是无消费者的完整工作项；违反 INV-08（范围校准）且属投机 |

## 4. 影响与复审

- **正面**：FR-104 变得可审计并关闭；`requirements.md`/`traceability.md`/`development-status.md` 与已实现现实一致；边界项作为复审触发条件保持可见而非静默掉落。
- **负面**：无功能影响 —— 无代码、CLI 或发射字节变更。
- **文档同步**（在关联任务卡下、本 ADR 被接受后执行）：
  - `requirements.md` FR-104 → `Implemented`。
  - `traceability.md` FR-104 → 以本 ADR 的 D1–D4 非目标替换「remaining stages per ADR-0219 D5」。
  - `development-status.md` Open Items「16-bit OMF extensions」→ 去掉 `u`/`q`/`s` 与 COFF/ELF 成员（经 ADR-0254/0238/0248 解决），保留四个 D1–D4 项加 FR-105 Mach-O 归档成员项。
- **重估**：上述 D1–D4 任一触发条件。
