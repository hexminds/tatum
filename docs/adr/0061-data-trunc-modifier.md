---
title: 数据伪指令的显式截断修饰词
adr_id: ADR-0061
version: 0.1
status: Proposed
owner: funnyddq
last_reviewed: 2026-11-21
source_of_truth: true
---

# ADR-0061 数据伪指令的显式截断修饰词

- **状态**：Proposed（待 funnyddq 批准；属黄区——新增语言可见语法，按
  `process/change-control.md` §1 是 L2，要 ADR + 任务卡）
- **日期**：2026-11-21
- **影响范围**：`src/lang_asm.c`（`asm_data` 的操作数预处理、
  `emit_data_value` 的截断标志、`emit_value` 的值域分支）、
  `src/diag_codes_table.h` 与 `tests/gen_diag_codes.py`（新增一个诊断码，
  码表 438 → 439）、`docs/diagnostics.md`、`docs/syntax-v0.1.md` §9.7、
  `tests/unit/test_lang_asm.c`、`docs/03-requirements.md`（新 FR）、
  `docs/07-traceability.md`、`docs/development-{status,log}.md`
- **前置**：`docs/syntax-v0.1.md` §9.7 的「数据伪指令数值越界报 `AS023`、
  不做 NASM 的静默截断」一节（2026-11-21 已落地）、ADR-0031 D7（字符串
  按元素宽度补零）、`parse_operand()` 的 `strict` 修饰词先例

## 1. 背景与问题

`db`/`dw`/`dd`/`dq` 的数值操作数按元素宽度检查值域，越界报 `AS023` 并
拒收——`%assign ch 'ab'` 求值为 `0x6261` 之后，`db ch` 是错误而不是
`0x61`。这条口径与 NASM 刻意不同（NASM 给 `number-overflow` 警告后截断），
理由在 §9.7 与 FR-72 里写明：静默截断会让数据错得无声。

但「**我确实只要低字节**」是合法需求，现在只有算术写法：

```asm
a: db ch & 0xFF          ; 低 8 位
b: dw ch & 0xFFFF        ; 低 16 位
c: dd ch & 0xFFFFFFFF    ; 低 32 位
```

两个问题：

1. **掩码宽度靠用户数位**。伪指令宽度是 `db`/`dw`/`dd` 已经声明的，
   再让用户手写一遍 `0xFF`/`0xFFFF`/`0xFFFFFFFF` 是重复，且**写错不报错**：
   `db ch & 0xFFFF` 仍是 `0x6261`，照样被 `AS023` 拒；`db ch & 0x7F`
   则悄悄改掉最高位，编出来是合法的错数据。
2. **意图看不出来**。`& 0xFF` 读作「按位与」，不读作「按字段宽度截断」；
   在 `dq` 上更荒谬——`dq ch & 0xFFFFFFFFFFFFFFFF` 恒等于 `dq ch`。

## 2. 决策

### D1 语法：操作数前的 `trunc` 修饰词

`db`/`dw`/`dd`/`dq` 的**每个操作数**前可以写一个 `trunc`：

```asm
ch:  equ 0x6261          ; 或以 %assign 得到
a: db trunc ch           ; 61
b: dw trunc ch           ; 61 62
c: dd trunc ch           ; 61 62 00 00
d: dq trunc ch           ; 61 62 00 00 00 00 00 00（dq 本就装得下，等价 no-op）
```

`trunc` 是**上下文修饰词**，不是保留字：只在数据伪指令的操作数首位、
且后面还有表达式时被识别；其余位置按普通标识符处理（与 `strict` 同构，
见 `parse_operand()` 的 `while` 循环）。

### D2 语义：按元素宽度取低位

`trunc` 的值 == `expr & (2^(8*width) - 1)`，`width` 是该伪指令的元素宽度
（1/2/4/8）。**只跳过 `AS023` 的值域检查，不改变写入字节数**——`db` 仍然
写 1 字节，两趟定长不变。字符串操作数不受影响（字符串没有「截断」语义）。

### D3 四条边界规则

