---
title: 收窄点的语义与 --number-overflow 两档
adr_id: ADR-0068
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-22
source_of_truth: true
---

# ADR-0068 收窄点的语义与 `--number-overflow` 两档

- **状态**：Accepted（funnyddq 2026-11-22 选定「丙」：默认仍是 error，
  新增 `--number-overflow <error|warn>`，warn 档复刻 NASM 的
  warning + 截断 + 照常出产物。语言可见行为 + CLI 契约 + 配置项，按
  `process/change-control.md` §1 属 L2，要 ADR + 任务卡 TC-102）
- **日期**：2026-11-22
- **影响范围**：`src/lang_asm.c`（值域检查与数据写出）、`src/cli.c`、
  `src/config.c` / `src/config.h`、`include/tatum/tatum.h`、
  `src/lang_asm.h` / `src/lang_run.c`、`src/diag_codes.def`（新码
  `AS241`）、`docs/syntax-v0.1.md` §9.7、`docs/keywords.md`、
  `docs/03-requirements.md`（FR-96）、`docs/07-traceability.md`
- **相关**：ADR-0031（D2 不静默截断）、ADR-0039（多错误恢复）、
  ADR-0051（`%assign` 纯数值）、ADR-0057（抑制表）、ADR-0061（`trunc`）、
  FR-72 / FR-80 / FR-91、TC-101

## 1. 背景

上一轮讨论的起点是一句 NASM 手册的转述：**表达式按 64 位整数求值，然后
根据使用位置调整到适当大小**。核对下来，我们缺的不是求值模型——`int64_t`
求值、环绕语义、`bits` 模式与表达式位宽不串，这三条已经与 NASM 逐字节
一致（`dq 0x7FFF…FFFF + 1` → `…80`、`dq 0xFFFF…FFFF + 1` → 全零、
`dq -2^63-1` → `FF … 7F`，`bits 16` 下 `dw 0x12345` 不按 16 位环绕）。
缺的是**「调整」那一步的策略**。

现状是「一律拒收」：`db 300`、`mov al, 300`、`dw 0x12345` 都报 `AS023`、
rc=1、不出产物。NASM 默认是「warning + 截断 + 照常出产物」。于是同一份
在 NASM 下能编过的源码，在我们这里过不去。

但「跟着 NASM 把默认改成 warning」是错的，见 §2 的第三条实测。真正的
问题是本项目**没有升降级机制**：诊断体系是单向的（warning 可按码/前缀
抑制，error 不可），没有 `-Werror` / `-Wno-error` 这一层。所以这件事
不是「改一个默认值」，而是补一个缺失的机制。

## 2. 实测（NASM 3.02 与 tatum Debug，2026-11-22）

| 写法 | NASM 3.02 | tatum 现状 |
| --- | --- | --- |
| `db 300` | `warning: byte exceeds bounds` → `2C`，rc=0 | `error[AS023]`，rc=1 |
| `dw 0x12345` | `warning: word exceeds bounds` → `45 23`，rc=0 | `error[AS023]`，rc=1 |
| `dd 0x1FFFFFFFF` | `warning: dword exceeds bounds` → `FF FF FF FF` | `error[AS023]`，rc=1 |
| `mov al, 300` | `warning: byte exceeds bounds` → `B0 2C`，rc=0 | `error[AS023]`，rc=1 |
| `push 0x100000000` | `warning: signed dword exceeds bounds` → **`6A 00`** | `error[AS023]`，rc=1 |
| `mov rax, 0x100000000` | `48 B8 00 00 00 00 01 00 00 00`，无告警 | 同字节 |
| `dq 1 << 64` | `01 00 …`（计数按 `& 63` 屏蔽），无告警 | `error[EX011]` |

三条关键观察：

1. **NASM 的严厉度是开关，不是语言属性。** `-Werror`（或按类
   `-Werror=number-overflow`）把同一条从 warning 变成 error、rc 从 0 变 1；
   `-w-number-overflow` 则完全静默。也就是说 NASM 的模型是「64 位求值 +
   按位置收窄 + **默认只警告**」，「拒绝出产物」在 NASM 里是用户选的模式。
   我们缺的正是这一层选择权。
2. **NASM 在 `push 0x100000000` 上让截断污染了形式选择。** 它先判定
   「值装不进 imm8」，却据此改用 `6A`（imm8 符号扩展）再截断成 0 ——
   编出来的是 `push 0`。该指令明明有 `68 id`（imm32）形式。这不是
   「收窄」，这是「形式选择被截断反向污染」。它证明：**有些位置的
   值域决定的是「选哪个字段」，另一些位置决定的只是「字段里装什么」**。
   后者能定义截断，前者不能。
