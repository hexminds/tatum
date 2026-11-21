---
card_id: TC-092
title: 数据伪指令的 trunc(…) 显式截断构造
level: L2
status: Done
owner: funnyddq
created: 2026-11-21
related_adr: [ADR-0061, ADR-0031]
related_task: [TC-060, TC-091]
related_inv: [INV-04]
---

# TC-092 数据伪指令的 `trunc(…)` 显式截断构造

## 目标

`db`/`dw`/`dd`/`dq` 的数值操作数现在越界报 `AS023` 并拒收（口径见
`syntax` §9.7）。「我确实只要低字节」目前只能写 `db ch & 0xFF`，掩码宽度
要用户按伪指令手写一遍、写错不报错。本卡按 ADR-0061 加一个**操作数级**的
`trunc(<expr>)` 构造：按元素宽度取低位、跳过值域检查，写入字节数不变。

## 依据

- ADR-0061（Accepted，2026-11-21；D1 三条句法、D2 语义、D3 六条边界、
  D4 新码 `AS239`、D5 与 `strict` 的分工、D6 与 `& 0xFF` 同字节）
- `syntax` §9.7 的越界口径（本批前一步已落地，`c9b119b`）
- `parse_operand()` 的 `strict` 修饰词先例（上下文修饰、不占保留字）

## 变更级别与理由

L2：新增语言可见语法（`trunc(...)` 与 `AS239`），按
`process/change-control.md` §1 要 ADR + 任务卡。ADR-0061 已 Accepted。

## 实现要点

1. **`asm_data()` 剥外壳**：切完操作数后，若某操作数满足「首记号是
   `trunc` 标识符 + 次记号是 `(`」，从 `(` 起做括号配平找到 `j`；
   - `j != 末尾` → `AS239`，文案指向 `trunc(expr + n)`；
   - 内部为空或含**顶层逗号** → `AS239`，文案「exactly one operand」；
   - 内部首记号是字符串 → `AS239`，文案「requires a numeric operand」；
   - 否则内部区间走**原有** `merge_local_refs` + `lang_parse_expr_tokens`，
     置 `wrap = true`。
2. **不碰表达式解析器**：`trunc` 不进 `lang_parse_expr_tokens`，
   `db foo(1)` 仍由那里报 `AS013`（回归断言不得放宽）。
3. **`emit_value()` 加 `bool wrap`**：`wrap` 为真时跳过值域检查、直接写低
   `width` 字节；为假时原路径不变。
4. **`emit_data_value()` 加 `bool wrap`**：object 模式 + `expr_has_symbol`
   且 `has_reloc` 为真时报 `AS239`（截断是编译期断言，地址宽度不确定）；
   `bin` 模式的符号有确定值，照常截断。
5. **诊断码**：`src/diag_codes.def` 加 `DIAG_CODE(AS239, error, ...)`，
   跑 `tests/gen_diag_codes.py` 重新生成码表与 `docs/diagnostics.md`
   （438 → 439）。

## 边界（ADR-0061 D3，逐条落测）

| 写法 | 期望 |
| --- | --- |
| `db trunc` | 按普通符号（无括号，不识别为构造） |
| `db trunc(ch) + 1` | `AS239`「must span the whole」 |
| `db trunc()` / `db trunc(a, b)` | `AS239`「exactly one operand」 |
| `db trunc('ab')` | `AS239`「requires a numeric operand」 |
| `db trunc(sym)` + object 模式重定位 | `AS239` |
| `db trunc(trunc(x))` | 合法，等价截一次 |
| `db foo(1)` | 仍 `AS013`（回归） |

## 验收

- 四种宽度 × `trunc(x)` 与 `x & 0xFF` / `& 0xFFFF` / `& 0xFFFFFFFF` 并列同字节；
- 上述七条边界全部有断言（正例走 `asm_ok`、反例走 `asm_fail_msg` 断文案）；
- `test_lang_asm` 全绿（8629 起步），Debug/Release ctest 各 262/262；
- 七道门禁全绿，含 `gen_diag_codes --check` 与 `--self-test`；
- `syntax` §9.7 补 `trunc(...)` 的用法与边界；FR 与 traceability 同步；
- golden 字节不变（`trunc` 只影响是否报错，不改长度）。

## 实际改动 / 偏离项（完成后填写）

**改动**：`src/diag_codes.def` 加 `AS239`；`src/lang_asm.c` 的 `emit_value()`
与 `emit_data_value()` 各加 `bool wrap`（前者跳过值域检查，后者在 object
模式 `has_reloc` 时拒绝），`asm_data()` 在字符串分支之后做 `trunc(...)`
外壳剥离（`is_punct()` 配平，内部 token 走原有 `merge_local_refs` +
`lang_parse_expr_tokens`）；`tests/unit/test_lang_asm.c` 加
`asm_fail_msg_opt()`（`asm_fail_msg()` 改为它的薄包装）+ 28 条断言。

**偏离 2 处**：

1. **剥壳写成 `while` 而不是 `if`**。用 `if` 时 `trunc(trunc(x))` 剥掉外层
   后内部仍是 `trunc(...)`，落进表达式解析器报 `AS013`——那是给
   `db foo(1)` 准备的错。循环剥离后嵌套自然等价于一次截断（ADR-0061 D3
   要求「嵌套合法」）。
2. **诊断坐标改用 `mark = &s->v[start]`**（不是循环外的 `first`），因为
   `start` 在剥离时前移；否则内层的错会指到最外层 `trunc`。

**测试用例踩坑**：第一版用 `ch equ 0x6261` 定义常量，报 `PA006`——tatum
没有 `equ`（`syntax` §9.7），lang 前端用 `#const ch = 0x6261`。

**验证**：`test_lang_asm` 8629 → **8657**（四宽度与算术写法并列同字节 +
七条边界 + `db foo(1)` 仍 `AS013` 的回归）；码表 438 → **439**、覆盖率
622 → **626/626**、`--self-test` 8/8；Debug/Release ctest 各 **262/262**；
七道门禁全绿；`syntax` §9.7、FR-91、traceability、`diagnostics.md`
（生成）同步。golden 未动（`trunc` 只影响是否报错，不改输出长度）。
