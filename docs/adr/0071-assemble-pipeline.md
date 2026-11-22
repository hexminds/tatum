---
title: 传统前端一条命令走完「宏替换 + 汇编」，-E 单出宏替换结果
adr_id: ADR-0071
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-22
source_of_truth: true
---

# ADR-0071 传统前端一条命令走完「宏替换 + 汇编」，`-E` 单出宏替换结果

- **状态**：Accepted（funnyddq 2026-11-22 选定：传统前端同时支持「宏展开
  输出」与「列表输出」，lang 前端只支持列表输出；TC-104 的预处理清单
  按前端保留。CLI 契约变更 + 新增一条执行路径，按
  `process/change-control.md` §1 属 L2，要 ADR + 任务卡 TC-105）
- **日期**：2026-11-22
- **影响范围**：`include/tatum/tatum.h`（`TATUM_FRONTEND_ASM`）、
  `src/cli.c`（新选项与校验矩阵、帮助文案）、`src/preproc.c`
  （`run_stream_into()` / `run_pipeline()` / 分派）、`src/lang_asm.c`
  （表头去重）、`docs/keywords.md` §7、`docs/syntax-v0.1.md` §9.5.1、
  `docs/03-requirements.md`（FR-100）、`docs/07-traceability.md`
- **相关**：ADR-0070（`-l` 两类清单）、ADR-0063 / ADR-0064（`%line`
  源位置表与展开链）、ADR-0039（层间不级联）、ADR-0068（`-f` 与
  `--number-overflow` 的前端归属）

## 1. 背景

用户诉求拆成两句话：

> 宏替换输出宏替换以后的结果。列表功能输出汇编后的代码。

两件事今天**各自都能做，但不能一起做，而且默认那条路给不出第二件**：

```
$ tatum a.tasm -o a.pp                     # 宏替换结果，rc=0
$ tatum --frontend=lang a.pp -l a.lst -o a.bin   # 汇编清单，rc=0
```

直接拿源文件走 lang 前端会炸——lang 不做预处理：

```
$ tatum --frontend=lang -f bin -l a.lst a.tasm
a.tasm:1:1: error[AS165]: expected label, directive or instruction, got '%'
a.tasm:5:1: error[AS121]: unsupported instruction 'm'
```

默认前端下 `-l` 给的是预处理清单（ADR-0070）：行号、展开后语句、宏链，
**没有地址与字节**——因为预处理阶段没有段布局，也没有编码。

于是「列表功能输出汇编后的代码」在默认前端上是拿不到的：要么用户自己
跑两条命令，要么改 `--frontend=lang` 然后被宏挡住。**缺的不是任何一个
功能，缺的是把两段接起来的那一步。**

还有一个隐坑：要清单里出现**源文件行号与宏链**，第一步必须亲手加
`--line-markers`：

```
$ tatum a.tasm -o a.pp                     # 忘了 --line-markers
$ tatum --frontend=lang -l a.lst a.pp
   10  0003  B8 34 12                 mov ax, 0x1234    # 行号是 .pp 的，宏链没有
```

这个前置条件写在哪都不显眼，实际用起来几乎必然忘。

## 2. 决策

### D1 `--frontend` 增加第三个取值 `asm`，`--assemble` 是它的别名

`asm` 的语义是**一条命令走完两段**：preproc → lang。`lang` 保持原义
（输入**已经**是展开后的文本），`preproc` 保持原义（只展开）。

`--assemble`（布尔，无短选项）与 `--frontend=asm` 完全等价，给「我只想
在传统前端上加一步汇编」的用法一个顺手的写法。两者同时给且取值一致时
不算冲突；`--assemble` 与 `--frontend=preproc` / `--frontend=lang` 同时给
按用法错误拒绝（它们互相矛盾）。`tatum --help` 把 `asm` 与 `--assemble`
写成同一件事的两种写法。

### D2 默认前端仍是 `preproc`，零破坏

> **已被 ADR-0072 取代（2026-11-22）**：默认前端改为 `asm`，无 `-o` 时按
> 输入名派生产物，`-E` 成为「只出展开文本」的唯一入口。本节保留是为了
> 记录当时的取舍与代价估计（推翻它的正是这份估计里那 271 条用例与用户
> 脚本——代价算对了，只是用户选择了付）。D1 / D3–D8 仍然有效。

