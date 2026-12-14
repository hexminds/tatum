---
title: NASM `[warning]` 汇编期警告开关在 --syntax=nasm 下支持
adr_id: ADR-0211
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: false
---

# ADR-0211 NASM `[warning]` 汇编期警告开关在 `--syntax=nasm` 下支持

- **状态**：Accepted（2026-12-10 用户要求收口 `[warning]` 缺口）
- **日期**：2026-12-10
- **影响范围**：`src/lang_asm.c`（白名单与分派）、
  `src/lang_asm_internal.h`（`Asm.warn_overflow`）、
  `src/lang_asm_data.c` 与 `src/lang_asm_eval.c`（越界策略）、
  `src/lang_asm_directive.c`（`asm_warning`）、
  `tests/unit/test_lang_asm.c`、`tests/compare_nasm/nasm_syntax_matrix.py`、
  `docs/adr/0074-nasm-syntax-mode.md` §4.2
- **相关**：ADR-0074（NASM 方言）、ADR-0068（收窄点越界策略）、
  ADR-0208（方括号伪指令）、ADR-0210（`[list]`）、TC-299（本卡）

## 1. 背景与问题

`[warning]` 是 NASM 汇编器在源码内调整警告类别的伪指令，
`[map]` 与它是 ADR-0074 §4.2 最后两个方括号缺口。tatum 的汇编器只有一类可调警告：
`AS241`（收窄点越界、`--number-overflow warn`，
ADR-0068）；默认是 `AS023` 错误拒收，`wrap` 显式截断时不提示。

NASM 3.02 实测（2026-12-10）：

| 写法 | NASM 行为 |
| --- | --- |
| `[warning -number-overflow]` + `db 300` | 通过，截断写出，无警告 |
| `[warning +number-overflow]` | 恢复警告并截断 |
| `[warning error=number-overflow]` | 越界变成错误，`rc=1` |
| `[warning -all]` / `[warning +all]` / `[warning error=all]` | 作用于全部类别 |
| `[warning]` / `[warning foo]` / `[warning -foo]` / `[warning error=foo]` | 接受，未知类别忽略 |
| `[warning -ALL]` / `[warning error=NUMBER-OVERFLOW]` | 类别名大小写不敏感 |
| 裸写 `warning -all` | 不是伪指令，按标签/语句报错 |

## 2. 决策

### D1 只接受方括号形式，只在 `--syntax=nasm` 下

把 `warning` 加入 ADR-0208 白名单；裸写形式不新增分派（NASM 自己也不认）。

### D2 类别映射

只识别 `all` 与 `number-overflow`，
都作用于 `AS241` / `AS023` 这一条越界策略。其余类别、
缺参数都按 NASM 的行为**静默忽略**，不产生诊断。类别名大小写不敏感。参数形式：

- `+<class>`：恢复为该类「警告并截断」；
- `-<class>`：关闭该类提示（截断但不警告）；
- `error=<class>`：该类越界改为错误。

`error=` 前缀先于 `+`/`-` 判断；多余记号忽略。

### D3 三态覆盖，不动全局配置

`Asm.warn_overflow`：`-1` 跟随 `--number-overflow`（默认），
`0` 静默截断，`1` 警告并截断，`2` 报错。
`emit_value` 与 `check_value` 先算有效档位：`2` → `AS023`；
`1` → `AS241`；`0` → 直接写低字节。显式 `wrap`（逐点声明）仍优先于本覆盖，语义不变。

### D4 作用域与两趟

只影响汇编器 warnings，不影响预处理器；从伪指令之后生效，
第一趟与第二趟都执行，第二趟开头重置为 `-1`。
与 `[list]` 一样属于「状态采样」而非产物差异。

### D5 不新增诊断码

未知类别与缺参数走 NASM 的静默忽略路径；
不引入 `AS281`，避免把「NASM 接受」变成新的拒收差异。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 接受 `[warning]` 但完全无效果 | 用户显式要求改变越界处理时会被静默无视，比拒收更隐蔽 |
| 未知类别报错 | NASM 实测静默忽略；会制造新的 `gap` |
| 为每个 NASM 类别建立独立诊断码 | tatum 目前只有 `AS241` 一类汇编期警告，映射表没有第二个落点 |
| 让 `-all` 同时影响预处理器警告 | `[warning]` 是汇编器伪指令；预处理器有自己的 `%warning` 语义 |

## 4. 后果

**正面**

- `[warning ±all]`、`[warning ±number-overflow]`、
  `[warning error=…]` 可直接汇编，越界行为与源码意图一致。
- 方括号缺口只剩 `[map]`。

**负面**

- `[warning -number-overflow]` 会把 tatum 默认的错误降为静默截断；
  这是用户在源码里显式要求的，但需要在文档里写明与默认档的差异。
- 类别表目前只有两项；新增汇编期警告时需要同步扩展。

## 5. 复审触发条件

- 新增第二类可调汇编期警告；
- NASM 改变 `[warning]` 的类别名或 `error=` 语义；
- 需要把预处理器警告也纳入源码内开关。

## 6. 依据

- NASM 3.02 实测（2026-12-10）：见 §1 表格。
- ADR-0068（`AS241` 与 `AS023` 的既有分档）。
- ADR-0208/0210（方括号白名单与状态类伪指令的先例）。
