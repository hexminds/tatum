---
title: 隐含内存访问指令的段前缀词
adr_id: ADR-0013
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: true
---

# ADR-0013 隐含内存访问指令的段前缀词

- **状态**：Accepted（2026-11-18 经 funnyddq 确认，随 TC-012 落地；范围取「`xlat`/`xlatb` + `lods*`/`movs*`/`cmps*`」）
- **日期**：2026-11-18
- **修正**：ADR-0009 §2(1)「没有内存操作数一律报错」的适用范围
- **影响范围**：`src/lang_asm.c`、`tests/unit/test_lang_asm.c`、
  `tests/compare_nasm/nasm_diff.py`、`docs/syntax-v0.1.md`、
  `docs/03-requirements.md`、`docs/07-traceability.md`
- **相关**：FR-65（`bits 16` 与 8086 支持）、ADR-0009（段超越与远指针）、
  ADR-0012（8086 完整性）、`.ai/bug-log.md` BUG-018

## 1. 背景与问题

ADR-0009 §2(1) 定的规则是：段超越必须写成 `es:[bx]`，**必须紧跟一个内存
操作数**，没有内存操作数（`es mov ax, bx`）一律报错，不按 NASM 的「前缀
语句」语义处理。

这条规则在 `xlat` 与串指令上有个洞：**它们的内存操作数由指令隐含**。

| 指令 | 隐含访问 | 段可超越 |
| --- | --- | --- |
| `xlat` / `xlatb` | `AL ← DS:[BX+AL]` | 是（DS 可换） |
| `lodsb`/`lodsw`/`lodsd`/`lodsq` | `AL/AX/EAX/RAX ← DS:[SI]` | 是 |
| `movsb`/`movsw`/`movsd`/`movsq` | 源 `DS:[SI]` → 目的 `ES:[DI]` | 源可、目的不可 |
| `cmpsb`/`cmpsw`/`cmpsd`/`cmpsq` | `DS:[SI]` 与 `ES:[DI]` 比较 | 源可、目的不可 |
| `stosb`/…、`scasb`/… | 只有 `ES:[DI]` | **不可** |

源码里既然没有方括号可挂，段超越在语法上就无处安放——这是**表达力缺口**，
不是编码缺口（`2E` 前缀字节的发射路径 ADR-0009 已建好）。

缺口的现实代价：`XLAT CS:表` 是 MASM 的合法写法，IBM 5150 BIOS 用的正是它
（原始 ROM 里两个 `2E D7` 可证），Tatum 无法表达，只能写成语义等价的
`mov al, cs:[bx]`（`2E 8A 07`，每处多 1 字节）。

另一个促成因素：`cs: xlatb`（带冒号）在 Tatum 里被**静默当成标签定义**
（BUG-018），说明「前缀 vs 标签」的边界本来就要重划一次；与其让使用者
在两种猜测之间试，不如把合法形态定死。

## 2. 决策

**（1）新增「段前缀词」：`es` / `cs` / `ss` / `ds` 可作为语句的第一个词，
作用于同一语句内的那条指令**，与既有 `rep` / `lock` 同层
（`PrefixKind` / `prefix_kind` / `prefix_byte` / 发射点），**不是**跨语句
语义。`cs xlatb` 编 `2E D7`，`cs movsd` 编 `2E 66 A5`（段前缀在 `0x66`
之前，与 NASM 3.02 实测一致）。

**（2）口子只对「无显式操作数 + 段可超越」的指令开放**：

- `xlat` / `xlatb`
- `lodsb` / `lodsw` / `lodsd` / `lodsq`
- `movsb` / `movsw` / `movsd` / `movsq`（源操作数）
- `cmpsb` / `cmpsw` / `cmpsd` / `cmpsq`（源操作数）

不满足条件的组合一律报错，诊断区分三种情形：

| 写法 | 结果 |
| --- | --- |
| `cs xlatb` / `cs lodsb` / `cs movsb` / `cs cmpsb` | 合法，发 `2E` |
| `cs stosb` / `cs scasb` | **报错**：目的 `ES:[DI]` 的段不可超越 |
| `cs add ax, bx` | 报错：该指令没有隐含内存访问 |
| `cs mov ax, [bx]` | 报错：有显式内存操作数时仍写 `cs:[bx]` |

