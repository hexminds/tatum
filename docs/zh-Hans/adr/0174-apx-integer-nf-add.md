---
title: APX 整数提升族前置方案与 `add` 首批（含 NF 与 `{evex}` 选择）
adr_id: ADR-0174
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0174 APX 整数提升族前置方案与 `add` 首批

- **状态**：Accepted（2026-12-02T08:12:00+08:00 用户经选项卡片选定「做 APX NF 建模」
  → 复选「add 全形式」定范围；2026-12-02T08:23:00+08:00 确认「按方案开工」）；
  2026-12-02T08:52:00+08:00 实施后修订 D4、
  D5（0.1→0.2，理由见两处「修订」段）
- **日期**：2026-12-02
- **影响范围（确认后）**：`tools/insns.dat`、`tools/xref_access.dat`、
  `tools/gen_insn_tables.py`、`src/lang_asm.c`、
  `src/lang_disasm.c`、`src/lang_lex.c`（如装饰符要过词法）、`tests/`、`docs/`
- **相关**：ADR-0170（APX 前置与 map4 首批）、ADR-0171（REX2）、
  ADR-0172（EGPR）、ADR-0143（`{vex}` 语句头前缀）、ADR-0115（候选≠缺陷）、
  ADR-0054（取证层级）、ADR-0002（行序即语义）、ADR-0003（生成物）

## 1. 背景与问题

`docs/comparison/intelxed-crosscheck-2026-12.md` §3.2 登记了一条语义偏差与一条待办：
APX 把 `EVEX.aaa` 重解释为「低两位必须为 0、bit2 是 **NF**（No Flags）」，
把 `EVEX.b` 重解释为 **ND**（New Data Destination）；
而 tatum 当前的 APX 支持只有 ADR-0170 的四条 map4 栈操作，用 `B1` 标志把 `EVEX.b` **恒置 1**。

用户要求「做 APX NF 建模」。**取证后判定 NF 无法单独落地**：

1. `tools/insns.dat` 现有 6 条 APX
   行（`push2`/`pop2`/`push2p`/`pop2p`/`pushp`/`popp`）
   **没有一条写标志**——push/pop 语义上不写 EFLAGS，NF 对它们无意义。没有会写标志的 APX 形式，NF 位就没有可挂载的数据行。
2. NF 与 ND 共用同一段字节（`EVEX.aaa` bit2 与 `EVEX.b`），
   把 NF 建起来就必然要把 `B1` 的「恒 1」
   改成 ND 语义——否则 `add {evex} rax, rbx`（`b=0`）根本发不出来。两件事是同一批。
3. 因此本 ADR 以「APX 整数提升族」为对象，NF 作为其中一位落地；
   首批选 `add` 一条助记符做全形状，避免 `$group arith` 八条一起上导致 diff 不可审。

## 2. 上游依据与实测字节

判据：NASM 3.02 `-f bin`（`bits 64`）逐字节实测；取证层级按 ADR-0054，
无硬件实测，字节契约以 NASM 为准。探针落在 `temp/probe_apx_add.py`。

**装饰符与选择器**

| 源码 | NASM 3.02 | 说明 |
| --- | --- | --- |
| `add rax, rbx` | `48 01 d8` | 传统编码，未被抢占 |
| `add {evex} rax, rbx` | `62 f4 fc 08 03 c3` | 显式选 EVEX map4 |
| `add {nf} rax, rbx` | `62 f4 fc 0c 03 c3` | `{nf}` **隐含** `{evex}` |
| `{nf} add rax, rbx` | `62 f4 fc 0c 03 c3` | 前缀位与助记符后两种写法等价 |
| `add rax, rbx, rcx` | `62 f4 fc 18 03 d9` | 三操作数**无需**装饰符即选中 APX |
| `add {rex2} rax, rbx` | `d5 08 01 d8` | REX2，与 `{evex}` 互斥 |
| `add rax, r16` | `d5 48 01 c0` | EGPR 出现即自动 REX2，无需装饰符 |

