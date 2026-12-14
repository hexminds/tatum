---
title: 32 位 OMF 读入与 PE32 链接（L2）
adr_id: ADR-0225
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-11
source_of_truth: true
---

# ADR-0225 32 位 OMF 读入与 PE32 链接（L2）

- **状态**：Accepted（2026-12-11 用户选定 PE32 输出、
  `-l` 按后缀识别、拒绝 16/32 混位宽节，并指示继续开发）。
- **影响范围**：`tatum-link` 的 OMF 读入面与输出格式选择、
  `-l` 在 OMF 模式下的语义、`--subsystem`/`--image-base` 的适用范围；
  `tatum -f omf` 与 16 位 MZ/COM 路径不变。
- **前置**：ADR-0223（16 位 OMF/MZ/COM）、
  ADR-0224（32 位 OMF writer）、ADR-0219（链接器引入）、ADR-0222（32 位链接）。

## 1. 背景

ADR-0224 让 `tatum -f omf` 能产出 OMF-386，
但 `tatum-link` 仍只读 16 位 OMF：`SEGDEF` 的 P 位、
32 位记录类型与 `LOC=9` 都会按 `LK025` 拒绝。
writer 已能交给外部工具链使用，本仓库却无法消费自己的 OMF-386 产物，
端到端链路断开。用户于 2026-12-11 选定链接输出为 PE32（复用既有 PE32 写出与导入表路径），
`-l` 按后缀区分 DLL 与静态库，模块内 16/32 混位宽节一律拒绝。

## 2. 决策

### D1 范围

- `tatum-link` 接受全 `use32` 的 OMF-386 模块，合并后写 PE32；
  16 位 OMF 继续走 MZ EXE / `.COM` 路径，字节与诊断不变。
- 不做：4 GByte 段（SEGDEF 的 B 位）、`LOC=11` 的 48 位指针、
  overlay、DOS 扩展器（LE/LX/PharLap）输出、32 位 OMF 归档库产出。
- 32 位 OMF 输入以 PE32 为唯一输出；`--dynamic-linker` 仍报 `LK009`。

### D2 位宽判定

- 模块位宽由 `SEGDEF` 的 P 位判定：任一 P=1 即 32 位模块；
  同一模块同时出现 P=1 与 P=0 的段报 `LK025`（用户选定拒绝混位宽）。
- 链接位宽由首个输入决定；后续输入位宽不同报 `LK023`。
  OMF 与其他格式混用仍报 `LK013`。
- `link_main.c` 的 OMF 位宽探测改为扫描 `SEGDEF` 记录，
  不再固定返回 16。

### D3 记录接受面

- 接受 `0x98/0x99`（SEGDEF）、`0x9A/0x9B`（GRPDEF）、
  `0x90/0x91`（PUBDEF）、`0xA0/0xA1`（LEDATA）、
  `0xA2/0xA3`（LIDATA）、`0x9C/0x9D`（FIXUPP）、`0x8A/0x8B`（MODEND）
  与既有 THEADR/LNAMES/EXTDEF/COMDEF；`COMENT` 继续跳过。
- 记录内数值字段宽度由记录类型决定：`0x99` 的段长、`0x91` 的符号偏移、
  `0xA1` 的块偏移、`0xA3` 的块偏移与 Repeat Count、
  `0x9D` 的目标位移均为 4 字节；`0x98/0x90/0xA0/0xA2/0x9C` 保持 2 字节。
  32 位模块允许 16 位窄记录（数值零扩展），与 NASM 的按值选宽一致。
- 未登记类型仍报 `LK025`，结构截断/越界/校验和错误仍报 `LK024`。

### D4 节映射

- 32 位 OMF 按段类名映射到 PE 固定节，段名只参与同节合并：
  `CODE → .text`、`CONST → .rdata`、
  `BSS/STACK → .bss`、`DATA → .data`；类名未知时若段名（含/不含前导点）
  命中四个固定名则沿用，否则归入 `.data`。类名比较大小写不敏感。
- 对齐取 ACBP 的 A 字段（1/2/4/16/256/4096），
  同名段合并取最大值；段长累加，超过 32 位报 `LK027`。
- `GRPDEF` 仍完整校验（成员越界/重叠报 `LK027`），
  但 PE32 是平坦地址空间，组不参与布局，也不做组重排。
  `PUBDEF` 的 group 字段只校验范围。

### D5 重定位

- 32 位模块只接受 `LOC=9`：`M=1` 为 32 位绝对（VA），
  `M=0` 为 32 位自相对（`S + A - (P + 4)`）。
  `LOC=1/2/3` 在 32 位模块报 `LK025`；`THREAD` 子记录与绝对 target 保持既有拒绝。
- `LOC=9` 的 `M=1`（段相对）只接受 `FRAME=TARGET`（`0x54/0x56`）；
  显式组/节 frame 在平坦 PE 中语义不等价，报 `LK026`。
  `M=0`（自相对）与 frame 无关，允许 NASM 发出的显式节 frame，
  只按 `目标 - (位置 + 4)` 计算。
- 字段宽度固定 4 字节；`P=1` 时无目标位移，`P=0` 时目标位移为 4 字节。
  内部目标以 `target_sec + addend` 登记，
  外部目标按 `EXTDEF/COMDEF` 名登记并标记 `used` 供导入解析使用。
