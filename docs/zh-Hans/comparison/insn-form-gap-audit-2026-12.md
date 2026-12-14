---
title: 形式级缺口审计（2026-12-03）
doc_id: COMPARE-INSN-FORM-GAP
version: 0.11
status: Archived
owner: funnyddq
last_reviewed: 2026-12-03
source_of_truth: false
---

# 形式级缺口审计：NASM 每个操作数签名 vs tatum

> **本文件是只读取证快照，不是当前行为的权威来源。
> ** 行为以 [`../syntax-v0.1.md`](../syntax-v0.1.md)、
> `design-*.md`、代码与 `tests/` 为准。本文回答的是「2026-12-03 这次形式级审计量到了什么」。
>
> 取证时点：2026-12-03。被测：`build/bin/Release/tatum.exe`。
> 复现脚本：[`../../tools/probes/insn_form_census.py`](../../tools/probes/insn_form_census.py)。

## 1. 结论摘要（2026-12-03 收口）

> 本审计已于 TC-291 收口：候选缺口 337 条中，真实缺口全部补齐，
> 余 86 条 `gap_reject` 经三方取证确认为 NASM 宽松，**无待办项**。
> 下表保留初测（2026-12-03 早些时候）的结论作为历史取证，当前数字见 §11。

| 问题 | 初测结论（TC-283） | 收口结论（TC-291） |
| --- | --- | --- |
| 已支持助记符是否每个 NASM 形式都覆盖？ | **否**。4063 个签名生成 11374 个变体，逐字节相同 10503、tatum 拒收 337、字节不同 50；另有 156 个源码 NASM 自己拒收、11 个签名无法映射（未定桶）。 | 真实缺口已全部补齐：same **10784**、reject **86**、diff 20、nasm_fail 156。86 条全为 NASM 宽松，**无真实缺口**。 |
| 缺的主要是什么？ | MMX 形式（19 助记符 / 73 行）、x87 显式操作数、隐式 `xmm0` 别名、VEX/AVX2 形式与宽度、少量 AVX-512 变体、APX ND 与 MSR imm32。 | 已按 TC-284…TC-288、TC-290、TC-291 分批补齐；逐批数字见 §11 与 `../development-log.md`。 |
| 哪些不是缺口？ | NASM 宽松/扩展写法与编码择优差异。 | 86 条 NASM 宽松（含 AMX 32 位 21 条 / BUG-054、`pop cs`、r64/r8/r16 源宽度放宽）与 diff 20（择优差异）均不修，依据 ADR-0123/0204/0206。 |
| 与助记符级普查的关系 | 助记符级普查按「至少一个形式相同」记 `same`；本审计证明 `same` 之下仍有形式级缺口，二者口径不同、互不覆盖。 | 口径差异仍成立；本审计的 86 条剩余不再构成待办。 |

## 2. 判据与语料

- 输入：NASM 3.02 `x86/insns.dat` 中**助记符已出现在**
  [`../../tools/insns.dat`](../../tools/insns.dat) 的行，共 **4063 个签名**。
- 生成：每个签名映射为具体寄存器/内存/立即数；`rm`/`xmmrm` 类同时生成寄存器与内存变体，
  带 `*` 的可选源再生成省略变体；
  装饰符（`|mask`/`|z`/`|b32`/`|sae`/`|er`/`|to`）剥离后生成无装饰源码。
- 位宽：默认 `bits 64` 与 `bits 32` 各一遍；
  含 64 位 GPR token 或 **EVEX 编码**的签名只跑 `bits 64`（本仓把 EVEX 限定在长模式，
  `bits 32` 报 `AS234`）。
- 排除：直接分支（`jmp`/`jcc`/`call`/`loop*`）
  由现有对拍用例负责；`meta`/伪指令不在语料。
- 判定：NASM 与 tatum 各编一次，逐字节比较；
  tatum 拒收或字节不同即候选缺口。字节差须再按位宽用 iced-x86 解码判责。

## 3. 总账（2026-12-03）

| 分类 | 数量 |
| --- | ---: |
| 生成的签名 | 4063 |
| 具体变体（签名 × 变体 × 位宽） | 11374 |
| 逐字节相同 `same` | 10503 |
| tatum 拒收 `gap_reject` | 337 |
| 两侧都过、字节不同 `gap_diff` | 50 |
| 生成源码 NASM 拒收（未定） | 156 |
| 签名无法映射（未定） | 11 |

