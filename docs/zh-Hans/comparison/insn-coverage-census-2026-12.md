---
title: 指令助记符普查（2026-12-02）
doc_id: COMPARE-INSN-CENSUS
version: 0.8
status: Archived
owner: funnyddq
last_reviewed: 2026-12-03
source_of_truth: false
---

# 指令助记符普查：NASM 3.02 / MASM 14.52 vs tatum

> **本文件是只读取证快照，不是当前行为的权威来源。** 行为以
> [`../syntax-v0.1.md`](../syntax-v0.1.md)、`design-*.md`、
> 代码与 `tests/` 为准；回归数字只由 [`../development-status.md`](../development-status.md)
> 维护。本文回答的是「2026-12-02 这次普查量到了什么」。
>
> 取证时点：2026-12-02。被测：`build/bin/Release/tatum.exe`。
> 复现脚本：[`../../tools/probes/insn_census.py`](../../tools/probes/insn_census.py)。

## 1. 结论摘要

| 问题 | 结论 |
| --- | --- |
| 16/32/64 位指令集是否完备？ | **按现行三判据完备；按 NASM 全助记符普查不完备。** 615 个 NASM 独有助记符里，246 个逐字节相同，**363 个 NASM 能编而 tatum 不能**（77 个静默输出 0 字节，286 个 `AS121`），6 个模板未命中（含 2 个伪指令）。 |
| 缺的主要是什么？ | AVX-512 的 `vpcmp* imm`、`vptestm/n`、`vpermb/w/i2/t2`、`vblendm*`、`vpabsq`/`vpmin/max q`、广播族；VEX 化的旧 SSE；x87 四条无操作数；`movntps/pd`；MPX、RTM、SGX/SEV/SVM、Cyrix、LWP、PadLock；FMA 置换别名与数据宽度伪指令。 |
| 与 MASM 的关系 | MASM 14.52 接受上述多数编码（`movntps/pd`、`vpcmpb`、`vpermb`、`vpabsq`、`vptestmb`、`vblendmps`、`vpandnd`、`serialize`、`xabort`、`encls`、`jmpabs` 等），所以这些是**对 NASM 与 MASM 同时存在的缺口**。MASM 的独有面是指令级宏/伪指令，不是编码。 |
| 为什么现有审计没发现？ | [`nasm-insn-coverage-audit-2026-11.md`](./nasm-insn-coverage-audit-2026-11.md) 用固定模板、只试 `bits 64`，到不了掩码目的、纯立即数与无操作数形态；其 **599 条「未定」**正是本批缺口的主要藏身处。 |

## 2. 判据与语料

- 候选全集：NASM 3.02 源码 `x86/insns.dat`，**1996 个助记符**。
- tatum 集合：[`../../tools/insns.dat`](../../tools/insns.dat) 展开 `$group` 后 **1715 个助记符**。
- 模板：无操作数、GPR8/16/32/64、MMX、XMM/YMM/ZMM、K、
  BND、TMM、段/控制/调试寄存器、显式宽度内存、立即数、`{k}`/`{z}`、
  广播、`xmm0, k1`、`k1, xmm0, xmm1, 1`、`$` 等。
- 每助记符在 `bits 16/32/64` 各取 NASM **第一个成功形式**，
  再跑 `tatum --syntax nasm -f bin`，**逐字节比较**输出。
- 只读探针：不改指令表、测试或产品代码。脚本不进 CTest。

## 3. 总账（2026-12-02）

| 分类 | 数量 |
| --- | ---: |
| NASM 独有助记符 | 615 |
| tatum 能编出**完全相同字节** | 246 |
| tatum 退出 0 但**输出 0 字节**（`diff`） | 77 |
| tatum 明确报 `AS121`（`reject`） | 286 |
| 模板未命中（`no_accept`） | 6 |
| **NASM 能编、tatum 不能（`diff` + `reject`）** | **363** |

