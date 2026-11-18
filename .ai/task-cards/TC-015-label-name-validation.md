---
card_id: TC-015
title: 标签名不得是寄存器或宽度词（修 BUG-018 问题 a）
level: L2
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0015]
related_task: [G6]
related_inv: [INV-01, INV-06]
---

# TC-015 标签名不得是寄存器或宽度词

> **状态说明**：本卡 `Done`（2026-11-18 用户批准并当日实施完成，提交
> `3d2ef0e`）。改动让此前「静默通过」的非法源码开始报错，属
> `change-control.md` §1 的「语言可见行为」，按 L2 走：ADR-0015 已转
> `Accepted`。
>
> **口径修正（同日，用户质疑后实测，两轮）**：
> 1. 初版把「寄存器 + 全部保留字」一起拒。实测证明助记符、伪指令、
>    `far`/`short`、`rep`/`lock` 当标签**完全可引用**（`90 EB FD`），
>    没有冲突，已按 ADR-0015 v0.2 收窄为「操作数位置被优先吃掉的名字」。
> 2. 局部标签同样豁免：`base: nop` + `.ax: nop` + `jmp .ax` 实测
>    `90 90 EB FD`（NASM 3.02 同），`.ax` 没被吃掉，不在拒绝范围。

## 目标

`<名字>:` 不再无条件当标签定义：名字在**操作数位置会被优先解释成别的
东西**时报错，诊断带源位置。可判定标准：

1. 15 条非法写法报错，文案区分两类（`is a register` /
   `is a size specifier`）；
2. 正常标签、局部标签、助记符/伪指令/修饰词/前缀词名标签行为零变化；
3. `cs: xlatb` 由「编出 `D7`（丢 CS 段超越）」变为报错，指向 `cs`。

| 源码（`bits 16`） | 改动前 | 改动后 |
| --- | --- | --- |
| `ax: nop` | 编出 `90`，且 `jmp ax` 实为 `FF E0` | `label name 'ax' is a register` |
| `al: nop` | 编出 `90` | 同上（`al`） |
| `es: nop` | 编出 `90` | `label name 'es' is a register` |
| `cs: nop` | 编出 `90` | `label name 'cs' is a register` |
| `ss: nop` / `ds: nop` | 编出 `90` | 同上 |
| `xmm0: nop` | 编出 `90` | `label name 'xmm0' is a register` |
| `rax: nop` | 编出 `90` | `label name 'rax' is a register` |
| `st: nop` | 编出 `90` | `label name 'st' is a register` |
| `byte: nop` | 编出 `90` | `label name 'byte' is a size specifier` |
| `word: nop` | 编出 `90` | 同上（`word`） |
| `dword: nop` / `qword: nop` / `tword: nop` | 编出 `90` | 同上 |
| `AX: nop` | 编出 `90`，且 `jmp AX` 实为 `FF E0` | `label name 'AX' is a register`（判定不分大小写） |

不改变的（逐条要有断言）：

| 写法 | 期望 | 说明 |
| --- | --- | --- |
| `start: nop` | `90` | 普通标签 |
| `start: nop` + `.loop: jmp .loop` | `90 EB FE` | 局部标签 |
| `mov: nop` + `jmp mov` | `90 EB FD` | **助记符可以当标签**，且可引用 |
| `org: nop` + `jmp org` | `90 EB FD` | 伪指令同理 |
| `bits: nop` + `jmp bits` | `90 EB FD` | 同上 |
| `far: nop` + `jmp far` | `90 EB FD` | 修饰词同理 |
| `short: nop` + `jmp short` | `90 EB FD` | 同上 |
| `rep: nop` + `jmp rep` | `90 EB FD` | 前缀词同理 |
| `base: nop` + `.ax: nop` + `jmp .ax` | `90 90 EB FD` | **局部标签豁免**：`.ax` 是另一个记号，没被吃掉，NASM 3.02 同样接受 |
| `cs xlatb` | `2E D7` | 段前缀词（ADR-0013）不受影响 |
| `mov ax, cs:[si]` | `2E 8B 04` | 方括号内 `cs:` 走 `parse_mem`，与标签判定无关 |

