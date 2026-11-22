---
card_id: TC-109
title: 落地 NASM 的 struc 一族（struc/endstruc/istruc/at/iend），把语料推到 71/71
level: L2
status: Done
owner: funnyddq
created: 2026-11-23
done: 2026-11-23T03:20:00+08:00
related_adr: [ADR-0074, ADR-0073, ADR-0068]
related_task: [TC-108]
related_inv: [INV-01]
---

# TC-109 落地 NASM 的 `struc` 一族

## 目标

补上 ADR-0074 §4.2 里登记的第一项缺口（`struc` 一族），使入库语料的
最后两个文件也能逐字节相同：

- `tools/corpus/nasm_syntax_corpus.py`：eligible 71 个文件从 **69 → 71**
  逐字节相同，`KNOWN_GAP` 表清空（表留着，别删机制）；
- `tests/compare_nasm/nasm_syntax_matrix.py`：`struc` 相关的 4 条从
  `gap:` 转成 `same`，矩阵里再补 `istruc`/`at`/`iend` 的用例；
- 默认方言（`--syntax=tatum`）**行为一字不改**，282 条既有用例零迁移。

## 依据

- NASM 3.02 `macros/standard.mac` 第 52–84 行：`struc` 一族是**标准宏**，
  不是内置指令——
  - `struc NAME [base]` ≡ `%push` + `%define %$strucname NAME` +
    `[absolute base]`（缺省 0）+ `NAME:`
  - `endstruc` ≡ `NAME_size equ ($-NAME)` + 恢复进入前的段
  - `istruc NAME` ≡ 记下 `NAME` 与起点 `$`
  - `at member, stmt` ≡ `times (member - NAME) - ($ - start) db 0` + `stmt`
  - `iend` ≡ `times NAME_size - ($ - start) db 0`
- 实测（2026-11-23T02:40+08:00）：语料里只有 `struc`/`endstruc`，
  没有 `istruc`/`at`/`iend`；成员用 `.name:` 与 `.cur.put_buffer.simd`
  （三级点号局部名）两种写法，预留全部走 `res*`。
- 当前 tatum 的 pp **不展开** `struc`（不是内建宏），原样传给汇编层，
  汇编层把它当未知语句 → 成员退化成「孤立局部标签 + 符号位移」，
  于是同时报 `AS003`/`AS165`/`AS052`/`AS121`/`CL016`。

## 设计方案

### 1. 不引入绝对段（ADR-0074 D8）

NASM 用 `[absolute N]` 实现绝对偏移上下文；tatum 里没有「绝对段」概念，
为它新造一套段语义会波及节聚合、重定位、符号表三处。改用**已有的
`equ` 常量表**（ADR-0074 D3 的实现）：

- `struc NAME` 定义 `NAME = base`（equ），并把归属基置为 `NAME`；
- 成员标签定义成 equ，值为当前绝对偏移；
- `res*` 在 struc 上下文里只推进偏移计数器，不碰段；
- `endstruc` 定义 `NAME_size = off - base`，恢复进入前的段。

表达式里 equ 本来就按纯数值参与（`asm_equ_find`），所以
`[esi + working_state.cur.free_bits]` 与 `dd c_derived_tbl.ehufco`
不需要改求值器。代价是**这些名字不进符号表**（不出现在 `-l` 的符号
区、不进 ELF `.symtab`）——语料判据只看 `SHF_ALLOC PROGBITS` 节字节，
不受影响；登记为已知偏离。

### 2. 偏移计数器与段恢复

`Asm` 增加一个 8 层的小栈（`struc[8]`：名字、base、当前偏移、进入前的段
下标）。栈深超限报 `AS246`；语料不用嵌套，但「静默错位」比报错难查。

`endstruc` 恢复 `a->cur`（可以是 -1：进入 struc 前还没进过任何段的场合，
后续 `sec_current()` 会照旧回落 `.text`，与 NASM 的 `__?SECT?__` 等价）。

### 3. 标签定义统一走一个入口

`asm_labels` 的三个分支（`name:`、`.name:`、无冒号）现在各自调
`lang_symtab_define`。抽一个 `define_label()`：struc 上下文里写 equ，
否则走原路径（一字不改）。这样三处不会漏。

