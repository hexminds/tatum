---
title: 16 位 OMF 目标文件与 DOS MZ/COM 链接（L2）
adr_id: ADR-0223
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-11
source_of_truth: true
---

# ADR-0223 16 位 OMF 目标文件与 DOS MZ/COM 链接（L2）

- **状态**：Accepted（2026-12-11，用户选定 OMF 并要求继续开发）。
- **影响范围**：`tatum` 新增 `-f omf` 输出；`tatum-link` 新增 OMF 输入与
  MZ EXE / `.COM` 输出；`LK` 诊断码；链接器与目标文件验证矩阵；文档。
- **前置**：ADR-0219 D2/D3/D5（16 位阶段与格式选择）、ADR-0048
  （32 位目标文件）、ADR-0222（位宽模型）。

## 1. 背景

ADR-0219 D5 第 5 阶段要求在 16 位目标格式落地后输出 MZ EXE 与
`.COM`。仓库此前只有 `-f bin` 成品，没有可重定位的 16 位对象格式。
用户在 OMF 与 16 位 COFF 之间选择 OMF，以获得与 DOS 工具链一致的
目标文件语义。

## 2. 决策

### D1 格式子集

- 采用 Intel OMF（OMF-51 记录格式）的小端 16 位子集；只处理
  `bits 16` 源文件，32 位 OMF 与 32 位段属性报错。
- 首批记录：`THEADR(0x80)`、`LNAMES(0x96)`、`SEGDEF(0x98)`、
  `EXTDEF(0x8C)`、`PUBDEF(0x90)`、`LEDATA(0xA0)`、`FIXUPP(0x9C)`、
  `MODEND(0x8A)`；忽略 `COMENT(0x88)` 等非语义记录。
- 首批**不**支持 `GRPDEF`、`LIDATA`、`COMDEF`、`LINNUM`、库文件、
  覆盖层与 32 位段；遇到即报 `LK025`（不支持）或 `LK024`（记录损坏）。
- 段对齐固定 paragraph(16)；`CODE`/`DATA`/`BSS` 由节属性决定 class；
  未命名节用序号生成名字。

### D2 `tatum -f omf`

- 每个可分配节输出一条 `SEGDEF`，按出现顺序编号（1 基）。
- 全局已定义符号输出 `PUBDEF`；未定义外部符号输出 `EXTDEF`；
  局部符号不发布到 `PUBDEF`：被引用时 `FIXUPP` 直接指向其所属
  `SEGDEF`，符号偏移留在被修正字段里（与 NASM `-f obj` 实测一致，
  避免跨模块局部名冲突）。
- 节数据按 1 KiB 分块输出 `LEDATA`；BSS 不输出数据。
- 重定位输出 `FIXUPP`：首批只支持 16 位段内偏移与自相对（PC 相对）
  修正；需要段基址（paragraph）的修正报 `AS` 诊断，留第二批。
- `MODEND` 写入模块结束；暂不写入口地址（入口由链接器 `-e` 指定）。
- 段内加数直接写入被修正字段；`FIXUPP` 只表达目标与位置。

### D3 `tatum-link` 输入与符号

- 按首记录识别 OMF：首字节最高位为 1、长度与校验和合法，且在前
  若干记录内出现 `THEADR`；与 COFF/ELF/Mach-O 互斥（`LK013`）。
- 解析 `LNAMES`/`SEGDEF`/`EXTDEF`/`PUBDEF`/`LEDATA`/`FIXUPP`/`MODEND`；
  段按 paragraph 对齐合并到 `LinkImage`，符号沿用全局/弱/未定义模型。
- 位宽固定 16：`LinkImage.bits = 16`；与 32/64 位 OMF 或其他格式
  混链报 `LK023`。
- 首批修正：16 位偏移（frame=目标段，target=段或外部符号）与
  PC 相对；段基址修正（MZ 重定位表）留第二批。遇到段基址修正报
  `LK026`。

### D4 输出

- `-o *.com` → `.COM`：只允许单段、无段基址修正；文件 = `0x100`
  字节零前缀 + 段数据，入口 IP = `0x100 + 入口偏移`；不写 MZ 头。
- 其他输出名 → MZ EXE：段按 paragraph 顺序装入，镜像从
  `header_paragraphs * 16` 开始；入口为 `CS:IP`；链接器在镜像后
  合成 4 KiB 栈（`SS = 镜像末段 + 1`，`SP = 0x1000`，`minalloc = 0x100`，
  `maxalloc = 0xFFFF`）。
- MZ 头字段：`MZ`、最后页字节数、页数、重定位项数、头长度（0x20
  段）、`minalloc`/`maxalloc`、`SS:SP`、校验和 0、`IP`、`CS`、重定位表
  偏移、覆盖号 0；首批重定位项数为 0，第二批写 `SEG` 修正表。
- 不写 DOS 头扩展、不压缩、不做 overlay；不产 `.LIB`。

### D5 诊断

- 新增 `LK024`（OMF 记录损坏：长度/校验和/索引越界）、`LK025`
  （不支持的 OMF 记录或属性）、`LK026`（段基址修正暂不支持）、
  `LK027`（MZ/COM 布局失败：段/入口/栈越界）、`LK028`（`.COM`
  约束不满足：多段或含段修正）。
- `AS283`：`-f omf` 要求 `bits 16`；`OB004`：OMF 段/符号超过 16 位或
  名称过长。符号重复/缺失、入口缺失沿用 `LK004`/`LK005`/`LK010`，
  不支持的 32 位重定位沿用 `AS020`。

### D6 验证

- 单元测试：OMF 记录读写、LNAMES/SEGDEF 索引、PUBDEF/EXTDEF、
  LEDATA 分块、FIXUPP 偏移与 PC 相对、校验和、损坏记录错误码；
  MZ 头字段、段布局、栈、入口；COM 前缀与约束。
- 端到端：`tatum -f omf` + `tatum-link` 产出 MZ/COM，Python 解析
  头与镜像并核对入口与字节；无 DOS 运行环境，所有宿主只做结构
  Golden，不以运行断言代替。
- 可选交叉验证：若宿主有 NASM，用 `nasm -f obj` 产出 OMF，再由
  `tatum-link` 读取并做结构核对；缺失时 SKIP 77。
- 全量 Debug/Release ctest 与文档门禁。

## 3. 被否决的方案

| 方案 | 理由 |
| --- | --- |
| 16 位 COFF | 用户明确选择 OMF；DOS 工具链与 OMF 语义更匹配 |
| 自造 T16 格式 | 失去与 DOS 目标文件的兼容性，违背选择 OMF 的初衷 |
| 首批就做 GRPDEF/LIDATA/COMDEF/32 位 | 范围过大，先把单段偏移/PC 相对闭环跑通 |
| 用 `-f bin` 冒充对象格式 | 没有重定位与符号，无法多模块链接 |
| 运行时用 DOSBox 断言 | 引入外部依赖且 CI 不可控；结构 Golden 已能锁定字节 |

## 4. 后果与复审

- **正面**：`tatum` 具备 16 位可重定位对象输出，`tatum-link` 能产
  MZ/COM；符号与段模型与 32/64 位共用。
- **负面**：首批多段程序的段寄存器装载需要第二批的 `SEG` 修正；
  无组（DGROUP）支持；COM 只支持单段。
- **复审触发**：需要 `SEG`/段基址、组、库、COMDEF、32 位 OMF、
  overlay，或 DOS 运行时自动回归。
