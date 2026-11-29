---
title: 换行处理与 NASM 兼容剩余缺口取证报告（2026-11-29）
doc_id: COMPARE-LB-NASM
version: 0.1
status: Draft
owner: funnyddq
last_reviewed: 2026-11-29
source_of_truth: false
---

# 换行处理与 NASM 兼容剩余缺口取证报告

> **本文件是一次取证快照，不是行为事实的权威来源。** 与
> [`../syntax-v0.1.md`](../syntax-v0.1.md)、
> [`../guide-user-manual.md`](../guide-user-manual.md)、
> [`../adr/0074-nasm-syntax-mode.md`](../adr/0074-nasm-syntax-mode.md) 冲突时
> 以那几份为准；回归数字（用例数、矩阵统计、诊断码数）一律以
> [`../development-status.md`](../development-status.md) 为唯一出处，本文只记
> 本次实测的原始结果与口径解释，不另立数字。
>
> 取证时点：**2026-11-29T13:22:20+08:00**。被测二进制：
> `build/bin/Debug/tatum.exe`（与 Release 树同源码）；探针输入落在
> `temp/line-cont-probe/`，不进 CTest。
> NASM 在本项目中的地位是「逐条字节对拍基线」，不是设计标准
> （见 [`../reference/sources.md`](../reference/sources.md) §1、S-02）。

## 0. 怎么读这份报告

| 章节 | 内容 | 读者 |
| --- | --- | --- |
| §1 | 换行/续行在两层里的分工与规则 | 使用者 |
| §2 | 本次实测的原始证据（命令、退出码、字节、诊断） | 复核者 |
| §3 | `--syntax=nasm` 剩余缺口清单（真实 gap 与有意偏离分开） | 移植者、维护者 |
| §4 | 发现的分层不一致（手册例子在默认前端下失败）与待办口径 | 维护者 |
| §5 | 复现方法 | 复核者 |

## 1. 换行与续行的两层机制

项目把换行处理分在两层，二者互相独立，`--frontend` 决定是否都经过：

| 层 | 代码位置 | 规则 |
| --- | --- | --- |
| 预处理读入层（文件源） | `src/preproc.c` 的 `read_logical_line_line()` / `read_logical_line_stream()` | 物理行以 `\` 结尾（必须是行尾最后一个字符）则删 `\` 并与下一物理行**直接拼接**；`\` 后有空白不续行；剥尾 `\r\n`；块注释未闭合时由 `src_next()` 继续取行并以 `\n` 拼接 |
| lang 词法层 | `src/lang_lexer.c`（`test_lang_lexer.c:254` 覆盖） | `()` / `[]` 内换行不结束语句（单一深度计数器 d）；`{}` 内换行仍结束语句；**不认 `\` 续行符**，见到反斜杠报 `LX004` |

推论：默认 `--frontend=asm` 先过预处理层，`\` 在到达 lang 之前已被合并，所以
`mov eax, \` + 下一行 `1` 可用；`--frontend=lang` 直接吃源码时同一写法报 `LX004`。
`--syntax` 与 `--frontend` 正交：`--syntax=nasm` 不改续行机制，两档方言下 `\
` 续行都由预处理层处理。手册
[`../guide-user-manual.md`](../guide-user-manual.md) §3.3 与
[`../syntax-v0.1.md`](../syntax-v0.1.md) §2.3 写的「没有反斜杠续行」指的是
**lang 方言自身的词法规则**，不是默认 `asm` 流水线的行为——两处描述各自成立，
但读者容易误读为「默认也不能写 `\`」。
[`../keywords.md`](../keywords.md) §1.6「`\` 之后有空白则不续行」同属预处理层口径，
与本次实测一致。

## 2. 实测证据

输入文件与结果（`-E` 的 CRLF 在表中显示为 `|`）：
`bits 32` + ` mov eax, \` + `1`。

| 命令（省略输入与 `-o`） | rc | 产物字节 / 展开文本 | 诊断 |
| --- | --- | --- | --- |
| 默认（无参数） | 0 | `b8 01 00 00 00` | — |
| `--syntax nasm` | 0 | `b8 01 00 00 00` | — |
| `--read-buffer 8`（环形流路径） | 0 | `b8 01 00 00 00` | — |
| `--frontend preproc -E` | 0 | `bits 32 |  mov eax, 1 |` | — |

同一例子走 `--frontend lang` 直接输入 rc=1，报
`cont.tasm:2:11: error[LX004]: unexpected character '\'`。
反斜杠后加一个空格（`mov eax, \ `）在默认前端下同样 rc=1 / `LX004`。