## 依据

- `.ai/bug-log.md` BUG-018 及其两段追记（2026-11-18T09:52 / 10:20）：
  问题 (a) 为「非法输入被静默接受」，问题 (b) 已由 ADR-0013 解决。
- NASM 3.02 实测（2026-11-18）：`ax:`/`cs:`/`bits:`/`far:`/`rep:` 全部
  报错，`mov:` **接受**（exit 0）。
- tatum 实测（2026-11-18，本轮为定口径重做）：把 30 余个保留词逐个定义
  成标签再 `jmp` 回引，分成两组——
  - **引不到**：`ax`（`90 FF E0`，编成间接跳寄存器）、`cs`/`es`/`xmm0`/`st`
    （`must be an immediate operand`）、`rax`（`64-bit operand is not
    available in 16-bit mode`）、`byte`/`word`/`dword`/`qword`/`tword`
    （`size prefix requires a memory operand`）；
  - **引得到**：`mov`、`org`/`section`/`bits`/`cpu`/`align`/`global`/
    `extern`/`float`/`double`/`db`–`dq`/`resb`/`segment`、
    `far`/`near`/`short`/`strict`/`rel`、`rep`/`lock`——全部 `90 EB FD`；
    局部标签 `.ax` 也在此列（`90 90 EB FD`，NASM 同）。
- `docs/adr/0015-label-name-reserved-words.md` v0.2 决策 D1–D5（判据：
  「名字在操作数位置是否被优先吃掉」，不是「是否出现在某张清单里」）。

## 变更级别与理由

**L2**：语言可见行为变化（此前接受的输入开始报错），并新增两条诊断
文案。

**不做的事**：不改段超越语法；不为 `st` 造寄存器表项；**不拒绝助记符、
伪指令、修饰词、前缀词**（实测无冲突）；不动 `#local` 生成的新鲜名
（`..@N.name:` 只由宏系统产生，见 §9.1）。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `src/lang_asm.c`
     - 新增 `label_name_operand_word(const char *name, int *is_reg)`：
       `reg_lookup(name) != NULL` → 寄存器类；`width_prefix(name) != 0`
       → 宽度词类；`strcasecmp(name, "st") == 0` → 寄存器类。其余返回
       false。**不复用** `prefix_kind` / `is_data_directive` /
       `is_res_directive`，也不需要那 13 项静态表——v0.1 方案里为此准备的
       前置声明一并省掉。
     - `asm_labels()` 的**顶层** `name:` 定义点在 `lang_symtab_define`
       之前调用校验，失败即 `*ok = false` 返回；两趟都判。`.name:` 局部
       标签豁免（操作数位置的 `.name` 是另一记号，实测可引用）。
   - `tests/unit/test_lang_asm.c`：15 负例 + 11 正例（见测试计划）。
   - 文档：`syntax-v0.1.md` §9.1 加一条规则与判据、`keywords.md` 的
     保留字说明。

2. **取向（为什么这样切）**
   - **校验点在 `asm_labels`，不放进符号表**：符号表只认「名字 → 地址」，
     不知道寄存器与宽度词；把语言规则塞进去会让它依赖汇编器的表
     （ADR-0015 §3(D)）。
   - **判据取「操作数位置的解析优先级」**：这是唯一有客观证据的分界线
     ——引不到 = 名字被吃成寄存器/宽度词；引得到 = 只有语句位置有含义。
     v0.1 按「是不是保留字」切，把三十来个可正常引用的名字误伤。
   - **局部标签豁免**：`.ax` 与 `ax` 是两个不同记号，`jmp .ax` 实测落在
     局部标签上（`90 90 EB FD`，NASM 同），按上一条判据不该拒。
   - **两条文案而不是一条**：`ax:` 与 `byte:` 是两类错误（寄存器 vs
     尺寸前缀），分开报能直接告诉使用者改什么。
   - **两趟都判**：第二趟若放行会拿着未定义的符号继续编，产生连带诊断。

