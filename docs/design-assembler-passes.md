---
title: 汇编器三趟结构与松弛复用
doc_id: DESIGN-ASM-PASSES
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-19
source_of_truth: true
---

# 汇编器三趟结构与松弛复用

> 本文件是 `lang_asm` 的**趟结构契约**：哪几趟、每趟做什么、趟之间必须
> 重置什么、末轮松弛结果能复用到什么程度。语言可见行为以
> [`syntax-v0.1.md`](./syntax-v0.1.md) §9 为准，对象文件格式以
> [`design-object-files.md`](./design-object-files.md) 为准；本文件只管
> 「趟怎么排、状态怎么传」。

## 1. 阶段顺序

```
                 ┌─ 松弛轮 × N（N ≥ 0）──────────────┐
IR ──▶ relax ────┤  每轮 = 一次完整的第一趟 + 分支判定 │──▶ 末轮布局
                 └──────────────────────────────────┘        │
                                                             ▼
                                    第一趟（relax 关闭时才有）→ 声明校验
                                                             ▼
                                              global 应用 → 定 file_off
                                                             ▼
                                                     第二趟（出字节）
                                                             ▼
                                           清单渲染 → 对象文件收尾
```

- 松弛开启（`--branch-relax auto`，默认）且至少跑过一轮时，**末轮的布局
  直接作为第一趟的结果使用**，不再单独跑一趟（ADR-0036）。
- 松弛关闭（`--branch-relax none`）时没有松弛轮，第一趟照旧单独跑。
- 收敛上限 1000 轮，超了报 `branch relaxation did not converge`。

## 2. 每趟做什么

### 2.1 第一趟（含松弛轮）

按语句顺序消费 IR：

- 建节、记属性、累计 `Section.size`（不写字节）；
- 定义标签、维护符号表与符号出现序 `sym_order`；
- 处理 `org` / `global` / `extern` / `cpu` / `bits` 等伪指令；
- 直接分支按**当前** `branch_near[]` 布局取形式（`rel8` / `rel16` /
  `rel32` / 无 386 时的「短跳 + `jmp rel16`」展开）并累加大小；
- 记清单的语句地址（`want_list` 为真时，一次写满 `LstRec` 的
  `sec/off/size/base`）；
- 记交叉引用（`want_list` 为真时，`(名字,行)` 去重，ADR-0028/0034）。

松弛轮额外做两件事：`collect_branches` 打开（收集 `BranchRec`），
以及在**本趟结束后**逐个检查短分支的位移是否落在 `rel8` 内
（`relax_step` 的判定循环）。判定用 `cur_override` 把 `$` 固定到分支
自身的位置。

### 2.2 声明校验（`global` / `extern`）

第一趟之后、global 应用之前：`global` 与 `extern` 同名报错、`global`
必须在本文件有定义、`extern` 不得在本文件定义。**只看符号表，不看
`file_off`**，所以放在定 `file_off` 之前不影响结果。

### 2.3 定 `file_off`

按节顺序把各节拼进输出：`bin` 逐节累加偏移，`elf64` 一律 0（各有节偏移）。
该函数**幂等**（每次从 0 重算），重复调用不会叠加。

### 2.4 第二趟（出字节）

按语句顺序重新求值操作数、编码并写入 `Section.bytes`；重定位、RIP 相对
位移回填、清单的字节列（`b_off`/`b_len`）都在这一趟产生。

## 3. 末轮复用不变式（ADR-0036）

末轮松弛轮产生的 `Asm` 要能直接当第一趟结果用，必须同时满足：

| 前提 | 为什么 | 不满足会怎样 |
| --- | --- | --- |
| `want_list` 与 `list` 在**松弛轮内**就已就绪 | 清单的语句地址只在第一趟产生 | 清单所有行的地址为空/错乱 |
| 松弛轮内 `branch_near[]` 已是最终值 | 第二趟按它选分支形式 | 字节长度与第一趟布局不一致 |
| 判定循环结束后清 `has_cur_override` / `cur_override` | 否则第二趟的 `$` 会被钉在最后一个分支的位置 | 所有 `$` 表达式取到错值 |
| 第二趟前重置 `cur`、`last_label`、`cpu_restricted`/`cpu_feat`/`cpu_name` | `cpu`/`bits` 是**按语句顺序生效**的，第二趟必须从头再走一遍 | 第二趟后半段沿用末条 `cpu` 设置 |
| `collect_branches` 不再影响第二趟 | 收集条件带 `pass == 1`，第二趟不会重复追加 `BranchRec` | 分支记录翻倍（泄漏 + 判定错） |
| `global` 应用在复用之后、第二趟之前 | 它只改 `sym_order[].global`，不影响布局 | 导出的符号丢失 |

失败路径：任一轮 `asm_pass` 或判定失败 → dispose 该轮的 `Asm` 与 `list`、
整体失败返回，不进入后续阶段。

## 4. 与清单 / 交叉引用的关系

- 松弛轮**每轮都会写一遍** `LstRec` 与 xref；只有末轮的那份被保留
  （之前的连同 `Asm` 一起释放）。多写的代价是每轮一次 `memset` + 每语句
  一次结构赋值，相对整趟可以忽略。
- 分支目标表达式在 `asm_pass` 内已求值一次（算位移用），判定循环里再求
  一次——两处都调用 `asm_note_ref`，靠 `(名字,行)` 去重收敛为一条，
  **顺序仍由第一次（语句序）决定**，所以清单产物与「单独跑第一趟」逐字
  相同。

## 5. 幂等与顺序约束

- `assign_file_off` 幂等；`asm_validate_decls` 与 global 应用不改布局；
  因此「先定 file_off、再校验、再应用 global」与原来的「先校验、再应用、
  再定 file_off」等价。
- `sec.size` 只在第一趟累加，第二趟写 `bytes`；任何「第二趟再累加 size」
  的改动都会让两趟不一致。
- 松弛只能**单调升级**（`0 → 1/2`，不降级），这是收敛的保证；引入
  「按目标地址回退到短形式」的多轮优化会破坏该保证，须另立 ADR。

## 6. 依据与关联

- ADR-0036（末轮复用）、ADR-0028（清单与交叉引用）、ADR-0023（分支形式
  与 `0x67`）、ADR-0009（远指针与 `org`）。
- 实测与验证记录见 [`development-log.md`](./development-log.md) 的
  TC-037 条目；分析依据见
  [`comparison/nasm-gap-analysis-2026-11.md`](./comparison/nasm-gap-analysis-2026-11.md) §3.2。
