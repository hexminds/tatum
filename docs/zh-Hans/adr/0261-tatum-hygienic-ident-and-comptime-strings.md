---
title: "以 `#ident`/`#sym` 与编译期字符串强化原生 tatum 卫生展开（L2）"
adr_id: ADR-0261
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-31
category: decision
source_of_truth: false
---

# ADR-0261 以 `#ident`/`#sym` 与编译期字符串强化原生 `tatum` 卫生展开（L2）

- **状态**：Accepted（2026-12-27）
- **日期**：2026-12-23
- **范围**：原生 `--syntax=tatum` 展开层（`src/lang_parser.c`、`src/lang_exec_internal.h`、`src/lang_exec.c`、`src/lang_exec_expr.c`、`src/lang_exec_macro.c`、`src/diag_codes.def`、`docs/syntax-v0.1.md`、`docs/macro-system.md`、`docs/guide-user-manual.md`、测试）。不改变 `--syntax=nasm`、`--syntax=masm`、`--syntax=asm86`、指令编码器或目标文件发射器。
- **取代**：ADR-0244（未包含 P27-M4 `#ident(...)`）。
- **相关**：ADR-0260（CLI 方言统一与原生 `-D`/`-E`）、ADR-0049（原生宏边界）、ADR-0241（`#include`/`#import`）、ADR-0243（操作数参数类别）、ADR-0250 / ADR-0256（汇编期内省）。

## 1. 背景与问题

在 ADR-0260 下，原生 `--syntax=tatum` 不再串联 `%` 前缀的 NASM 文本预处理器；取而代之的是 `#` 元编程层（`lang_exec`）作为 tatum 专属的卫生展开阶段（带 `-D` 定义与 `-E` 展开文本输出）。

虽然 `#include`、`#import`、`#const`/`#var`/`#expr`、`#if`/`#for`/`#while`、`#local` 与带类型的 `#macro` 参数（`reg`/`mem`/`imm`）在大多数任务上已胜过文本预处理，但有两种现实世界的汇编模式在没有文本预处理器时仍很别扭：

1. **逐迭代标识符合成**：`#local` 按「宏展开 × 声明点」生成一个新鲜名字，而非按 `#for` 迭代。在 `#for` 循环里编写跳转表、分发表或 256 个中断服务例程桩（`isr_0` .. `isr_255`）目前无法实现，除非手工展开或借助外部代码生成。
2. **编译期字符串构造**：`lang_exec` 中的编译期值目前被限制为 `int64`（`LVAL_INT`）。无法原生地把版本横幅（`"v1.2.3"`）、构建标签字符串或格式化的诊断表从 `#const` / `-D` 值构造进 `db` 语句。

本 ADR 在卫生 `#` 展开层内部干净地弥合这两个缺口，而不重新引入无作用域的 `%+` 令牌拼接或第二个文本预处理器。

## 2. 决策

以两个正交的切片扩展原生 `--syntax=tatum` 展开：**受控标识符合成**（`#ident` 用于卫生标签，`#sym` 用于显式公开符号）与**带类型的编译期字符串值**（带显式字符串运算的 `LVAL_STR`）。

### D1 受控标识符合成：`#ident(...)` 与 `#sym(...)`

两种形式只出现在**普通汇编语句**的令牌流中（标签位置、操作数位置或助记符位置）。两种形式都不是编译期表达式值（不能出现在 `#const`、`#var`、`#if`、`#expr` 或 `#for` 头部）。

#### D1.1 卫生 `#ident(part1, part2, ...)`（重开 ADR-0244 附录 A）

- **作用域**：只允许出现在 `#macro` 体内部。在顶层使用 `#ident(...)` 报告 `EX072`（「`#ident` 只允许在 `#macro` 内使用」）。
- **部件求值**：每个逗号分隔的参数都经当前作用域替换（`#const`、`#var`、`#for` 循环变量、宏参数）。替换之后，每个部件必须**恰好一个令牌**：要么是 ASCII 标识符，要么是非负整数字面量（归一化为十进制数字）。第一个部件必须是标识符。空参数列表、负整数、浮点数、字符串或多令牌操作数报告 `EX073`。
- **结果拼写**：`..@<展开序列号>.<part1><part2>...`，与 `#local` 共享卫生命名空间。同一宏展开内两次部件相同的 `#ident(...)` 调用（例如一个宏内两个 `#for` 循环之间）产生完全相同的标签；不同展开总是产生不同名字。
- **示例**：