3. **兼容性与影响面**
   - 仓内自查（2026-11-18）：`tests/**/*.tasm`、`temp/bios8086` 中
     **没有**以寄存器名/宽度词开头的标签定义，既有 Golden 与对拍矩阵
     不受影响。
   - 移植器侧：`masm2tatum.py` 已把 `XLAT CS:表` 直译成 `cs xlatb`
     （TC-013），不再产生 `cs:` 形态。
   - 诊断面：新增两条文案，均带源位置（INV-06）。
   - `#local` 生成的新鲜名 `..@N.name:` 不经过用户命名空间，不校验。

4. **被否决的方案与理由**（细节见 ADR-0015 §3）
   - 拒绝全部保留字与助记符（v0.1 口径）：实测这些标签可达，无收益。
   - 只拒段寄存器：`ax:`（`FF E0`）/`byte:` 同样静默不可达。
   - 把 `cs:` 特判成段前缀：违反 ADR-0009 §2，且一件事两种写法。
   - 在符号表里校验：符号表不认寄存器概念。
   - 只校验第一趟：会产生连带诊断。
   - 完全不校验：`jmp ax` 的静默错码无法靠文档消除。

5. **验证方式**
   - 期望值来源：本轮实测表（引不到 / 引得到两组）+ NASM 3.02 对照。
   - 红阶段：15 条负例在改动前失败（「该报错却成功」）。
   - 绿阶段：`test_lang_asm` 全绿；10 条正例字节不变。
   - 文案与列号逐条断言（取标签记号）。
   - 完整 Debug/Release ctest；四道文档门禁。

## 允许改动的文件（白名单）

- `src/lang_asm.c`（`asm_labels` + 谓词）
- `tests/unit/test_lang_asm.c`
- `docs/syntax-v0.1.md` §9.1、`docs/keywords.md`
- `docs/03-requirements.md`、`docs/07-traceability.md`、
  `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`
- `.ai/bug-log.md`（BUG-018 状态）

## 明确禁止

- 不拒绝助记符、伪指令、`far`/`near`/`short`/`strict`/`rel`、
  `rep` 族与 `lock` 当标签（实测无冲突，须有正例锁死）。
- 不改段超越/段前缀词的语法与语义。
- 不动 `#local` 新鲜名（`..@N.`）的定义路径。
- 不在符号表层做这项校验。

## 测试计划（先于实现填写）

- 负例（`bits 16`，逐条断言文案与列号）：
  - 寄存器类 9 条：`ax:`/`al:`/`es:`/`cs:`/`ss:`/`ds:`/`xmm0:`/`rax:`/
    `st:`；
  - 宽度词类 5 条：`byte:`/`word:`/`dword:`/`qword:`/`tword:`；
  - 大小写 1 条：`AX:`（文案回显 `'AX'`）。
- 正例（11 条，断言字节）：普通标签（`90`）、局部标签（`90 EB FE`）、
  `base: nop` + `.ax: nop` + `jmp .ax`（`90 90 EB FD`）、
  `mov:`/`org:`/`bits:`/`far:`/`short:`/`rep:` 六条 + `jmp <名>`
  （均 `90 EB FD`）、`cs xlatb`（`2E D7`）、`mov ax, cs:[si]`（`2E 8B 04`）。
- 红阶段预期：15 条负例全红（改动前静默编出字节）。

## 验收

- [x] 红阶段：15 条负例在改动前失败，原因与预期一致
- [x] 绿阶段：`test_lang_asm` 全绿（15 负 + 13 正）
- [x] 文案与位置断言逐条对齐（`is a register` / `is a size specifier`）
- [x] 正例里 6 个「保留字名标签」与局部 `.ax:` 仍可定义并 `jmp` 引用
- [x] 既有 Golden、`nasm_diff_8086`、`iced_check_8086` 零变化
- [x] 完整 Debug 与 Release ctest 全通过
- [x] 四道文档门禁通过；受控文档一轮 `+0.1`
- [x] BUG-018 台账 `(a)` 标「已修复」并回填提交号
- [x] 提交（`fix(lang-asm): TC-014/TC-015 ...`）——已提交

## 需要同步的文档

