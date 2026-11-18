---
title: 标签定义处拒绝「操作数位置被优先吃掉」的名字
adr_id: ADR-0015
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-18
source_of_truth: true
---

# ADR-0015 标签定义处拒绝「操作数位置被优先吃掉」的名字

- **状态**：Accepted（2026-11-18 用户批准；同日按卡 TC-015 实施完成。
  提出当日按实测两次收窄：先去掉「全部保留字」，再去掉局部标签）
- **日期**：2026-11-18
- **影响范围**：`src/lang_asm.c`（`asm_labels` 与一个保留字谓词）、
  `tests/unit/test_lang_asm.c`、`docs/syntax-v0.1.md` §9.1、`docs/keywords.md`
- **相关**：BUG-018 问题 (a)、ADR-0013（段前缀词，问题 (b) 的解法）、
  ADR-0009（段超越契约）、INV-01 / INV-06

## 1. 背景与问题

`<标识符>:` 在语句开头被**无条件**当作标签定义，名字不与任何表校验。
把各类保留词逐个定义成标签、再用 `jmp <名字>` 回引（实测 2026-11-18，
`bits 16`，`temp/build-v2`），结果清楚地分成两类。

**第一类：定义得出来，却永远引用不到**——名字在操作数位置被优先吃成
别的意思：

| 源码 | 现状 | 回引 `jmp <名字>` |
| --- | --- | --- |
| `ax: nop` | 编出 `90` | `90 FF E0`：编成**间接跳寄存器** |
| `cs:` / `es:` / `ss:` / `ds:` | 编出 `90` | `operand 1 of 'jmp' must be an immediate operand` |
| `xmm0:` / `st:` | 编出 `90` | 同上 |
| `rax: nop`（`bits 16`） | 编出 `90` | `64-bit operand is not available in 16-bit mode` |
| `byte:` / `word:` / `dword:` / `qword:` / `tword:` | 编出 `90` | `size prefix requires a memory operand` |

危害有两层：

1. **静默错码**：`ax: nop` 之后源码里每一处 `jmp ax` 都在跳寄存器，而
   作者以为在跳自己定义的标签，全程没有任何提示。
2. **偷走段超越**：`cs: xlatb`（BUG-018 的原始触发，IBM 5150 BIOS 的
   `XLAT CS:表`）被读成「标签 `cs` + `xlatb`」，段前缀消失，产物 `D7`
   去读 DS 而不是 CS。

**第二类：完全没有冲突**——语句开头的 `X:` 只有「标签」一种读法，
操作数位置的 `X` 只有「符号」一种读法，实测均可正常引用：

| 名字 | 实测 |
| --- | --- |
| 助记符 `mov` | `mov: nop` + `jmp mov` → `90 EB FD` |
| 伪指令 `org` `section` `bits` `cpu` `align` `global` `extern` `float` `double` `db` `dw` `dd` `dq` `resb` `segment` | 均 → `90 EB FD` |
| 修饰词 `far` `near` `short` `strict` `rel` | 均 → `90 EB FD` |
| 前缀词 `rep` `lock` | 均 → `90 EB FD` |
| 局部标签 `base:` 之后的 `.ax:` | `90 90 EB FD`：`jmp .ax` 正常落在局部标签上，NASM 3.02 同 |

本 ADR 的 v0.1 把第二类也一并拒绝（理由是「保留字不该当标签」）。实测
推翻了这条：这些标签是**可达**的，拒绝只会造出比 NASM 更严、且无人
受益的差异。

问题 (b)（无操作数指令没有段超越表达方式）已由 ADR-0013 / TC-012 的
「段前缀词」解决（`cs xlatb` → `2E D7`），本 ADR 只处理 (a)。

## 2. 决策

**D1（校验点在 `asm_labels` 的符号定义之前，两趟同判）**：只第一趟真正
`lang_symtab_define`，但校验放在**两趟都执行**的位置（`name:` 与
`.name:` 两个定义点入口），否则第二趟会拿着未定义的符号继续编，产生
连带诊断。