**（3）`stos*` / `scas*` 明确拒绝，刻意偏离 NASM**：它们唯一的内存访问是
`ES:[DI]`，而 ES 段不可超越（SDM Vol.1 §3.7.1.1），前缀会被硬件忽略。
NASM 3.02 静默编出 `2E AA`；Tatum 报错，因为「接受一个字节层面存在、
语义上无作用的写法」会把拼写错误变成静默产物差异。记入
`syntax-v0.1.md` §9.7 的偏离清单。

**（4）有显式操作数的指令仍然否决**（保留 ADR-0009 §2(1) 的结论），
但**理由改写**：原记录给的理由是「前缀是作用于下一条指令的跨语句语义，
宏展开后『下一条』不可判定」——这条理由在 `rep`/`lock` 落地后就已不成立
（它们同样是同语句前缀词）。**真实理由**是「同一件事不给两种写法」：
`es:[bx]` 已经能表达，再允许 `es mov ax, [bx]` 只会让语言有两套等价拼法，
且段前缀在两种位置上的作用域（操作数级 vs 指令级）不同，容易写出
`es mov es:[bx], ds:[si]` 这类自相矛盾的句子。

**（5）只在 `bits 16` 生效**（与 ADR-0009 §2(1) 一致）。`bits 64` 报错：
64 位模式只有 `fs`/`gs` 有意义，而它们尚未在 `tools/regs.dat` 定义。

**（6）前缀词不组合**：一条语句最多一个前缀词，`rep cs movsb` 报错
（沿用既有「前缀不能叠加」的规则）。属**显式 Non-goal**——需要给前缀
排定序、为每条前缀定组合矩阵，而材料里零用例。

**（7）前缀词不跨行**，沿用 `rep`/`lock` 的既有语义：`cs` 单独一行
报 `'cs' must be followed by an instruction`，**不**把前缀留到下一行。

这一条是**刻意偏离 NASM**：NASM 把前缀当字节，`cs` 换行 `xlatb` 编
`2E D7`，`rep` 换行 `db 0x90` 甚至粘成 `F3 90`，单独一个 `rep` 到
文件尾会输出裸 `F3`。Tatum 的模型是「前缀词 + 指令」共处一条语句：

- 语句切分在 `lang_exec.c`（`lang_ir_push`），一行或一个 `;` 段就是一条
  语句，没有跨行延续机制；`encode_insn` 只在**同一条语句的 token 序列**里
  找跟随的指令，前端没有「待定前缀」状态。
- `#repeat`/`#macro` 展开的是整条语句，同语句内的前缀天然不会被切断；
  这是 ADR-0009 §3 否掉「跨语句前缀」的真正理由（「下一条」不可判定），
  而该理由对同语句不成立——`rep movsb` 早已如此。
- 顺带避免「裸前缀字节」这类无主产物：NASM 允许一条语句只产出前缀字节，
  Tatum 不允许。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 用方括号形式 `xlatb cs:[bx]` / `xlat cs:[bx]` | `xlat` 的 `[bx]` 不是可寻址操作数，只是语义占位；接受它就得为「形式上是内存操作数、实际不参与编码」开特例，`cs:[si]`、`cs:[di]` 写什么也没了依据。NASM 3.02 对 `xlatb cs:[bx]` 同样不接受 |
| 只给 `xlat` 开口，串指令不管 | 同一机制、同一类指令，只覆盖一个会留下「`cs xlatb` 行、`cs movsb` 不行」的无理由不一致。串指令的源操作数天生可超越，是这类指令的常用写法 |
| 完全照 NASM：任何指令都可加前缀，包括 `cs stosb` | 会静默接受语义上无作用的字节，与「明确优先于隐式」冲突；且与第 (4) 条对 `es mov ax, [bx]` 的否决自相矛盾 |
| 支持前缀组合（`rep cs movsb`） | 需给前缀字节排定序 + 定组合合法性矩阵，属无需求扩张（BIOS 材料零用例） |
| 按 NASM 的字节级模型做前缀（可跨行、可粘数据、可单独成句） | 前缀一旦脱离指令就没有作用域，`#repeat`/`#macro` 展开后「下一条指令」不可判定（ADR-0009 §3 的原始否决理由）；且允许只产出前缀字节的无主产物。Tatum 用「前缀词 + 指令」同语句模型，代价是两处写法差异（跨行、`cs stosb`），收益是前缀永远有明确作用对象 |
| 把 `cs:`（带冒号）也当段超越 | 与语句标签定义语法正面冲突，NASM 也拒绝。这是 BUG-018（标签名不校验）该修的地方，不是这里开口子 |

