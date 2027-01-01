---
title: IBM 5150 BIOS 移植报告：8KB ROM 的语义等价验证
doc_id: REPORT-BIOS-5150
version: 0.11
status: Archived
owner: funnyddq
last_reviewed: 2027-01-01
source_of_truth: false
---

# IBM 5150 BIOS 移植报告

> 本文件是一份**验证报告**，不是任何行为事实的权威来源。编码规则以 [`../syntax-v0.1.md`](../syntax-v0.1.md)、[`../design-insn-tables.md`](../design-insn-tables.md) 为准；运行数字以 [`../development-status.md`](../development-status.md) 为唯一出处。本文的数字是**本份材料的一次性实测**（脚本与输入材料不入库），复现步骤见 §9，与 status 的回归数字不是同一套口径，不要互相覆盖。
>
> 涉及的三条缺陷记录在 [`../../tracking/bug-log.md`](../../tracking/bug-log.md)（BUG-016 已修、BUG-017 已修、BUG-018 已修）。操作手册见 [`../../tools/bios-port/README.md`](../../tools/bios-port/README.md)。

## 1. 结论

用 Tatum `lang` 前端把 IBM 5150 BIOS（ROM 日期 `04/24/81`）的 MASM 源重编，得到的 8KB 镜像与原始 ROM **语义等价**：

| 判据 | 结果 |
| --- | --- |
| 产物长度 | 8192 字节（与原始一致） |
| 字节和 mod 256 | **0**（POST 校验通过；修复前是 117，会拒绝启动） |
| 复位向量与 ROM 日期 | `FFF0` 起 15 字节与原始**逐字节相同** |
| `FFDA`–`FFEF` | 全 `FF`（按 `PCBIOS.TXT` 的要求） |
| 对齐指令组 | 3858 组 → **语义差异 0 组** |
| 编码选择不同 | 530 组（全部可归因，见 §5） |
| 结构差异 | 6 段 = **全部**是 1981 汇编器插入的 `nop` |
| 代码段长度差 | 33 字节（Tatum 更短，`-27 - 6` 可算平） |

「语义差异 0」是**严格判据**下的 0：没有一条靠内容指纹或漂移区间放行（`by_fingerprint` / `by_bracket` 计数均为 0），全部由操作数逐一相等判定。

这个结论的意义不在「ROM 能跑」，而在于：**Tatum 编真实程序时，错的只有编码选择，不缺指令、不误判宽度、不错算地址**。此前暴露的 6 处表地址静默偏差（BUG-016）正是被这套判据抓出来的。

## 2. 输入、流程与判据

### 2.1 输入材料（外部文件，不入库）

| 文件 | 内容 |
| --- | --- |
| `PCBIOS.ASM` | 5941 行 MASM 源码，7 个段，87 个 `PROC`（其中 12 个 `FAR`） |
| `BIOS_IBM5150_24APR81_5700051_U33.BIN` | 原始 8KB ROM 镜像，对拍基准 |
| `PCBIOS.TXT` | 原始清单自带差异说明，判「谁该改」的第一依据 |

### 2.2 地址模型

原始源码 7 段里只有 `CODE`（AT `0F000H`）与 `VECTOR`（AT `0FFFFH`）产生 ROM 字节，其余段是 RAM / 显存，只贡献字段偏移。翻译侧取 `org 0xE000`，于是符号值恰好等于 `F000:xxxx` 的段内偏移，bin 输出就是物理 `FE000`–`FFFFF` 的 8KB。代码段之外的段字段一律折成绝对偏移（`DS` 段内写 `[0x42]`，`ES=0` 段写 `es:[0x8]`）。

### 2.3 两级对拍

| 脚本 | 回答的问题 | 判据 |
| --- | --- | --- |
| `cmp_rom.py` | 字节哪里不同 | 对两侧解码流做序列比对，输出「同长异写 / 长度差」hunk，带源行 |
| `verify_rom.py` | **语义哪里不同** | 按助记符对齐后逐操作数比较；ROM 内地址按漂移**区间**补偿 |

判据定在语义层，不是「字节相同」。理由见 §6——原始 ROM 与任何现代汇编器的产物都不可能字节相同，但语义必须相同。

## 3. 翻译器的改写规则与实际命中量