**D2（拒绝集合 = 「在操作数位置被优先吃掉的名字」，恰好三个来源）**：
- `reg_lookup(name)` 命中：GPR、向量寄存器、`mm`/`k`、以及段寄存器
  `es`/`cs`/`ss`/`ds`；
- `width_prefix(name)` 命中：`byte`/`word`/`dword`/`qword`/`tword`；
- 字面量 `st`（`st(0)` 语法会先吃掉它，未登记在 `regs.dat`）。

就这三条，**不引入任何额外的保留字静态表**。判据是「这个名字在操作数
位置会不会被优先解释成别的东西」，而不是「它是否出现在某张清单里」。

**校验范围只到顶层标签的裸名**：`.name:` 这类局部标签豁免——操作数位置
的 `.name` 是另一个记号，实测可引用（`base: nop` + `.ax: nop` +
`jmp .ax` → `90 90 EB FD`），NASM 3.02 同样接受。按上一条判据，它没有
任何「被吃掉」的风险，拒它就是过严。

**D3（放行集合，须有断言锁死）**：助记符、伪指令、`far`/`near`/`short`/
`strict`/`rel`、`rep` 族与 `lock` 一律可以当标签名，且必须保持可引用。
它们只占**语句位置**，与操作数位置不冲突。

**D4（两条文案，风格与既有诊断一致）**：
- 寄存器类：`label name '%s' is a register`
- 宽度词类：`label name '%s' is a size specifier`
位置取标签记号自身的 `line`/`col`（INV-06）。

**D5（D2 的判据要写进文档，防止下次顺手扩大）**：以后新增寄存器或宽度词
只改 `regs.dat` / `width_prefix` 即可，校验点不动；新增**语句级**关键字
（例如提案中的 `segment xxx { }`）**不得**因此加进拒绝集合——除非它同时
占用操作数位置。

**D6（标签名的完整规则，一句话版本）**：改名法在 `syntax-v0.1.md` §9.1
要一次说全，不只说「不许用寄存器名」：

| # | 规则 | 依据（实测 2026-11-18） |
| --- | --- | --- |
| R1 | 名字必须是标识符 `[A-Za-z_][A-Za-z0-9_]*`。`.`、`$`、`@`、数字开头、非 ASCII 都不是标识符字符 | `.:` 报 `expected label, directive or instruction, got '.'`；`$cs:` 同形报错；`_cs`/`cs1`/`st0` 正常（`90 EB FD`） |
| R2 | 点语法只有 `.name:` 一种，是**局部标签**；`.` 是独立标点，`name` 仍须是标识符；完整名为 `<上一非局部标签>.name`，前面没有非局部标签则报错 | `.ax:`（无前置）报 `local label '.ax' without preceding non-local label`；有前置则 `90 90 EB FD` |
| R3 | 顶层裸名按本 ADR 的拒绝集合判（9 个寄存器名 + 5 个宽度词），**判定不分大小写** | `AX: nop` + `jmp AX` = `90 FF E0`，与 `ax` 完全同形 |
| R4 | 符号本身**区分大小写**，拒绝集合只借寄存器/宽度词的匹配规则，不改变符号表语义 | `Foo: nop` + `jmp foo` 报 `undefined symbol 'foo'` |
| R5 | 局部标签豁免（D2 末段），`.cs:` / `.ax:` 允许且可引用 | 同上，NASM 3.02 一致 |

这张表是实现与文档的唯一口径：`ax:` 拒、`.ax:` 收、`mov:` 收、
`AX:` 拒、`Foo`/`foo` 是两个符号。

## 3. 被否决的方案