| 情形 | 处理 | 理由 |
| --- | --- | --- |
| `db trunc`（操作数只有 `trunc` 一个记号） | 按**普通符号**解析，与今天一致 | 允许名为 `trunc` 的标签/`equ` 继续可用（`strict` 先例） |
| `db trunc -1`（`trunc` 后是运算符开头的表达式） | 按普通符号 `trunc` 参与运算 | 避免「截断 -1」与「符号减 1」的歧义；要截断负数写 `db trunc (-1)` |
| `db trunc 'ab'` | 报错（新码） | 字符串按字符写，`trunc` 无意义；静默忽略会让读者以为发生了截断 |
| `db trunc sym`（object 模式且 `sym` 需要重定位） | 报错（新码） | 截断是编译期断言，符号地址宽度不确定；`bin` 模式下符号有确定值，照常截断 |

### D4 诊断码

新增一个码（`AS239`，按现有码表续号）：

- `'trunc' requires a numeric operand`——字符串操作数，或需要重定位的
  符号（D3 表后两行）。

文案要点：说清「为什么不接受」，而不是只说「类型不对」。码表、`docs/diagnostics.md`
与生成器自检同步更新（诊断体系自 TC-073…084 起要求每个调用点带码）。

### D5 与 `strict` 的分工

| 修饰词 | 作用域 | 含义 |
| --- | --- | --- |
| `strict byte|word|dword|qword` | 指令**立即数** | 强制编码宽度（选 1/2/4 字节的形式），值域仍检查 |
| `trunc` | 数据伪指令**操作数** | 按元素宽度取低位，跳过值域检查 |

两者都在操作数前、都是上下文修饰词，但**不交叉**：`strict` 只在
`parse_operand()`（指令路径），`trunc` 只在 `asm_data()`（数据路径）。
一条语句里出现两者互不可见，不报冲突（数据伪指令没有立即数编码宽度可选）。

### D6 与算术写法的关系

`trunc` 是**语法糖，不是新语义**：`db trunc x` 必须与
`db x & 0xFF` 产出完全相同的字节。测试里两种写法并列断言，防止实现
在某个宽度上算错掩码。

## 3. 备选与否决

| 方案 | 否决理由 |
| --- | --- |
| **不加语法，只文档化 `& 0xFF`** | 已做（§9.7）。但掩码宽度要用户手写，写错不报错（`db ch & 0x7F` 是合法的错数据）；在 `dq` 上退化成恒等式。**这条是「不做」时的退路，不是坏方案**——见 §4 的代价对比 |
| 内置函数 `trunc(v, 8)` | 现在 `db` 的操作数里**没有函数调用**（`AS013: function calls are not supported in assembly operands`），`#expr` 也在 exec 层求值、拿不到汇编器的元素宽度。为它破例会打开「表达式里可以有函数」的口子，远超本 ADR 的范围 |
| CLI 开关 `--data-wrap` | 全局改变语义，无法逐个操作数控制；与 ADR-0028 否掉 `--list-stats` 的理由同类（能用默认行为表达的事不加开关） |
| `db ch as byte` | tatum 没有类型系统，`as` 无处依附 |
| 用 `strict` 扩展（`db strict byte ch`） | `strict` 的语义是「编码宽度」而不是「截断」，借用会让同一个词在两个位置含义不同 |

## 4. 代价与风险

- **新语法面**：一个修饰词、四条边界规则、一个诊断码，外加码表生成器
  重跑与文档同步。按 L2 走，需任务卡。
- **同名符号的行为改变**：既有程序里若存在 `trunc` 符号，`db trunc 5`
  的含义会从「符号+5」变成「截断 5」。这是**接受**的 trade-off——`strict`
  当年也做了同样选择，且 `db trunc` 单独出现仍然按符号处理，改名的成本是
  在符号后加空格或括号（`db trunc + 5`）。
- **收益**：把「我确实要截断」从算术技巧变成语言声明，且掩码由伪指令
  宽度决定，不会写错。

若 §4 的第一条（新语法面）被认为不值得，本 ADR 应转 **Rejected**，
退路是「只文档化 `& 0xFF`」——那条已经落地，不需要额外动作。

## 5. 验证计划（落地时）

1. 四种宽度 × `trunc` 的正例（掩码与 `& 0xFF` 并列断言）；
2. D3 四条边界的正反例：`db trunc` 当符号、`db trunc -1` 当符号、
   `db trunc 'ab'` 报错、object 模式的 `db trunc sym` 报错；
3. `trunc` 与字符串混排（`db trunc 1, 'ab'`）不串味；
4. golden：不改输出字节（`trunc` 只影响是否报错，不改长度）；
5. 完整 ctest 双配置 + 七道门禁（含诊断码 `--check` 与 `--self-test`）。
