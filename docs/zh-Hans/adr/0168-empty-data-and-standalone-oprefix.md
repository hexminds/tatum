---
title: P20 第四十五批：空数据声明、空 org 与独立 o16/o32 前缀
adr_id: ADR-0168
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-03
source_of_truth: false
---

# ADR-0168 P20 第四十五批：空数据声明、空 org 与独立 o16/o32 前缀

- **状态**：Accepted（2026-12-01T23:07:55+08:00 用户经选项卡片确认「按方案开工」；
  2026-12-01T23:03:47+08:00 用户选定「伪指令/前缀批」方向）
- **日期**：2026-12-01
- **影响范围**：`src/lang_asm.c`、`tests/unit/test_lang_asm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`、`docs/syntax-v0.1.md`、
  `docs/plan/roadmap.md`、`docs/development-status.md`、`docs/development-log.md`、
  `docs/comparison/nasm-insn-coverage-audit-2026-11.md`、`.ai/sessions/`
- **相关**：ADR-0115（覆盖审计）、ADR-0074（NASM 方言）、ADR-0009 D?（org 位置语义，
  见 `syntax-v0.1.md` §9.2）、ADR-0020 D1（`want_size_prefix` 单点判据）

## 1. 背景与问题

P20 审计剩余 34 条候选里有 11 条集中在前端伪指令与语句前缀，本仓与 NASM 3.02 的差别如下（NASM 3.02 `-f bin`、
默认 `bits 64` 实测，`temp/probe-pseudo.txt`）：

| 候选 | NASM | tatum | 本批决策 |
| --- | --- | --- | --- |
| `db` / `dw` / `dd` / `dq`（无操作数） | 成功、0 字节、发 `db-empty` warning | `AS127` | D1：接受，0 字节 |
| `dt` / `do` / `dy` / `dz`（无操作数） | 成功、0 字节、同上 warning | `AS121` | D1：接受，0 字节 |
| `org`（无操作数） | 成功、0 字节、发 `pp-macro-params` warning | `AS143` | D2：接受，0 字节，不改变位置 |
| `o16`（独立一行） | `66`（bits 32/64），0 字节（bits 16） | `AS121` | D3：接受，按模式发前缀字节 |
| `o32`（独立一行） | `66`（bits 16），0 字节（bits 32/64） | `AS121` | D3：接受，按模式发前缀字节 |

11 条全是**前端行为**，不触及指令编码表、能力键或生成物；
共同点是 NASM 对空声明/独立前缀只发 warning（非 error），而本仓此前一律报错。
这些 warning 属于 `db-empty` / `pp-macro-params` / `other`（冗余前缀），
不是字节契约，本批不引入 warning 码，只让产物与 NASM 逐字节一致（与既有「warning 不进判据」口径相同）。

## 2. 上游依据与实测字节

NASM 3.02 `-f bin` 实测（`temp/probe-pseudo.py`）：

- 空声明：`db`/`dw`/`dd`/`dq`/`dt`/`do`/`dy`/`dz` 单独一行均为 0 字节，
  只发 `warning: no operand for data declaration [-w+db-empty]`。
  带整数操作数的 `dt 1` 等被 NASM 拒绝（`integer supplied as 80-bit data`），本仓维持现状。
- `org` 单独一行 0 字节；`org 0x100` 之后再来一个无参 `org` 不改变已设的 origin；
  `db 1` 之后的无参 `org` 也不报位置错误。
  NASM 的无参 `org` 是「多行宏没有取 0 参数」的 warning，等价于空语句。
- 独立前缀：bits 64 下 `o16` = `66`、`o32` = 空；bits 16 下 `o16` = 空、
  `o32` = `66`；bits 32 下 `o16` = `66`、`o32` = 空。
  这与本仓 `want_size_prefix(a, 2)` / `want_size_prefix(a, 4)`
  的判据一致——独立前缀行只在「请求宽度不等于本模式默认操作数宽度」时发 `0x66`。
- 独立前缀**不持久**：`o16\nmov eax,1` = `66 b8 01 00 00 00`（`66` 只属前一行，
  `mov eax,1` 仍按原宽度编）；`o32\nmov ax,1` = `66 b8 01 00`（`o32` 行不发字节，
  第二行照常发 `66`）。因此不能把它实现成「改变后续指令默认尺寸」的状态位。
- 重叠前缀：`o16` 连写两行 = `66 66`（逐行独立，不做去重）；
  `o16 o32` 同一行 NASM 报 `conflicting prefixes`，本批不覆盖同一行的多前缀写法。
- 对照：`o64` 在 bits 64 下 NASM 自身触发
  `instruction length changed during code generation (0 -> 1)`
  的内部 panic；`a16` 在 bits 64 下报
  `impossible combination of address sizes`。这两条不在审计候选，本批不跟进。

## 3. 决策

**D1 空数据声明接受、0 字节**：在 `asm_data()` 的「无操作数」分支（AS127）
改为成功并返回，不写任何字节、不抬 `max_align`、不改变 `seen_stmt`（保持「无输出语句」
的清单口径）。四条既有 `db`/`dw`/`dd`/`dq` 与四条新登记的
`dt`/`do`/`dy`/`dz` 共用这一分支。`dt`/`do`/`dy`/`dz` 只在「无操作数」
时放行：带整数仍由 NASM 拒绝的同一理由报 `AS011`；
带浮点/串的 80/128/256/512 位格式本仓不支持，维持现状（本批只消化审计候选的空写法，
不扩成通用宽数据伪指令）。（2026-12-03 补记：ADR-0198 已另行扩展这四条伪指令的字符串写法；
整数改报 `AS275`。ADR-0199 已补上 `dt/do` 的 80/128 位浮点初值，
`dy/dz` 的浮点仍报 `AS276`。本条「本批」的范围不变。）