```text
#macro dispatch_table(n: value) {
    #for (i in 0 .. n) {
        dq #ident(entry, i)
    }
    #for (i in 0 .. n) {
        #ident(entry, i):
            mov eax, i
            ret
    }
}
```

#### D1.2 显式公开符号合成 `#sym(part1, part2, ...)`

- **作用域**：`#macro` 内部与顶层都允许（例如顶层 `#for` 循环内）。
- **部件求值**：校验规则与 `#ident(...)` 相同（非法部件报告 `EX073`；第一个部件必须是标识符，其余部件为标识符或非负整数）。
- **结果拼写**：`<part1><part2>...`，**无**卫生前缀 —— 产生普通用户可见标识符，适用于 `global`、`extern` 或 ABI 导出的标签表。
- **理由**：默认让 `#ident(...)` 保持卫生，同时提供显式 `#sym(...)` 形式，使非卫生符号生成成为调用点可见的显式选择，覆盖内核/ABI 模式，例如：

```text
#for (i in 0 .. 32) {
    global #sym(isr_, i)
    #sym(isr_, i):
        push i
        jmp isr_common
}
```

- **长度上界**：合成的标识符超过 255 字节报告 `EX076`。
- **`..` 的词法边界（已在词法层面由 TC-502 解决，2026-12-31）**：除 `..@` 卫生标号外，以 `..` 开头的标识符（`..start`、`wrt ..gotpc` / `..gotoff` / `..got` / `..plt` / `..sym` / `..tpoff`）仅在 `--syntax=nasm` 方言下生效。在原生 `tatum`（lang）方言中，普通用户标识符规则为 `[A-Za-z_][A-Za-z0-9_]*`，不能以 `@` 开头，因此 `..@` 卫生标号与区间右端点完全不相交。词法器（`src/lang_lexer.c`）按 `lx.nasm ? is_nasm_id_start(lx.p[2]) : lx.p[2] == '@'` 分派：非 NASM 方言下仅 `..@` 整体扫成标识符，其余所有 `..` 直接切为区间运算符。因此 `0..n`、`n..m`、`(a+1)..n`、`0..(n)` 与 `0 ..n` 全部在**词法层面**一次解决，`src/lang_parser.c` 零改动。

### D2 带类型的编译期字符串值（`LVAL_STR`）

- 扩展 `src/lang_exec_internal.h` 中的 `LValKind`，增加 `LVAL_STR`，存储 `const char *str`（驻留在 `LangPool` 中）与 `size_t str_len`（原始未加引号的字节内容，UTF-8 / 二进制安全）。
- `#const` 与 `#var` 接受字符串字面量（`"..."`）与字符串值的编译期表达式：

```text
#const MAJOR = 1
#const MINOR = 2
#const BANNER = "tatum v" + str(MAJOR) + "." + str(MINOR)
```

- `#expr` 函数与 `#macro` 的 `value` 参数同时接受 `LVAL_INT` 与 `LVAL_STR` 值。
- **不隐式 int/string 强转**：对字符串的算术、位运算、移位、一元 `-`/`~` 与顺序运算符（`<`、`<=`、`>`、`>=`）——以及在 `+`、`==`、`!=` 中混用 `LVAL_INT` 与 `LVAL_STR`——报告 `EX074`（编译期类型不匹配）。
- **语句替换**：当一个 `LVAL_STR` 绑定被替换进普通汇编语句（例如 `db BANNER, 0`）时，它发射一个 `LANG_TOK_STRING` 令牌表示 `"<content>"`（保留引号定界符，使 `lang_asm` 数据指令像消费字面量字符串一样消费它）。
- **可选的 `#ident` / `#sym` 交互**：在本 ADR 中 `#ident` 与 `#sym` 的部件严格保持为标识符与非负整数（字符串部件不会被隐式拼接进标识符，保持数据字符串与符号名之间的清晰分离）。
- **硬长度上限**：任何合成的 `LVAL_STR` 超过 65,536 字节报告 `EX076`（防止 `#for`/`#while` 循环中的指数级字符串翻倍）。

### D3 编译期字符串运算符与内建函数

