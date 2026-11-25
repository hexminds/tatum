---
title: 3DNow! 采用「0F 0F /r + 后缀 imm8」的独立编码种类（kind=10）
adr_id: ADR-0043
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: true
---

# ADR-0043 3DNow! 的「后缀 imm8」编码种类

- **状态**：Accepted（用户 2026-11-19 选「继续开发」，收口 T7 指令覆盖最后一块）
- **日期**：2026-11-19
- **影响范围**：`tools/insns.dat` 的编码规格语法；`tools/gen_insn_tables.py`；
  `src/lang_asm.c` 的模式引擎；生成的 `lang_insn_tables.h`
- **相关**：TC-049；缺口由 TC-044 建立的覆盖探针量化（`coverage_probe.py`）

## 1. 背景与问题

3DNow! 的编码形状在 x86 里是独一份的：

```text
0F 0F /r  ib
```

`0F 0F` **本身不是任何指令**；ModRM 的 reg/rm 是常规的「mm 目的 / mm 或
m64 源」；真正决定这条指令做什么的是 ModRM（含 SIB/disp）**之后**的那个
imm8——AMD 叫它 **opcode suffix**：

| 源 | 字节 | 后缀 |
| --- | --- | --- |
| `pfadd mm1, mm2` | `0F 0F CA 9E` | `9E` |
| `pfsub mm1, mm2` | `0F 0F CA 9A` | `9A` |
| `pfmul mm1, mm2` | `0F 0F CA B4` | `B4` |
| `pfrcp mm1, mm2` | `0F 0F CA 96` | `96` |
| `pfadd mm1, qword [rax+8]` | `0F 0F 48 08 9E` | `9E`（在 disp 之后） |

现有九种编码种类**一个都表达不了**：

| 种类 | 为什么不行 |
| --- | --- |
| `FIXED`（kind=2） | 没有 ModRM，操作数表只能为空或 `ax` |
| `SSE`（kind=1） | ModRM 之后跟的是**用户写的**立即数（`+ib`），而这里后缀是编码的一部分、用户不可见 |
| `VEX`/`EVEX`（kind=0/6） | 前缀形状完全不同 |
| `X87`（kind=3） | 指令身份在**转义字节**（D8–DF），且形状是 `/m` 或 `+st` |
| `GPR`（kind=4） | 指令身份在 ModRM.reg 的组号，不是尾巴字节 |
| `BR`/`FAR`/`MOFFS`/`ENTER`（5/7/8/9） | 与 ModRM 无关 |

如果把后缀写成 `+ib`，源码就得写成 `pfadd mm1, mm2, 0x9E`——把一个纯粹的
编码细节暴露成操作数，而且用户写错后缀会静默编出**另一条指令**。这不可接受。

## 2. 决策

### D1 新增规格 `3DNOW.<ss>/r`，编译成 `kind=10`

```text
3DNOW.<ss>/r        ss 为两位十六进制后缀（00–FF），只有 /r 一种角色
```

生成器把它编译成 `kind=10, map=1, opc=0x0F, pp=0（NP）, w=0, ext=0xFF`，
并把 `ss` 写进新增的 `InsnForm.suffix` 字段。数据行因此只写：

```text
pfadd  mm,mm/m64  3DNOW.9E/r  amd3dnow
```

**只允许 `/r`**：3DNow! 没有存储形式（目的恒为 mm）、没有 `/N` 组号、
没有 `/s`、没有可组合的前缀。多一个可选语法就是多一种写错的可能。

### D2 后缀是 `InsnForm.suffix`，不是 `+ib`

`+ib` 的语义是「末尾追加一个**操作数**的字节」，配套的校验（`ops[-1]`
必须是 `imm8`）、匹配（立即数种类与值域）与发射（`emit_trailing_imm8`
从操作数取值）全都建立在「它是个操作数」上。后缀不是操作数，走 `+ib`
就要在三四处的校验里都开一个「但 3DNow! 例外」的口子。

新增一个 `unsigned char suffix` 字段的成本只有一处：`InsnForm` 用 **C99
designated initializer**（ADR 见 `design-insn-tables.md` §4），既有行一个
字都不用改，也不会发生位置错位。

### D3 发射复用 `emit_legacy_modrm`，随后补后缀

```c
if (f->kind == 10) {
    if (!emit_legacy_modrm(a, b, 1, 0, false, reg_field, 0x0F, rm, ...)) {
        return false;
    }
    put8(b, f->suffix);
    return true;
}
```

`emit_legacy_modrm` 的职责就是「前缀 + `0F` + [38/3A] + 操作码 + ModRM +
SIB + disp」；`map=1, opc=0x0F` 恰好产出 `0F 0F`，后面的 ModRM/SIB/disp
逻辑与 SSE 完全一致。**不新写一个 emit 函数**：3DNow! 与 SSE 的唯一差别
就是「尾巴多一个固定字节」，复制一套 ModRM 发射只会让两边漂移。

REX 不会发射（mm 只有 0–7，`build_rex` 无从置位），`0x66` 不会发射
（`pp=NP`），地址尺寸前缀与段前缀仍由语句级发射（`encode_insn`）照常处理。

### D4 `femms` 不进这个种类——它是 `FIXED.0F0E`

`femms`（清空 MMX 状态）是 `0F 0E` 两字节，无 ModRM、无后缀。按既有
`FIXED` 种类登记即可，`kind=2` 不需要任何改动。

