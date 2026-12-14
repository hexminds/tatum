---
title: 原生编译 IBM 5150 BIOS：--syntax asm86、绝对段 ROM 映像与 ASM86 兼容编码
adr_id: ADR-0162
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0162 原生编译 IBM 5150 BIOS：`--syntax asm86`、绝对段 ROM 映像与 ASM86 兼容编码

- **状态**：Accepted（2026-12-01 funnyddq 确认「确认，开始实现」）
- **日期**：2026-12-01
- **影响范围**：`include/tatum/tatum.h`（`syntax`/`compat` 字段）、`src/cli.c`、
  `src/config.c`、`src/lang_lexer.c`、`src/lang_parser.c`、`src/lang_asm.c`、
  `src/lang_run.c`、`src/lang_disasm.c`（如需）、`src/diag_codes.def`、`docs/`、`tests/`
- **相关**：ADR-0074（`--syntax=nasm` 先例）、ADR-0002（首匹配与数据行序）、
  ADR-0012（8086 短编码与分支松弛）、ADR-0003（生成物）、`tools/bios-port/README.md`、
  `docs/comparison/bios-5150-port-report.md`

## 1. 背景与问题

`temp/BIOS/PCBIOS.ASM` 是 IBM PC 5150 BIOS（ROM 日期 `04/24/81`）
的 5941 行 Intel ASM86 源（MASM 兼容子集）。它当前不能交给 Tatum 的 `lang` 前端：
`--frontend lang -f bin` 在第 5 行就报 `LX003 invalid numeric literal`（`;` 注释、
`60H/12Q` 后缀、`SEGMENT AT`、`EQU`、`PROC/ENDP`、`ASSUME`、`LABEL`、
无冒号标签、`OFFSET`、`PTR`、`SHORT`、`DUP(?)`、单引号多字符串、`$TITLE` 全部不在现有语法内）。

现有做法是先用 `tools/bios-port/masm2tatum.py` 翻译成 Tatum 方言再汇编：
产物 8192 字节、校验和 0、语义差异 0，但**逐字节只有 747/8192 相同**。差异已归因：

| 类别 | 组数 | 说明 |
| --- | --- | --- |
| 方向位（D 位） | 329 | 寄存器-寄存器时 1981 ASM86 选目的在 `ModRM.reg`（`8A/8B/2A/…`），Tatum 选 `88/89/28/…` |
| 立即数/位移随漂移 | 44 | 布局前移后字段值变化；不是编码形式问题 |
| 相对分支 | 136 | 目标地址已逐条核对 |
| 长度差 | 21 组（−27 字节） | `MOV disp16→disp8` 13 组、`JMP E9→EB` 4 组、`AND/CMP 81→83` 4 组 |
| ASM86 插入的 `nop` | 6 处 | `E34B/E9EF/EB60/EB7B/EDAB/F65F`，源里没有，是 1981 汇编器的前向引用布局残留 |

用户已确认三点：① **原生编译** `PCBIOS.ASM`，不是继续用翻译器；
② 判据是**逐字节一致**（含 1981 汇编器怪癖）；③ ASM86 方言**只覆盖 PCBIOS.ASM 用到的子集**。

这三条合在一起，要求 Tatum 同时具备「ASM86 方言」「绝对段 ROM 映像」「ASM86 编码与布局偏好」
三项能力，且三者都必须可被普通源使用，不能把 PCBIOS 的具体地址或字节写死在 C 代码里。

## 2. 决策

### D1 新增 `--syntax asm86`，作为第三个语法方言

`--syntax <tatum|nasm|asm86>`，默认仍是 `tatum`。与 `--frontend` 正交：
`--syntax asm86 -E` 仍只取预处理文本；默认的 `--frontend asm`（预处理 + 汇编）
对 `PCBIOS.ASM` 已经够用——实测 `-E` 原样保留了 `$TITLE`、`60H`、
`10110110B`、`;` 注释与单引号字符串。不新增前端取值，理由与 ADR-0074 D1 相同。

词法按 MASM 的字符表复刻，范围限于 PCBIOS.ASM：

