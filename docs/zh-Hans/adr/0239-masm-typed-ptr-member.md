---
title: "补全 MASM 类型化指针成员访问 `(type PTR mem).field`（L2）"
adr_id: ADR-0239
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-21
category: decision
source_of_truth: true
---

# ADR-0239 补全 MASM 类型化指针成员访问 `(type PTR mem).field`（L2）

- **状态**：Accepted（2026-12-17 用户指令「approve and start implementation」，接受本 ADR 并确认关联的 `TC-379` 卡片）
- **范围**：仅 `--syntax=masm` 表达式解析器与求值器。其他方言与编码器/反汇编器不变。不新增编码类型，不改变目标文件或 CLI 契约。
- **前序**：ADR-0231（MASM 完整性 B4）、TC-331（引入 `STRUCT`/`UNION`/`RECORD`/`TYPEDEF` 与成员访问）。

## 1. 背景

P25-M2 审计了 `--syntax=masm -f win64` 的系统/内核指令与伪指令。所有已命名目标（系统/特权指令、`EXTERNDEF`/`PUBLIC`/`ALIGN`、`STRUCT`/`UNION`/`RECORD`、多模块符号边界）都已支持。唯一真实缺口出现在结构体边界处。

TC-331 / ADR-0231 B4 承诺通过显式类型化指针访问成员，写作 `(type PTR mem).field`，并将其列入卡片的验证计划。已交付的实现支持三种成员访问形式中的两种：

- `type.field` —— 以类型名作为基址，得到常量字段偏移（可用）。
- `var.field` —— 以带类型的数据变量作为基址，得到其地址加上字段偏移（可用）。
- `(type PTR mem).field` —— 带显式类型强转的内存表达式 —— **被拒绝**，报 `PA007: expected ')'`，因为解析器把 `(Point PTR [rbx])` 当作普通括号表达式读取，不把 `type PTR` 识别为强转。

这是规范与实现不一致（INV-01），而非新特性。在 MASM 6.11 / ML64 语法中，这是通过指针寄存器访问结构体字段的标准写法，ML64 14.52 接受它。

## 2. 决策

在 MASM 方言中新增类型化 PTR 强转作为一等表达式形式，并让现有的 `.field` 后缀操作符以它作为基址。具体如下：

1. 在 MASM 表达式文法中，将括号内的 `<ident> PTR <expr>` 识别为携带类型名与内部（地址）表达式的强转表达式。
2. 扩展 `LANG_EXPR_MEMBER` 求值：当基址是类型化 PTR 强转时，在强转类型中查找字段偏移，并加到求值后的内部地址上 —— 匹配 ML64 的 `[reg + field_offset]` 结果。
3. 保持 `type.field` 与 `var.field` 语义不变。

### D1 字节权威

ML64 14.52（`S-11`，结构参考；在 INV-01 下**不是**字节基线）是语法权威：`mov ax, (Point PTR [rbx]).y`，其中 `Point STRUCT / x DW 1 / y DW 2`，汇编为 `66 8B 43 02`（`mov ax, word ptr [rbx+2]`）。期望值由字段偏移（`y` 在 `+2`）与操作数大小前缀手工推导，并与 ML64 交叉核对。不参考 NASM：它没有 MASM 类型化 PTR 成员语法，因此无法评判此形式。

### D2 本决策后三种形式的状态

| 形式 | 之前 | 之后 |
| --- | --- | --- |
| `type.field` | 可用 | 不变 |
| `var.field` | 可用 | 不变 |
| `(type PTR mem).field` | `PA007` | 求值为字段类型中的 `[mem + offset]` |

## 3. 拒绝的选项

| 方案 | 理由 |
| --- | --- |
| 把 `PTR` 当作无大小前缀并忽略强转类型 | 丢弃了类型，因此无法解析字段偏移；会静默产生错误字节 |
| 在预处理器中把 `(Type PTR expr).field` 正则重写为 `expr+offset` | 预处理无法在汇编期解析结构体偏移或寄存器表达式，且错误会指向生成的文本（与 ADR-0231 §3 同样的理由） |
| 声明该形式超出范围并关闭缺口 | TC-331 已在验证计划中承诺它；保持拒绝会使 INV-01 持续违反 |
| 只对寄存器实现，不对一般 `mem` 实现 | 任意边界；ML64 接受任何内存操作数，且求值路径完全相同 |

## 4. 影响与复审

- **正面**：关闭 TC-331 验证计划中最后一项未满足条目；MASM 结构体成员访问在三种文档化形式上均与 ML64 对齐。
- **负面**：新增一个表达式节点类型与求值器中的一个强转分支，MASM 表达式面小幅增加；不影响其他方言。
- **复审触发条件**：嵌套强转、通过类型化指针的「结构体数组」索引，或需要用强转类型来设置操作数大小（如 `(BYTE PTR [rbx]).field`）—— 均超出本 ADR 范围。