MASM 与 Tatum 的语法差异由 `masm2tatum.py` 承担，共 13 条规则（另有一条 `JMP <符号>(VECTOR)` 的远跳改写，本材料用的是另一种写法、未触发）。下表是这份材料上的实际命中量，可用来判断哪个规则是「主战场」：

| # | 改写 | 命中 |
| --- | --- | --- |
| 1 | `OFFSET X` → `X`（裸符号即地址） | 79 |
| 2 | `X[REG]` → `[X+REG]` | 20 |
| 3 | `SHORT` 去掉（分支自动松弛） | 27 |
| 4 | `PTR` 去掉，改宽度前缀 `byte`/`word` | 13 |
| 5 | `DUP(n)` → `resb/resw/resd` | 8 |
| 6 | 带初值的 `DUP` → 展开重复操作数 | 0（本材料未用） |
| 7 | 数值 `EQU` → 内联字面量 | 62 |
| 8 | `EQU $-X` → `名字_END - X`（插锚点标签） | 0（本材料未用） |
| 9 | 字段名 → `word [0x42]`（裸符号是立即数不是内存） | 203（产物中纯绝对偏移引用数，含源码原有写法） |
| 10 | `ES:字段` → `word es:[0x8]`（段超越写在方括号外） | 31 |
| 11 | `'text'` → `"text"`（Tatum 单引号只收单字符） | 1（版权串 `DB '5700051 COPR. IBM 1981'`） |
| 12 | `XLAT CS:表` → `cs xlatb`（段前缀词，见 §5.6） | 2 |
| 13 | `PROC FAR` 内的裸 `RET` → `retf` | 3 |

规则 12、13 是这次移植挖出来的两条真缺陷的产物，见 §5.6。

## 4. ROM 硬约束验收

5150 的 POST 对 ROM 有三条硬要求（长度、校验和、复位入口），任何一条不满足都表现为「机器不启动」，而且现象相同、极难区分；另有两项与原始 ROM 的内容约定。逐条核：

| 约束 | 要求 | 原始 ROM | Tatum 产物 |
| --- | --- | --- | --- |
| 长度 | 8KB（`E000`–`FFFF`） | 8192 | 8192 |
| 校验和 | 全镜像字节和 mod 256 = 0 | 0 | **0** |
| 复位入口 | `FFF0` = `EA 5B E0 00 F0`（`jmp far F000:E05B`） | 一致 | 一致 |
| ROM 日期 | `FFF5` 起 `"04/24/81"` | 一致 | 一致 |
| 未用区 | `FFDA`–`FFEF` 全 `FF` | 是 | 是 |

产物尾部实际字节：

```
FFF0: EA 5B E0 00 F0 30 34 2F 32 34 2F 38 31 FF FF 6A
      └─ jmp far ─┘ └─ "04/24/81" ─┘ └FF┘ └校验字节┘
```

最后一个字节是校验字节（当前 `0x6A`，随代码变化而变；原始 ROM 是 `0xEB`）。它不是手写的——翻译器先按占位编一趟拿代码长度，再按成品算 `(-sum) & 0xFF` 回填复编，两趟收敛。

**踩过的坑**：最初用 `resb` 填未用区，Tatum 的 bin 输出对 `resb` 出 `0x00`，而原始 ROM 是 `0xFF`；这一项不影响校验和（补零也自洽），但会让未用区内容与原始不符，`PCBIOS.TXT` 明确要求 `FF`。改成显式 `db 0xff` 后逐字节对齐。

## 5. 差异全景与归因

### 5.1 总量

```
原始 3901 条 / tatum 3912 条（多出的条数是 0xFF 填充被解码成的伪指令）
对齐 3858 组：编码不同 530 组，语义差异 0 组，数据区跳过 806 组
结构差异 6 段（另有 16 段落在数据区）
数据区 13 段，共 1663 字节
代码段长度差 33 字节（tatum 更短），逐字节同位置相同 747 / 8192
```

指令条数差 9 条不是「多编了指令」：`FA4F`–`FE4E` 的 1024 字节字符点阵表在两侧被解码成不同条数的「伪指令」，这类差异全部被数据区过滤掉了。

### 5.2 A 类：编码选择差异（530 组，语义等价）

按成因分四桶，加起来正好 530：