3. **`trunc(...)` 与「允许截断」不是同一范围。** `trunc` 只认四个数据
   伪指令的数据项（`db trunc(x)` 可以，`mov al, trunc(300)` 报 `AS013`
   ——`trunc` 是操作数外壳不是表达式函数），且拒绝需要重定位的符号
   （ADR-0061 D3）。而 NASM 的 `number-overflow` 覆盖数据与立即数两类位置。
   把 `trunc` 当成「避免告警的通用办法」会漏掉指令立即数那半边。

## 3. 决策

### D1 把「收窄点」定义为两族

**收窄点**（narrowing site）指「字段宽度由编码结构或伪指令固定、而表达式
值是 64 位整数」的位置。按「截断是否有定义」分两族：

- **A 族（字段宽度固定，截断即语义）**：数据伪指令的每个数值项
  （`db`/`dw`/`dd`/`dq`）、指令立即数字段（`ib`/`iw`/`id`/`io`/`idz`/
  `ibs` 之外的固定宽字段）、8 位立即数操作数（`pextrb` 一类）、8 位端口号。
  这些位置的字段长度**不依赖值**，取低 N 位是定义良好的：`db 300` 与
  `db 300 & 0xFF` 是同一串字节。
- **B 族（值域参与形式选择）**：`imm8` 符号扩展短形式（`83`/`6A`/`6B`）
  的可行域判定、`AS200`（64 位操作数取符号扩展 32 位立即数）、`AS201`
  （负移位计数）、`AS205`（分支目标越界）、`EX011`（移位计数）。这些
  位置决定的是「用哪个形式」，截断后字节含义就变了——§2 观察 2 的
  `push 0x100000000` 就是反例（退化到 imm8 之后 `push 0`）。
  实现上它们**不经过** `check_value()` / `emit_value()`，各有专用判据。

分组的判据是「**这个值决定字段装什么，还是决定选哪个字段**」，不是
「截断后语义变不变」——后者对所有位置都成立（`mov al, 300` 出 `B0 2C`
也是「push 44」）。A 族能定义截断，是因为字段宽度已经由指令/伪指令
固定，剩下的只是「装低位」；B 族不能，因为退化形式之后连「该有几个
字节」都变了。

### D2 新增 `--number-overflow <error|warn>`，默认 `error`

- 命令行：`--number-overflow error|warn`，取值非法按用法错误拒绝
  （`CL001`，退出码 2），与 `--branch-relax` 同形态。
- 配置键：`"number-overflow": "error" | "warn"`，默认 `"error"`。
  优先级沿用「命令行 > 配置文件 > 内置默认」，与其它键一致。
- 作用域：只对 `--frontend=lang` 生效（preproc 前端不做值域检查）。

默认值保持 `error` 的理由：现有契约（FR-72 / FR-80 ②）是「不静默编出
值错的字节」，默认改成 warning 会在用户无感的情况下改变产物。NASM 的
默认值不是我们要对齐的对象——**它的机制**才是。

### D3 warn 档只覆盖 A 族；B 族恒为 error

`warn` 档下 A 族越界：报一条 warning、把值截断到字段宽度、照常写出字节、
退出码仍为 0。B 族不降级，仍报 `AS200`/`AS201`/`AS205` 并拒收（`imm8`
符号扩展形式的兜底仍报 `AS023`）：那里没有「按固定字段截断」这个语义，
只有「编码错了」。若用户在 B 族位置需要低位，正确写法是改源码
（`& 0xFF`、`trunc(...)`）或换形式。

**`push 0x100000000` 不属于 B 族。** 它走 `68 id`（固定 imm32 字段），
warn 档下报 `AS241`、写出 `68 00 00 00 00`——这是「imm32 字段的低位」，
符合 D1 的定义。它与 NASM 的 `6A 00` 字节不同，差别正是在于 NASM 让
截断污染了形式选择（观察 2），而我们没有。两家都得不到「push 2^32」，
因为这颗指令本来就没有这个形式。

这条是本案与「无脑对齐 NASM」的分界线。NASM 在 B 族的做法（§2 观察 2）
是产出错误的字节，我们不跟随。

### D4 warn 档用新码 `AS241`，不复用 `AS023`

`AS023` 在 `src/diag_codes.def` 登记为 `error`，而 error 码**不可抑制**
（ADR-0057 D1，`diag_suppress_check` 直接返回 `DIAG_SUPPRESS_IS_ERROR`）。
同码两级别会让「可抑制性」变成运行时属性，抑制表就不再是静态可判的。

