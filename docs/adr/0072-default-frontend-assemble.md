---
title: 默认前端改为汇编流水线：一条命令即出产物
adr_id: ADR-0072
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-23
source_of_truth: true
---

# ADR-0072 默认前端改为汇编流水线：一条命令即出产物

- **状态**：Accepted（funnyddq 2026-11-22T20:50+08:00 选定：`tatum a.tasm`
  应当「默认就汇编出产物」，无 `-o` 时按输入名派生。取代 ADR-0071 D2
  「默认前端仍是 `preproc`」。CLI 契约变更，按 `process/change-control.md`
  §5 属 L2，要 ADR + 任务卡 TC-106）
- **日期**：2026-11-22
- **影响范围**：`src/cli.c`（默认值、`-M` 归一化、产物名派生、帮助文案）、
  `src/diag_codes.def`（新码 `CL021`）、`docs/diagnostics.md`（生成）、
  `docs/keywords.md` §7、`docs/syntax-v0.1.md` §9.5、`docs/03-requirements.md`
  （FR-101）、`docs/07-traceability.md`、`docs/guide-user-manual.md`、
  `tests/golden/run_case.cmake`、`tests/unit_tests.py`
- **相关**：ADR-0071（本条取代其 D2）、ADR-0070（`-l` 两类清单）、
  ADR-0071 D5（`-E`）、ADR-0039（层间不级联）、ADR-0006（两个前端一个二进制）

## 1. 背景

ADR-0071 收口时把「默认前端不动」写成硬约束（D2），理由是「一次改掉所有既有
命令行的语义」。用户第二天实测后的反馈是：

> `tatum a.tasm` 现在直接输出宏替换结果了，和以前行为不一样。

先核查「有没有被改坏」。用 TC-103 之前构建的二进制（`build-clang/bin/Release/
tatum.exe`，2026-11-22 02:15）与 HEAD 的二进制对同一份输入逐字节比较：

```
$ tatum a.tasm            # 三份输入：单宏、含注释与 %rep、无宏
mov eax, 42               # 两者输出完全相同（od -c 逐字节一致）
```

`git log` 也印证：`TATUM_FRONTEND_PREPROC` 作为默认值在 468e435（引入
`--frontend` 的那次）就位，此后再没动过；在它之前工具只有预处理一段，
`tatum a.tasm` 同样往 stdout 吐展开文本。**行为没有回归**。

所以分歧不在实现，在**默认值本身**：ADR-0071 D2 把「不换语义」当成不可动的
约束，但用户要的正是「无选项即出产物」。D2 是当时的取舍，不是判据；本条按
用户取向推翻它，并把代价显式写清。

## 2. 决策

### D1 默认前端 = `asm`：一条命令走完 preproc → lang

`tatum a.tasm` 等价于 `tatum --assemble a.tasm`：先展开宏，再汇编。三个取值
（`preproc` / `lang` / `asm`）与它们的显式入口全部保留——`--frontend=preproc`、
`--frontend=lang`、`-a/--assemble` 都还能写，`-a` 因为已是默认而变成「写明
意图」的等价写法。

`-E/--preprocess` 从「默认行为的别名」升级为**唯一**能只出展开文本的入口。
这不是新增能力，是能力归属变了：宏替换结果从此必须被点名索取。

### D2 无 `-o` 时按输入名派生产物名

产物落在**当前工作目录**，名字 = 输入文件的 basename 去掉最后一个扩展名 +
按格式的后缀：

| `-f` | 后缀 | 例 |
| --- | --- | --- |
| `bin`（默认） | `.bin` | `a.tasm` → `a.bin` |
| `elf32` / `elf64` | `.o` | `sub/a.tasm` → `./a.o` |
| `macho32` / `macho64` | `.o` | 同上 |
| `win32` / `win64` | `.obj` | `sub/a.tasm` → `./a.obj` |