## 4. 后果

**正面**

- `cs xlatb` → `2E D7`，与 MASM `XLAT CS:表`、NASM `cs xlatb` 三方一致。
  IBM 5150 移植侧可去掉 `mov al, cs:[bx]` 兜底，产物中该两点与原始 ROM
  逐字节对齐（原兜底每处多 1 字节，去掉后长度差从 31 增到 33，
  即 `-27 - 6`）。
- 复用既有前缀层，新增代码约 40 行 + 两个静态集合；`resolve_rip_fixes`
  的「前缀 1 字节」假设仍成立（段前缀也是 1 字节）。
- 错误路径全部可判定：无操作数要求不满足、ES 固定段、非 16 位模式、
  前缀叠加，各有一条负例。

**负面与代价**

- `PrefixKind` 从 5 值扩到 9 值。`prefix_name()` 现有的
  `default: return "lock"` 必须改成穷举——否则段前缀在诊断里会被叫成
  `lock`（这是本 ADR 点名的一处必改点）。
- 与 NASM 两处新的刻意偏离（`cs stosb` 拒绝、前缀不跨行），都要写进
  `syntax` §9.7。跨行这条尤其要让使用者知道：从 NASM 抄来的
  「前缀独占一行」写法在 Tatum 会报错，而且报的是「前缀后面没有指令」，
  不是「不支持段前缀」，容易误判成段前缀没实现。
- `stos`/`scas` 的拒绝依赖「ES 不可超越」这条 SDM 事实；若将来支持
  `bits 32` 的 `fs`/`gs`，可超越集合要按模式重列。

## 5. 复审触发条件

- 要支持 `fs`/`gs` 段前缀（需先在 `tools/regs.dat` 定义，且只在
  `bits 64` 有意义）。
- 要支持前缀组合（`rep cs movsb`）。
- 要支持跨行前缀（`cs` 独占一行再接下一条指令）——那是 `rep`/`lock`
  层面的模型变更，与本 ADR 无关，需单独决策。
- `bits 32` 实现（G4）——届时 `cs lodsd` 的宽度前缀组合要重新验证。
- 若发现实际代码依赖「`cs stosb` 可编」，则第 (3) 条降级为警告。

## 6. 依据

- SDM Vol.2 `XLAT`/`XLATB`：`AL ← DS:[(E)BX + AL]`，段可超越
  （`docs/reference/sources.md` S-01）。
- SDM Vol.1 §3.7.1.1：`stos`/`scas` 的目的操作数固定 `ES:[DI]`，
  ES 不可超越。
- NASM 3.02 实测（`docs/reference/sources.md` S-02）：`cs xlatb` →
  `2E D7`、`es xlatb` → `26 D7`、`ss xlatb` → `36 D7`、
  `ds xlatb` → `3E D7`、`cs movsd` → `2E 66 A5`、`cs stosb` →
  `2E AA`（静默接受，语义无作用）。
- Tatum 现状实测：`cs xlatb` 报 `unsupported instruction 'cs'`；
  `cs: xlatb` 被解析成标签定义（BUG-018）；`rep` 换行 `movsb` 报
  `'rep' must be followed by an instruction`（前缀不跨行，是既有语义）。
- NASM 的前缀是**字节级**：`rep` 换行 `movsb` → `F3 A4`、
  `rep` 换行 `db 0x90` → `F3 90`、单独一个 `rep` 到文件尾 → 裸 `F3`、
  `cs` 换行 `xlatb` → `2E D7`。
- MASM 侧：`XLAT [[段:]表]`，段超越挂在可选表操作数上，表名不参与编码
  （IBM 5150 BIOS `PCBIOS.ASM` 第 2161、2224 行 `XLAT CS:K11` / `CS:K9`）。