按 ADR-0056 D8「同一段文案在不同语义下必须拆码——尤其当修复动作不同时」，
两档的修复动作本就不同：`error` 档要改源码，`warn` 档要改选项（或抑制）。
故新增 `AS241`（`warning`）：

```
value 300 out of range for db, truncated to 8 bits
```

文案保留 `value … out of range for …` 的主干（与 `AS023` 同读法），
尾部说明已截断及其位宽——用户看日志就能知道「出产物了、但字节被收窄」。

### D5 warn 档的诊断可被 `--suppress AS241` 静默

`AS241` 是 warning 级，自动落入现有抑制机制（`--suppress` / `TATUM_SUPPRESS`
/ 配置 `"suppress"` 三来源并集，ADR-0057 D3），与 NASM 的
`-w-number-overflow` 同构。**静默不改变产物**：字节仍然截断写出，只是
不再报告。默认不静默。

### D6 两档都不改变编码长度与两趟定长

A 族的字段长度由形式/伪指令决定，与值无关；`check_value` 只在第二趟
（`a->pass == 2`）执行，`emit_value` 也只在第二趟调用。所以 warn 档
只影响「第二趟的诊断级别与是否继续写字段」，**布局与第一趟逐字节相同**。
这条要在用例里钉住（同一输入两档产物相同，只有 stderr 与退出码不同）。

### D7 `trunc(...)` 与 warn 档是两件事，不互相替代

| | `trunc(expr)` | `--number-overflow warn` |
| --- | --- | --- |
| 粒度 | 逐个操作数 | 全局 |
| 覆盖 | 四个数据伪指令 | A 族全部（含指令立即数、端口号） |
| 重定位符号 | 拒绝（`AS239`） | 不涉及（字段本就不检查） |
| 诊断 | 无 | `AS241`，可抑制 |
| 语义 | 编译期断言「我只要低位」 | 全局放宽「越界就截断」 |

`trunc` 是**逐点显式**的，warn 档是**全局默认**的。数据伪指令上两者同字节，
但 `trunc` 覆盖不到指令立即数（`mov al, trunc(300)` 是 `AS013`），所以
「用 `trunc` 就能完美避免告警」不成立——它只是四个伪指令上的解法。

### D8 移位计数偏离登记为「刻意偏离」，不跟随 NASM

`dq 1 << 64` 在 NASM 里按 `& 63` 屏蔽成 `1 << 0` 且不告警；我们报 `EX011`
拒收。这条**不在本 ADR 的放宽范围内**：`& 63` 屏蔽的是「移位计数的 UB
邻域」（x86 硬件只取低 5/6 位），与「字段太窄装不下」不是同一类事——
前者会让用户以为算的是 64 位，后者至少字节是同一个数的低位。保持
`EX011`，并在 `syntax-v0.1.md` §9.7 的偏离清单里**显式登记**（此前
只有值域那条登记过，移位这条一直没写）。

### D9 字符常量的转义口径统一到「解码后」，`PP027` 收窄到 ≥2 字节

> **已被 ADR-0069 取代**：「统一到解转义」这条语义结论作废——转义只属于
> 反引号（ADR-0069 D1）。本节的基础设施结论保留：`expr_charconst_nbytes()`
> 作为「解码后字节数」的唯一出口、`EX055` 作为解码错误码、`PP027` 按
> ≥2 字节判定，这三条都在 ADR-0069 的 `quote_decode()` 之上继续生效。

查 `PP027` 的判据时发现两个前端对字符常量的转义口径不一致：

- `src/expr.c` 的 `parse_charconst`（preproc 表达式）**不解转义**，按原文
  字节数打包：`%assign X '\n'` 折成 `0x6E5C` = 28252（`\` 与 `n` 各一字节）。
- `src/lang_asm.c` 的 `decode_quoted`（lang 前端）**解转义**：`db '\n'`
  出 `0A`。
- 而 `decode_char_const` 的注释写着「与 `%` 前端 expr.c 的 parse_charconst
  一致……两个前端的字符常量不再各说各话」——注释与实现相反。
- `syntax-v0.1.md` §4 已经写明「两者都支持转义：`\\`、`\'`、`\"`、`\n`、
  `\r`、`\t`、`\0`、`\xHH`」，是**文档许诺了一致性，实现没做到**。

三种口径互斥，按「文档是契约、实现服从文档」定案：

1. **preproc 改为解转义**，转义集合与 `decode_quoted` 完全相同；两条出口
   共用同一份解码实现（`parse_charconst()` 与 `expr_charconst_nbytes()`
   都走 `decode_charconst()`，不复制逻辑）。`%assign X '\n'` 从 28252
   变 10、`db X` 从 `AS023` 变 `0A`。新增 `EX055`（转义序列非法：未闭合、
   未知转义、`\x` 后不是两位十六进制——三处修复动作相同，共用一个码）。
