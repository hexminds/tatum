---
card_id: TC-327
title: MASM 可重定义等价与匿名标号
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-11
confirmed: 2026-12-11
related_adr: [ADR-0231, ADR-0217]
related_inv: [INV-01, INV-03, INV-06]
---

# TC-327 MASM `name = expr` 与 `@@`/`@F`/`@B`

## 目标

- `name = expr`：MASM 的可重定义数值等价。同一名字可多次赋值，
  表达式在**该语句处**求值，后向引用报 `AS012`。
- `@@:` 匿名标号与 `@F`（下一个）/`@B`（上一个）引用：按源序解析，
  同一名字可重复出现任意次。
- 两者都只在 `--syntax masm` 下生效，其它方言行为不变。

## 依据

- ADR-0231 D2（B2）、D5（匿名标号重写）
- 实测（2026-12-11）：`foo = 5` 报 `EX046`；`@@:` + `jmp @f` 报
  `AS012 undefined symbol '@f'`。

## 变更级别与理由

L2：新增语言可见语法与语义（可重定义等价、匿名标号），按
`change-control.md` §1 需 `Accepted` ADR 与 `Confirmed` 任务卡。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/lang_asm_directive.c`：`asm_directive_stmt()` 在 `masm_processor`
  之后识别 `IDENT` + `=` 标点，调用新 `masm_assign()`。
- `src/lang_asm_symbol.c`：`masm_assign()`（解析 `body+2` 起的表达式，
  `asm_eval` 求绝对常量，`asm_equ_set` 写入）。
- `src/lang_asm.c`：新增 `masm_rewrite_anon()`，在 `lang_asm_assemble`
  进入两趟之前遍历 IR 语句表，把 `@@` 改名、`@F`/`@B` 换成对应名字。
- `tests/unit/test_lang_asm.c`：MASM 块新增用例。

### 2. 取向

- **`=`**：直接复用 `asm_equ_set()` 的「有则覆盖」语义，因此可重定义
  天然成立；求值用 `asm_eval(..., REF_ACC_ADDR)`，与 `EQU` 同口径
  （不允许前向引用）。不复用 `asm_equ()`，因为它的入口偏移是
  `body + 2`（`name equ expr`），而 `=` 是 `body + 2`（`name = expr`）
  ——两者相同，但语义不同，独立函数便于以后给 `=` 加限制。
- **`@@`**：一次 IR 遍历，维护计数器 `n`；遇到 `@@` 标签把它改名为
  `@@0001` 形式的唯一名并递增；遇到 `@F` 改名为 `@@(n+1)`、`@B` 改为
  `@@n`（`n == 0` 时报 `AS012`）。唯一名用 `@@` + 4 位十进制，与用户
  标识符不可能撞（MASM 标识符不允许以 `@@` 开头后接数字？实际允许，
  因此再加一个不可能出现在源里的前缀 `@@~`）。
- 重写只改 `LangTok.text`（驻留进 pool），不动行号列号，诊断仍指向
  原始位置。

### 3. 兼容性与影响面

- `=` 与 `@@` 只在 `a->masm` 生效；NASM/tatum/asm86 零变化。
- `@@` 重写对所有 MASM 源生效，但只有出现 `@@` 的源会变；不含 `@@`
  的源语句表逐字不变。
- 用户写的 `@@0001` 与生成名冲突：用 `@@~N` 前缀规避。

### 4. 被否决的方案与理由

- 在词法层把 `@@` 直接编号：词法不知道宏展开后的顺序，且 `%include`
  的文件边界会让编号跨文件漂移。
- 用相位表推迟 `@F` 解析：`@F` 的目标在源序上确定，推迟只会让
  `AS012` 的报告位置变远。
- 把 `=` 做成预处理期文本宏：值依赖 `$` 与段偏移，预处理期不可求。

### 5. 验证方式

- `test_lang_asm`（MASM 块）：
  1. `X = 5` / `MOV AX,X` / `X = 7` / `MOV AX,X` → `B8 05 00 B8 07 00`。
  2. `X = Y`（`Y` 未定义）→ `AS012`。
  3. `@@: NOP` / `JMP @F` / `@@: NOP` → 两处跳转各自指向正确的下一个
     `@@`；`@B` 反向同理；首个 `@@` 之前的 `@B` → `AS012`。
  4. `@@` 重复 3 次，交叉 `@F`/`@B`。
- 全量 Debug/Release ctest 与五项门禁。

## 白名单

- `src/lang_asm_directive.c`、`src/lang_asm_symbol.c`、`src/lang_asm.c`
- `src/lang_asm_internal.h`（新函数声明）
- `tests/unit/test_lang_asm.c`
- `docs/syntax-v0.1.md` §9.5.4、`docs/keywords.md`（若涉及保留字）、
  `docs/adr/README.md`、`docs/07-traceability.md`、
  `docs/development-status.md`、`docs/development-log.md`
- `.ai/sessions/`、本卡

## 明确禁止

- 不得让 `=` 覆盖已定义的**标签**或 `EQU` 常量（同名冲突仍报既有
  重复定义诊断）。
- 不得改 `@@` 之外的 `@` 标识符（`@data`、`@code` 等）。
- 通用禁止项见 `AGENTS.md` §8。

## 风险

- **两趟一致性**：`=` 在第二趟重新求值并覆盖，若表达式含 `$`，两趟
  值不同——MASM 的 `=` 允许 `$`（当前偏移），第二趟覆盖正是想要的结果；
  但若第一趟用它决定编码长度、第二趟值变化会导致长度不一致。用
  「`X = $` 后跟一条指令」的用例钉住并记录口径。
- **`@F` 越界**：最后一个 `@@` 之后的 `@F` 必须报错而不是指向 0。

## DoD

- [x] 先写失败测试并记录命令与现象
- [x] `=` 与 `@@`/`@F`/`@B` 实现并有正负用例
- [x] 其它方言零回归
- [x] 全量 Debug/Release ctest 与五项门禁通过
- [x] 文档、追踪、状态、交接同步
- [ ] 未提交改动等待授权

## 实际改动 / 偏离项

- 实现：`masm_assign()`（`lang_asm_symbol.c`）复用 `asm_equ_set()` 的
  覆盖语义；`masm_rewrite_anon()`（`lang_asm.c`）在进入两趟前改写
  `@@`/`@F`/`@B`；`LangTokVec` 增加 `masm` 标记，`lang_parse()` 据此
  不再把 `name = expr` 当赋值语句。
- 偏离：`lang_asm_assemble()` 的 `ir` 参数由 `const LangIr *` 改为
  `LangIr *`（白名单外，调用方都持有非 const 对象）。未做 `$` 参与
  `=` 的两趟一致性专项用例，登记为复审触发。
- 验证：`test_lang_asm` 14651 → 14737；Debug/Release ctest 308/308。