- `docs/syntax-v0.1.md` §9.1（一次说全标签名法：标识符字符集；点语法只有
  `.name:` 局部标签且需前置非局部标签；顶层裸名不得是寄存器或宽度词，
  附判据——这类名字在**操作数位置**会被优先解释成寄存器/尺寸前缀，定义
  出来也永远引用不到；助记符、伪指令、修饰词、前缀词不受限；寄存器判定
  不分大小写，符号本身区分大小写）
- `docs/keywords.md`（注明「操作数位置被优先吃掉的名字不得用作标签名」，
  不要把整张保留字清单都标成不可用）
- `docs/03-requirements.md` / `07-traceability.md`（若需要新增 FR）
- `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`
- `.ai/bug-log.md`（BUG-018 状态）

## 实际改动 / 偏离项（完成后填写）

- **实际改动**
  - `src/lang_asm.c`
    - 新增 `label_name_operand_word(const char *name)`（返回 1 = 寄存器、
      2 = 尺寸前缀词、0 = 都不是）：`strcasecmp(name, "st")` → 1，
      `reg_lookup(name)` 命中 → 1，`width_prefix(name)` 命中 → 2。
      在 `asm_labels` 之前加了前置声明（两个被复用的函数定义在文件后半）。
    - `asm_labels` 的顶层 `name:` 分支：算出 `fresh` 之后、`pass == 1`
      判断之前校验裸名，命中即 `diag_error_at` + `*ok = false` 返回。
      两趟都判；`.name:` 分支完全不碰。
  - `tests/unit/test_lang_asm.c`：新增「标签名不得是寄存器或宽度词」小节
    ——15 条负例（9 个寄存器名 + `AX` 大小写 + 5 个宽度词，逐条断言文案）、
    13 条正例（普通/局部标签、六个语句级关键字标签 + `jmp` 引用、
    `_cs`/`st0` 整名匹配、`.ax`/`.loop` 局部豁免、`cs xlatb`、
    `mov ax, cs:[si]`）。
  - 文档：`docs/syntax-v0.1.md` §9.1 新增「名字形态」「顶层不得是寄存器或
    宽度词（含理由与放行清单）」「局部标签豁免」三条；ADR-0015 转
    `Accepted`；BUG-018 追加处置追记。
- **偏离项**
  1. **没有改 `docs/keywords.md`**（卡里列了）：该文件是**宏语言**参考
     （M6，`%define`/`%assign` 那一层），全文不含汇编器的标签、助记符与
     保留字规则，把标签名规则塞进去会放错位置。规则只落
     `syntax-v0.1.md` §9.1。
  2. **正例 13 条而不是 11 条**：多出 `_cs:` 与 `st0:` 两条，用来锁住
     「保留词按整名匹配、不做前缀判定」——它们是这次判据的设计边界的
     直接证据，顺手补上。ADR-0015 §5 的计数已同步。
  3. **没有新增 FR**：本条是缺陷修复（BUG-018a），`docs/03-requirements.md`
     里没有对应条目，也未把「标签名校验」提升为需求；追踪矩阵不动。
- **口径修正记录（同日两轮，均写入 ADR-0015 与卡内状态说明）**
  1. 用户质疑「cs/ax 做标签为什么不允许，现在不冲突啊」→ 实测 30 余个
     保留词，只有寄存器与宽度词引不到，助记符/伪指令/修饰词/前缀词全部
     可引用（`90 EB FD`），初版「拒绝全部保留字」作废。
  2. 局部标签 `.ax:` 也引得到（`90 90 EB FD`，NASM 同），从负例挪进正例，
     校验只覆盖顶层裸名。
- **遗留**
  - `fs`/`gs` 尚未登记为段寄存器，因此 `fs:`/`gs:` 目前**可用且可引用**
    （实测 `fs: nop` + `jmp fs` → `90 EB FD`）。一旦 16 位边角把
    `fs`/`gs` 加进 `regs.dat`，`reg_lookup` 命中即自动落进拒绝集合，
    校验点不必再改——但那一次属破坏性变更，要在那张卡里显式说明。