`LVAL_STR` 支持的运算符：

| 运算符 | 签名 | 语义 |
| --- | --- | --- |
| `+` | `(str, str) -> str` | 逐字节拼接（受 64 KiB 上限约束，`EX076`） |
| `==`、`!=` | `(str, str) -> int` | 逐字节相等，返回 `1` 或 `0`（可用于 `#if` / `#assert`） |

支持的纯内建函数（零外部依赖，纯 C11）：

| 内建 | 签名 | 语义 |
| --- | --- | --- |
| `str(x)` | `(int) -> str`（或 `(str) -> str` 恒等） | 以十进制格式化 `int64`（`str(42)` → `"42"`，`str(-1)` → `"-1"`） |
| `hex(n)` | `(int) -> str` | 以无 `0x` 前缀的小写十六进制格式化 `int64`（`hex(255)` → `"ff"`，负数取无符号二进制补码） |
| `strlen(s)` | `(str) -> int` | 返回 `s` 的字节长度，作为 `int64` |
| `substr(s, start, len)` | `(str, int, int) -> str` | 返回字节切片 `[start, start + len)`；若 `start < 0`、`len < 0` 或 `start + len > strlen(s)` 则报告 `EX075` |

### D4 对 ADR-0049 与 ADR-0244 的重新裁决

- **取代 ADR-0244**：鉴于 ADR-0260 使 `#` 展开成为原生 `tatum` 的唯一宏层，P27-M4 现在重开并以 `#ident(...)`（卫生）加 `#sym(...)`（显式公开符号）实现。
- **对 ADR-0049 D2/D3/D4 的重新裁决**：
  - `ADR-0049` 的 D2（`%00`）与 D3（`%?` / `%??`）仍然**不包含**：卫生性由 `#ident(...)` 自动处理，显式名字由 `#sym(...)` 处理，无需原始宏名令牌。
  - `ADR-0049` 的 D4（NASM 字符串指令 `%defstr`/`%strcat`/`%substr`）对原生 `tatum` 而言，由带类型的 `LVAL_STR` 值与 `+` / `str()` / `hex()` / `strlen()` / `substr()` 取代。

### D5 诊断码分配（`src/diag_codes.def`）

`EX071` 之后的下一个可用 `EX` 码：

| 码 | 级别 | 条件 |
| --- | --- | --- |
| `EX072` | error | `#ident(...)` 在 `#macro` 体之外使用 |
| `EX073` | error | 非法的 `#ident(...)` / `#sym(...)` 参数（空列表、第一个部件非标识符，或部件既非标识符也非非负整数） |
| `EX074` | error | 编译期类型不匹配（如字符串用于数值运算符、`int + str`、传给 `str`/`hex`/`strlen`/`substr` 的参数类型错误） |
| `EX075` | error | `substr(s, start, len)` 的 start 或 length 越界 |
| `EX076` | error | 合成的标识符（> 255 字节）或编译期字符串（> 65,536 字节）超过最大长度 |

通过 `tests/gen_diag_codes.py` 重新生成 `src/diag_codes_table.h` 与 `docs/diagnostics.md`，并校验 `--check`。

## 3. 替代方案与拒绝理由

| 选项 | 拒绝理由 |
| --- | --- |
| 通用的 `%+` / `##` 令牌拼接运算符 | 破坏卫生性，允许跨文法边界拼接任意标点/部分令牌，重新引入文本预处理器最脆弱的部分 |
| 只有卫生 `#ident(...)` 而没有 `#sym(...)` | 给真实 OS/固件代码留下明显缺口（用 `global` 导出 `isr_0..isr_255` 或 `syscall_0..syscall_N`），把用户推回外部生成脚本 |
| 只有 `#sym(...)` 而没有卫生 `#ident(...)` | 丢失宏内部循环标签的卫生性，当宏被调用两次时冒着标签静默冲突的风险 |
| 在 `+` 中隐式 `int` ↔ `str` 强转 | 当数值常量意外与字符串拼接时隐藏 bug；显式 `str(n)` / `hex(n)` 使表达式无歧义 |
| 允许 `#ident`/`#sym` 出现在 `#const` 表达式中 | 模糊值（`int`/`str`）与语法级标识符之间的边界；把标识符合成保持在语句作用域内，避免需要标识符值类型 |

## 4. 影响

### 正面

