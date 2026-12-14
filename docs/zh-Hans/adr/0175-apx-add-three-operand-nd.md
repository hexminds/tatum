---
title: APX 三操作数 ND 形式（add 批次二：role=4/5 与 NOOPT 行标志）
adr_id: ADR-0175
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0175 APX 三操作数 ND 形式（`add` 批次二：role=4/5 与 NOOPT 行标志）

- **状态**：Accepted（2026-12-02T09:20:00+08:00 起草；
  2026-12-02T09:23:00+08:00 用户经选项卡片确认「确认，开工」，TC-236 同时置 Confirmed；
  同日 09:23 实施后按实测修订 D5、D6 与 §7 的兜底口径，见两处「实施修订」段）
- **日期**：2026-12-02
- **影响范围（确认后）**：`tools/insns.dat`、`tools/gen_insn_tables.py`、
  `src/lang_insn_tables.h`（重生成）、`src/lang_asm.c`、`src/lang_disasm.c`、
  `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`、`docs/`
- **相关**：ADR-0174（APX `add` 首批、`{evex}`/`{nf}`、
  `NFOK`/`SEL`）、ADR-0074 D3（NASM 可省略操作数）、ADR-0170（map4）、
  另立 ADR（待起草：立即数形状）、ADR-0002（行序即语义）、ADR-0003（生成物）

## 1. 背景与问题

ADR-0174 §6 把 APX 整数提升拆成四批，本 ADR 是**批次二**：`add` 的三操作数 ND 形式。
首批已落地的两操作数形式（`62 f4 fc 08 03 c3`）用 `EVEX.b = 0`、
`vvvv` 为保留值；三操作数形式则 `EVEX.b = 1`，
`vvvv` 承载**第一操作数**（ND = New Data Destination），ModRM 的两个位置分别给第二、第三操作数。

现有 role 词汇表只有四个值（`0` 保留、`1` NDS、`2` NDD、`3` NDS3），
其中没有一个能表达「`vvvv = op0` 且 `reg = op1` 且 `rm = op2`」
——role=2 表达 `vvvv = op0`，但编码器把 `reg` 固定给 `op0`（`reg_idx = 0`），
三操作数下会把 `op0` 同时写进 `vvvv` 与 `reg`，发出两个位置的 `rax`。
role=3 表达 `vvvv = op2`、`rm = op1`，方向也不同。

第二个问题是**静默失效面**：ADR-0074 D3 的「NASM 可省略操作数」
规则按「存在 `nops == n + 1` 且 `role != 0` 的形式」触发。
一旦 `add` 有了三操作数且 `role != 0` 的行，**`add rax, rbx`（两操作数）
在 nasm 方言下会被补成 `add rax, rax, rbx` 并命中 APX 三操作数行**，
发出 `62 f4 fc 18 03 c3` 而 NASM 给的是 `48 01 d8`。这不是「参数不同」而是整条字节错，且没有任何诊断。

## 2. 上游依据与实测字节

判据：NASM 3.02 `-f bin`（`bits 64`）逐字节实测，
探针 `temp/probe_apx_nd.py`（不入库）。取证层级按 ADR-0054，无硬件实测，字节契约以 NASM 为准。

| 源码 | NASM 3.02 | 位置分配 |
| --- | --- | --- |
| `add rax, rbx, rcx` | `62 f4 fc 18 03 d9` | `vvvv=op0`（rax）、`reg=op1`（rbx）、`rm=op2`（rcx） |
| `add eax, ebx, ecx` | `62 f4 7c 18 03 d9` | 同上，无 W、pp=NP |
| `add ax, bx, cx` | `62 f4 7d 18 03 d9` | pp=66 |
| `add al, bl, cl` | `62 f4 7c 18 02 d9` | 8 位改用 `02`（`add r8, r/m8`） |
| `add rax, rbx, [rcx]` | `62 f4 fc 18 03 19` | `rm` 为内存，`/r` 同形 |
| `add rax, rbx, [rcx+0x7f]` | `62 f4 fc 18 03 59 7f` | disp8 不压缩（tuple 缺省） |
| `add rax, [rbx], rcx` | `62 f4 fc 18 01 0b` | `rm=op1`（内存）、`reg=op2`、`01`（`add r/m, r`） |
| `add al, [rbx], cl` | `62 f4 7c 18 00 0b` | 8 位改用 `00` |
| `add {nf} rax, rbx, rcx` | `62 f4 fc 1c 03 d9` | `aaa` bit2=1，其余同 |
| `add {nf} rax, [rbx], rcx` | `62 f4 fc 1c 01 0b` | NF 与 NDM 正交 |
| `add {nf} al, bl, cl` | `62 f4 7c 1c 02 d9` | 8 位 NF |
| `add [rax], rbx, rcx` | — | **NASM 拒绝**（目的必须是寄存器） |
| `add rax, rbx` | `48 01 d8` | 传统编码，必须继续选中它 |

