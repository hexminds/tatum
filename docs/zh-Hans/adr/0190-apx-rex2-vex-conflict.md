---
title: APX 批次十七：`{rex2}` 与 `{vex}`/`{evex}`/`{nf}` 的冲突诊断（关闭留白）
adr_id: ADR-0190
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0190 APX 批次十七：`{rex2}` 与 `{vex}`/`{evex}`/`{nf}` 的冲突诊断（关闭留白）

- **状态**：Accepted（2026-12-02 用户要求「执行吧」；范围 = 本 ADR D1–D4 与 TC-253；
  取代 ADR-0183 D5、ADR-0185 D5、ADR-0187 D4、
  ADR-0188 D4 中的「`{rex2}` 与 `{vex}`/`{evex}` 组合」留白项）
- **日期**：2026-12-02
- **影响范围（确认后）**：`src/lang_asm.c`、
  `src/diag_codes.def`（`docs/diagnostics.md` 重新生成）、`tests/`、
  `docs/`；**不改** `tools/insns.dat`、`tools/regs.dat` 与任何生成表
- **相关**：ADR-0177 D3（`{rex2}` 与 `{evex}`/`{nf}` 互斥）、
  ADR-0143（`{vex}`）、ADR-0174（`{evex}`/`{nf}`）、
  ADR-0183 D5、ADR-0185 D5、ADR-0187 D4、
  ADR-0188 D4、ADR-0115（为什么接受面差异要逐条登记）

## 1. 背景与问题

`{rex2}` 与 `{vex}`/`{evex}`/`{nf}` 都是语句级编码选择装饰符，
语义上互斥：REX2 是 APX 的传统形式前缀，
VEX/EVEX 是另一套编码前缀，同一条指令不能同时走两条路径。
但当前实现把冲突检查分散在两个位置，且判定顺序不一致，导致同一类错误按写法落到不同诊断：

| 源码（`bits 64`，`--syntax nasm`） | 改动前 | 应有 |
| --- | --- | --- |
| `{rex2} {vex} add eax, ebx` | `AS259`（没有 VEX 形式） | `AS268` 冲突 |
| `{rex2} {vex} add rax, rbx` | `AS259` | `AS268` 冲突 |
| `{vex} {rex2} add rax, rbx` | `AS259` | `AS268` 冲突 |
| `{vex} vaddps {rex2} xmm0, xmm1, xmm2` | `AS267`（没有 REX2 形式） | `AS268` 冲突 |
| `{evex} {rex2} add rax, rbx` | `AS268`（文案只提 `{evex}`/`{nf}`） | `AS268` 冲突 |
| `{rex2} {nf} add rax, rbx` | `AS268` | `AS268` 冲突 |

`AS259` 与 `AS267` 描述的是「本助记符没有对应编码形式」，
与用户真正写错的地方（两个前缀互斥）无关；
`{vex}` 的缺失还让 `AS268` 的文案只覆盖了一半装饰符。
ADR-0183/0185/0187/0188 的留白清单把这一组合记作「另开 ADR/TC」，一直没有收口。

## 2. 取证

**NASM 3.02（`-f bin`，`bits 64`）
** 对上述六种写法全部报
`instruction has conflicting prefixes`（另有针对缺形式的第二条错误，但第一条已定性为冲突）。

**改动前本仓实测**（`tatum --syntax nasm`，`bits 64`）即 §1 的表：
三条 `AS259`、一条 `AS267`、两条 `AS268`（文案缺 `{vex}`）。

由此确认两点：

1. 冲突是**装饰符之间**的关系，
   不依赖助记符有没有某种形式——所以判定必须先于「有没有 VEX/REX2 形式」的形式检查；
2. `{vex}` 既可写在语句头，
   也可由语句头通道之外的位置出现（例如 `vaddps {rex2}` 的 `{rex2}` 在助记符之后，
   由操作数解析阶段记录），只有等操作数解析完成，两个标志才都可靠。

## 3. 决策

**D1 — 冲突检查前移到操作数解析之后、指令分派之前。
** `encode_insn()` 在 `parse_operands()` 返回后统一判定：

```
if (enc_rex2 && (force_vex || enc_evex)) -> AS268, 拒收
```

`{nf}` 已隐含 `enc_evex`，无需单独判断。这样语句头写法与助记符后写法（`add {rex2} …`、
`vaddps {rex2} …`）共用同一条路径，
`{rex2}` 的顺序（`{vex} {rex2}` 或 `{rex2} {vex}`）也不影响结果。

