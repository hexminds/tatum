---
title: OMF 32 位段基址重定位：LOC=13（L2）
adr_id: ADR-0230
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-11
source_of_truth: true
---

# ADR-0230 OMF 32 位段基址重定位：`LOC=13`（L2）

- **状态**：Accepted（2026-12-11 用户确认：
  按规范写 `LOC=13`，链接器两种形态都收；同日批准 TC-325 开工）。
- **影响范围**：`tatum -f omf` 的 32 位节 `SEG sym` 接受面与 OMF writer；
  `tatum-link` 32 位模块的 FIXUPP 接受面与 PE32 回填；
  `LK025`/`LK026` 文案；OMF 验证矩阵与文档。其它目标格式、16 位路径与既有字节不变。
- **前置**：ADR-0223（16 位 OMF/MZ/COM、`LOC=2`）、
  ADR-0224（32 位 OMF writer）、ADR-0225（32 位 OMF 读入 → PE32）、
  ADR-0229（远指针 `LOC=11/3`，§4 把 `LOC=13` 留作单独批次）。

## 1. 背景

ADR-0224 D6 把 32 位节的 `SEG sym`（取段基址）
固定写成 `LOC=2`（16 位基址），并在发射期只允许 2 字节字段；
ADR-0229 §4 因此把 `LOC=13`（32 位基址）登记为不做项。
结果是 32 位节的 `dd seg sym` 报 `AS020`（`'SEG' requires a 16-bit field`），
32 位 OMF 的段基址字段没有 4 字节表达方式。

2026-12-11 用 NASM 3.02 实测，修正了一个关键事实：**NASM 不写 `LOC=13`**。
`-f obj` 的 `use32` 节里 `dd seg foo` 被接受，
但 NASM 给出
`warning: 32-bit segment relocation zero-extended from 16 bits[-w+zext-reloc]`，
实际仍写 `LOC=2`（`0x9D` 记录，字段 4 字节、高 2 字节保持 0）；16 位节同样接受并同样零扩展。
也就是说「按规范支持 `LOC=13`」与「读取 NASM 的零扩展对象」是两件不同的事。

用户选定：`tatum -f omf` 在 32 位节按规范产出 `LOC=13` 单条修正；
`tatum-link` 32 位模块同时接受 `LOC=13` 与 NASM 已有的 `LOC=2` 半条形态；
平坦 PE32 的基址字段写 0。

## 2. 决策

### D1 范围

- `tatum -f omf` 32 位节：`SEG sym` 的 **4 字节字段**（`dd seg sym`、
  `mov eax, seg sym` 等）写 `LOC=13`（`0x9D` 记录）。
- 16 位节：`SEG sym` 的 2 字节字段仍写 `LOC=2`，
  4 字节字段仍报 `AS020`（不跟随 NASM 的零扩展）。
- 32 位节的 2 字节字段（`dw seg sym`）仍写 `LOC=2`。
- 组目标（裸组名或 `SEG group`）的 4 字节形式仍报 `AS020`：
  平坦 PE32 不解析组 frame，组基址的 `LOC=13` 语义留待需要时另案。
- 不做：4 GByte 段（SEGDEF 的 B 位）、加载器解析（`LOC=5/6`）、
  组基址的 `LOC=13`、`LOC=13` 的 P=0 目标位移、16 位节的零扩展。

### D2 语法与接受面

- 仅 `--syntax nasm` + `-f omf` + `bits 32` 接受 4 字节字段的 `SEG sym`；
  `sym` 是本文件标签、节名、`extern` 或 `common` 符号。
- 非 OMF、16 位节、组目标、8 位字段与 64 位字段保持既有诊断。
- 默认方言与 `masm` 方言的 `SEG` 行为不变（`SEG` 只在 NASM 方言解析，
  见 `syntax-v0.1.md` §9.7）。

### D3 writer 编码

- 新增内部重定位 `LANG_R_SEG32 = 1015`，
  只有 OMF writer 接受；其它格式在 `reloc_add`
  的统一关口的 `reloc_type_supported()` 报 `AS020`。
- `omf_reloc_width()`：`LANG_R_SEG32` 为 4 字节；`LANG_R_SEG16` 仍 2。
- FIXUPP：`LOC=13`、`M=1`、`P=1`（无 Target Displacement），
  字段写 0；段目标 `FIXDAT=0x54`、外部目标 `0x56`；组目标在发射期已被拒。
- 记录：32 位节写 `FIXUPP32(0x9D)`；
  1 KiB 分块把 4 字节字段整体锁定，`LIDATA` 重复串旁路。
- 汇编器的宽度升级放在既有 `hint == LANG_R_SEG16` 分支：
  宽度 2 保持 `SEG16`，宽度 4 且当前为 32 位时改用 `SEG32`；
  其余组合报 `AS020`。`eval_seg()` 仍返回 `SEG16` 作为「段基址」提示，组目标不升级。

### D4 linker 读入面与回填