本审计的「缺口」是**候选**，不等于都要修：是否支持由任务卡 / ADR 决定。

## 4. 候选缺口分类

### 4.1 真实缺口（建议另开卡）

| 族 | 证据 | 数量 | 说明 |
| --- | --- | ---: | --- |
| MMX 形式缺失 | `AS108`，源码含 `mm0/mm1` | 73 行 / 19 助记符 | `paddq`/`psubq`/`pabsb/d/w`/`pshufb`/`palignr`/`phadd*`/`phsub*`/`pmaddubsw`/`pmulhrsw`/`psign*` 只有 `xmm` 行；NASM 还有 `mmxreg,mmxrm` |
| x87 显式操作数 | `AS081` | 约 40 行 / 16 助记符 | `fxch st0,st1`、`fcom st0,st1`、`fucom`、`fcomp`、`fcmovb`…`fcmovu`；tatum 只收无操作数形式 |
| 隐式 `xmm0` 三操作数别名 | `AS081` | 16 行 / 4 助记符 | `blendvps/pd xmm,mem,xmm0`、`pblendvb`、`sha256rnds2`；NASM 允许把隐式 `xmm0` 显式写出 |
| 系统指令显式操作数 | `AS081` | 6 行 | `mwait eax,ecx`、`mwaitx`、`tpause`、`umwait`；NASM 接受显式寄存器写法，tatum 只收无操作数 |
| XOP 可选源三操作数 | `AS081` | 约 30 行 | `vfrcz*`、`vphadd*`、`vphsub*` 的 `xmmreg,xmmreg*,xmmrm` 形式，tatum 只收两操作数 |
| AVX2 VEX 形式缺失 | `gap_diff` / `AS234` | `vpsllvq`、`vpsrlvq` 各 18 | tatum 只有 EVEX 行；NASM 的 AVX2 VEX 形式编出 `C4 E2 F9 47 …` |
| VEX 内存宽度类型错误 | `gap_diff` / `AS235` | 8 行 | `vpmovsxbd/bq/wq`、`vpmovzxbd/bq/wq` 的 `ymm` 行把源写成 `xmm/m128`，NASM 的 VEX 形式是 `m64`，导致 tatum 落到 EVEX |
| AVX-512 变量移位 | `AS096` | 9 行 | `vpslld/vpsllq/vpsrld/vpsrlq/vpsrad/vpsraq zmm,zmm,xmm/m128`（非立即数形式） |
| AVX-512 SM4 zmm | `AS118` | 4 行 | `vsm4key4`/`vsm4rnds4` 的 zmm 形式 |
| `vcmpph` 内存源 | `AS109` | 3 行 | `vcmpph k, [mem], imm`；tatum 的该行只接寄存器 |
| `vldmxcsr`/`vstmxcsr` 显式宽度 | `AS120` | 4 行 | `vldmxcsr dword [rax]`；`m` 类型不接受显式 `dword` |

### 4.2 NASM 侧问题（不修 tatum）

| 现象 | 证据 | 判定 |
| --- | --- | --- |
| 32 位模式接受 64 位 GPR | `AS234` 35 行（`vpinsrq`、AMX `t2rpntlvwz0` 等） | NASM 宽松；tatum 的 `AS234` 正确。其中 AMX 21 条经 2026-12-03 只读复审确认为 NASM 3.02 数据表漏标 `LONG`（BUG-054）：SDM 的 `64/32 bit Mode Support` 为 `V/N.E.`、XED 全族 `mode64`、NASM 同族标 `LONG` 的 `tdpbssd` 等在 32 位正确拒收；维持本判定，不补码 |
| `movd`/`vmovmskpd`/`extractps` 的 r64 形式 | `AS105`，`MOVD`/`MOVMSKPD`/`EXTRACTPS` | NASM 的 `o64` 扩展；`movd r64` 等价 `movq` |
| `pinsrw`/`pextrw`/`vpinsrb` 接受 8/16 位 GPR | `AS105` | NASM 未校验源寄存器宽度 |
| `crc32 rax, r/m8` 漏 `REX.W` | `gap_diff` 4 行 | iced：NASM `F2 0F 38 F0`=`crc32 eax,bl`，tatum `F2 48 …`=`crc32 rax,bl`；tatum 正确 |
| `pop cs` | `AS105` | NASM 接受 8086 形态；超范围 |
| `bswap ax` | `AS105` | 已登记 ADR-0074 §4.2（有意偏离） |