`no_accept` 6 条：`equ`、`incbin`（伪指令，tatum 由预处理/数据层支持）；
`rsldt`/`rsts`/`svldt`/`svts`（NASM 自身标 `NEVER`，本机 NASM 也拒收）。

## 4. 缺口分类（363 条）

| 类别 | 数量 | 代表 |
| --- | ---: | --- |
| FMA 置换/别名 | 80 | `vfmadd123ps`、`vfmadd312ps`、`vfmadd321ps`、无数字 `vfmaddps`（无数字名实为 FMA4，见 §4.1） |
| `vpcmp* imm` 族 | 76 | `vpcmpb k1,xmm0,xmm1,1`、`vpcmpequb`、`vpcmpgeuw` |
| AVX-512 测试/置换/混合/最值 | 23 | `vptestmb`、`vpermb`、`vpermi2b`、`vblendmps`、`vpabsq`、`vshuff32x4`、`vpandnd` |
| 广播 / 掩码广播 | 14 | `vbroadcastf32x4`、`vbroadcasti64x4`、`vpbroadcastmb2q` |
| VEX 化的旧 SSE | 18 | `vblendps/pd`、`vdpps/dppd`、`vpextrb/w/d/q`、`vpinsrb/w/d/q`、`vpmovmskb`、`vphminposuw` |
| `vpblendm*` | 4 | `vpblendmb/md/mq/mw` |
| AVX512-FP16 / 4FMAPS / 4VNNIW | 10 | `vfcmaddcph/csh`、`vendscaleph/sh`、`v4fmaddps/ss`、`vp4dpwssd/s` |
| AMX 转置/复数 | 10 | `t2rpntlvwz0rs`、`tconjtfp16`、`ttcmmimfp16ps` |
| MPX | 7 | `bndcl/bndcn/bndcu/bndldx/bndmk/bndmov/bndstx` |
| Cyrix EMMI/SMM | 19 | `paddsiw`、`pmachriw`、`rdsdc/svdc`、`rdshr/wrshr` |
| RTM/HLE | 3 | `xabort`、`xend`、`xtest`（`xbegin` 已计入 `reject`） |
| x87 无操作数 / 287 | 10 | `fptan`、`ftst`、`fxam`、`fxtract`、`ffreep` |
| SSE 非临时存 | 2 | `movntps`、`movntpd` |
| AMD LWP | 2 | `lwpins`、`lwpval` |
| 别名 / 杂项 | 17 | `brkpt`、`int01/03`、`nop2`、`ud0/ud1/ud2a/b`、`jmpabs`、`vldqqu`（基础名是 `vlddqu`，见 §4.1） |
| 数据宽度伪指令 | 4 | `reso/rest/resy/resz`（[ADR-0078](../adr/0078-cond-misc-directives.md) 已登记未实现） |
| 系统/虚拟化/SGX/SEV/PadLock/其它 | 64 | `invpcid`、`invlpga`、`vmrun/vmload/vmsave/vmmcall`、`encls/enclu/enclv`、`serialize`、`wbnoinvd`、`clzero`、`rdpru`、`mwaitx`、`rmpadjust`、`pvalidate` |

## 4.1 别名/映射取证更正（2026-12-03）

本报告是助记符级快照：分类名只说明「哪些名字缺」，**不定义别名映射**。TC-278 实施时对每条候选回查 NASM `x86/insns.dat` 并逐字节实测，更正三处：

| TC-278 卡原推断 | 实测 | 证据 |
| --- | --- | --- |
| `vldqqu` → `vmovdqu` | `vldqqu` → `vlddqu` | NASM 为 `F2 0F F0`（VLDDQU 的 256 位形式）；`vmovdqu` 是 `F3 0F 6F` |
| 无数字 `vfmaddps` 等是 132/213/231 的别名 | 它们是 AMD FMA4 | 4 操作数、VEX map3 + `/is4`；`vfmaddps xmm0,xmm1,xmm2` → `C4 E3 79 68 C1 20` |
| `123/312/321` 需要操作数重排 | 纯改名，不重排 | `vfmadd312ps` 与 `vfmadd132ps` 同为 `C4 E2 71 98 C2` |

