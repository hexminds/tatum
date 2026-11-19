---
title: `%assign` 遇到纯字符常量时保留原文
adr_id: ADR-0050
version: 0.2
status: Superseded
owner: funnyddq
last_reviewed: 2026-11-20
source_of_truth: true
---

# ADR-0050 `%assign` 遇到纯字符常量时保留原文

- **状态**：**Superseded**（2026-11-20，由 ADR-0051 取代其 D1：`%assign`
  恢复纯数值语义，折叠处改为在定义点告警）
- **日期**：2026-11-20
- **取代者**：ADR-0051
- **影响范围**：`src/preproc.c`（`handle_define` 的 `MK_NUM` 分支）、
  `tests/golden/cases/assign.tasm` 与期望文件、`tests/unit_tests.py`、
  `docs/macro-system.md` §3.1、`docs/keywords.md` 的 `%assign` 条目
- **相关**：ADR-0031 D2（不静默出码）、`macro-system.md` §3.1 的 `MK_NUM`
  语义；`tests/golden/fail_cases/lang_asm_range.tasm`（`db 300` 负例）

## 1. 背景与问题

用户探针（`tests/golden/cases/assign.tasm` 的尾部）：

```asm
%assign ch 'ab'
    db ch
```

实测三条路径（NASM 3.02 与 tatum 同一份源）：

| 路径 | preproc 输出 | `db` 的字节 |
| --- | --- | --- |
| NASM `%assign` | `db 25185` | 告警 `byte exceeds bounds` 后写 `61` |
| tatum `%assign`（改前） | `db 25185` | lang 前端报 `value 25185 out of range for db`，无产物 |
| NASM / tatum `%define` | `db 'ab'` | 写 `61 62` |

根因在 `MK_NUM`：求值把字符常量按 1..8 字节小端打包成 `int64`，展开时
只写十进制字面量。于是 `db ch` 从「字符串逐字节写出」退化成「数值截断」，
且同一份源在四种数据宽度上的语义不一致（`db` 必然越界，`dw`/`dd`/`dq`
恰好放得下）。`%define` 路径没有该问题，因为宏体保留了原记号。

## 2. 决策

### D1 纯字符常量按原文保存

`%assign` / `%iassign` 展开后，若宏体**恰好是一个字符常量记号**
（`body.n == 1 && body.v[0].kind == TK_STRING`），宏按 `MK_LAZY` 语义
保存原文，展开时原样输出 `'ab'`；其余情形仍求值为 `int64` 并输出十进制。

判据刻意只看「单个记号」：

- `%assign x 'ab' + 1` 必须仍是数值（NASM 实测 25186）；
- `%assign x ''` 仍走空字符常量报错；
- 多个记号（`'ab' 'cd'`）仍走求值路径并报 `unexpected token`。

### D2 与 `%define` 同构

改后 `%assign ch 'ab'` 与 `%define ch 'ab'` 在四种宽度上字节相同：

| 指令 | 字节 |
| --- | --- |
| `db ch` | `61 62` |
| `dw ch` | `61 62` |
| `dd ch` | `61 62 00 00` |
| `dq ch` | `61 62` + 6×`00` |

### D3 刻意偏离 NASM

NASM 在同一路径折成数值、`db ch` 只写 1 字节。本项目保留字符串，理由是
「`db` 对字符串逐字节写出」比「数值截断」更接近源码意图，且 `%assign`
与 `%define` 不必对同一个字符常量给出两种结果。该条与 ADR-0031 D2
（不静默出码）同一取向：宁可让越界在上游消失，也不靠下游截断兜底。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| `%assign` 收到纯字符常量就报错，要求改用 `%define` | 合法 NASM 源直接编不过，且错误位置离「想存字符串」的真实意图太远 |
| 维持数值折叠，把 lang 的 `db` 越界改成告警后截断 | 推翻 ADR-0031 D2 的「不静默出码」；`db 25185` 这类错误源会静默产出 1 字节 |
| 由下游宽度决定是否保留字符串 | preproc 不解析数据宽度，做不到；会把「输出取决于下游」变成隐式契约 |

## 4. 后果

- **正向**：`%assign` 与 `%define` 对字符常量同构；`db ch` 不再必然越界；
  四种宽度的字节与 `%define` 路径一致。
- **负向（已知且接受）**：把字符常量宏当数值用的写法会改变行为。例如
  `%rep ch`、`%assign n ch` 现在拿到的是 `'ab'` 记号——在表达式中它仍
  求值为 25185，但 `%rep` 的参数解析不接受字符串记号，会报错；NASM 在
  这两种写法上能得到 25185。

> **2026-11-20 更正（ADR-0051 复审时实测）**：上一条的后半句是错的。
> `%rep ch` 并不报错，而是**重复 25185 次**；`%if ch` 也照常判真。即
> 「保留原文」实际只影响 `db/dw/dd/dq` 四个数据指令，其余数值语境一
> 引用就重新按字符常量求值。这条实测正是 ADR-0051 判定「语义随操作数
> 形态漂移」的直接依据。
- **对拍口径**：`%assign` + 字符常量 + `db` 这一组合判为**有意不同**，
  不加入 `nasm_diff.py` 的 `EXPECT` 名单。

## 5. 验证

| 项 | 结果 |
| --- | --- |
| `golden_assign` | `db/dw/dd/dq ch` 四行均输出 `'ab'`，期望文件同步 |
| `test_assign_charconst_*` | 四宽度折成原文、`'ab' + 1` 仍为 25186、8 字节上限、9 字节与双引号负例 |
| lang 端到端 | `db ch` → `61 62`；与 `%define ch 'ab'` 逐字节相同 |
| 回归 | Debug 全量 ctest 242/242；五道门禁全绿 |

## 6. 复审触发条件

- 引入字符串宏指令或 `%strcat` 一类需要「字符常量既有文本又有数值」的
  能力时，重新审视本文的 D1 判据（只看单个记号）；
- 上游 NASM 改变 `%assign` 对字符常量的处理方式。