| 项 | ASM86（MASM 兼容）规则 | 实现口径 |
| --- | --- | --- |
| 注释 | `;` 到行尾；字符串内的 `;` 不是注释 | asm86 模式下行注释；先扫描引号再判注释 |
| 字符串 | 单引号包任意长度文本（可含 `;` `$` `"`） | asm86 模式允许 `'...'` 多字符；不引入反斜杠转义 |
| 整数 | 默认十进制；后缀 `H` 十六进制、`Q` 八进制、`B` 二进制、`D` 十进制、`T` 十进制、`O` 八进制；前导 `0` 不改变进制 | 新增 asm86 数字扫描；PCBIOS 用到 `H`/`Q`/`B` |
| 大小写 | 指令、寄存器、伪指令、符号均不区分大小写 | asm86 模式下符号名按大写归一化查表；仅该方言生效 |
| 标题 | `$TITLE(text)` 是模块标题伪指令 | 接受、不产生字节；`-l` 可带出标题文本，产物不受影响 |
| 行注释外 | 无 `//`、`/* */` | asm86 模式不继承 Tatum 扩展，避免与 `/` 除法歧义 |

`$` 在 PCBIOS 中只出现在 `$TITLE`；MASM 的位置计数器 `$` 不在本子集内，
遇到按 `AS261`（不支持的 ASM86 构造）报错，不静默当标识符。

### D2 ASM86（MASM 兼容）语法子集：按白名单实现，白名单外显式报错

只实现 PCBIOS.ASM 实际用到的构造，逐项如下（括号内是本源命中量，供验收对照）：

- `name SEGMENT [AT addr]` / `name ENDS`（7 个段）；
- `name PROC [NEAR|FAR]` / `name ENDP`（87 个过程，13 个 `FAR`）；
- `name LABEL BYTE|WORD|DWORD|NEAR|FAR`（38）；
- `name EQU expr`（62 个数值常量）；
- `ORG expr`（9）；
- `ASSUME seg:segname,…` / `ASSUME NOTHING`（36）；
- `DB` / `DW` / `DD`，含 `n DUP(?)`（8）与单引号字符串；
- 操作数：`seg:expr`、`seg:sym[reg]`、`seg:[reg+disp]`、`BYTE PTR`、
  `WORD PTR`、`DWORD PTR`、`OFFSET`、`SHORT`、`NEAR`、`FAR`；
- `END` 结束模块。

语义要点（与 Tatum 默认方言不同，全部只在 asm86 模式下生效）：

1. **裸数据符号是内存，不是立即数。** `MOV AH,BYTE PTR EQUIP_FLAG` 编 `8A 26 10 00`（DS 段内偏移），
   不是 `MOV AH, imm16`。要立即数必须写 `OFFSET`。
2. **段名是立即数。** `MOV AX,DATA` 取 `DATA` 的 `AT` 值（`0x40`），
   不是物理地址 `0x400`；`MOV AX,CODE` 取 `0xF000`。
3. **`OFFSET sym` 是段内偏移**；物理地址 = 段值 × 16 + 偏移，只在构造远指针/远跳时使用。
4. **跨段 `JMP`/`CALL` 是远形式。** `VECTOR SEGMENT AT 0FFFFH`
   里的 `JMP RESET` 编 `EA 5B E0 00 F0`（偏移在前、段值在后）。
5. **`PROC FAR` 决定裸 `RET`。** 裸 `RET` 在 `NEAR` 过程编 `C3`，
   在 `FAR` 过程编 `CB`；`RET n` 分别为 `C2 iw` / `CA iw`。
6. **`XLAT CS:表` 只取段前缀。** 编 `2E D7`；表名不参与编码。

白名单之外的 MASM/ASM86 构造（宏、`IF`/`IFDEF`、`INCLUDE`、
`STRUCT`/`RECORD`、`.MODEL`、`TYPE`/`LENGTH`/`SIZE`/`SEG` 运算符、
浮点字面量、`END` 之外的模块伪指令）报 `AS261`「unsupported ASM86
construct '%s' in the implemented subset」，带源位置。不静默跳过、不猜语义。

### D3 绝对段与 ROM 映像：`SEGMENT AT` 决定地址，`--rom-size` 决定窗口

asm86 方言下，`SEGMENT AT addr` 的段基址是 `addr × 16`，
段内偏移从 0 起，`ORG` 设置段内偏移。符号携带 `(段, 偏移)` 二元组，而不是单一线性地址。

`-f bin` 的 asm86 模式按**物理地址稀疏映像**输出：

- `?` 与 `n DUP(?)` 只推进偏移，不产生字节；
- 已初始化字节写到 `段基址 + 段内偏移`；
- 两个段写到同一物理地址、或写到窗口之外，报 `AS262`（ROM 映像重叠/越界）；
- 不写 `--rom-size` 时，输出窗口 = `[最低已初始化地址, 最高已初始化地址]`，空隙填 `0x00`；
- 写 `--rom-size N`（N 为 2 的幂）时，
  窗口起点 = `floor(最低已初始化地址 / N) × N`，
  长度 N；窗口内未写字节填 `--rom-fill`，默认 `0xFF`；