**P2 位分解**（`62 f4 fc 08/0c/18/1c …`）：`bit4 = ND`、
`bit2 = NF`、`bit1:0 = aaa[1:0]` 必须为 0。四种组合实测：

| 写法 | P2 | 含义 |
| --- | --- | --- |
| `add {evex} rax, rbx` | `08` | ND=0 NF=0 |
| `add {evex} rax, rbx, rcx` | `18` | ND=1 NF=0 |
| `add {evex} {nf} rax, rbx` | `0c` | ND=0 NF=1 |
| `add {evex} {nf} rax, rbx, rcx` | `1c` | ND=1 NF=1 |

**NF 与指令语义绑定，不是全局开关**：`adc {evex} rax, rbx` = `62 f4 fc 08 13 c3` 可编，
但 `adc {evex} {nf} …` 被 NASM 拒绝（`instruction not encodable with{evex} prefix`）
——读 CF 的指令不能抑制标志写入；`cmp`/`test` 同样拒绝 `{nf}`。
`push2 {nf} rax, rbx` 则被 NASM **静默忽略**（`62 f4 7c 18 ff f3`，`aaa=0`）。

**宽度与形状**（每行只变一个操作数）：

| 源码 | NASM 3.02 | 备注 |
| --- | --- | --- |
| `add {evex} al, bl` | `62 f4 7c 08 02 c3` | 8 位走 `02/00`，pp=00 |
| `add {evex} ax, bx` | `62 f4 7d 08 03 c3` | pp=01（66） |
| `add {evex} eax, ebx` | `62 f4 7c 08 03 c3` | W=0 |
| `add {evex} rax, rbx` | `62 f4 fc 08 03 c3` | W=1 |
| `add {evex} [rbx], rax` | `62 f4 fc 08 01 03` | 存储形式 `01 /r` |
| `add {evex} rax, [rbx]` | `62 f4 fc 08 03 03` | 装载形式 `03 /r` |
| `add {evex} rax, 5` | `62 f4 fc 08 83 c0 05` | `83 /0 ib` |
| `add {evex} rax, 0x1234` | `62 f4 fc 08 81 c0 34 12` | `81 /0 iz` |
| `add {evex} [rbx], 5` | `62 f4 7d 08 83 03 05` | 裸内存缺省 **dword**（W=0） |
| `add {evex} rax, [rbx+r16*2]` | `62 f4 f8 08 03 04 43` | EGPR 变址改 P1 bit2 |

**tatum 现状（红阶段实测）**

| 写法 | tatum | 诊断 |
| --- | --- | --- |
| `add {evex} rax, rbx` | 拒 | `AS122 decorator must follow an operand` |
| `add {nf} rax, rbx` | 拒 | `AS122` |
| `{nf} add rax, rbx` | 拒 | `AS165 expected label, directive or instruction` |
| `add rax, rbx, rcx` | 拒 | `AS081 instruction 'add' expects 2 operands, got 3` |
| `add {rex2} rax, rbx` | 拒 | `AS122` |
| `add rax, r16` | **接受但字节错**：`4c 01 c0`（= `add rax, r8`） | 无诊断，静默截断 |

最后一行是**独立的缺陷**（不是本 ADR 引入的）：`regs.dat` 的 EGPR 名字已入库（ADR-0172），
但传统 `add` 走 REX 路径时只取 `code & 7`，`r16` 被静默编成 `r8`。
本 ADR 把它列为批次三的必解项（§6），批次一不得让该路径继续静默通过。

## 3. 设计决策

**D1 — NF 不单独立项，随「APX 整数提升族」落地。
** 首批只做 `add` 一条助记符的 EVEX 两操作数全形状（寄存器/内存/立即数 × 8/16/32/64 位），
三操作数 NDD 与 REX2 分属批次二、三。理由：
`$group arith` 八条助记符一起上会让 diff 无法审阅；而 `add` 覆盖了所有形状，后续同族只需复制行。

**D2 — 新增两个装饰符 + 一个新标志，撤掉 `B1`。**