- `link_pe.c` 的 `ADDR32/REL32` 应用补 `sym == NULL` 且
  `target_sec >= 0` 的分支：`S = image_base + 目标节 rva + addend`。

### D6 公共符号

- 32 位模块的 `COMDEF` 允许 `size/align` 超过 `0xFFFF`，
  上限 `0xFFFFFFFF`；纯 16 位模块维持 64 KiB（ADR-0223 D11）。
- 布局前把仍为公共的符号按各自对齐分配进 `.bss`，符号值即节内偏移；
  总长超过 32 位报 `LK027`。真实 `PUBDEF` 仍优先。
- far COMDEF（`0x62`）与非法对齐保持既有 `LK025`/`LK024`。

### D7 `-l` 语义

- OMF 模式下按后缀识别（用户选定）：`.dll`（大小写不敏感）按 PE 导出表导入，
  无路径时先去后缀，再依次查 `-L` 目录、
  `SystemRoot/System32` 与当前目录（与 `resolve_dll` 的无后缀搜索规则一致），
  找不到报 `LK006`；其余名字按 OMF 静态库打开（`<name>.lib` → `<name>`，
  先 `-L` 后当前目录），找不到报 `LK029`。
- 静态库成员必须与链接位宽一致：32 位链接中的 16 位成员报 `LK023`。
  按需拉取与不动点迭代沿用 ADR-0223 D14。
- 先拉取静态库成员，再分配公共符号，
  最后解析 DLL 导入，保证库定义的符号优先于导入。

### D8 CLI 与输出

- 32 位 OMF 接受 `--subsystem`（默认 console）
  与 `--image-base`（默认 `0x400000`，
  必须落在 32 位内）；16 位 OMF 仍对三者报 `LK009`。
- 32 位 OMF 的 `-o` 不按扩展名切换格式；
  `.com` 后缀报 `LK009`（PE32 无法装入 DOS 的 `PSP:0x100` 模型）。
- 入口仍由 `-e` 指定，必须已定义；未定义报 `LK010`/`LK005`。

### D9 诊断

- 不新增诊断码：`LK005/006/009/010/011/023/024/025/026/027/029/030`
  复用既有语义。诊断文案中的位宽与记录类型按实际值生成。

### D10 验证

- 单元测试逐记录核对 32 位 OMF 的宽度选择、`LOC=9` 的 M/LOC/字段宽度、
  公共符号大尺寸与混位宽拒绝；再用 `link_pe_build` 校验 PE32 头、
  节表、IAT 槽与 `FF 25` 绝对桩。
- e2e：同一份 `bits 32` 夹具分别由 `tatum -f omf` 与
  `nasm -f obj`（`section ... use32 class=CODE/DATA`）
  汇编，再由 `tatum-link` 链接为 PE32；Windows 宿主运行并断言退出码。
  负例覆盖 16/32 混链 `LK023`、混位宽节 `LK025`、
  `LOC=1` `LK025`、显式 frame `LK026`、
  `.com` 与 `--dynamic-linker` 的 `LK009`、静态库/DLL 后缀识别。
- 全量 Debug/Release ctest 与五项门禁。

## 3. 被否决的方案

| 方案 | 理由 |
| --- | --- |
| 输出 ELF32 | 复用 ELF32 路径可行，但 OMF-386 来自 Windows/DOS 工具链，PE32 与来源语义、DLL 导入和既有 PE32 契约一致；ELF 还需重新定义 `-l` 共享库搜索 |
| 输出 Mach-O 32 | 现代 macOS 不运行 i386，只能做结构验证，收益最低 |
| `-l` 一律视为静态库，DLL 导入另立 `--dll` | 与 16 位一致但 32 位 OMF 无法调用系统 API；新增选项扩大 CLI 契约，后缀识别已能无歧义区分 |
| 按文件内容嗅探 `.lib` 与 DLL | 归档与 PE 都有明确魔数，但用户传入的名字可能不存在于搜索路径；后缀规则可预测且与现有 `resolve_*` 一致 |
| 允许 16/32 混位宽节并零扩展 | 会把 16 位代码静默放进 PE32，运行期必然错误；拒绝并报 `LK025` 更安全 |
| 支持 `LOC=1/2` 的平坦映射 | 16 位偏移与段基址在 PE32 中没有等价物，强行截断会静默出错；登记为不支持 |
| 同时实现 LE/LX/PharLap 输出 | 需要另立可执行格式与加载器契约，超出本批范围 |

## 4. 后果与复审

- **正面**：`tatum -f omf` 的 OMF-386 产物有了本仓库消费者；
  32 位 OMF 可以走 `tatum` → `tatum-link` → PE32 的完整链路；
  16 位路径与既有 Golden 零变化；`-l` 的后缀规则与现有解析器复用。
- **负面**：不支持 `LOC=1/2`、显式 frame、
  groups 影响布局、4 GByte 段与 DOS 扩展器输出；
  32 位 OMF 静态库成员与 DLL 混用时依赖后缀，
  拼写错误的库名会得到 `LK029` 而非 `LK006`。PE32 仍无 `.reloc` 与 ASLR。
- **复审触发**：需要 `LOC=1/2` 的 32 位 OMF、
  显式 frame、组影响布局、4 GByte 段、48 位指针、
  LE/LX/PharLap 输出，或 32 位 OMF 归档库产出。