**D2 — 删除 `enc_insn_db()` 里的旧 AS268 分支。** 冲突已由 D1 拦下，
内层分支不可达；保留它会让两处判定口径再次分叉。`enc_insn_db()` 的 `{rex2}` 块只保留「仅 64 位」
「要求 R2OK 同操作数形式」「APX 能力」三项。

**D3 — `AS268` 文案补齐 `{vex}`。** 由
`'{rex2}' cannot be combined with '{evex}' or '{nf}'`
改为 `'{rex2}' cannot be combined with '{vex}', '{evex}' or '{nf}'`；
`src/diag_codes.def` 的描述同步为「`{rex2}` 不能与 `{vex}`、
`{evex}` 或 `{nf}` 同时使用」，`docs/diagnostics.md` 重新生成。

**D4 — 关闭留白。** ADR-0183 D5、ADR-0185 D5、ADR-0187 D4、
ADR-0188 D4 中的「`{rex2}` 与 `{vex}`/`{evex}` 组合」
由本 ADR 取代：它不是待实现的接受面，而是一条**永久冲突**规则。
`syntax-v0.1.md` §9.7 与 `design-insn-tables.md` 的留白清单同步改写。

## 4. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 在 `enc_insn_db()` 顶部加统一检查，保留现有结构 | 覆盖不到手写编码器与字符串指令路径；`enc_insn_db()` 只在数据库分派里被调用，冲突判定会随指令实现方式漏判。 |
| 只在语句头前缀循环里判定 | 助记符之后的 `{rex2}`（`add {rex2} …`）在操作数解析阶段才记录，语句头阶段无法看到，`{vex} vaddps {rex2} …` 会漏判。 |
| 让 `{rex2}` 与 `{vex}` 组合落到「缺形式」诊断（`AS259`/`AS267`） | 诊断指向错误位置；两项都是合法装饰符，用户写错的是组合而不是形式，违反 INV-06 的「诊断要指向真实原因」精神。 |
| 接受该组合并自行选一种前缀 | 没有架构依据；两条编码路径语义不同，静默择一会产出用户没要的字节（违反「不静默」口径）。 |
| 保留 `{evex}`/`{nf}` 的旧文案，只对新路径补 `{vex}` | 同一码在不同路径下文案不同，INV-01 无法收口；`AS268` 的用户可见文案应只有一份。 |

## 5. 后果

**正面**

- 六种写法统一报 `AS268`，诊断指向「装饰符冲突」而不是「缺形式」；
- 判定点从「数据库分派内部」前移到「分派之前」，
  覆盖全部指令实现路径（数据库、手写、字符串指令）；
- 旧 ADR 的四条留白一次收口，
  `syntax` / `design` / `status` 的口径与实现一致；
- 无生成表、无数据行、无编码字节变化，回归面只在诊断分支。

**负面**

- `AS268` 的文案与 `diagnostics.md` 变化属于用户可见接口变更，
  需要同步 Golden 与文档（本批已做）；
- 依赖操作数解析的副作用标志（`enc_rex2`/`enc_evex`）做判定，
  后续若把装饰符解析移出 `parse_operands()`，需要重新确认判定点；
- 冲突判定先于「`{rex2}` 仅 64 位」检查：
  `bits 32` 下同时写 `{rex2} {vex}` 现在报 `AS268` 而不是 `AS270`，
  这是刻意的（冲突更根本）。

## 6. 复审触发条件

- 装饰符解析从 `parse_operands()` 移出或改为预先扫描；
- NASM / SDM 后续版本允许 REX2 与 VEX/EVEX 在一条指令上共存；
- `AS268` 被赋予新的冲突对象（例如 `{xop}`）或文案需要再扩展；
- 出现需要区分配置「冲突」与「缺形式」的调用方。

## 7. 依据

- 现状：`src/lang_asm.c` 的 `encode_insn()`（操作数解析后）
  与 `enc_insn_db()`（原 AS268 分支）；`src/diag_codes.def` 的 AS268。
- 取证：NASM 3.02 `-f bin`（`temp/tc253/*.asm`，不入库）
  对六种写法均报 `instruction has conflicting prefixes`；改动前本仓诊断见 §1 表。
- 关闭对象：ADR-0183 D5、ADR-0185 D5、ADR-0187 D4、ADR-0188 D4。