- `{evex}`：只在**语句头**（同 ADR-0143 的 `{vex}`）
  或紧邻助记符之后识别，大小写不敏感、重复幂等、
  只作**形式过滤**（只允许 EVEX 形式命中），本身不发字节。
- `{nf}`：同上位置规则；语义为「只允许带 `NFOK` 标志的形式命中，
  并把 `EVEX.aaa` bit2 置 1」；**隐含 `{evex}`**（实测 §2），与 `{rex2}` 互斥。
- `NFOK`：数据行标志，声明该形式允许 NF；
  不带 `NFOK` 的形式收到 `{nf}` 报 `AS265`（新增诊断码），
  **不跟随 NASM 对 `push2 {nf}` 的静默忽略**（见 §4）。
  `{evex}` 落在无 EVEX 形式的助记符上报 `AS266`；两者都把诊断打在装饰符自身的源位置上（INV-06）。
- `B1` 撤除：`EVEX.b` 改由 **role 推导**——`kind == EVEX && role == NDD` 时 b=1（ND），
  否则 b=0。ADR-0170 D2 的「`B1` 恒 1」是对 ND 的误解，
  本 ADR 予以更正（ADR-0170 本身不改，修订记录写在其 §6 与本 ADR §7）。

**D3 — `aaa` 的低两位必须为 0，NF 只吃 bit2。
** 编码器在 EVEX 路径按 `aaa = nf ? 4 : 0` 写；
掩码 `{k}` 与 APX 形式共存时报既有 `AS213`（`NM` 已在 ADR-0170 首批补齐）。反汇编侧：
`aaa & 3 != 0` 退回 `db`（TC-234 已实现），`aaa & 4` 且形式带 `NFOK` 时渲染 `{nf}`。

**D4 — 三操作数需要新 role。** 现有 role 只有 0（vvvv 保留）、1（NDS，
vvvv=op1）、2（NDD，vvvv=op0 且 rm=op1）、3（NDS3，vvvv=op2 且 rm=op1）。
APX 三操作数寄存器形式是 vvvv=op0、**reg=op1**、rm=op2，四个都不匹配，
需新增 role=4（`NDD3`）；内存源形式 `add rax, [rbx], rcx` 是 vvvv=op0、
rm=op1、reg=op2，与 role=2 同形但 op2 进 reg，需 role=5（`NDM`）。

> **修订（0.2）**：初版写「批次一定义 role 但**不使用**」，
> 实施时改为**批次一不定义 role=4/5**。理由：批次一没有三操作数数据行，
> 先定义 role 就是死代码，且生成器的 role 枚举与 `parse` 分支要成对出现，
> 落一个只有注释能说明用途的枚举值比留到批次二更差。
> 批次二把 role 定义与数据行放在同一提交里，红阶段可以直接拿三操作数用例判定。

**D5 — 数据行落点与行序。** 生成器要求「同一助记符的形式必须相邻」，
且 EVEX 行必须在同助记符的**非 EVEX 行之后**；而 `$group arith` 按「成员 × 模板」
交错展开，`add` 的 EVEX 行插不进组内——插在组前会让 `add` 与组展开行不相邻（报
`forms of 'add' must be consecutive`），
插在组后则报 `EVEX form ... must follow the non-EVEX form`。
故 `add` **从 `$group arith` 拆出**（组定义去掉 `add` 成员），11 行传统形式按模板逐行显式写出，
EVEX 行紧贴其后。默认写法仍命中传统行（`add rax, rbx` = `48 01 d8`），
`{evex}`/`{nf}` 过滤后才取 EVEX 行；再加 `SEL` 标志把 EVEX 行从隐式匹配里摘掉，语义不依赖行序巧合。

宽度**必须逐档写**：`gprW`/`gprmW` 在 EVEX 路径不通——`gprmW` 让反汇编解不出寄存器宽度，
`rm64` 对显式 `qword` 报 `AS120`。装载用 `gpr8,r8/m8` 与
`gpr16/32/64,r16/32/64/m16/32/64`（`02`/`03`），存储用
`m8/16/32/64,gpr8/16/32/64`（`00`/`01` + `/s`），共 **8 行** → 形式 3531→**3539**、助记符仍 1713。