2. **`PP027` 收窄到「解码后 ≥2 字节」**。`%assign K 'A'` 折成 65 不丢
   任何信息，`%define K 'A'` 之后 `db K` 还是 `41`，那条「改用字符串宏」
   的建议在单字节场景是错的、纯噪声。只有 ≥2 字节（`'ab'` → 25185）才是
   「按数值用会丢字节」。
3. **不跟随 NASM 的单引号语义**。NASM 不解单引号转义（`db '\n'` 出
   `5C 6E`），我们保持「单双引号等价、都解转义」——这是 §4 的既有契约，
   改回去要推翻它，影响面比本条大得多。

这条同时堵住了 trunc 最危险的一处：修复前 `db trunc(X)` 在
`%assign X '\n'` 下静默输出 `5C`（把 28252 的末字节当成了 `'\n'`）；
修复后 `X` 本来就是 10，`trunc` 只是把 10 写成一字节，不再掩盖错误。

## 4. 否决的方案

- **甲 直接把默认改成 warning + 截断**（完全对齐 NASM 默认）。会推翻
  FR-72 / FR-80 ② 的「不静默编出值错的字节」，且默认行为变更会让既有
  用户的产物字节悄悄变化；`trunc` 也随之空心化（它存在的唯一理由就是
  「显式跳过 `AS023`」）。否决。
- **乙 只把 64 位模型写成条款，不加开关**。语义收口，但「能过 NASM 的
  源码过不了我们」这个现实问题无解，等于要求用户自己发明 `-Werror`
  这种我们并不支持的惯例。否决。
- **丙′ 只推广 `trunc` 到指令操作数**（让 `mov al, trunc(300)` 合法）。
  这会把 `trunc` 从「数据伪指令的操作数外壳」升级成「通用表达式函数」，
  与 ADR-0061 D4「`trunc` 不是表达式函数、`db foo(1)` 仍报 `AS013`」冲突，
  且仍解决不了「我不想逐个写 `trunc`」的批量场景。否决。
- **丁 复用 `AS023` 发 warning**。见 D4：error 不可抑制，同码两级别会
  让抑制表失去静态可判性。否决。

## 5. 后果

- **默认行为不变**：不加新选项时，所有既有用例、golden、fuzz 语料的
  字节与退出码零变化。
- **可选的源码兼容**：`--number-overflow warn` 下，`db 300` / `mov al, 300`
  一类与 NASM 同语义（warning + 截断 + 出产物）。**不承诺与 NASM 逐字节
  相同**：形式选择不受截断影响，所以 `push 0x100000000` 在我们这里是
  `68 00 00 00 00`、NASM 是 `6A 00`。这一点必须写进 `syntax-v0.1.md`，
  否则会被当成「对齐了 NASM」。
- **B 族不受该选项影响**：符号扩展 imm8 的兜底（`AS023`）、`AS200`、
  `AS201`（负移位）、`AS205`（分支越界）、`EX011`（移位计数）照旧拒收。
- **新公开常量**：`include/tatum/tatum.h` 增
  `TATUM_NUMBER_OVERFLOW_ERROR`（0）/ `TATUM_NUMBER_OVERFLOW_WARN`（1）
  与 `TatumOptions.number_overflow`，与 `branch_relax` 同形态。
- **文档**：`syntax-v0.1.md` §9.7 的「数据伪指令数值越界」一条要改写
  （把「一律拒收」改成「默认拒收，`warn` 档截断」），并新增「收窄点两族」
  与「移位偏离」两段；`keywords.md` 补选项与配置键；`03-requirements.md`
  增 FR-96；`07-traceability.md` 增行；`diagnostics.md` 由生成器重出。

## 6. 验证

- **单元**（`test_lang_asm.c`）：warn 档下 `db 300` → 字节 `2C` + 一条
  `AS241` + rc=0；`mov al, 300` → `B0 2C`；B 族 `push 0x100000000` 在
  warn 档下**仍然**报 `AS023`；两档产物字节相同（D6）。
- **配置**（`test_config.c`）：`"number-overflow"` 键解析、非法值拒收、
  默认 `error`、`--show-config` 往返。
- **CLI**：非法取值 → `CL001` + rc=2；`--help` 列出该选项。
- **Golden**：一条 warn 档字节级用例（`db`/`dw`/`dd` 越界 + 一条立即数），
  断言十六进制产物；并复用 `run_pipeline_fail.cmake` 的负例证明默认档仍拒收。
- **抑制**：`--suppress AS241` 下 stderr 无输出、产物字节不变。