### D5 `prefetch` 也不进这个种类——它是 `SSE.NP.0F:0D/0`

AMD 的 `prefetch` 是 `0F 0D /0`（ModRM.reg=0、rm=内存），与已有的
`prefetchw`（`/1`）、`prefetchwt1`（`/2`）同组同映射，用既有 `SSE` 种类
表达，`kind=1` 不需要改动。

**门控用 `amd3dnow`**：`0F 0D /0` 是 AMD 在 K6-2 一代随 3DNow! 一起引入的，
Intel 至今没有这个编码。`prefetchw`/`prefetchwt1` 现有的 `sse` 门控是
**既有写法**，本 ADR 不动它——它们的正确门控应该是一个独立的 `prefetchw`
特征位（PREFETCHW 是 CPUID.80000001H:ECX 的独立位，AMD 与 Intel 都实现），
那是特征表的事，列在 `development-status.md` 遗留表里。

### D6 助记符集合以 AMD APM 为准，`pmulhrw` 用 iced 核对

24 条算术 + `femms` + `prefetch`，共 26 个助记符。其中 **`pmulhrw` NASM
3.02 已经不认**（报 `instruction expected`），只能靠 iced-x86 回读确认：
`0F 0F CA B7` → `pmulhrw mm1, mm2`。

判据与 `sysretq` 那条一致：**助记符名以厂商手册为准**——3DNow! 不在
Intel SDM 里，权威是 AMD APM Vol 3，`PMULHRW` 在 `0F 0F /r B7` 上确实
存在（与 `PAVGUSB` 同属 3DNow!/MMX 扩展组）。NASM 只是逐字节对拍的基线，
它删掉了某个词条不构成「这条指令不存在」的证据。

**补记（2026-11-20）**：复核发现 NASM 3.02 并非没有这条编码，而是**换了名字**
——它把 `0F 0F /r B7` 登记为 `pmulhrwa`（AMD 版），`pmulhrw` 这个词条被删。
`pmulhrwa mm1, mm2` → `0F 0F CA B7`、`pmulhrwa mm3, [eax]` → `0F 0F 18 B7`，
与 Tatum 的 `pmulhrw` 逐字节一致（`ndisasm` 反读同字节亦为 `pmulhrwa`）。
故 D6 的「只能靠 iced 核对」升级为「NASM 的 `pmulhrwa` 作字节基线 + iced
回读」，**助记符名仍取 `pmulhrw`**（APM 与 iced 的写法）。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 后缀走 `+ib`，让用户写 `pfadd mm1, mm2, 0x9E` | 后缀是编码细节不是操作数；暴露出去等于允许用户用后缀把一条指令写成另一条，且要在匹配、`imm8` 值域、发射三处开「3DNow! 例外」 |
| 把 `0F 0F` 拆成 `opc` 高字节 + 低字节，复用 `SSE` | `opc` 是单字节字段，扩成 16 位会波及所有种类与 `check_insn_tables.py` 的校验；而且「后缀在 disp 之后」这件事 `SSE` 仍然表达不了 |
| 手写 `emit_3dnow_form` 完整发射 ModRM | 与 `emit_legacy_modrm` 重复 90% 逻辑，违背 ADR-0001 的三层数据驱动边界（编码种类应尽量薄） |
| 给 3DNow! 单独一套 `emit_mmx_*` | mm 寄存器与 GPR 的差别已经由 `OPK_MMX` 类型词吸收了，不需要按寄存器族分发射路径 |

## 4. 后果

**正面**

- T7「指令覆盖补口」的探针缺口从 51 条降到 **2 条**（`sysretq` 刻意不登记、
  `vgetexpss` 的三操作数写法刻意拒收），这项系统性清点可以结案；
- 编码种类从九种到十种，但新增的发射代码只有 6 行——因为复用而不是复制；
- `InsnForm` 加字段对既有 3003 行数据零影响（designated initializer）。

**负面 / 风险**

- `InsnForm` 结构体长 1 字节，`INSN_FORMS` 数组整体变大（2423 行 × 1 字节，
  可忽略）；生成物 diff 会覆盖**全部行的初始化器文本**（`.suffix = 0` 出现在
  每一行），审阅时要看的是「所有既有行只多了 `.suffix = 0`」而不是逐行读；
- 3DNow! 受 `amd3dnow` 的 `min_bits 32` 约束（与 `mmx` 一致），即
  `bits 16` 下不可用。这是仓库既有的能力建模口径（`mmx` 也是 32），
  不是本 ADR 引入的偏差；
- `pmulhrw` 的字节基线来自 NASM 3.02 的 `pmulhrwa`（同一编码、不同词条名），
  另有 iced-x86 回读；助记符名按 APM 取 `pmulhrw`，2026-11-20 复核后关闭该项。

## 5. 复审触发条件

- NASM 恢复 `pmulhrw` 词条（当前只有 `pmulhrwa`，字节基线已具备），
  或引入第二个 3DNow! 解码器（届时补第三道对拍）；
- 出现**第二种**「ModRM 之后跟固定字节」的指令族（例如 VIA PadLock 的
  `0F A7` 一族若被纳入）——届时 `suffix` 要从「3DNow! 专用」提升为通用的
  「尾部固定字节」概念，规格名也要跟着改；
- `prefetchw` 引入独立特征位（届时 D5 的门控不对称应一并处理）。