不做「默认改成汇编器」。理由不是保守，而是**同一批命令行会集体换语义**：
`tatum a.tasm` 现在把展开文本写到 stdout、`-o` 是文本；改成汇编后
`tatum a.tasm` 会往 stdout 吐二进制、`-o` 变产物。既有 271 条用例里
绝大多数依赖前者，用户脚本同理。要一步到位必须配一个「旧行为」开关，
那就是两个开关解决一个开关的问题。

### D3 两段之间走内存临时流，不落中间文件

`run_stream()` 拆出 `run_stream_into()`：把「往哪个 `FILE *` 写」与
「失败不覆盖产物」的落盘逻辑分开。流水线用 `tmpfile()` 作中间流，
写完 `fflush` + `rewind`，直接交给 `lang_run_stream()`，用完 `fclose`。

不落中间 `.pp` 的理由：① 用户没要这个文件，落盘就得管命名、覆盖与清理；
② `tmpfile()` 由 CRT 管生命周期，异常退出也不留垃圾；③ 中间产物一旦
可见，就会被当成契约（TC-104 之前 preproc 清单就是这个教训的反面教材）。

**失败不级联**（ADR-0039 D2）：预处理 `rc != 0` 时直接返回，不进 lang
阶段。否则上游报 `PP010`、下游再对半展开的文本报一串 `AS165`，噪声
淹掉根因。

### D4 流水线内部强制 `emit_line_markers`，用户不传

`asm` 模式下 preproc 阶段恒开行标记，因为：

- 汇编清单的行号列过 `LangSrcMap`（ADR-0063 D5），没有标记就只剩 `.pp`
  行号；
- 符号表的 `line` 列与 `; source` 切换标记同理。

用户可见的产物里没有 `%line`（中间流不落盘、不进 `-o`），所以这个强制
不改变任何输出契约。`-E` 模式**不开**标记：宏替换结果的默认形态是干净的
展开文本。

### D5 `-E` / `--preprocess` 显式表示「只到宏替换」

`-E` 与 GCC/NASM 的 `-E` 同义：只做预处理，输出展开文本。它今天等价于
默认前端的既有行为，加它的理由是把「宏替换」从「默认行为」提升为
**可命名的功能**：

- `-E` 与 `--assemble` / `--frontend=asm` / `--frontend=lang` 互斥
  （`CL006`）——它们的语义是「别汇编」，不能同时要求汇编；
- `-E -l` 允许，产出预处理清单（即 ADR-0070 那份），此时 `-o` 是展开
  文本、清单另走 `-l`；
- `-E` 不改默认前端，只是为了把意图写在命令行上，并防止将来默认值变动
  时用户脚本静默换语义。

### D6 `-o` 与 `-l` 的语义严格按模式切分

| 命令行 | `-o` 产物 | `-l` 清单 |
| --- | --- | --- |
| `tatum a.tasm` / `tatum -E a.tasm` | 展开文本 | 预处理清单（ADR-0070） |
| `tatum --assemble a.tasm` | 二进制 / 对象文件 | 汇编清单（地址 + 字节） |
| `tatum --frontend=lang a.pp` | 二进制 / 对象文件 | 汇编清单 |

同一条命令里 `-o` 只承载一种产物，不存在「有时文本有时二进制」。这是
D2 的直接后果，也是 D8 被否决的原因。

### D7 校验矩阵按「会不会汇编」重写，不按枚举值逐个补

现有校验里 `frontend != TATUM_FRONTEND_LANG` 的判据全部换成
「`frontend == TATUM_FRONTEND_PREPROC`」这一侧：

- `-f <非 bin>`、`--emit-asm`、`--dump-tokens` 在 `asm` 下同样有效
  （它们作用于流水线的 lang 阶段）；
- `-M` 与 `asm` 互斥（`CL006`）：`-M` 的语义是「出依赖规则、丢弃预处理
  结果」，后面没有东西可汇编；
- `--number-overflow` / `--branch-relax` / `--max-errors` 在 `asm` 下生效，
  与 `lang` 一致。

**已知副作用并接受**：一次运行只有一个 `Diag`，`asm` 模式下 lang 的
错误上限（`--max-errors`，默认 20）在绑定时就设上，因此上游预处理阶段
也受同一上限约束（ADR-0039 §5 里「上限只作用于 lang 前端」的表述在
`asm` 模式下要加一句限定）。这与「一次运行一个诊断上下文」的既有结构
一致；要按阶段分上限得给 `Diag` 加阶段概念，收益不足。

### D8 清单表头去重：`for a.tasm` 不再重复 `(source a.tasm)`