**位分解**（`62 f4 fc 18 03 d9`）：`P2 = 0x18` → `b = 1`（ND）、`V' = 1`、
`aaa = 000`；`P1 = 0xfc` → `W = 1`、`vvvv = 1111`（取反即 0 = rax）、`pp = NP`。
`{nf}` 版 `P2 = 0x1c`，只多 `aaa` 的 bit2。

## 3. 决策

**D1 — role 扩到 5，语义按「谁进哪里」定义。**

| role | 名称 | vvvv | ModRM.reg | ModRM.rm | 典型来源 |
| --- | --- | --- | --- | --- | --- |
| 0 | 保留 | — | op0 | op1（或末位） | 传统形式、APX 两操作数 |
| 1 | NDS | op1 | op0 | op1 之后 | VEX 三操作数 |
| 2 | NDD | op0 | op0 | 末位 | `push2`、`vpslld`（imm8） |
| 3 | NDS3 | op2 | op0 | op1 | BMI2 `shlx` 一类 |
| **4** | **NDD3** | **op0** | **op1** | **op2** | **本批：`add r, r, r/m`** |
| **5** | **NDM** | **op0** | **op2** | **op1** | **本批：`add r, m, r`** |

role=4 与 role=2 的差别只在 `reg` 从 `op0` 移到 `op1`；
role=5 再把 `rm` 从末位前移一位。四个位置互不重叠，不存在「同一操作数进两处」。

**D2 — 编码器按 role 查索引表，不写下标算术。** 现有
`rm_idx = (role == 3) ? last - 1 : last` 与 `reg_idx = store ? last : 0`
改成一张静态表（role → `reg_idx/rm_idx/vvvv_idx` 的取值规则），
role 4 取 `reg_idx = 1`，role 5 取 `rm_idx = last - 1、reg_idx = last`。
这样新增 role 时只改表，不改条件链；也避免「role==4」出现在五个不同函数里。

**D3 — `EVEX.b` 的推导扩到 role 4/5。
** ADR-0174 D2 的判据是 `kind == EVEX && role == NDD && map == M4`，
本批改为「role ∈ {NDD, NDD3, NDM} 且 map4」——三者都是 ND 形式，
`b` 必须为 1。`vprold` 一类 AVX-512 的 NDD 组形式仍被 `map == M4` 挡在外面。

**D4 — 数据行 8 条（4 宽度 × 2 形状）。** 装载（role=4）：`02`（8 位）
/`03`（16/32/64 位，`66` 与 `W` 区分宽度）；NDM（role=5）：`00` / `01`。
全部带 `EVEX.LIG.NFOK.NM.NP.M4`（16 位加 `66`、64 位加 `W`）。
**不加 `SEL`**：本批形式靠操作数个数选中，两操作数走不到这里；`SEL` 留给「同签名同个数」
的两操作数 APX 行。形式 3539 → **3547**，助记符 1713 与能力键 103 不变。

**D5 — 新行标志 `NOOPT`，并把省略规则收窄。
** ADR-0074 D3 的触发条件追加 `&& !f->noopt`。理由见 §1 第二条：
不加这个守卫，`add rax, rbx` 会静默发 APX 字节。
**不能靠行序解决**——省略规则在匹配**之前**改写操作数列表，行序根本不参与；
也不能靠 `SEL`——`SEL` 的语义是「只由装饰符选中」，而本批形式正是**不需要**装饰符就要被选中的。

*实施修订*：漏标兜底原写作「`role != 0` 且三操作数且 `op0` 是 GPR 类型」，
实测会误伤 BMI2——`bzhi`/`sarx`/`shlx` 的 `r32,r32/m32,r32`
正是「role=3 + 三操作数 + `op0` 是 GPR」，而它们**合法依赖**可省略规则（`shlx rax, rbx`
在 NASM 里就等于 `shlx rax, rax, rbx`）。兜底条件改为
「`kind == EVEX &&map == M4 && role != 0 && 操作数 ≥ 3`」——APX 专有，不碰 VEX 的既有语义。