### 4.3 编码择优/选形差异（待判，不一定是 bug）

| 现象 | 证据 | 说明 |
| --- | --- | --- |
| `movsx ax,al`→`66 98`、`movsx eax,ax`→`98`、`movsx rax,eax`→`48 98` | `MOVSX`/`MOVSXD` 6 行 | NASM 择优到 `cbw`/`cwde`/`cdqe`；tatum 发规范 `0F BE/BF/63`，语义相同 |
| `xchg eax,eax`→`87 C0` vs `90` | 1 行 | tatum 选 `nop`，NASM 选 `xchg` |
| `popcnt ax,bx`→`66 F3` vs `F3 66` | 4 行 | 强制前缀顺序不同，解码一致 |
| AVX-VNNI/VCVTSI2S*：NASM 选 EVEX、tatum 选 VEX | 约 30 行 | 两侧编码都有效；是否统一取决于择优策略 |
| `vcvtqq2ps xmm,[mem]` 裸内存取 LL=1 vs LL=0 | 4 行 | 裸内存宽度歧义；写显式宽度词可消除 |
| `vpdpbusd` 等 EVEX/VEX 选形 | 数十行 | 与上一行同源 |

## 5. 未定桶

| 原因 | 数量 |
| --- | ---: |
| 签名无法映射：`reg64:reg64` 8、`reg_treg` 2、`rm_sel` 1 | 11 |
| 生成源码 NASM 拒收（多为需要显式宽度词、特殊寄存器或标签的签名） | 156 |

未定桶不计入「已覆盖」，也不计入「缺口」；后续可扩充映射再缩小。

## 6. 结论去向

| 结论 | 建议承接 |
| --- | --- |
| MMX 形式缺失（19 助记符 / 73 行） | TC-284 |
| x87 显式操作数 + XOP 可选源三操作数 | TC-285 |
| 隐式 `xmm0` 别名、`mwait` 一族显式操作数 | TC-285（同族清理） |
| AVX2 VEX 形式缺失、`vpmovsx*` VEX 宽度类型 | TC-286 |
| AVX-512 变量移位/SM4/`vcmpph` 内存源/`vldmxcsr` 显式宽度 | TC-287 |
| NASM 侧问题与择优差异 | 不改 tatum；需要时在矩阵登记 `diff` 标签 |

## 7. 复现

```sh
python tools/probes/insn_form_census.py \
  --nasm "$LOCALAPPDATA/Programs/NASM/nasm.exe" \
  --insns "$HOME/github/netwide-assembler/nasm/x86/insns.dat" \
  --tatum build/bin/Release/tatum.exe --jobs 24
```

JSON 落在 `temp/probes/insn_form_census.json`。
脚本不进 CTest；NASM 版本或映射表变化后必须重跑，
本文数字随脚本输出更新（报告只保留一次快照）。

## 8. 口径边界

- 每个签名只生成一套代表操作数；同一签名内的值域、
  广播/掩码装饰符与寄存器编号未穷举。
- `gap_diff` 只说明两侧选了不同编码，
  不直接说明谁错；判责须用 iced-x86 与 SDM。
- 本报告不修改任何产品代码、指令表、测试或生成物。

## 9. 后续复核（TC-284）

TC-284 补齐 18 个助记符的 MMX 形式后重跑同一脚本：same 10503→10575，
reject 337→265。MMX 相关的 73 行里 72 行转为 `same`；
`MOVD` 的 `rm64` 行仍拒收，属 NASM `o64` 扩展（§4.2），
不计入缺口。§6 的 MMX 承接项已完成，其余承接项不变。

## 10. 后续复核（TC-285…TC-287）

TC-285…TC-287 完成 x87 显式操作数、XOP 省略源、
AVX2 VEX 与 AVX-512 残余形式后重跑同一脚本：same 10575→10683，
reject 265→187，diff 50→20。与 §4.1 的差异说明：

