---
title: 32 位 OMF 目标文件写出（L2）
adr_id: ADR-0224
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-11
source_of_truth: true
---

# ADR-0224 32 位 OMF 目标文件写出（L2）

- **状态**：Accepted（2026-12-11 用户选定「32 位 OMF」
  并确认本批只做 writer，同日批准本 ADR 与 TC-319 开工）。
- **影响范围**：`tatum -f omf` 的位宽接受面与记录形状、
  `src/lang_*` 的节位宽模型、`AS283`/`AS020` 诊断文案与验证矩阵；
  `tatum-link` 读入面本批不变（仍只读 16 位 OMF）。
  32 位 OMF 读入与 PE32 输出已于同日由 ADR-0225 落地，本 ADR 的 writer 部分不变。
- **前置**：ADR-0223（16 位 OMF 读写、MZ/COM 链接）、
  ADR-0048（32 位目标文件）、ADR-0222（32 位链接）。

## 1. 背景

ADR-0223 D1/D2 把 `-f omf` 限定为 `bits 16`，
理由是当时的消费者只有 MZ/COM 链接器。OMF-386（OMF 1.1 的 Use32 扩展）
在 DOS 扩展器与 Watcom 32 位工具链中仍有实际用途：
`tatum -f omf` 若能把 `bits 32` 源文件写成 OMF-386，
就能被外部链接器直接消费。用户于 2026-12-11 选择先补齐 writer，
再把链接器读入另立一批，避免在同一张卡里同时改动对象格式与可执行输出契约。

## 2. 决策

### D1 范围

- 本批只改 `tatum`：`-f omf` 接受 `bits 16` 与 `bits 32`，
  按节写出对应的 16/32 位 OMF 记录。
- `tatum-link` 本批**仍只读 16 位 OMF**：
  32 位 OMF 输入继续按 `LK025`（不支持的记录/属性）
  拒绝；读入与输出格式选择留到下一批，并另立 ADR。
- 不实现 4 GByte 段（SEGDEF 的 B 位特例）、`LOC=11` 的 48 位指针、
  overlay、32 位 `LIDATA` 嵌套写入与 DOS 扩展器输出。

### D2 节位宽模型

- `Section` 与 `LangObjSection` 增加节级 `bits`（16/32）；
  `bits` 伪指令作用于当前节，新节继承当前 `bits`；
  同一节内多次 `bits` 以最后一次为准（OMF 的段属性只有 P 一位）。
  同一模块允许 16 位与 32 位节并存，OMF 用 SEGDEF 的 P 位逐节表达。
- `-f omf` 的默认位宽仍为 16；`bits 64` 仍报 `AS283`，
  文案改为“只接受 bits 16 或 bits 32”。
- 非 OMF 格式不读该字段，行为零变化。

### D3 SEGDEF

- ACBP 保持 `A=3`（paragraph 对齐）、`C=2`（public），
  P 位取节位宽（16 位为 0，32 位为 1）：16 位写 `0x68`，32 位写 `0x69`。
- 段长 ≤ `0xFFFF` 时写 `SEGDEF(0x98)` + 2 字节长度；
  超过时写 `SEGDEF32(0x99)` + 4 字节长度。B 位恒 0。
- 段名、类名、overlay 索引与 16 位路径相同。

### D4 数据记录

- 块内偏移 ≤ `0xFFFF` 时用 `LEDATA(0xA0)`/`LIDATA(0xA2)` 的 2 字节偏移；
  超过时用 `LEDATA32(0xA1)`/`LIDATA32(0xA3)` 的 4 字节偏移。
- `LIDATA32` 的 Repeat Count 为 4 字节；
  Block Count 仍为 2 字节，只写平铺字面块（与 16 位 D13 相同）。
- 1 KiB 分块与“重定位字段不跨块”的规则不变。

### D5 PUBDEF

- 段内所有公共符号偏移 ≤ `0xFFFF` 时写 `PUBDEF(0x90)` + 2 字节偏移；
  任一符号超过时整条写 `PUBDEF32(0x91)` + 4 字节偏移。
- group/segment 索引与 type index 0 的写法不变。

### D6 FIXUPP

- 节位宽 16 时保持 `FIXUPP(0x9C)` 与 2 字节目标位移；
  节位宽 32 时写 `FIXUPP32(0x9D)` 与 4 字节目标位移。