> **修订（0.2）**：初版预估「落点在组展开块之后」与「12 行、形式→3543」。
> 实施时组展开的行序约束使该落点不可行，改为拆组（代价：`arith` 少一个成员、
> `add` 的传统行由模板生成改为显式书写、生成物里 `add` 之后的形式下标整体后移约 2100 行 diff，
> 语义不变）；行数也由 12 降到 8——初版把 16/32/64 三档算成三行，
> 实际每档各需装载与存储两行，但不再额外拆 8 位，净减 4 行。

**D6 — 反汇编必须能往返。** 三种输出：

- `ND=0`、`NF=0`：输出 `{evex} add rax, rbx`（**必须带 `{evex}`**，
  否则重编命中传统行、字节变了）。
- `NF=1`：输出 `{nf} add rax, rbx`（`{nf}` 隐含 `{evex}`，不再重复写）。
- `ND=1`：三操作数自选，无需装饰符。

NASM 的 `ndisasm` 只输出 `add rax,rbx`（不可往返），
本 ADR **不跟随**；理由：往返是既有硬约束（ADR-0173 已因往返断裂返工一次）。

**D7 — `{rex2}` 与 EGPR 自动选择属批次三。
** 实测 `add {rex2} rax, rbx` = `d5 08 01 d8`，
与 `pushp` 的 kind=12 同构（`InsnForm.opc` 存基操作码 `01`）；
`add rax, r16` 的自动 REX2 是**行为修正**，不是新增能力，必须连 `r16` 作 `add` 操作数的静默截断一起修（§2 末行）。

**D8 — 明确留白。** 本 ADR 不覆盖：`adc`/`sbb`/`cmp`/`test` 的 APX 形式（NF 语义不同，
另批）；`imul`/`shl`/`shr`/`sar`/`inc`/`dec`/`neg`/`not`；
`EVEX.aaa` 的 SCC（`{scc}`）字段；
`{evex}` 与 `{vex}` 同时出现的诊断；冒号写法（`add rax:rbx`）。

## 4. 被否决的方案与理由

- **只做 NF 位与装饰符，不加指令**：
  NF 没有可挂载的形式（§1 第 1 条），机制空转且无测试对象，等于零交付。
- **把 NF 做成全局装饰符（不查 `NFOK`）**：`adc {evex} {nf}` 会被 tatum 编出而 NASM 拒绝，
  属于「比 NASM 宽松」，违背 INV-01 与字节判据。
- **跟随 NASM 静默忽略 `push2 {nf}`**：`push2` 不写标志，
  `{nf}` 是无效意图，静默接受会让用户以为抑制生效。
  本 ADR 选择报错并登记为**有意偏离**（矩阵标签 `gap:AS265`），与既有偏离同口径。
- **保留 `B1` 再加 `NF` 标志**：`add {evex} rax, rbx` 需要 `b=0`，
  与 `B1` 恒 1 直接冲突，只能再补一个 `B0` 标志——两个标志表达一个位，
  且反汇编无从判断。由 role 推导是唯一自洽解。
- **一次性做完 `arith` 八条助记符**：`$group` 模板没有逐成员能力位，
  `adc`/`sbb`/`cmp` 不能带 `NFOK`，必须拆出显式行；
  八条 × 8 形状 ≈ 64 行，红绿阶段无法审阅，且与「按批次一个提交」的节奏冲突。

## 5. 验证方式（首批）

- 红阶段：`tc235-*` 矩阵正例 8 条（`{evex}`/`{nf}` × 8/16/32/64 位、
  装载/ 存储、`{nf}` 前缀与后缀两种写法）与负例 4 条（`{nf}` 用在 `add` 之外的 `adc`、
  `{nf}` 用在 `push2`、`{evex}` 用在 `lea`、`bits 32` 下的 `{evex}`），
  确认现状全拒（实际红阶段 7 种写法分别报 `AS122`/`AS165`/`AS081`）。