**规则**：别名/映射必须引用 NASM 数据行（操作数签名 + 编码字段 + 操作数个数），不得从命名推断；普查报告的分类名不能直接当方案。

### 4.2 后续复核（2026-12-03）

TC-273 把 77 条静默 0 字节改为 `AS121`；TC-274 与 TC-278 合计把约 94 个助记符转为逐字节相同。用当前二进制重跑同一脚本（`--only-missing`）：待普查 590 条中 **316 相同 / 268 拒绝 / 6 no_accept**，另有 `SMSW` 的位宽级 `66` 前缀字节差。TC-275 再跑（2026-12-03，二进制含 55 个新数据行）时待普查降到 **515 条：383 相同 / 125 拒绝 / 1 diff / 6 no_accept**；本卡前缀的 64 个谓词别名已判 `same`，55 个数据行助记符因进入指令表而不再出现在缺口语料中。TC-276 再跑（`--only-missing`，二进制含 26 个新行）降到 **492 条：383 相同 / 102 拒绝 / 1 diff / 6 no_accept**，本卡 23 个助记符全部 `same`。TC-277 再跑（`--only-missing`，二进制含 22 个新行）降到 **473 条：383 相同 / 83 拒绝 / 1 diff / 6 no_accept**；支持族 21 条全部 `same`（`rdpru` 因 NASM 3.02 不识别而不在语料，`monitorx` 走宏未进语料），非目标族按 ADR-0202 保持 `reject`。TC-282 再跑（`--only-missing`，二进制含 16 个新行）降到 **462 条：383 相同 / 72 拒绝 / 1 diff / 6 no_accept**，本卡 11 个助记符全部 `same`。缺口分类与承接见 §4 与 §11。

## 5. 最严重的一类：静默输出 0 字节（77 条）

`--syntax nasm` 把未识别的**无操作数**助记符当标签：
退出码 0，但不发射任何字节。同一源码在 `lang` 前端会正常报 `AS121`。
这意味着源文件「汇编成功」而指令被丢弃。

| 源码 | NASM 字节 | tatum |
| --- | --- | --- |
| `fptan` | `D9 F2` | 空 |
| `ftst` | `D9 E4` | 空 |
| `fxam` | `D9 E5` | 空 |
| `fxtract` | `D9 F4` | 空 |
| `encls` | `0F 01 CF` | 空 |
| `vmrun` | `0F 01 D8` | 空 |
| `serialize` | `0F 01 E8` | 空 |
| `xtest` | `0F 01 D6` | 空 |
| `xend` | `0F 01 D5` | 空 |
| `wbnoinvd` | `F3 0F 09` | 空 |

77 条集中在：x87 无操作数/287、系统/虚拟化/SGX/SEV/PadLock、
RTM、Cyrix、VIA PadLock、`loadall` 一族、`ud0/ud1`、
别名（`brkpt`、`int01/03`、`nop2`）。完整名单见脚本输出 `diff` 段。

## 6. 16 / 32 / 64 位分别看

| 模式 | 判断 |
| --- | --- |
| 16 位 | 基础整数、字符串、段寄存器、寻址齐全；缺口是 `salc`、`loadall/loadall286`、x87 四条无操作数、Cyrix。**未发现 16 位专用编码/前缀缺失。** |
| 32 位 | 通用缺口之外，主要是 MPX、Cyrix EMMI、`salc`、`ud0/ud1`、系统/VM 指令。**地址尺寸与 32 位编码本身无缺口。** |
| 64 位 | 缺口最多：AVX-512 若干整族、VEX 化的旧 SSE、APX `jmpabs`、RTM、SGX/SEV/SVM、系统指令。 |