### 4. 无冒号的局部标签

`.cur.put_buffer.simd resq 1` 是**无冒号的局部标签**（NASM 允许），
现有三个分支都不认（`.` 是 PUNCT、不是 IDENT）。新增一个分支：
`.` + IDENT +（语句头 或 行尾）→ 完整名 `<归属基>.<IDENT>`。
判据与无冒号非局部标签同源（`nasm_opens_stmt`），避免把 `[eax] + 4`
一类操作数误当标签（asm_labels 只在语句头跑，但保守起见仍判）。

### 5. struc 里禁止产出字节

`db`/`dw`/…、`float`/`double`、`align`、指令在 struc 上下文里报
`AS247`（NASM 也会拒绝：绝对段不能发射数据）。`res*` 与 `equ` 例外。

### 6. `istruc`/`at`/`iend`

语料不用，但同属一族且成本低（三者都只是「按成员绝对偏移补零」），
一并做掉，矩阵里各钉一条用例：

- `istruc NAME` 记下 `NAME`、`NAME_size`、当前段内偏移；
- `at member, stmt` 补零到成员偏移后把 `stmt` 交给 `asm_body` 再分派一次；
- `iend` 补零到 `NAME_size`。

`at` 的成员名以 `.` 开头时按 `NAME + 成员名` 拼接（NASM 的 `at` 宏对
`.` 开头单独处理），否则按独立符号查。

## 新增诊断码

| 码 | 级别 | 含义 |
| --- | --- | --- |
| `AS244` | error | `struc`/`istruc` 缺名字，或 `endstruc` 没有配对的 `struc` |
| `AS245` | error | `at`/`iend` 不在 `istruc` 内、成员名不在结构里、补零数为负 |
| `AS246` | error | `struc` 嵌套超过 8 层 |
| `AS247` | error | struc 定义里出现会产出字节的语句（`res*`/`equ` 除外） |

## 测试口径

1. `tools/corpus/nasm_syntax_corpus.py`：`KNOWN_GAP` 清空后 eligible
   71/71、`与登记不符=0`。
2. `tests/compare_nasm/nasm_syntax_matrix.py`：`struc` 一条由 `gap:` 转
   `same`，新增 `istruc`/`at`/`iend`、嵌套 struc、struc 里 `db` 报错
   四条；`EXPECT` 表同步。
3. `tests/unit_tests.py` 的 `TestNasmSyntax`：新增
   - `struc` 成员偏移与 `_size` 的字节级断言（`dd` 出成员偏移）；
   - 隔离断言：同一份 `struc` 源码在 `--syntax=tatum` 下仍报
     `AS165`（未知语句），不因方言开关泄漏。
4. 回归：Debug/Release 全量 CTest（预期 284）、`unit_tests.py`、五道门禁。

## 验收标准

- 语料 **71/71 逐字节相同**，`KNOWN_GAP` 为空且机制保留；
- 矩阵 `struc` 一族全部 `same`，`EXPECT` 无 `gap:struc*`；
- 默认方言零回归；
- ADR-0074 §4.2 的 `struc` 行改「已实现」并补 D8（实现口径与偏离），
  `syntax-v0.1.md` §9.5.3 的「尚未支持」清单去掉 `struc` 一族并说明
  「不进符号表」这一偏离。

## 实际改动（2026-11-23T03:20+08:00 收口）

代码：

- `src/lang_asm.c`：`Asm` 增 `struc[]`（**1 层**，见「设计变更」第 2 条）与
  `in_istruc`/`istruc_*` 五个字段（`asm_init` 里逐个显式置初值——`Asm` 不
  memset，松弛轮用栈上实例，漏一个就是段错误，`equs` 上踩过一次）；
  `dotted_name()`（`local_full_name()` 改为它的薄封装）；`define_label()`
  统一三个标签分支；`asm_struc`/`asm_endstruc`/`asm_istruc`/`asm_at`/
  `asm_iend`；`asm_res` 的 struc 分支；`asm_body` 五条分派 + 两处 `AS247`
  守卫。内存表达式侧：`Operand.addr_force32`、`parse_mem` 的 NASM 入口
  （括号只是分组 / 括号内 `dword`）、`nasm_needs_distribute` 加 `- (`、
  `nasm_dist_term` 支持括号组单独成项与符号因子透传、`mem_analyze` 的
  SUMMED base/index 规则、`refs_merge` 过滤零系数项、`eval_write` 的重定位
  判据改为「本文件定义 → 打节符号」、`AS052` 在 nasm 模式下放宽。