**D2 空 `org` 接受、0 字节**：`asm_org()` 在「无操作数」分支不再报 `AS143`，
改为直接成功返回，不设 origin、不置 `seen_org`、不检查是否首条语句；等价 NASM 的「空宏调用」。
既有的 `org expr` 位置约束（首条、至多一次、flat binary）零变化。

**D3 独立 `o16`/`o32` 前缀**：在 `asm_body()` 识别 `head` 为
`o16`/`o32` 且该语句除前缀外无其他记号时，按 `want_size_prefix(a, 2)`
/ `(a, 4)` 决定是否向当前节直接写一个 `0x66`（第一趟只加长度、第二趟写字节），
不设任何跨语句状态，不进入 `insn_db_lookup()`。语句后跟指令的写法（`o16 nop`、
`o16 mov ax,1`）仍按现状报 `AS121`/`PA006`——那是「语句前缀修饰下一条指令」
的语义，属于另一批（见 §4）。其它前缀词（`o64`/`a16`/`a32`/`osp`/`asp`）不在本批。

**D4 清单与诊断口径**：独立前缀产生的 `66` 计入 `LST_KIND_INSN`（与既有 `rep`/段前缀一致，
因为它是真实输出字节）；空数据/空 `org` 不产字节，
维持 `seen_stmt` 既有语义。不新增诊断码，**已登记码仍 504**；
删去一处 `AS127` 与一处 `AS143` 调用点，
`docs/diagnostics.md` 重新生成后调用点 **883→881**、覆盖率仍 100%。

**D5 审计判读**：11 条候选全部转正，预期审计候选 34→**23**、
两侧成功 1244→**1255**、未定 599 不变；报告用 `--check` 逐字节复核。
其余 23 条（APX、未来 ISA、NASM 怪例等）留后续批次。

## 4. 被否决的方案

| 方案 | 否决理由 |
| --- | --- |
| 把 `o16`/`o32` 实现成「改下一条指令默认操作数尺寸」的状态位 | 实测不持久（`o16\nmov eax,1` 第二行仍按原尺寸编）；状态实现会多出 `66 66`，与 NASM 字节不符。本批只做独立前缀行 |
| 同一行支持 `o16 o32` / 多前缀重叠 | NASM 自己对冲突前缀报错；冗余前缀只发 warning，不是字节契约，且需改前缀解析路径 |
| 顺手实现 `o16 nop` 等「前缀修饰指令」 | 要改 `enc_insn_db()` 的形式匹配与 `want_size_prefix()` 的入参语义，影响所有指令族；超出本批「前端伪指令」范围，需另立 ADR/TC |
| 把 `dt`/`do`/`dy`/`dz` 扩成通用宽数据伪指令（浮点 80/128 位、串 256/512 位） | 需要 80/128 位浮点位模式生成（`eval_float_bits` 当前只到 8 字节），是新能力；审计候选只覆盖空写法，按 ADR-0115 D5 不为「可能的候选」扩范围 |
| 跟随 NASM 对空声明发 `db-empty` warning | 本批判据是「产物逐字节一致 + 退出码成功」；新增 warning 码会改诊断契约与 Golden，且与既有「warning 不进对拍判据」口径冲突 |
| 跟进 `o64` / `a16` | NASM 自身 panic 或报地址尺寸不可能，不是本仓缺陷 |

## 5. 验证与风险

- **红阶段**：11 条源码在当前二进制分别报 `AS121`/`AS127`/`AS143`；
  对拍矩阵 `tc228-*` 在 tatum 侧失败。
- **正例**：空 8 条 + 空 `org` + 独立 `o16`/`o32` 的 bits
  16/32/64 六形态 + 重叠两行 `o16\no16`。字节期望全部来自 §2 的 NASM 实测。
- **负例**：`dt 1`、`do 1`（整数仍拒）、`o16 o32`（同行冲突）、
  `o16 nop`（前缀修饰仍报 `AS121`）、
  `org 1` 后接第二条 `org`（既有 AS141）、非 bin 格式下 `org`（既有 AS140）。
- **字节守卫**：`db 1` / `dw 1` / `dd 1` / `dq 1`、
  `float 1.0` / `double 1.0` 的既有字节零变化；`mov ax, 1` 在三种位宽的 `66` 判定不变。
- **矩阵**：新增 `tc228-*` 覆盖 11 条 + 六种位宽形态，
  全部 `same`；全量矩阵无新增不符。
- **审计**：重新生成报告，`--check` 复核；记录实测计数。
- **全量**：Debug/Release 构建 0 warning、CTest 各 284/284；文档门禁全绿。
- **风险**：`asm_data` 的空分支同时服务默认与 NASM 方言，
  须保持 `pass 1`/`pass 2` 行为一致（都不写字节）；`o16`/`o32` 的清单归类只影响 `-l` 统计口径，不影响字节。

## 6. 复审触发条件

- NASM 后续版本给空声明/`org` 改为 error，或给独立前缀定义持久语义时，重新取证。
- 若要求 `o16 nop` 一类「前缀修饰指令」与 NASM 一致，另立 ADR/TC（改形式匹配）。
- 若要求 `dt`/`do` 浮点初值（80/128 位），另立 ADR/TC 引入长双精度位模式生成。