| 桶 | 组数 | 说明 |
| --- | --- | --- |
| A1 方向位选择 | 329 | `MOV/SUB/XOR/OR/ADD/AND/CMP` 的 `r/m,r` 与 `r,r/m` 两种编码都可表达同一语义，1981 汇编器与 Tatum 各选一边 |
| A2 立即数/位移随漂移 | 44 | `mov reg,imm16`（把段内偏移当立即数）、`XCHG`、`SUB/CMP/TEST imm16`、段超越指令——指令形式相同，字段值因布局前移而变 |
| A3 相对分支位移 | 136 | `CALL rel16` 53、`JMP rel16` 48、`JMP rel8` 14、`Jcc rel8` 21——目标地址已逐条核对 |
| A4 长度不同 | 21 | 见下 |

A1 的明细（前几类）：`MOV 8A→88` 117、`MOV 8B→89` 48、`SUB 2B→29` 40、`XOR 32→30` 21、`OR 0A→08` 21、`ADD 03→01` 21、`SUB 2A→28` 17、`XOR 33→31` 15、`OR 0B→09` 9、`AND 22→20` 7、`CMP 3A→38` 4……

**这不是 Tatum 的偏差**：NASM 3.02 在这些形式上选的是同一端（抽样 8 条 `mov/sub/xor/or/add/and/cmp` 的寄存器-寄存器形式，两侧逐字节相同，均为 `89/29/30/08/01` 方向），是 1981 年的 MASM 1.x 选了另一端。判据只能定在语义层，否则等于要求 Tatum 复刻一个四十年前汇编器的字节偏好。

A4 的 21 组（净短 27 字节）：

| 成因 | 组数 | 每组差 |
| --- | --- | --- |
| `MOV 8B/89/C7`：地址前移后 disp16 收窄成 disp8 | 13 | −1（9 组）/ −2（4 组） |
| `JMP E9→EB`：分支松弛 | 4 | −1 |
| `AND/CMP 81→83`：符号扩展 8 位立即数 | 4 | −1 |

### 5.3 B 类：1981 汇编器插入的 `nop`（6 处）

原始 ROM 在下列地址各有一条 `0x90`，Tatum 产物没有——因为源里根本没有，是当年汇编器在生成短跳转时插的对齐填充：

| 原始地址 | 字节 | 上下文 |
| --- | --- | --- |
| `E34B` | `90` | `nop` |
| `E9EF` | `90` | `nop` |
| `EB60` | `90` | `nop` |
| `EB7B` | `90` | `nop` |
| `EDAB` | `90` | `nop` |
| `F65F` | `90` | `nop` |

`PCBIOS.TXT` 已说明这类出入（原始清单里 `JMP` 用 `E9` 而 ROM 是 `EB xx 90`）。它们贡献 **−6 字节**的长度差（产物缺这 6 个字节），且**不改变语义**——`nop` 唯一的语义是占位。

### 5.4 C 类：布局漂移 33 字节

长度差可以逐项算平，这是「差异已归因」最硬的证据（增量按「产物 − 原始」记，负数表示产物更短）：

```
A4 编码更紧（21 组）                 -27
B  产物缺 6 个汇编器插入的 nop       -6
                                     ────
合计                                 -33   （tatum 代码段比原始短 33 字节）
```

原始两侧长度差 33 恰好对上，说明**没有未归因的字节**——不是「大概差不多」，是收支平衡。

漂移随地址单调累积，采样如下（漂移 = 原始偏移 − 产物偏移）：

| 原始地址 | `E000` | `E400` | `E800` | `EC00` | `EF00` | `F000` | `F400` | `F800` | `FE00` | `FF00` |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 漂移 | 0 | 3 | 15 | 23 | 24 | 25 | 32 | 33 | 33 | 33 |

**这 33 字节是「差异之王」**：它让所有后续数据整体前移，于是 ① 所有 `mov reg,imm16` 的表地址、所有相对分支的位移都跟着变（A2/A3 共 180 组）；② 字节级比对失效（747/8192 相同全是巧合）。但它本身不是缺陷——Tatum 选择更短编码是设计决定（ADR-0012 D1/D5），只要语义对，短比长好。

### 5.5 D 类：移植侧等价改写（0 处，曾有 2 处）