- 32 位节内的重定位：
  - 32 位绝对偏移：`LOC=9`、`M=1`；
  - 32 位自相对（近 call/jmp）：`LOC=9`、`M=0`；
  - 16 位偏移（`dw sym`）：`LOC=1`、`M=1`；
  - 段基址（`SEG sym`/组名）：`LOC=2`、`M=1`。
- 内部绝对目标仍把“符号偏移 + 加数”写进字段；外部符号只写加数；
  自相对目标的 Target Displacement 为 4 字节，字段按既有规则清零。
- 8 位与 64 位重定位仍按 `AS020` 拒绝。

### D7 MODEND 与公共符号

- 模块内任一节为 32 位时写 `MODEND32(0x8B)`，
  否则写 `MODEND(0x8A)`；两者都不带起始地址（body 为 `0x00`）。
- `COMDEF` 仍用 `0xB0`；模块含 32 位节时，
  `size/align` 允许超过 `0xFFFF` 并按既有的 `0x81/0x84/0x88` 变长编码写出；
  纯 16 位模块仍限制在 64 KiB 内。`align` 仍要求为 2 的幂且整除 `size`。

### D8 诊断

- `AS283` 文案改为“`-f omf` 只接受 bits 16 或 bits 32”。
- `AS020` 在 32 位节内接受 32 位绝对/自相对重定位；
  其余宽度仍拒绝，文案按实际宽度生成。
- 不新增诊断码。

### D9 验证

- 单元测试逐记录核对字节与校验和：32 位 SEGDEF（`0x98`/`0x99`）、
  `0x90`/`0x91`、`0xA0`/`0xA1`、`0xA2`/`0xA3`、
  `0x9D` 的 LOC/M/ 目标位移宽度、`0x8B`、`COMDEF` 的大尺寸编码、16/32 位混节。
- e2e：同一份 `bits 32` 源文件分别用 `tatum -f omf` 与 `nasm -f obj` 汇编；
  Python 解析两侧记录后按语义比较（节名/类名/ use32/长度、
  公共符号名/节/偏移、外部符号、公共量、每节数据字节、规范化后的 FIXUPP：
  节、偏移、LOC、M、目标类别与位移）。忽略以下登记偏离后必须完全一致：
  ACBP 对齐位（tatum 为 paragraph）、THEADR 模块名、
  COMENT 记录、数据记录分块、LIDATA 压缩，
  以及 NASM 的 OMF 段名去掉前导点（`.text` → `text`）。
- 全量 Debug/Release ctest 与五项门禁。

## 3. 被否决的方案

| 方案 | 理由 |
| --- | --- |
| 只做模块级位宽、拒绝 16/32 混节 | 实现更小，但 `bits` 切换后已发射的节会被静默按最终位宽编码；节级位宽只多一个字段 |
| 32 位节一律用 `0x99/0x91/0xA1/0xA3/0x9D` | 形状统一，但所有小段都与 NASM 的按值选宽不同，判据更弱；按值选宽同时符合规范“16 位字段零扩展”条款 |
| 32 位节一律不写 LIDATA | 简化 writer，但放弃 D13 已建立的压缩语义，且与 16 位行为不一致 |
| 本批同时实现 `tatum-link` 读入并链接为 PE32 | 需要在同一张卡里定义输出格式选择、`-l` 与 DLL 导入语义，范围过大；拆到下一批 |
| 用 `bits 32` 强制 64 位禁用之外的格式门控 | 会把 OMF 的位宽规则扩散到其他 32 位格式；保持现有各格式门控 |

## 4. 后果与复审

- **正面**：`tatum -f omf` 能产出 OMF-386，
  交给外部 Watcom/DOS 扩展器工具链；
  16 位路径字节零变化；节级位宽为下一批链接器读入提供直接依据。
- **负面**：writer 与 NASM 仍存在已登记的对齐/模块名/分块差异；
  32 位 OMF 尚无本仓库消费者；`COMDEF` 的大尺寸仅在含 32 位节时放开，
  纯 16 位模块仍受 64 KiB 限制。
- **复审触发**：需要 `tatum-link` 读 32 位 OMF、PE32 输出、DLL 导入、
  4 GByte 段、48 位指针、overlay 或 32 位 `LIDATA` 嵌套。