| 方案 | 结论 | 理由 |
| --- | --- | --- |
| (A) 拒绝全部保留字与助记符（v0.1 的 D2） | 否决 | 实测 `mov:`/`org:`/`bits:`/`far:`/`rep:`/`segment:` 定义后都能被 `jmp` 正常引用（`90 EB FD`），没有冲突；拒绝只制造与 NASM 的无谓差异 |
| (B) 只拒绝段寄存器（足以上报 BUG-018 的现象） | 否决 | `ax:`（编成 `FF E0`）与 `byte:`（`size prefix requires a memory operand`）同样不可达、同样静默，留着就是下一个 BUG |
| (C) 把 `cs:` 特判成段前缀（让 `cs: xlatb` 编 `2E D7`） | 否决 | 段超越的契约是「写在方括号外、紧跟**内存操作数**」（ADR-0009 §2），无操作数指令的段超越已由 ADR-0013 的前缀词承担；同一件事不给两种写法 |
| (D) 在符号表 `lang_symtab_define` 里校验 | 否决 | 符号表不知道「寄存器」与「宽度词」的概念，把语言规则塞进去会让它依赖汇编器的表；且局部标签的完整名（`base.ax`）在那里已经拼好，判定反而更绕 |
| (E) 只在第一趟校验 | 否决 | 第二趟会拿着没定义成功的符号继续编，产生连带诊断，代价为零的活没必要省 |
| (F) 完全不校验，只写文档说明 | 否决 | `ax:` 的静默错码（`jmp ax` 实为间接跳寄存器）无法靠文档消除，出错点离定义点可能几百行 |

## 4. 影响面与兼容性

- **语言可见行为**：此前静默通过的 14 类写法改为报错（9 个寄存器名 +
  5 个宽度词；判定不分大小写，`AX:` 与 `ax:` 同类；`.name:` 局部标签
  不在其列）。仓内自查（2026-11-18）：`tests/**/*.tasm`、
  `temp/bios8086` 中**没有**这类标签定义，既有 Golden 与对拍矩阵不受影响。
- **放行集合**：第二类名字的行为零变化（`mov:`/`org:`/`far:`/`rep:` 等
  仍可定义、仍可引用）。
- **诊断面**：新增两条文案，均带源位置。
- **不在本卡范围**：`fs`/`gs` 仍不是寄存器（报 `undefined symbol`）；
  `cs xlatb` 的段前缀词语义不变；`#local` 生成的新鲜名 `..@N.name:` 由宏
  系统产生，不经过用户命名空间，不校验。

## 5. 验证口径

1. `test_lang_asm` 负例 15 条：`ax:`/`al:`/`es:`/`cs:`/`ss:`/`ds:`/
   `xmm0:`/`rax:`/`st:`（寄存器类 9 条）、`byte:`/`word:`/`dword:`/
   `qword:`/`tword:`（宽度词类 5 条），另 `AX:` 一条锁「判定不分大小写」；
   逐条断言文案与列号。
2. 正例 13 条（须断言字节）：普通标签（`90`）、局部标签（`90 EB FE`）、
   `base: nop` + `.ax: nop` + `jmp .ax`（`90 90 EB FD`，局部名豁免）、
   `mov:`/`org:`/`bits:`/`far:`/`short:`/`rep:` + `jmp <名>`
   （均 `90 EB FD`）、`_cs:` 与 `st0:`（整名匹配，`90 EB FD`）、
   `cs xlatb`（`2E D7`）、`mov ax, cs:[si]`（`2E 8B 04`）。
3. 全量 Golden、`nasm_diff_8086`、`iced_check_8086` 零变化。
4. 完整 Debug/Release ctest；四道文档门禁；受控文档一轮 `+0.1`。
5. BUG-018 的现象复现：`cs: xlatb` 由「编出 `D7`」改为报错、指向 `cs`，
   note 提示改写成 `cs xlatb`（note 可选，卡内决定）。

## 6. 实施顺序

1. `lang_asm.c`：`label_name_operand_word()` 谓词（`reg_lookup ||
   width_prefix || st`）+ `asm_labels` 的顶层 `name:` 调用点（`.name:`
   局部标签豁免）。
2. 单测（15 负 / 13 正 + 文案与列号）。
3. 文档：`syntax-v0.1.md` §9.1 加一条规则与判据、`keywords.md` 注明
   「操作数位置被优先吃掉的名字不得用作标签名」。
4. 卡为 TC-015。