`XLAT CS:表` 出现 2 次（标签 `K56`/`K64` 处，表分别是 `K11`/`K9`，即扫描码转 ASCII 的对照表）。在 Tatum 支持段前缀词之前，移植脚本只能改写成 `mov al, cs:[bx]`（`2E 8A 07`，3 字节），而原始 ROM 是 `2E D7`（`xlat`，2 字节）——语义等价、每处 +1 字节。

ADR-0013 / TC-012 落地后 `cs xlatb` 合法（`2E D7`），TC-013 把翻译器改成直译，**这类差异归零**：产物中两处与原始 ROM 逐字节一致（`EBC3`/`EC15` 对 `EBDA`/`EC2C`，差 23 字节即当时的漂移）。代价是产物更短了 2 字节，长度差从 31 增到 33。

另外 1 处裸 `XLATB` 保持原样（产物中仍是 `xlatb`），因为它不带段超越。

### 5.6 E 类：三条真缺陷

移植过程暴露的不是「翻译器写得不好」，而是 **Tatum 与 MASM 的语义模型有缝**：

**BUG-016：disp16 被当有符号数校验（Tatum 缺陷，已修）**

Tatum 拒收 `0x8000`–`0xFFFF` 的 16
位位移（`displacement 59510 out of rangefor disp16`），
而 SDM 的 ModRM 表把 disp16 定义为**无符号** 16 位字段——`0xE876` 与 `-0x178A` 是同一串字节 `76 E8`。

危害远大于「报错」：它逼出了 `表-0xE000` 这类绕法，导致 **6 处表地址静默少 `0xE000`**（`INT 10h` 的模式表 `M5`/`M6`/`M7`、向量遍历 `M1`/`K7X`、`V1`）。字节级比对看不出任何异常（都是合法的 ModRM 位移），只有语义级对拍能抓到。修复见 TC-011（`98d7ebb`），另增 NASM 对拍 3 例防回归。

**BUG-017：`PROC FAR` 里的裸 `RET n`（移植侧缺陷，已修）**

源里有 3 处 `RET 2`，全部位于 `PROC FAR` 内。MASM 按**过程属性**决定远近（`CA`/`C3`），源码上完全看不出来；逐行直译会编成 `C2 02 00`（近返回），栈上少弹一个 CS，中断返回即崩。修复后 3 处与原始 ROM 的 3 个 `CA` 一一对应。判据：**遇到 `RET` 必须查所在过程是 NEAR 还是 FAR**，不能只看助记符。

**BUG-018：三家的段超越写法各不相同，Tatum 曾把非法的那种静默吃掉（问题 (a) 已由 TC-015 修复，能力部分由 TC-012 补上）**

这条要先把三家的写法分开，混为一谈会得出错误结论：

| 写法 | NASM 3.02 | MASM（1981） | Tatum |
| --- | --- | --- | --- |
| `xlatb` | `D7` | `XLAT` → `D7` | `D7` |
| `cs xlatb` | `2E D7` | 不支持 | `2E D7`（TC-012 之后；此前报 `unsupported instruction 'cs'`） |
| `cs: xlatb` | **报错**（`expected ':'`） | 不适用 | **报错** `label name 'cs' is a register`（TC-015 之后；此前静默编 `D7`） |
| `XLAT CS:表` | 语法不同 | `2E D7` | 报错（`xlat` 期望 0 操作数） |

NASM 对段超越有**两种**合法写法：前缀词 `cs xlatb` 与方括号内 `mov al, [cs:bx]`（实测前者 `2E D7`、后者 `2E 8A 07`）。Tatum 两条都支持，但分工明确：
有显式操作数时写 `cs:[bx]`（`[cs:bx]` 报 `segment override must be written outside thebrackets`），隐含内存访问的指令用**段前缀词**（ADR-0013，TC-012）。
NASM 的前缀词还可以独占一行（`cs` 换行 `xlatb`，字节与 `cs xlatb` 完全相同）；Tatum 刻意不这样——前缀必须与指令同一语句，否则孤立前缀会粘到后面的任意字节上（`rep` 换行 `db 0x90` 在 NASM 里是 `F3 90`）。

`cs: xlatb` 不是任何一家的合法写法——NASM 直接拒绝。Tatum 把它接受下来，是因为「`<标识符>:` = 标签定义」这条规则不看名字：`ax:`/`bx:`/`cs:`/`ds:` NASM 全部拒绝，Tatum 全部接受、不报错、不产生字节，而且定义出的 `cs` 标签**永远无法被引用**（操作数位置的 `cs` 仍解析为段寄存器）。