拼接是**直接相接、不插入空格**：写成 `mov eax,\` + `1` 时 `-E` 输出
` mov eax,1`，编码仍是 `b8 01 00 00 00`；续行符前的空白需要作者自己留。

括号跨行对照（`bits 32` + ` mov eax, (1 +` + `    2)`）：

| 命令 | rc | 产物 / 展开文本 | 诊断 |
| --- | --- | --- | --- |
| 默认 `--frontend=asm` | 1 | 无产物；`-E` 保留两个物理行 | `cont.tasm:3:1: error[PA002]: expected expression` |
| `--frontend=lang` 直入 | 0 | `b8 03 00 00 00` | — |
| `asm` + 反斜杠续行 `(1 + \` + ` 2)` | 0 | `b8 03 00 00 00`；`-E` 合成 ` mov eax, (1 +  2)` | — |

既有 Golden `golden_continuation`（输入 `tests/golden/cases/continuation.tasm`，
期望 `tests/golden/expected/continuation.asm`）覆盖 `%define` 参数表跨行与
`db 1 + \` 跨行，默认配置下通过，与本次实测一致。

## 3. `--syntax=nasm` 剩余缺口清单

P16 已收口：常设判据为 `nasm_syntax_matrix.py`（117 条：95 same / 0 diff /
**2 gap**）、`nasm_macro_matrix.py`（186 条：183 same / **0 gap** / 3 nasm_err，
`nasm_err` 是两侧都拒绝）、`nasm_syntax_corpus.py`（语料 71/71）。`diff` 归零。

### 3.1 仍登记为 gap 的两条

| 矩阵标签 | NASM 行为 | Tatum 行为 | 判据出处 |
| --- | --- | --- | --- |
| `struc-nested` | 允许嵌套 `struc` | 拒收 `AS246`；实测 NASM 的 `endstruc` 会把当前空间从绝对段拽回具名节，导致 `outer_size` 随 `.text` 已有字节数变化，判为宏实现副产物而非可用语义，不复刻 | ADR-0074 §4.4 D8 第 2 条 |
| `brackets-seg-64-es` | 64 位照发 `[es:rbx]` 等前缀（硬件忽略） | 拒收 `AS056`，长模式只认 `fs:` / `gs:` | ADR-0031 D5；ADR-0074 §4.2 |

### 3.2 有意偏离（不是「没实现」，是刻意与 NASM 不同）

多数因为照抄 NASM 会产出坏对象或固化缺陷，逐条以 ADR-0074 §4.2 表为准：

- `-O0` / `-O1` 报 `CL022`；`level >= 2`（含 `-Ox`）接受且产物不变
  （ADR-0091）。
- `wrt ..gotpc` 窄字段（`db` / `dw` / `mov r64`）报 `AS256`，NASM 会把 32 位
  重定位写进 1/2/8 字节字段产出坏对象（ADR-0090 D6）。
- `global sym:type` 于 `-f bin` 带类型在声明处即报 `AS253`；未定义 typed
  global 早拒（ADR-0086 D3 / ADR-0089 D6）。
- ELF32 `dd sym+4 wrt ..sym` 保留常量 4（NASM 丢弃）；ELF32 `..plt` 的局部与
  `sym+4`、ELF32 `dq` 配本族修饰登记 gap（ADR-0092）。
- `%pragma macho no_dead_strip`（NASM 3.02 恒报错）与空 `%pragma macho`
  （3.02 崩溃）不实现；`subsections_via_symbols` 已落地并关闭跳转短形择优
  （ADR-0094 D5）。
- `struc NAME base` 不存在（`AS244`）；`struc` 成员名不进符号表，用 equ 常量
  承载（节字节不受影响，符号表对比会有差，ADR-0074 §4.4 D8 第 1、3 条）。
- `incbin` 支持 1–3 参数，但 `-M` 依赖列表不含被嵌文件（ADR-0085）。
- COFF 下符号 bind/visibility 与跨格式词仍报 `AS255`；一个符号只允许一个
  特殊词，异词报 `AS257`（ADR-0093）。

### 3.3 方言开关不覆盖的架构能力

`--syntax` 只切词法/方言，不补架构能力：指令覆盖为 x86 常用子集对 NASM
全量，优化只有形式级短编码选择 + 分支松弛，输出格式与生态兼容按
[`../01-charter.md`](../01-charter.md) 的 Non-goal 走。这些不因方言参数而获得，
判据口径见 [`nasm-comparison.md`](./nasm-comparison.md) §3、§5（架构对比快照）。

## 4. 发现的分层不一致与待办口径

手册 [`../guide-user-manual.md`](../guide-user-manual.md) §3.3 的例子
`dw (1 +` 换行 `    2)`（产物 `03 00`）在默认 `--frontend=asm` 下**不成立**：
本次实测报 `PA002`（见 §2）。原因：`()` 内换行不结束语句是 lang 词法层规则，
而默认流水线先经预处理层 `read_logical_line()`，它不维护括号深度、按物理行
切开输出，lang 层收到的已是两个独立逻辑行。只有 `--frontend=lang` 直入时
该例子成立。

**本次未改代码、未改手册、未开任务卡。** 按
[`../../AGENTS.md`](../../AGENTS.md) §5 分级与 §2.1：这是行为层面的语言可见问题，
若决定修须先写 ADR + 任务卡，等卡 `status: Confirmed` 后才写实现；若决定不改，
应把手册 §3.3 的例子改写成显式标注 `--frontend=lang`，并同步相应门禁。两种
取向都未在本次取证中选定。

## 5. 复现方法

在仓库根目录用 Debug 树二进制；探针文件写在 `temp/line-cont-probe/`：

```bash
# 续行（默认 / nasm 方言 / 流模式 三路同字节）
tatum.exe --no-config -o out.bin cont.tasm
tatum.exe --no-config --syntax nasm -o out2.bin cont.tasm
tatum.exe --no-config --read-buffer 8 -o out3.bin cont.tasm

# 看合并后的逻辑行
tatum.exe --no-config --frontend preproc -E cont.tasm

# lang 直入与括号跨行对照
tatum.exe --no-config --frontend lang -o out4.bin cont.tasm
tatum.exe --no-config -o paren.bin paren-direct.tasm
tatum.exe --no-config --frontend lang -o paren2.bin paren-direct.tasm
```

常设判据脚本（本报告不重跑，数字取 `development-status.md`）：
`tests/compare_nasm/nasm_syntax_matrix.py`、
`tests/compare_nasm/nasm_macro_matrix.py`、
`tests/compare_nasm/nasm_syntax_corpus.py`。