- `--rom-checksum` 把窗口最后一字节设为 `(-Σ其余字节) & 0xFF`，使整窗字节和 mod 256 = 0。

PCBIOS 的 `CODE AT 0F000H` 先 `DB 57344 DUP(?)`，
首个初始化字节在 `F000:E000` = 物理 `FE000`；`VECTOR AT 0FFFFH` 写到 `FFFF0`–`FFFFC`。
`--rom-size 8192` 得到 `[FE000, 100000)`，
`--rom-fill 0xFF --rom-checksum` 正好复现 `FFDA`–`FFEF` 全 `FF` 与 `FFFF` 的校验字节 `EB`。

### D4 新增 `--compat asm86`：复刻 1981 汇编器的编码与布局偏好

`--compat <none|asm86>`，默认 `none`。与 `--syntax` 正交，
但验收组合是 `--syntax asm86 --compat asm86`。设为 `asm86` 时启用以下三组规则：

**D4.1 方向位：两个 GPR 操作数时目的在 `ModRM.reg`。**

`MOV/ADD/SUB/AND/OR/XOR/CMP` 等传统 ALU 形式在两侧都是寄存器、
且数据行同时存在 `r/m,r` 与 `r,r/m` 两种形式时，
优先选**第一个操作数在 `reg` 字段**的形式（`8A/8B/2A/2B/02/03/22/23/0A/0B/32/33/38/39`）。
只作用于 `kind=0` 的传统 GPR 形式，不触碰 x87、SSE、VEX/EVEX/XOP。

**D4.2 立即数宽度：有全宽形式就不选符号扩展的 8 位形式。**

`AND/CMP/ADD/… r16, imm` 在值可用 `83 /x`（符号扩展 imm8）
表达时，ASM86 仍选 `81 /x`（imm16）。`--compat asm86` 下禁用 `83` 的短立即数择优，
回落到全宽形式；显式写 `BYTE` 立即数宽度时不受影响。

**D4.3 分支布局：前向引用按 ASM86 的「先宽后缩」处理。**

- 显式 `SHORT` 恒为 rel8，显式 `NEAR` 恒为近形式，`CALL` 不看 PROC 属性。
- 裸 `JMP`/`Jcc` 的前向引用在布局第一趟按**近形式**预留（`JMP` 3 字节；
  `Jcc` 2 字节短形式），后向引用按实际距离直接选短/近。
- 第二趟只要第一趟距离装得进 rel8 且目标在同一段内，前向 `JMP` 缩为 2 字节；
  **跨 PROC 的前向裸 `JMP` 不缩**（PCBIOS 的 `JMP TST6/TST8/TST12` 因此保持 `E9 rel16`）。
- 缩短 `JMP` 时，若该 `JMP` 位于「更早的前向 `Jcc` → 目标标签」
  的跳过区间内，在 `JMP` 之后补 1 个 `0x90`，
  保持该 `Jcc` 已固定的目标地址不变。这正是原始 ROM 5 处 `EB xx 90` 的成因。
- `MOV r16, OFFSET <前向符号>` 位于前向 `Jcc` 的跳过区间、
  且该符号是该 `Jcc` 的目标时，同样在指令后补 1 个 `0x90`（PCBIOS 第 2511 行的第 6 处）。

D4.3 是**行为规格**而不是对 ASM86 内部算法的断言：
验收以原始 ROM 为准，实现可以在不改变可观察产物的前提下换用更一般的布局算法。
任何新增/修改的规则必须同时加一条合成用例，防止只对 PCBIOS 有效。

### D5 诊断与契约

asm86 方言新增三个诊断码（`AS260`–`AS262` 的具体编号在实现卡中按
`src/diag_codes.def` 的当前最大号顺延，不回收）：

| 场景 | 语义 |
| --- | --- |
| 不支持的 ASM86 构造 | `AS261` 风格：报构造名与源位置，不静默 |
| `SEGMENT` 无 `AT` 却参与 `-f bin` 映像 | 报错并指向该段 |
| ROM 映像重叠/越界/窗口不合法 | 报错并给出物理地址 |

`--syntax` 的取值、`--compat` 的取值、`--rom-size`/`--rom-fill`/`--rom-checksum` 都属于 CLI 公开契约，
按 AGENTS.md INV-07 同步 usage、`--show-config` Golden 与文档。

### D6 判据与不可入库材料

验收命令（本地，材料不入库）：