放在 cwd 而不是输入所在目录，是为了让「输入路径」与「产物路径」互不牵连：
`tatum sub/a.tasm` 不会去写 `sub/`，只读挂载的源码树也不会因为一次编译多出
文件。这也是 gcc / NASM 的默认行为。

派生名与输入同名（`tatum a.bin` 且 `-f bin`）走既有的 `CL010`
「input and output are the same file」拒绝，不覆盖源文件。

### D3 三类例外不派生

| 情形 | 产物去向 | 理由 |
| --- | --- | --- |
| `-E`（只展开） | 仍写 stdout | 宏替换结果的默认形态是可读文本，不是文件 |
| `--emit-asm` / `--dump-tokens` | 仍写 stdout | 这两个选项的语义是「替代汇编」，本身不产出产物 |
| `--disasm` / `--show-config` | 不涉及 | 反汇编入口与前端无关，配置打印早退 |

标准输入（`tatum -` 或管道）无法派生名字：新增 `CL021`，rc=2，提示用 `-o`。
`-o -` 仍是「显式要 stdout」，对该情形照常有效（二进制直接进管道）。

### D4 `-M` 隐含 `preproc`

`-M`（依赖规则）只属于预处理阶段。默认改成 `asm` 后若不管它，
`tatum -M a.tasm` 会撞上「`--dependencies` 与 `--assemble` 互斥」而报错——
这是把一个能用的用法改坏。因此：**未显式指定前端时，`-M` 把前端回落为
`preproc`**；显式 `-a` / `--frontend=asm|lang` 与 `-M` 同时给仍按 `CL007`
拒绝（它们是真的矛盾）。

### D5 `-l` 随默认一起变

`-l` 的内容由**实际执行的前端**决定（ADR-0070 D1 不变）：

```
tatum a.tasm -l a.lst              # 汇编清单：地址 + 字节 + 符号 + xref
tatum -E a.tasm -l a.lst           # 预处理清单：行号 + 展开语句 + 宏链
```

`-l -`（清单进 stdout）在派生输出下不再与产物冲突——这正是用户上一轮要的
「一条命令拿到汇编清单」。`-E -l -` 仍然与展开文本抢 stdout，维持 `CL010`。

### D6 破坏性与迁移

这是一次有意的破坏性变更。受影响的只有「不给 `-o` 且期望文本」的调用：

| 旧命令 | 旧结果 | 新结果 | 迁移写法 |
| --- | --- | --- | --- |
| `tatum a.tasm` | 展开文本 → stdout | `a.bin` | `tatum -E a.tasm` |
| `tatum a.tasm -o a.pp` | 展开文本 → `a.pp` | 二进制 → `a.pp` | `tatum -E a.tasm -o a.pp` |
| `tatum a.tasm -l a.lst` | 预处理清单 | 汇编清单 | `tatum -E a.tasm -l a.lst` |

给 `-o` 且要产物的调用不受影响（它们本来就该加 `--frontend=asm`，现在省了）。

### D7 测试口径：期望文本的用例必须显式点名 preproc

本条的直接后果是「测试里隐含依赖默认前端」这件事再也藏不住：

- `tests/golden/run_case.cmake`：ARGS 里没有出现 `--frontend` / `-a` /
  `--assemble` / `-E` / `--preprocess` / `--emit-asm` / `--dump-tokens` /
  `--disasm` 时，统一注入 `--frontend=preproc`——这套用例比的是预处理文本。
  （2026-11-22 起实现注入的是短形式 `-E`，两者同义；判据不变。改短形式的
  原因是测试报告要显示「实际执行的命令」，短形式与人手敲的一致。）
- `tests/unit_tests.py`：`run_tatum()` 同理注入 `-E`（它是「经 stdin 比展开
  文本」的助手）。要测真实默认的用例自己绕开助手直接起进程。
- 新增用例钉住新默认：派生名与字节、`-E` 仍出文本、`-M` 仍出规则、
  标准输入无 `-o` 报 `CL021`、默认 `-l` 是汇编清单。