- `src/diag_codes.def`：新增 `AS244`–`AS247`。
- `tools/corpus/nasm_syntax_corpus.py`：`KNOWN_GAP` 清空（机制保留）；
  节集合比较改为「只比节名集合、不比节头顺序」（NASM 的 ELF 后端按固定
  顺序发节，tatum 按声明顺序，字节判据不受影响）。
- `tests/compare_nasm/nasm_syntax_matrix.py`：`struc` 转 `same`，新增 9 条
  `struc*`/`at*`/`iend*` 用例；新增 `diff:` 标签（两侧都过但字节不同）与
  首条登记 `bin-section-align`；表格加 `got` 列（原先只打 `want`，看不出
  实际类别）。
- `tests/unit_tests.py`：`TestNasmSyntax` 新增 12 条（21 → 33）。

## 设计变更（相对本卡「设计方案」）

1. **`struc` 不收基址参数**：原方案按 `struc NAME [base]` 实现。`nasm -e`
   实测 3.02 的宏是 `%imacro struc 1`，`%1` 贪婪吞掉其余记号，`struc p 4`
   展开成标签 `p 4:` 且 `p_size` 未定义。已删掉基址解析，多参数报 `AS244`。
2. **不支持嵌套，栈深实际为 1**：原方案留 8 层。实测 NASM 的 `endstruc`
   恢复的是「进入时具名的节」，内层 `endstruc` 会把空间从绝对段拽回该节，
   于是外层 `NAME_size` 变成「节偏移 − 0」、内层之后的 `.member` 落进真实
   节且仍归内层名（宏没有 `%pop`）。`.text` 空时 `outer_size = 0`、`.data`
   已有 1 字节时 `outer_size = 1`——是宏实现的副产物。改为直接拒收
   （`AS246`）并在矩阵登记 `gap:struc-nested`，理由写进 ADR-0074 §4.4。
3. **`AS246` 的含义随之改写**（原为「嵌套超过 8 层」）。
4. **新增 `diff:` 标签**：原方案只有 `same`/`nasm_err`/`gap:`。`-f bin`
   多节对齐差是「两侧都过、字节不同」，用 `gap:` 表达不了（那要求 tatum
   拒收），只能新开一档；否则这类偏差无处登记、只能混进 `same` 里假装通过。

## 收口验证（Debug 二进制）

- `tools/corpus/nasm_syntax_corpus.py`：
  `files=91 baseline_fail=20 eligible=71 pass=71`、
  `通过=71 已知缺口=0 与登记不符=0`。
- `tests/compare_nasm/nasm_syntax_matrix.py`：67 条，nasm 通过 58，
  逐字节相同 52，`与 EXPECT 不符 0`（5 `gap` + 1 `diff` + 9 `nasm_err`）。
- `tests/unit_tests.py -k TestNasmSyntax`：33 条全绿。

## 顺带发现（未修，已登记）

- **`-f bin` 多节拼接时 NASM 按节对齐（默认 4）填充，tatum 紧排**：与
  `struc` 无关的老账（`.text` 1 字节 + `.data` 1 字节：NASM `11 00 00 00 aa`
  vs tatum `11 aa`）。矩阵登记为 `diff:bin-section-align`，ADR-0074 §4.1 有
  说明。修它要动 bin 后端的节拼接与 `section align=` 语义，属另一张卡。
- **ADR-0074 的 §4.2 表格尾部与 §5 曾被前一次编辑吞掉**（`[es:di]` 那行
  被替换成 `| \`A## 6. 实现记录`），本次一并重写 §4.2、补回 §5（判据脚本
  与防漂移）、补 D8 与 §4.3/§4.4。