所以这是两个问题叠在一起：

1. **缺陷（可直接开卡）**：标签定义处不校验寄存器名与关键字，非法输入被静默接受。修法很轻——定义标签时若名字是寄存器名或关键字就报错。
2. **能力缺口（已补）**：`xlat`/串指令这类隐含寻址的指令原本在 Tatum 里没有段超越写法（NASM 用前缀词，MASM 用文档操作数 `XLAT CS:表`，表名不参与编码、只贡献段前缀）。**ADR-0013 / TC-012 已落地段前缀词**，口径收窄到「无显式操作数 + 段可超越」（`xlat`/`lods*`/`movs*`/`cmps*`），`stos*`/`scas*` 因 ES 段不可超越而报错。移植侧随 TC-013 改为直译 `cs xlatb`，产物那两处与原始 ROM 逐字节一致。

**仍未修的只有 (a)**：`cs:` 这类非法标签定义照旧静默通过，`cs: xlatb` 依然编出 `D7`（丢前缀）。修法很轻（标签定义处校验名字），但要另开卡，因为它是语句识别而非编码器改动。

## 6. 为什么字节级比对不能当判据

| 现象 | 原因 |
| --- | --- |
| 逐字节相同只有 747 / 8192 | 33 字节漂移把后面全部错位 |
| 同一条指令字节不同但语义相同 | 方向位（329 组）、立即数与位移（44 组）、相对分支（136 组） |
| 长的原始 ROM 反而「多」字节 | 6 个汇编器插入的 `nop` |
| 数据区两侧都「解得出来」 | `db`/`dw` 被当指令解码，纯噪声 |

所以流程是**先比语义、再看字节**，而不是反过来。`cmp_rom.py` 仍然保留，它的价值是「语义差异出现时，告诉你字节差在哪、源行是哪一行」——定位工具，不是判据。

## 7. 语义级校验的三处关键设计

这套判据在实现过程中返工三次，三处修正都有普适性：

1. **漂移用区间，不用外推值。** 漂移随地址单调不减（Tatum 只会更短），落在两个对齐点之间的地址（数据表、表基址）真实漂移必在两点之间。最初用「最近前一条指令的漂移」外推，差 1 字节就误报（向量表那条 `mov si,0FEF4h` 报错，实际是对的）。加 `--tolerance` 是掩盖问题，已删除。
2. **数据区必须从漂移表里剔除。** 两侧各自把数据表当指令解码，会「恰好对齐」出 7、22 这类离谱漂移，把区间判据带偏。凭 `-l` 清单的 `db`/`dw`/`resb` 行划出 13 段 / 1663 字节并排除后，假差异消失。
3. **结构差异统计也要换算坐标。** 原始侧的数据表整体前移后，它的地址永远查不中自己的区间；必须按漂移换算回产物坐标再判。这一条把「26 段结构差异」还原成真实的 6 段。

另外两条等价规则：立即数只比值（不要求 OpKind 宽窄一致，`83`/`81` 都算对）；`ADD/ADC/AND/OR/XOR/TEST/XCHG` 在两侧都是寄存器时按**集合**比（`test cx,ax` 与 `test ax,cx` 结果与标志位完全相同）。

## 8. 遗留与后续

| 项 | 性质 | 状态 |
| --- | --- | --- |
| BUG-018 标签定义不校验寄存器名 | 诊断缺陷 | **已修**：TC-015 / ADR-0015 在标签定义处校验寄存器名与宽度词（`AS001`）；`cs xlatb` 仍为 `2E D7` |
| 隐含寻址指令的段超越（`xlat`/串指令） | 能力缺口，需 ADR | **已解决**：ADR-0013 / TC-012 落地段前缀词，移植侧改直译 `cs xlatb`（TC-013），产物与原始 ROM 那两处逐字节一致 |
| BUG-016 的 32 位部分 | `bits 32` 尚未实现（G4） | 推迟，无样本可验 |
| 26 条 `len` 差异 | `nasm_diff_8086` 里的已知项 | TC-010（`0F` 门控 + 长条件分支） |
| 530 组编码差异 | 判据在语义层 | **不追**，构成见 §5.2 |