结论：`bits`、`0x66/0x67`、REX2、
EVEX 等**模式引擎没有发现缺口**，缺的是助记符/编码族覆盖。

## 7. 与 MASM 14.52 的抽样对拍

用 `ml64 14.52.37025` 测试同一批语句，MASM **接受**而 tatum 拒绝的有：

`movntps/pd`、`vpcmpb`、`vpermb`、`vpermi2b`、`vpabsq`、`vptestmb`、
`vblendmps`、`vshuff32x4`、`vpandnd`、`vpmovmskb`、`vphminposuw`、
`vpextrb`、`serialize`、`wbnoinvd`、`xabort`、`xtest`、`vfcmaddcph`、
`jmpabs`、`bndcl`、`lwpins`、`clzero`、`rdpru`、`encls`。

因此这些不是「NASM 方言偏好」，而是对两家主流汇编器都存在的功能缺口。
MASM 的独有面是 `PROC`/`STRUCT`/`INVOKE`/`ASSUME`/`TYPEDEF`
等宏与伪指令，不是指令编码；
tatum 定位是 NASM 方言 + 自有 `lang`，不承诺 MASM 语法。

## 8. 与现有审计的关系

- [`nasm-insn-coverage-audit-2026-11.md`](./nasm-insn-coverage-audit-2026-11.md)
  的 10 条候选仍然成立；本报告不推翻它，
  只是把 599 条「未定」里的一批变成了可判定项。
- [`instruction-coverage-probe-2026-11.md`](./instruction-coverage-probe-2026-11.md)
  的「现行三判据下完备」仍然成立；本报告说明该结论的**判据边界**，
  不能外推成「NASM 全助记符覆盖」。
- 本文的数字与 `development-status.md` 的回归数字不是同一套口径，
  不得互相覆盖。

## 9. 复现

```sh
python tools/probes/insn_census.py --only-missing \
  --nasm "$LOCALAPPDATA/Programs/NASM/nasm.exe" \
  --insns "$HOME/github/netwide-assembler/nasm/x86/insns.dat" \
  --tatum build/bin/Release/tatum.exe
```

脚本输出 `same` / `diff` / `reject` / `no_accept` 四组与被试源码、
诊断；JSON 落在 `temp/probes/insn_census.json`。
模板或 NASM 版本变化后必须重跑，本文数字随脚本输出更新（报告只保留一次快照）。

## 10. 口径边界

- 这是**助记符级**普查：每个助记符每个位宽只取一个代表形式；
  某助记符可能「部分形式可用」，本文按「至少一个形式逐字节相同」记为 `same`。
- `reject` 只表示 tatum 报 `AS121`，
  不判断该指令是否值得支持；是否补码、是否列为非目标，由任务卡/ADR 决定。
- 已登记的有意偏离（[ADR-0074](../adr/0074-nasm-syntax-mode.md) §4.2、
  [ADR-0078](../adr/0078-cond-misc-directives.md)）不因本文改写。
- 本报告不修改任何产品代码、指令表、测试或生成物。

## 11. 结论去向

| 结论 | 承接 |
| --- | --- |
| 静默输出 0 字节 | TC-273 |
| x87 / SSE / VEX 标准缺口 | TC-274 |
| AVX-512 通用族 | TC-275（L2，需 ADR） |
| FP16/4FMAPS/4VNNIW/AMX 转置 + APX `jmpabs` | TC-276 已完成（ADR-0201） |
| 系统/虚拟化/厂商扩展 | TC-277 已完成（ADR-0202：支持 21 条，其余为非目标） |
| 普查残余 VEX blend / 3DNow / x87 / AVX512BMM | TC-282 已完成 |
| FMA 别名与杂项别名 | TC-278 |
| 数据宽度伪指令 | TC-279（L2，承接 ADR-0078） |