**D6 — 反汇编同样按表取索引，渲染顺序即操作数顺序。** *实施修订（同一决策的补充）*：
`render_kind6()` 里 `bcst = c->evex_b &&rm_mem`
会把 ND 形式的内存操作数当成广播——`add rax, [rbx], rcx`（`62 f4 fc 18 01 0b`）
的 `b=1` 且 `rm` 是内存，于是要求 `m64` 带 BC 标记，
整条退成 5 字节 `db`。判据改为 `bcst = c->evex_b && rm_mem && !f->evexb`：
ND 形式的 `b` 是「新数据目的」，与广播无关（与 `rnd` 早已排除 `f->evexb` 同口径）。
`render_kind6()` 的 `reg_idx/rm_idx/vvvv_idx` 换成与 D2 相同的表；
三操作数逐位渲染，`i == rm_idx` 的那一位按内存/寄存器渲染。
**三操作数不渲染 `{evex}`**：`evexb = 1` 已经把「这是 ND 形式」
写进字节，重编时按三个操作数自选，
往返自洽（ADR-0174 D6 的 `f->nops <= 2` 条件因此不动）。

**D7 — 生成器校验按 role 收紧。**

- role=4：操作数恰 3 个、`op1` 必须是寄存器类型（进 `ModRM.reg`）、
  `op2` 必须是 r/m 可用类型；不允许 `/s`、不允许 `+ib`。
- role=5：同前，但 `op1` 必须是 r/m 可用类型、`op2` 必须是寄存器类型。
- 两者都要求 `map == M4`（ND 只存在于 APX），
  否则报错——防止把 role 4/5 误用到 VEX 行。

**D8 — 立即数形状不进本批。** `add rax, rbx, 1`（`62 f4 fc 18 83 c3 01`）
与两操作数的 `add {evex} rax, 1`（`62 f4 fc 08 83 c0 01`）
共用「map4 上的 `+ib`/`+iz` 编码路径」，且 `iz` 需要按操作数宽度推 imm 宽度。
与本批混做会让红阶段同时出现两种失败原因，无法分层定位。另立 ADR 单独处理。

## 4. 否决方案

- **用 role=3（NDS3）承载三操作数**：NDS3 是 `op2 → vvvv`、
  `rm = op1`、`reg = op0`，实测字节是 `op0 → vvvv`、
  `reg = op1`、`rm = op2`，方向相反。
  强行复用会让 `add rax, rbx, rcx` 发出 `rcx` 在 `vvvv` 的字节，两侧都过不了逐字节判据。
- **不加 `NOOPT`，靠「`add` 的两操作数行在前」挡住**：
  省略规则在匹配前改写操作数列表，`add rax, rbx` 会变成三个操作数（`rax, rax, rbx`），
  两操作数行因个数不符直接跳过——行序无能为力，
  且失败是静默的（发出合法但语义不同的字节），属于 INV-04 明令禁止的隐式依赖。
- **把 `add rax, [rbx], rcx` 拆成「寄存器 + 内存」
  两条形式**：`rm` 的类型词本身就同时接受寄存器与内存（`r64/m64`
  与 `m64` 已在首批验证），拆行只会放大 diff。
- **顺手把 `{rex2}` 与本批一起做**：
  `add rax, r16, rbx` = `62 e4 fc 18 03 c3` 已经能解出（vvvv
  的 bit4 走 P2 bit3），但 EGPR 自动选 REX2 是独立缺陷（`add rax, r16` 静默截断成 `r8`），
  混批会让「三操作数」与「EGPR」两种失败交织。仍归批次四。

## 5. 验证方式

- **红阶段**（未改代码前）：`add rax, rbx, rcx`、`add rax, [rbx], rcx`、
  `add al, [rbx], cl` 三条分别报「操作数过多」类诊断；
  `add rax, rbx` 仍 `48 01 d8`。确认三种写法当前确实全拒，不是「碰巧过」。
- **绿阶段**：§2 表中 8 条形状与 NASM 逐字节相同；`{nf}` 三种组合（role=4、
  role=5、8 位）逐字节相同；`add rax, rbx` **回归必须仍为
  `48 01 d8`**（`NOOPT` 守卫生效的唯一外部证据）；`push2`/`pop2` 四条不变。