数据区 13 段（供以后重跑核对）：

```
E000-E015   22   版权串 "5700051 COPR. IBM 1981"
E4AD-E4B2    6
E720-E72F   16
E86E-E87D   16
E886-E972  237
EA75-EA98   36
EFB1-EFBB   11
F02D-F04C   32
F08B-F0E2   88
F782-F789    8
FA4F-FE4E 1024   CRT_CHAR_GEN 字符点阵（128 字符 × 8 字节）
FED4-FF33   96   VECTOR_TABLE
FFBB-FFFF   69   尾部（未用区 + 复位向量 + 日期 + 校验字节）
```

## 9. 复现

```bash
# 1. 翻译（两趟：先占位、再按成品算校验字节回填）
python tools/bios-port/masm2tatum.py --tatum temp/build-v2/bin/Debug/tatum.exe

# 2. 汇编（务必带 --frontend lang，否则走预处理器前端、原样抄源码）
temp/build-v2/bin/Debug/tatum.exe --no-config --frontend lang -f bin \
    -o temp/bios/tatum/pcbios.bin temp/bios/tatum/pcbios.tasm

# 3. 语义级校验（--lst 必给，用来识别数据区）
python tools/bios-port/verify_rom.py \
    temp/bios/BIOS_IBM5150_24APR81_5700051_U33.BIN temp/bios/tatum/pcbios.bin \
    --lst temp/bios/tatum/pcbios.lst
```

环境要求：Python 3 与 `iced-x86` 包（校验脚本依赖它反汇编）；输入材料放在 `temp/bios/`（可用 `TATUM_BIOS_DIR` 指向别处），不入库。

期望输出：`语义差异 0 组`、`结构差异 6 段`、`数据区 13 段，共 1663 字节`。

## 10. 原生编译（2026-12-01）

在 `--syntax asm86 --compat asm86` 下，
Tatum 可直接编译 `PCBIOS.ASM`，不再经 `masm2tatum.py` 翻译：

```bash
tatum --no-config --syntax asm86 --compat asm86 \
      --rom-size 8192 --rom-fill 0xff --rom-checksum \
      -f bin temp/BIOS/PCBIOS.ASM -o temp/BIOS/pcbios.bin
```

结果：产物 8192 字节，与 `BIOS_IBM5150_24APR81_5700051_U33.BIN`
**逐字节一致**（差异 0），SHA-256 同为
`A259306C47B43E14EF6378D7BDEFF67331A2519D363BC36B3F354BC91A6874C8`。

原汇编器的编码偏好按 ADR-0162 D3 落在 `--compat asm86`，实现见 TC-222：

- `op reg,reg` 方向位：目的/首操作数编进 `ModRM.reg`（`MOV BX,CX` → `8B D9`，
  `TEST AX,CX` → `85 C1`）；
- 逻辑组 `AND/OR/XOR` 不用符号扩展的 `83`，一律 `81`；算术/比较组在数值立即数放得下时用 `83`；
  AX 目的优先累加器短形（`CMP AX,20H` → `3D 20 00`）；
- 前向普通 `JMP` 占 3 字节：同 PROC 段 `EB rel8 90`，
  跨段 `E9 rel16`；显式 `JMP SHORT` 仍 2 字节；
- 前向 `Jcc` 后紧跟引用同一目标的 `MOV reg,OFFSET`
  时补 1 个 `nop`（原 ROM 的 `0xDAB`）；
- 裸数据符号及其 `符号+常量` 作内存操作数（`MOV AL,NEC_STATUS+3` → `A0 03 E0`）。

`tools/bios-port/verify_native.py` 可复核长度、SHA-256 与首个差异偏移。

### 运行记录（2026-12-01，Windows / Debug 构建）

```text
$ build\bin\Debug\tatum.exe --no-config --syntax asm86 --compat asm86 ^
      --rom-size 8192 --rom-fill 0xff --rom-checksum ^
      -f bin temp\BIOS\PCBIOS.ASM -o temp\BIOS\pcbios.bin
（无诊断输出，退出码 0）

$ python -c "...比对 pcbios.bin 与 BIOS_IBM5150_24APR81_5700051_U33.BIN..."
length=8192 diff=0 sha256=a259306c47b43e14ef6378d7bdeff67331a2519d363bc36b3f354bc91a6874c8
```