- 「XOP 可选源三操作数」实际是 **VEX/AVX2 的省略中位源**（`xmmreg*`）：
  tatum 的 NASM 方言中央规则已能展开 `vphadd*`/`vphsub*` 的两操作数写法；
  `vfrcz*` 的省略源是单操作数形式（源与目的同号），
  本批以数据行补齐，字节与 NASM 相同。
- `mwait`/`mwaitx`/`tpause`/`umwait`
  的显式寄存器与隐式 `xmm0` 别名未做：FIXED 形式只接受 `void` 或单个固定寄存器，
  且固定 `ecx`/`edx`/`xmm0` 类型词与多操作数 FIXED 机制均不存在；
  记为后续独立卡，不在本批扩面。
- 剩余 `MWAIT`、`PBLENDVB`、`SHA256RNDS2`、
  `MOVD` 等 reject 与 §4.2/§4.3 的 NASM 侧/择优差异一致，不属本批。

## 11. TC-288 之后（剩余 reject 分类，TC-290 修正）

TC-288 修复 XOP 长形式省略源、VEX-256/EVEX-256 的插入/提取、
标量 `vmov*`/`vcmp*`/`vrcp*` 三操作数与 32 位系统形式后：
same 10683→10753，reject 187→117，diff 仍为 20。

TC-290 按 ADR-0204 修正本节的分类：原先写成「64 宽松 + 24 非目标
+ 29 后续卡」，但 §4.2 已判定 AMX 的 32 位 `AS234` 与 `pop cs`
属 NASM 宽松/超范围，不能同时算进后续卡；
且 `pop cs` 被写进宽松清单却未计入那 64 条。实测 117 条按 §4.2 口径应归为：

- **NASM 宽松别名（86 条）**：原 64 条（`bswap ax`、
  `pextrw/pinsrw` 与 `vpextr*/vpinsr*` 的 8/16/64 位 GPR、
  `movd mm,r64`、`movmskps/pd`/`vpmovmskb` 的 r64、
  `vpbroadcastb/w` 的 reg8/16/64、
  `extractps`/`vextractps` 的 r64），
  加 AMX 21 条 32 位 `AS234`（`t2rpntlvwz*`/`tt*`/`td*`/`tconj*`/`tmmultf32ps`）
  与 `pop cs` 1 条。按 ADR-0123 与 §4.2 口径不算本仓缺口。
- **原定非目标（24 条，已由 TC-291 补齐）**：
  隐式 `xmm0` 别名（`blendvps/pd`、`pblendvb`、
  `sha256rnds2`）与 `mwait/mwaitx/tpause/umwait` 显式寄存器。
  ADR-0206 实测显式与隐式写法逐字节相同（`blendvpd xmm0,xmm1,xmm0`
  = `66 0F 38 15 C1`，`mwait eax,ecx` = `0F 01 C9`），
  补 8 行数据（`ASMONLY`）即可，不改编码路径；
  `K_FIXVEC` 与 `ecx`/`edx` 固定类型词按既有 `K_FIXREG` 模式扩展。
- **后续独立卡（7 条，已由 TC-290 补齐）**：
  APX `push/pushp/pop/popp reg64,reg64` 的 ND 别名 4 条，
  `rdmsr/urdmsr/uwrmsr` 的 imm32 形式 3 条（VEX MAP7，ADR-0205）。

TC-290 落地后复跑：same 10760、reject **110**、
diff 20；110 = 86 宽松 + 24 非目标，无剩余真实缺口。

TC-291 落地后复跑：same 10784、reject **86**、diff 20；
86 全部是 §4.2 的 NASM 宽松别名（含 AMX 32 位 21 条与 `pop cs`），
**24 条非目标清零、无剩余真实缺口**。AMX 32 位若要补码须先立 ADR 改判 §4.2；
其余 86 条按 ADR-0123/0204 不修。

diff 20 条仍是 §4.3 的择优/NASM 缺陷：`movsx/movsxd` 的等价短编码、
`popcnt` 前缀顺序、`xchg eax,eax`、`vcvtqq2ps/vcvtuqq2ps` 的 LL 选形；
`crc32 rax,*` 缺 REX.W 与 `vmaxsh` 两操作数省略源用错操作码（`57`，
iced 解码为 `(bad)`）见 `../external-tools/nasm-bugs.md`
BUG-015/BUG-053，本仓字节按 SDM 正确。