## 3. 后果

### 正面

- `tatum a.tasm` 的行为与 NASM 一类汇编器一致：无选项即出产物，`-o` 只是
  换个落点。上一轮加的 `-a` 变成冗余但无害的显式写法。
- 「宏替换结果」与「汇编产物」各自有了唯一入口：`-E` 与默认。ADR-0071
  D6 里那种「同一个 `-o` 有时是文本有时是二进制」的歧义消失了。
- 上一轮要的两件事（宏展开文本、汇编清单）在默认命令上都能一次拿到：
  `-E` 与 `-l`。

### 负面 / 代价

- **破坏既有脚本**：`tatum a.tasm > a.pp` 这类用法会静默变成「写了 a.bin，
  stdout 空」。缓解：`--help` 与手册把 `-E` 放在显眼位置；本 ADR 的迁移表
  进 `development-log` 与用户手册。
- **隐式落盘**：一条只读输入的命令会在 cwd 造文件。缓解：名字由规则唯一
  决定（不是时间戳、不是递增），`-o` 可覆盖；不覆盖输入自身（`CL010`）。
- **派生规则要维护**：新增对象格式必须同时加后缀映射，否则会落到 `.bin`。
  缓解：映射写在 `format_suffix()` 一处，未知格式显式回落并在 ADR 里点名。
- **测试面**：约 95 条 golden 用例与全部预处理单测都从「靠默认」变成
  「靠显式」，两处 harness 各注入一次即可，不改用例内容。

### 被否决的方案

- **默认 `asm` 但无 `-o` 仍写 stdout**：终端里糊一屏二进制，管道用法又和
  `-o -` 重复；`tatum a.tasm` 到底干了什么完全看不出来。用户明确要「出产物」。
- **保留默认 `preproc`，另加 `--build` 之类开关**：用户要的是「不写选项就
  汇编」，再加一个开关等于没解决（ADR-0071 D2 的老路）。
- **按输入所在目录派生**：只读源码树会被写；多目录工程里产物散落各处，
  与 Makefile 的 `$@` 也不一致。
- **派生名用 `.out` / 不区分格式**：`-f elf64` 还叫 `.bin` 会误导下游链接器。

## 4. 验证

| 用例 | 期望 |
| --- | --- |
| `tatum a.tasm`（cwd 下） | 生成 `a.bin`，字节与 `tatum -a -o a.bin a.tasm` 相同 |
| `tatum -f elf64 a.tasm` | 生成 `a.o`，与两步式 `-f elf64` 产物逐字节相同 |
| `tatum -E a.tasm` | stdout 是展开文本，不生成任何文件 |
| `tatum -E a.tasm -o a.pp` | `a.pp` 是展开文本（与 TC-105 时逐字节相同） |
| `tatum -M a.tasm` | 仍出依赖规则；不生成产物 |
| `tatum a.tasm -l a.lst` | `a.bin` + **汇编清单**（含地址与字节），头部不是 `; frontend preproc` |
| `tatum -E a.tasm -l a.lst` | `a.lst` 是预处理清单 |
| `echo 'nop' \| tatum -` | `CL021`，rc=2，提示 `-o` |
| `echo 'nop' \| tatum - -o -` | rc=0，stdout 是二进制 |
| `tatum --emit-asm a.tasm`（无 `-o`） | stdout 是语句 IR，不生成 `a.bin` |
| 默认调用的字节 | `golden_cli_default_derives_bin`：cwd 下出现 `default_derive.bin`，`03 eb fd` |

## 5. 复审触发条件

- 多目录工程里「派生到 cwd」造成稳定困扰 → 讨论按输入目录派生或
  `--output-dir`，需新 ADR。
- `-E` 之外再出现「我要文本且要产物」的稳定诉求 → 那时讨论 `--keep-pp`，
  不要把默认值改回去。
- 默认值再次翻转（回 `preproc`）→ 需要新的用户证据，不在本条有效期内重开。