判据达成：长度 8192、差异 **0**、SHA-256 与输入 ROM 相同。同轮回归：`test_lang_asm` 12554 项、Debug / Release 全量 CTest 各 **284/284** 通过。

### 1981 版（10/19，ASM86 V1.0 兼容档）

1981-10-19 的 `PCBIOSV2.ASM` 是同一份 BIOS 的 version 2（源码自带 `PCBIOS.TXT` 注明由 ASM86 V1.0 汇编），仍用 V1.0 兼容档：

```bash
tatum --no-config --syntax asm86 --compat asm86 \
      --rom-size 8192 --rom-fill 0xff --rom-checksum \
      -f bin temp/BIOS/1981-10-19/PCBIOSV2.ASM -o temp/BIOS/1981-10-19/pcbiosv2.bin
```

结果：产物 8192 字节，与 `BIOS_IBM5150_19OCT81_5700671_U33.BIN` **逐字节一致**（差异 0），SHA-256 为 `0932D30F91DF12761E05BB0229508B4255329990E76264FDC8F1CDC3BF07C0E4`。

运行记录（2026-12-01，Windows / Release 构建）：

```text
$ build\bin\Release\tatum.exe --no-config --syntax asm86 --compat asm86 ^
      --rom-size 8192 --rom-fill 0xff --rom-checksum ^
      -f bin temp\BIOS\1981-10-19\PCBIOSV2.ASM -o temp\BIOS\1981-10-19\pcbiosv2.bin
（无诊断输出，退出码 0）
len 8192  diff 0  sha256=0932d30f91df12761e05bb0229508b4255329990e76264fdc8f1cdc3bf07c0e4
```

三份 5150 BIOS 至此都做到逐字节一致：04/24/81 与 10/19/81 用 `--compat asm86`，10/27/82 用 `--compat asm86-v2`；同次复核三份产物差异均为 0。

### 1982 版（ASM86 V2.0 兼容档）

1982-10-27 的 `PCBIOSV3.ASM` 由 ASM86 **V2.0** 汇编，编码偏好与 V1.0 不同。按 ADR-0163 使用 `--compat asm86-v2` 直接编译：

```bash
tatum --no-config --syntax asm86 --compat asm86-v2 \
      --rom-size 8192 --rom-fill 0xff --rom-checksum \
      -f bin temp/BIOS/1982-10-27/PCBIOSV3.ASM -o temp/BIOS/1982-10-27/pcbiosv3.bin
```

结果：产物 8192 字节，与 `BIOS_IBM5150_27OCT82_1501476_U33.BIN` **逐字节一致**（差异 0），SHA-256 同为 `3700C345F3DCB76039986429ADE9FF0CFFBC2F0CAE535B987B95A5DE8AA0094F`。

V2.0 相对 V1.0 的差异落在 `--compat asm86-v2`（ADR-0163 / TC-223）：

- 16 位寻址下 `符号[SI]` 等已知符号位移压成 disp8（`MOV PRINTER_BASE[SI],DX` → `89 54 08`）；
- `CALL/JMP DWORD PTR` 编成远调用/远跳（`26 FF 1E`）；
- `LABEL FAR` 的直接分支发 `EA/9A`（`JMP RESET` → `EA 5B E0 00 F0`）；
- `ORG` 前跳空洞按 `--rom-fill` 填充；前向非 AX `OFFSET` 补 `nop`；
- ASM86 省略与默认段相同的显式 `DS:` 超越。

运行记录（2026-12-01，Windows / Release 构建）：

```text
$ build\bin\Release\tatum.exe --no-config --syntax asm86 --compat asm86-v2 ^
      --rom-size 8192 --rom-fill 0xff --rom-checksum ^
      -f bin temp\BIOS\1982-10-27\PCBIOSV3.ASM -o temp\BIOS\1982-10-27\pcbiosv3.bin
（无诊断输出，退出码 0）
len 8192  diff 0  sha256=3700c345f3dcb76039986429ade9ff0cffbc2f0cae535b987b95a5de8aa0094f
```

同轮回归：1981（`--compat asm86`）仍为 8192 字节、差异 0、SHA-256 `A259306C…`；`test_lang_asm` 12566 项；Debug / Release 全量 CTest 各 **284/284** 通过。