```
tatum --no-config --syntax asm86 --compat asm86 \
      --rom-size 8192 --rom-fill 0xff --rom-checksum \
      -f bin temp/BIOS/PCBIOS.ASM -o temp/BIOS/pcbios.bin
cmp temp/BIOS/pcbios.bin temp/BIOS/BIOS_IBM5150_24APR81_5700051_U33.BIN
```

验收基准（本次实测）：

- ROM：8192 字节，SHA-256
  `A259306C47B43E14EF6378D7BDEFF67331A2519D363BC36B3F354BC91A6874C8`；
  末字节 `EB`；`FFF0` 起 `EA 5B E0 00 F0 30 34 2F 32 34 2F 38 31 FF FF EB`。
- 源：SHA-256 `9A7862351ED9102AD33F62B9BF7ED90CBE53E7799EB8EA8710BDE01D967602CA`。

ROM 与源受版权保护，**不入库**。CI 只跑合成小用例，逐条锁住 D1–D4 的规则；
真实端到端由本地脚本执行，结果（哈希、差异块数 0）
记入交接与 `docs/comparison/bios-5150-port-report.md`。
报告从「语义等价」升级为「原生编译逐字节一致」，保留旧路径作为对照。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| A 继续用 `masm2tatum.py` 翻译，再对产物做二进制补丁 | 翻译器改变行号与布局，1981 怪癖无法从源恢复；补丁是外部知识，源改了就对不上；用户已明确选原生编译 |
| B 新增 `--frontend asm86` 作为第四条前端 | 前端取值从 3 变 4，`--frontend` 与 `-E`/`-a`/`-l` 的组合矩阵翻倍；ADR-0074 已证明 `--syntax` 正交开关更小 |
| C 只加一个 `--jmp-mode near` 选项 | 只影响 4 组 `JMP`，不解决 329 组方向位、4 组 `81/83`、13 组位移、6 处 `nop` 与 ROM 映像，永远达不到逐字节一致 |
| D 把 `AT` 段折算成 `org 0xE000` 的单一线性布局 | 把 PCBIOS 的 `E000` 写死进汇编器；其他 `AT` 段（`0`/`30H`/`40H`/`50H`/`0B800H`/`0FFFFH`）无法表达，`OFFSET` 与远跳也失真 |
| E 让 `--compat asm86` 直接读原始 ROM 做对拍 | 把验收基准变成运行时依赖；用户没有 ROM 时无法使用；违反「规范是唯一事实源」 |

## 4. 后果

**正面**

- `PCBIOS.ASM` 可原生编译，产物与 1981 ROM 逐字节一致；旧翻译器与语义对拍继续可用。
- `--syntax asm86` 为后续 ASM86/MASM 源提供入口；
  `--compat asm86` 把「复刻老汇编器」隔离为可选档，默认方言与 NASM 方言的字节零变化。
- 绝对段与 ROM 窗口能力可复用于其他 8 位/16 位固件。

**负面**

- 三套方言、一个兼容编码档、一套绝对段映像，长期维护面变大；
  每条 ASM86 怪癖都要有合成用例，否则只有 PCBIOS 一份材料在守着它。
- D4.3 的行为规格是从一份 ROM 反推的，可能还有未触发的 ASM86 行为；遇到第二份源时要复审。
- 真实端到端材料不能入库，CI 只能证明「规则被锁住」，
  不能证明「PCBIOS 仍逐字节一致」；本地验收是人工步骤。
- asm86 模式的大小写不敏感会改变符号查找路径，需确认不影响 tatum/nasm 两种方言。

## 5. 复审触发条件

满足任一条件时重新评估本决策：

- 出现第二份需要 `--syntax asm86` 的源，且它用到白名单外的构造；
- `--compat asm86` 的合成用例与真实 ROM 出现无法归因的字节差；
- 默认方言或 `--syntax nasm` 的任一既有 Golden/矩阵条目因本工作改变；
- `PCBIOS.ASM` 或 ROM 的 SHA-256 与 D6 记录不符。

## 6. 依据

- `docs/charter.md` §5（INV-01、INV-03、INV-04、INV-07、INV-08）
- ADR-0074（`--syntax` 形态与词法隔离）、ADR-0002（数据行序首匹配）、
  ADR-0012（8086 短编码与分支松弛）、ADR-0003（生成物）
- `docs/comparison/bios-5150-port-report.md` §5（差异归因）、§6（字节级判据的局限）
- `temp/BIOS/PCBIOS.TXT`（原始清单的差异说明）
- `temp/BIOS/tatum/cmp_auto.txt`（本次逐条差异定位）
- `src/lang_asm.c`（`emit_branch_form`、`relax_check_branches`）、
  `src/lang_lexer.c`、`src/lang_parser.c`、`src/cli.c`、`src/config.c`