`render_listing()` 现在只要输入带 `%line` 就追加 `(source <文件>)`。
`asm` 模式下 `a->file`（喂给 lang 的输入名）就是源文件本身，会打出
`for a.tasm (source C:/.../a.tasm)`。改为：源文件只有一个且与输入名
相同（`strcmp`）时省略 `(source ...)`。`lang` 前端是两步式，输入名是
`.pp`、源文件是 `.tasm`，两者不同，**表头一字不变**。

## 3. 后果

### 正面

- 「宏替换 + 汇编」从两条命令变一条，且清单自动带源行号与宏展开链，
  不再依赖用户记得传 `--line-markers`。
- 三个前端取值对应三个清晰的阶段：`preproc`（只展开）、`lang`（只汇编）、
  `asm`（两段都做）。没有隐式切换。
- `-f elf64` 等对象格式在 `asm` 下直接可用：用户不必先落一个 `.pp`。

### 负面 / 代价

- **多一条执行路径要维护**：`-l`、`-o`、`--emit-asm`、`--dump-tokens`、
  `-f`、`--number-overflow` 六组选项都有 `asm` 与 `lang` 两种到达方式，
  回归面至少翻一倍。缓解：`asm` 只是「先 preproc 再 lang」，不做任何
  自己的渲染或编码决策，回归集中在「串起来之后产物是否与两步式一致」。
- **诊断归属变复杂**：同一次运行里 `PP*` / `LX*` / `AS*` 混排，用户可能
  分不清哪条来自哪段。缓解：诊断前缀本身已经区分了阶段，不加额外标记。
- **`-E` 与默认行为重复**：两个等价入口，文档要明确「不给 `-E`、不给
  `--assemble` 就是 `-E`」。这是**有意的**：让功能可命名，而不是让它
  可发现性依赖「默认值恰好如此」。

### 被否决的方案

- **默认前端改成 `asm`**（D2）：一次改掉所有既有命令行的语义，
  271 条用例里大批要改期望，用户脚本静默换行为。
- **`-l` 出现时隐式串起两段**：`-l` + `-o` 的 `-o` 到底是文本还是二进制
  说不清，且同一份源码在有无 `-l` 时产物不同——最坏的一类隐式行为。
- **`--assemble` 与 `--frontend=asm` 只留一个**：只留枚举值不够顺手
  （要想「我该填哪个值」），只留开关则与 `--frontend` 这条既有轴打架。
  两者等价、同时接受，代价只是一行归一化。
- **中间产物落成 `<input>.pp` 再汇编**：用户没要这个文件；一旦可见就是
  契约（覆盖策略、命名冲突、`--include` 相对路径基准都会跟着来）。
- **`-E` 输出保留 `%line` 标记**：宏替换结果的价值就是「干净、可直接
  阅读/再喂给任何汇编器」。要标记的人可以显式给 `--line-markers`。

## 4. 验证

判据是「一条命令的产物 ≡ 两条命令的产物」，逐字节比：

```
tatum --assemble -f bin -o a.bin -l a.lst a.tasm
tatum --line-markers -o a.pp a.tasm && tatum --frontend=lang -f bin -o a.bin -l a.lst a.pp
```

两条路径的 `a.bin` 必须逐字节相同；`a.lst` 除表头 `for <名>` 一行外必须
相同（中间流不落盘，`a->file` 是源文件名）。

其余：

| 用例 | 期望 |
| --- | --- |
| `-E` 输出 | 与默认前端 stdout 逐字节相同 |
| `-E --assemble` | `CL006`，rc=2 |
| `--assemble -M` | `CL006`，rc=2 |
| `--assemble --frontend=lang` | `CL006`，rc=2 |
| 预处理失败（`%error`） | rc=1，不产出 `-o` 与 `-l` 文件 |
| `--assemble -f elf64` | 与两步式 `--frontend=lang -f elf64` 产物逐字节相同 |

## 5. 复审触发条件

- 出现「想在一条命令里同时拿到 `.pp` 与产物」的稳定诉求 → 那时再讨论
  `--keep-pp <file>`，不要偷偷把中间流落盘。
- 预处理阶段的错误上限在实践中被 `asm` 模式的上限截断并造成困扰 →
  给 `Diag` 加阶段概念，而不是把上限调大。
- 默认前端要不要翻转（D2）→ 需要新的用户调研与迁移方案，不在本 ADR
  的有效期内重开。