- 原生 `--syntax=tatum` 现在覆盖每一种实用的元编程模式（循环生成的内部标签、循环生成的导出符号表、编译期格式化的字符串数据），同时默认保持 100% 卫生，且无文本预处理器的脆弱性。
- 所有新特性严格可加，且仅限 `--syntax=tatum`；对既有 `.ttm` 程序或 `nasm`/`masm`/`asm86` 兼容方言零影响。

### 负面

- `lang_exec_expr.c` 从纯 `int64` 求值过渡到双类型带标签值（`LVAL_INT` / `LVAL_STR`），在表达式运算符与 `#if`/`#for`/`#while` 条件处增加类型检查分支（这些条件必须以 `EX074` 拒绝 `LVAL_STR`）。
- 五个新诊断码（`EX072`–`EX076`）需要在单元/黑盒测试中覆盖，以维持 100% 诊断码覆盖率。

## 5. 复审触发条件

满足以下任一条件时重新评估本决策：

- 真实源需要 `#ident` / `#sym` 接受 `LVAL_STR` 部件（例如 `#sym(PREFIX_STR, i)`），这可作为向后兼容扩展干净地加入。
- 编译期字符串格式化需要额外的纯助手（如 `upper(s)`、`lower(s)`、`find(s, sub)`）。
- 请求 CLI 上的 `-D NAME="text"` 字符串定义在原生 `tatum` 中直接绑定 `LVAL_STR`。

## 6. 依据与实现清单

推荐两切片交付（每个切片可独立测试）：

### 切片 1 —— `#ident(...)` 与 `#sym(...)`

1. `src/lang_parser.c`（`parse_meta_stmt`）：当 `#` 之后的指令名是 `ident` 或 `sym` 时，回退两个令牌并经 `parse_raw` 解析，使语句开头的 `#ident(...):` / `#sym(...):` 留在原始语句中。
2. `src/lang_exec_macro.c`（`subst_tokens`）：识别 `#` + `ident`/`sym` + `(...)`，替换部件，校验（`EX072` / `EX073` / `EX076`），在 `LangPool` 中驻留合成标识符，并发射一个 `LANG_TOK_IDENT` 令牌（`ident` 加 `..@<序列号>.` 前缀，`sym` 裸名）。
3. `src/diag_codes.def`：增加 `EX072`、`EX073`、`EX076`；重新生成 `src/diag_codes_table.h` 与 `docs/diagnostics.md`。
4. 测试：`tests/unit/test_lang_exec.c` 中的单元测试 + 端到端汇编测试（`#ident` 跳转表、`#sym` `global` ISR 表、`-E` 输出，以及所有错误路径）。

### 切片 2 —— 编译期字符串（`LVAL_STR`）

1. `src/lang_exec_internal.h` 与 `src/lang_exec_expr.c`：把 `LVAL_STR` 加入 `LValKind`，表达式求值返回带标签的 `LVal`，实现 `+`、`==`、`!=` 以及 `str`/`hex`/`strlen`/`substr`，并带严格类型/边界/长度检查（`EX074`、`EX075`、`EX076`）。
2. `src/lang_exec.c` 与 `src/lang_exec_macro.c`：在 `#const`/`#var`/`#expr`/宏 `value` 参数中支持 `LVAL_STR`，在仅数值上下文中（`#if` 条件、`#for` 范围、`#repeat` 计数）以 `EX074` 拒绝 `LVAL_STR`，并在把 `LVAL_STR` 替换进原始语句时发射 `LANG_TOK_STRING`。
3. `src/diag_codes.def`：增加 `EX074`、`EX075`；重新生成 `src/diag_codes_table.h` 与 `docs/diagnostics.md`。
4. 文档与测试：更新 `docs/syntax-v0.1.md`、`docs/macro-system.md`、`docs/guide-user-manual.md`、`docs/adr/README.md`，把 `ADR-0244` 标记为 `Superseded`，并运行完整 Debug/Release `ctest` + 文档门禁。

- 交付：两个切片在提交 `d57c5dd3` 落地；规范文本见 `docs/syntax-v0.1.md` §4.2.1（编译期字符串值）、§4.8（`#ident` / `#sym`）与 §5.2.1（区间写法），面向用户的文本见 `docs/guide-user-manual.md` §4.11 与 §4.13。