- 绿阶段逐字节期望取 §2 表；另加 `r8`/`r9`、
  `rsi`/`rdi` 交叉两例验证 ModRM 与 REX 位。
- 反汇编往返：`62 f4 fc 08 03 c3` → `{evex} add rax, rbx` → `62 f4 fc 08 03 c3`；
  `62 f4 fc 0c 03 c3` → `{nf} add rax, rbx` → 同字节；
  `aaa = 1/2/3` 三条仍退 `db`（TC-234 已覆盖，不得回退）。
- 生成物：`gen_insn_tables.py --check`、`check_insn_tables.py`；
  审计快照 `--check` 逐字节一致（APX `add` 不在审计模板内，计数不变）。
- 全量：Debug/Release 各 284/284、0 warning；
  三判据不退化；文档门禁与 `git diff --check` 全绿。
- 实施结果：`test_lang_asm` 12991→**13026**、`test_lang_disasm` 8099→**8140**、
  矩阵 1343→**1355**（1324 逐字节相同、1329 条 NASM 通过、不符 0）；
  诊断码 505→**507**、调用点 881→**883**；审计 1268/10/599 与 `--check` 逐字节一致。

## 6. 后续批次（本 ADR 范围内，另开 TC）

1. **批次二**：role=4/5 落地 + `add` 三操作数 ND 形式（含
   `ra, rb, imm8` 的 `83 /0` 变体），反汇编渲染三操作数。
2. **批次三**：`add {rex2}` 与 EGPR 自动选择；
   同批修掉 `add rax, r16` 的静默截断（应走 REX2，或在不支持时报错，绝不发 `r8` 的字节）。
3. **批次四**：`arith` 剩余成员按 NF 能力分组——`or`/`and`/`sub`/`xor` 带 `NFOK`，
   `adc`/`sbb`/`cmp` 不带；`inc`/`dec`/`neg`/`not`/`shl` 等另评。

## 7. 负面后果

- **撤 `B1` 会动到已验收的编码路径**：`evexb` 从「标志驱动」变成「role 推导」，
  `push2`/`pop2` 四条虽然字节不该变，但改动落在 `emit_evex_prefix()` 的调用点，
  属于「碰了老代码」。缓解：把四条字节不变列为第一道回归门，红阶段先锁字节。
- **装饰符数量上升到四个**（`{vex}`/`{evex}`/`{nf}`/`{rex2}`，
  后者批次三），组合语义（`{nf}` 隐含 `{evex}`、
  `{evex}` 与 `{rex2}` 互斥）需要清晰的诊断矩阵；这里多一条规则就多一处出错点。
- **反汇编输出与 `ndisasm` 不一致**：本 ADR 让 tatum 输出 `{evex}`，
  而 `ndisasm` 不输出。用户拿两边文本对比会看到差异，
  需要文档明确归因（往返约束是 tatum 的，不是 NASM 的）。
- **有意偏离又多一处**：`push2 {nf}` 报错而 NASM 静默忽略，
  矩阵里要新增一条 `deviation` 标签；偏离清单越长，「与 NASM 逐字节相同」这句话就越需要限定。
- **`gprW` 宽度推导在 EVEX 路径果然不成立**（实施中确认，见 D5 修订）：
  16/32/64 必须逐档写，装载与存储各四行。行数从预估 12 变 8，
  但生成物 diff 因拆组而放大，审阅成本主要落在 `add` 之后整体后移的形式下标上。

## 8. 与既有 ADR 的关系

- **ADR-0170 D2 的正确化**：该决定把 `EVEX.b` 写成 `B1`（恒 1），
  实测表明 `EVEX.b` 是 ND——`add {evex} rax, rbx` 的 P2 = `0x08`。
  ADR 冻结，不径改；`B1` 标志在 D2 中被 role 推导取代，ADR-0170 §6 的后续项在此获得落地。
- ADR-0171（REX2 kind=12）沿用，批次三只为 `add` 补数据行与自动选择。
- ADR-0172（EGPR）沿用；本 ADR 不新增寄存器名字，只修 `add` 路径的截断。
