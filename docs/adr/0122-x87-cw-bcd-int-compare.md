---
title: x87 控制字与 BCD/整数比较族（含 WAIT 前缀序与 m80 类型词）
adr_id: ADR-0122
version: 1.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# ADR-0122 x87 控制字与 BCD/整数比较族（含 WAIT 前缀序与 m80 类型词）

- **状态**：Accepted（2026-11-30T10:12:00+08:00，用户在选项卡片上选定
  「批准完整方案」，即批准 D1–D6 与 TC-170 实施）
- **日期**：2026-11-30
- **影响范围**：`tools/insns.dat`（7 行数据）、`tools/xref_access.dat`
  （5 条访存分类）、`tools/gen_insn_tables.py`（新增类型词 `m80` 与 x87
  白名单）、`src/lang_asm.c`（WAIT 前缀序修补）、`src/lang_insn_tables.h`
  （生成物）、`tests/compare_nasm/nasm_syntax_matrix.py`、
  `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
  `docs/syntax-v0.1.md`、`docs/design-insn-tables.md`
- **相关**：ADR-0115（覆盖审计，报告 §候选缺口列出 `fstcw`/`fbld`/`fbstp`/
  `ficom` 四条）、ADR-0121（上一批 PCLMUL 别名）、ADR-0054（取证层级）、
  ADR-0074 D3（NASM 逐字节判据口径）

## 1. 背景与问题

TC-163 审计报告把 4 个 x87 助记符列为候选。只读探针（`temp/probe`）
得到两组事实：

**① 缺的是形式，不是语义。** NASM 与 SDM 一致，编码全在既有 `X87` 规格内：

| 源码 | NASM 3.02 字节 | tatum |
| --- | --- | --- |
| `fstcw word [rax]` | `9b d9 38` | `AS121 unsupported instruction 'fstcw'` |
| `fstcw [eax]` | `9b 67 d9 38` | 同上 |
| `fbld tword [eax]` / `fbld [eax]` | `67 df 20` | 同上 |
| `fbstp tword [rax]` / `fbstp [eax]` | `df 30` / `67 df 30` | 同上 |
| `ficom word [eax]` | `67 de 10` | 同上 |
| `ficom dword [eax]` | `67 da 10` | 同上 |
| `ficomp word [eax]` | `67 de 18` | 同上 |
| `ficomp dword [eax]` | `67 da 18` | 同上 |

**② 两个连带发现，都不是「加数据行」能覆盖的。**

- **宽度缺省口径**：tatum 在「唯一宽度」时**已经**接受无尺寸内存
  （`fnstcw [eax]`=`67 d9 38`、`fldcw [eax]`、`movss xmm0, [eax]`、
  `sgdt [eax]` 都与 NASM 逐字节相同），只在**多个宽度并存**时要求显式
  宽度（`fld [eax]`、`fiadd [eax]` 报 `AS119`）。但类型词表里 `m80`
  只有 `m80!`（必须写宽度）一种，`m16` 有 `m16`/`m16!` 两种——于是
  `fbld [eax]` 会因「必须写 tword」被拒，即使 `fbld` 只有 80 位一个形式。
  这与 `fstcw`/`fnstcw` 的既有口径自相矛盾。
- **WAIT 前缀序**：`fstsw word [eax]` 实测 tatum 发 `67 9B DD 38`，
  NASM 发 `9B 67 DD 38`。`9B`（FWAIT）是**独立指令**，必须排在
  地址尺寸前缀之前；tatum 在语句级先发 `0x67`、再让指令体发 `9B`，
  顺序反了。既有用例全用 `[rax]`/`[bx]`（无 `67`），所以这个偏差
  一直没被矩阵抓到。本批新增的 `fstcw [eax]` 会直接踩中它。

判定四条候选是**遗漏而非有意偏离**：SDM 的 `FSTCW`/`FBLD`/`FBSTP`/
`FICOM`/`FICOMP` 都是 `D9 /7`、`DF /4`、`DF /6`、`DE|DA /2`、`DE|DA /3`
的规则形式；`fnstcw`（`D9 /7` 无 WAIT）、`fld m80!`、`fiadd m16!/m32!`
都已在表内，缺的是同一族里被漏掉的行。

`fstcw` 是 C 编译器在 `fnstcw` + `fldcw` 舍入模式切换路径上的标准出口
（`_control87` 的实现），缺了在需要改舍入模式的代码上必撞 `AS121`。

## 2. 决策

- **D1 补 7 行数据**（`tools/insns.dat` 的 x87 段）：

  ```
  fstcw     m16    X87.WAIT.D9:7/m  -
  ficom     m16!   X87.DE:2/m       -
  ficom     m32!   X87.DA:2/m       -
  ficomp    m16!   X87.DE:3/m       -
  ficomp    m32!   X87.DA:3/m       -
  fbld      m80    X87.DF:4/m       -
  fbstp     m80    X87.DF:6/m       -
  ```

  `fstcw` 用 `m16`（非 `!`）：与 `fstsw m16`、`fnstcw m16` 一致，
  宽度唯一可以不写前缀。`ficom`/`ficomp` 用 `m16!`/`m32!`：两个宽度并存，
  按现行口径要求显式尺寸。`fbld`/`fbstp` 用新的 `m80`（见 D2）。
  落点按既有分组：`fstcw` 紧随 `fnstcw`；`ficom`/`ficomp` 紧随
  `fidivr`（整数族末尾）；`fbld`/`fbstp` 紧随 `fistp`（装载/存储组）。
- **D2 新增类型词 `m80`（宽度可省略）**，与 `m16`/`m16!` 的既有分工同构：
  生成器类型词表加 `"m80"`（`K_VPATH`, `F_MEM_ONLY`, `mem_w = 10`,
  `H_TWORD`，**不带** `F_MEM_REQ`），`X87_MEM_TYPES` 白名单加 `m80`。
  类型词 84 → **85**。否决「用 `m80!` 加数据行」：那会让
  `fbld [eax]` 永远报 `AS119`，与 `fnstcw [eax]` 已能工作的口径冲突，
  也会把 NASM 能编的写法留成审计候选。
- **D3 修 WAIT 前缀序（BUG-032）**：`emit_x87_form()` 发出的 `9B` 改为
  在语句级前缀组（`rep`/`lock`、段超越、`0x67`）**之前**发射。实现取
  「剥离首字节」式：`dispatch_insn()` 产出 `tmp` 后，若首字节是 `0x9B`
  就先发它，再从 `tmp.data + 1` 拼装；`body_shift` 在拼装前按新的
  `b->len` 计算，重定位与 RIP 回填偏移随整体平移，不额外改。
  无前缀时字节不变（`9B` 本来就在最前），有前缀时与 NASM 一致
  （`9B 67 …`）。`fwait`/`finit`/`fstsw ax` 等既有 FIXED 形式不受影响。
- **D4 访存分类**：新增 `fstcw w`、`ficom r`、`ficomp r`、`fbld r`、
  `fbstp w`（与 `fnstcw w`、`fiadd r`、`fstp w` 同口径）。
- **D5 判据**：
  - 矩阵加 8 条：`fstcw word [rax]`、`fstcw [eax]`（验 9B 在 67 之前）、
    `fstsw word [eax]`（同一修补的回归点）、`fbld [eax]`、`fbstp [eax]`、
    `ficom word [eax]`、`ficom dword [eax]`、`ficomp dword [eax]`。
  - 单测：7 行编码正例（含三模式与显式/省略宽度两路）、`ficom [eax]`
    与 `fiadd [eax]` 仍报 `AS119`（多宽度必须显式）、`fbl` 别名拒绝、
    `lang_is_mnemonic` 正反例。
  - 反汇编往返：`fbld`/`fbstp` 渲染 `tword`、`ficom`/`ficomp` 渲染
    `word`/`dword`、`fstcw` 仍被拆成 `fwait` + `fnstcw`（与 `fstsw`
    同口径，`9B D9 38` 不合成一条 `fstcw`）。
- **D6 明确不跟随 NASM 的 x87 缺省宽度**：`ficom [eax]`、`fiadd [eax]`、
  `fld [eax]` 这类**多宽度**写法，NASM 静默取 32 位，tatum 继续报
  `AS119`。这是登记的有意偏离（显式尺寸可读性优先），本批不改；
  `ficom [eax]` 因此会留在审计候选里，ADR-0115 的候选数只减 3。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 用 `m80!` 而不加 `m80` 类型词 | 只解决「有这条指令」，`fbld [eax]`/`fbstp [eax]` 仍被拒，与 `fnstcw [eax]` 能工作的事实矛盾，审计候选不减 |
| 让所有 x87 内存形式跟随 NASM 的 32 位缺省 | 会把 `fld [eax]` 这类静默编成 dword，正是 `AS119` 想阻止的猜宽度；影响面覆盖整族，需单独 ADR |
| 在 `emit_x87_form()` 内部把 `9B` 提到所有前缀之前 | 函数只写指令体，`0x67` 由语句级发射，函数内无法前移；只能把 `9B` 拆到拼装处 |
| 只改数据行、不修 WAIT 前缀序 | 新增的 `fstcw [eax]` 会编出 `67 9B D9 38`，与 NASM 差字节，属最危险的 `diff` 类偏差 |
| 顺带补 `fisttp` 之外的 x87 全族（`fcmov`、`fxtract` 等） | 那些已在表内；本批只收审计列出的四条 + `ficomp`（同族对称） |

## 4. 后果

**正面**：x87 控制字与 BCD/整数比较族补齐，`_control87` 类代码可用；
类型词表补上 `m80` 与 `m16` 的分工，消除「同族两种宽度口径」的矛盾；
WAIT 前缀序与 NASM 对齐，把一条静默字节差消灭在矩阵里。

**负面**：类型词计数（84→85）、指令形式计数、矩阵用例数、`test_lang_asm`
检查项都要同步；`src/lang_asm.c` 的拼装处多一个「剥首字节」分支，
将来若有别的指令以 `0x9B` 起头需复查（当前只有 x87 WAIT 形式）。
`ficom [eax]` 仍留作候选，审计候选只减 3。

**复审触发**：若将来决定跟随 NASM 的 x87 缺省宽度（D6），`m16!`/`m32!`/
`m80` 三者的 `F_MEM_REQ` 取值需整体重估。

**验收**：8 条矩阵用例逐字节一致；单测正负例通过；反汇编往返一致；
审计报告候选 326→323 且 `--check` 逐字节复现；三判据与
Debug/Release CTest 全绿、构建零 warning。