- 32 位模块接受 `LOC=13`：字段 4 字节；`M=1`（`M=0` 报 `LK026`）；
  `P=1`（`P=0` 报 `LK026`）。
- frame：段内目标只接受 `FRAME=TARGET`（显式组/节 frame 报 `LK026`）；
  外部目标允许显式 frame 并忽略（与 `LOC=9` 的 M=1 规则一致）；
  组 frame（`0x55`）报 `LK026`。
- 内部新增 `LINK_R_BASE32`（32 位基址，4 字节），
  与既有 `LINK_R_SEG32`（`LOC=2` 的选择子半条，2 字节）区分。
- PE32 回填：`LINK_R_BASE32` 写 4 字节 0；
  `LINK_R_SEG32` 仍写 2 字节 0。`link_relocs_apply()` 的宽度判断同步。
- 16 位模块的 `LOC=13` 仍报 `LK025`；
  `LK025` 文案在 32 位提示中加入 `LOC=13`。

### D5 与 NASM 的关系

- 同一源文件：`tatum -f omf` 写单条 `LOC=13`（4 字节字段）；
  NASM 3.02 写 `LOC=2` 并警告零扩展，
  字段高 2 字节为 0。二者在平坦 PE32 中语义等价：基址字段全 0。
- 实测另有一点差异：`dd seg extvar`（外部符号）时，
  NASM 的 `LOC=2` target 写成**当前段**（`.text`），
  而 `tatum` 的 `LOC=13` target 写成外部符号名。
  对拍脚本对外部目标只比较位置与角色，不比较目标名。
- `tatum-link` 已能接受 NASM 的 `LOC=2` 半条（ADR-0229 D4），
  因此 NASM 的 `dd seg foo` 对象无需额外改动即可链接。
- 对拍脚本按语义归一：单条 `LOC=13`（4 字节 0）
  等价于 `LOC=2`（2 字节 0）加「后续 2 字节为 0」。
- NASM 不产 `LOC=13`，没有「NASM 写 13、
  tatum 读 13」的对拍；该方向由单元测试的手工记录夹具覆盖。

### D6 诊断

- 不新增诊断码：`AS020`（格式/位宽/组目标不支持）、`LK025`（16 位模块收到 `LOC=13`）、
  `LK026`（M/frame 形态）复用既有语义；
  只更新 `LK025`/`LK026` 的文案描述并重新生成 `docs/diagnostics.md`。

### D7 验证

- 单元测试：`test_lang_omf` 逐记录核对 `LOC=13` 的 `FIXDAT`、
  `M`、字段宽度与 1 KiB 边界；`test_link_omf` 覆盖 `LOC=13` 的接受、
  M=0/P=0/组 frame 负例、16 位模块 `LK025` 与 PE32 回填。
- 端到端：`omf32_writer.py` 增加 `dd seg sym` 夹具并做结构 Golden；
  `omf32_link.py` 把 tatum 的 `LOC=13` 与 NASM 的
  `LOC=2` 归一到同一语义后链接为 PE32，比较产物；
  `test_lang_asm` 覆盖非 OMF 与 16 位节的拒绝（若夹具成本过高，改由 e2e 负例覆盖并在卡内记录）。
- 全量 Debug/Release ctest 与五项门禁。

## 3. 被否决的方案

| 方案 | 理由 |
| --- | --- |
| 跟随 NASM：4 字节字段写 `LOC=2` 零扩展 | 与 NASM 逐字节一致，但不产出规范 `LOC=13`；用户选定按规范单条 |
| 只做 linker 接受、writer 不产 | 文档登记的 `LOC=13` 缺口不关闭 |
| 组目标也写 `LOC=13` | 平坦 PE32 不解析组 frame，组基址语义未定义，扩大未验证面 |
| 16 位节也允许 4 字节字段 | NASM 允许且警告，但 16 位段的基址只需 16 位；保持严格并登记偏离 |
| 让 `LOC=13` 的 `P=0` 也接受 | 没有源级构造产生目标位移，接受未验证形态没有收益 |
| 把 `LINK_R_SEG32` 直接扩展成 4 字节 | 会破坏 NASM 远调用对象 `LOC=2` 半条的 2 字节回填；新增类型更清晰 |

## 4. 后果与复审

- **正面**：`tatum -f omf` 的 32 位节能产出规范的 32 位基址修正，
  交给外部 OMF-386 工具链；
  `tatum-link` 同时消费自产对象与 NASM 的零扩展对象；16 位路径与既有字节零变化。
- **负面**：`LOC=13` 与 NASM 的 `LOC=2` 零扩展在对象层不一致，
  依赖对拍脚本的语义归一；平坦 PE32 中基址字段恒 0，
  只能做结构与字节验证；组基址的 4 字节形式仍不支持。
- **复审触发**：需要组目标的 `LOC=13`、
  `LOC=5/6` 加载器解析、4 GByte 段、16 位节的零扩展，
  或 OMF-386 外部工具链要求 `LOC=13` 之外的基址形态。