- **往返**：`62 f4 fc 18 03 d9` ⇄ `add rax, rbx, rcx`、
  `62 f4 fc 18 01 0b` ⇄ `add rax, [rbx], rcx`、
  `62 f4 7c 1c 02 d9` ⇄ `{nf} add al, bl, cl`，重编后逐字节一致。
- **四判据**：语法矩阵（新增正例 8 条 + 回归 `add rax, rbx` + 负例
  `add [rax], rbx, rcx` 记 `nasm_err`）、Debug/Release 全量 CTest、
  审计 `--check`、`check_insn_tables.py`；另加宏矩阵与语料两条不退化。
- **反例守卫**：`add [rax], rbx, rcx` 必须被拒（NASM 也拒），
  不能因为 role=5 允许 `op1` 为内存就把它放过去——目的恒为寄存器。
- **实施结果（2026-12-02T09:23）**：红阶段四种写法全报
  `AS081`（`instruction 'add' expects 2 operands, got 3`）；
  绿阶段 §2 表八条形状与 `{nf}` 三种组合全部逐字节相同，
  `add rax, r16, rbx` = `62 e4 fc 18 03 c3` 顺带成立（EGPR 走 vvvv 的 bit4，
  属批次四的意外收获，未单独建卡）；`add rax, rbx` 在两种方言下都是 `48 01 d8`（`NOOPT` 生效）；
  往返三例闭合；`test_lang_asm` 13026→**13071**、
  `test_lang_disasm` 8140→**8219**；矩阵 1355→**1370**（1335 逐字节相同、
  1340 条 NASM 通过、不符 0）；形式 3539→**3547**、助记符 1713 / 能力键 103 不变；
  Debug/Release 各 **284/284**、0 warning；
  审计 1268/10/599 与 `--check` 逐字节一致；宏矩阵 186（183 same）、语料 71/71。

## 6. 后续批次

1. **批次三（另立 ADR）**：`add` 的立即数形状——两操作数 `+ib`/`+iz`（8 位 `80 /0`、
   16/32/64 位 `83 /0` 与 `81 /0`）
   与三操作数 `+ib`/`+iz`（`83 c3 01` / `81 c3 …`），含 `{nf}` 组合。
2. **批次四**：`{rex2}` 与 EGPR 自动选择，
   含 `add rax, r16` 静默截断成 `r8` 的独立缺陷（目标字节 `d5 18 03 c0`，S-11 实测）。
3. **批次五**：`arith` 其余成员按 NF 能力分组（`or`/`and`/`sub`/`xor` 带 `NFOK`，
   `adc`/`sbb`/`cmp` 不带）。

## 7. 负面后果

- role 从 4 个变 6 个，编码器与反汇编各多一张索引表；
  表的正确性只能靠「每条 role 至少有一条数据行」来保证——本批只有 role 4/5 的 `add` 用例，
  role 3 仍是唯一覆盖 NDS3 的路径，
  改动索引表时必须连带回归 BMI2 的 `shlx`/`shrx`/`sarx`/`bzhi` 四条。
- `NOOPT` 是**负向**标志：新加三操作数 GPR 形式时忘了标，
  就会重新打开「两操作数被补成三操作数」的静默失效面。缓解：
  生成器对 APX 的「`map4` + 三操作数 + `role != 0`」
  **强制要求 `NOOPT`**（漏标即报错）；代价是这条兜底只能覆盖 APX——非 APX 的 GPR 三操作数形式（若将来出现）
  仍需人判断，因为 BMI2 的同类形状是**合法**依赖该规则的。
- 三操作数形式让 `add` 的形式数从 19 涨到 27，
  审计模板里 `add` 的候选计数会变；审计报告需按流程重生成并 `--check`。
- 反汇编新增三操作数渲染路径，`render_kind6()`
  的索引表与编码器不再共享同一份 C 代码——两处必须同步改，否则会出现「编得出、解不回」。

## 8. 与既有 ADR 的关系

- **ADR-0174**：本 ADR 落地其 §6 的批次二；
  D3 扩写其 D2（`b` 推导的 role 集合），D4 的数据行与 §2 的字节表续接其 §2。
  ADR-0174 的 D4「role=4/5 先定义不用」在本 ADR 中被取代为「与数据行同批落地」。
- **ADR-0074 D3**：本 ADR 的 `NOOPT` 是对该规则触发条件的**收窄**，
  不改其语义（向量形式的可省略操作数行为不变）。
- **ADR-0002/0003**：新增行的落点仍受「同助记符相邻」
  「EVEX 在非 EVEX 之后」约束；生成物一律重生成，不手改。
