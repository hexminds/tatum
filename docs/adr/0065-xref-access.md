---
title: 清单 xref 的访问分类（读/写/读改写/取地址）
adr_id: ADR-0065
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-21
source_of_truth: true
---

# ADR-0065 清单 xref 的访问分类（读/写/读改写/取地址）

- **状态**：Accepted（funnyddq 2026-11-21 在「下一步」卡片中选「xref 区分读/写」，
  在我给出「无访问位数据、错标风险高」的三选一后仍明确选「**真做读/写**」；
  随后在格式卡片中选「`行:列 R`」与「四类 R/W/RW/A」。属黄区——改 `-l`
  的生成物契约与新增一张逐助记符数据表，按 `process/change-control.md` §1
  是 L2，要 ADR + 任务卡）
- **日期**：2026-11-21
- **影响范围**：`src/lang_asm.c`（`asm_eval`/`eval_maybe_symbol`/`eval_write`/
  `asm_eval_refs` 加访问参数、`mem_analyze` 加访问参数、各求值点、xref 渲染）、
  `src/lang_insn_tables.h`（`InsnForm.acc`，重新生成）、
  `tools/xref_access.dat`（**新增**，逐助记符访问表）、
  `tools/gen_insn_tables.py`（解析 + 覆盖率强制）、
  `tests/check_insn_tables.py`（重生成比对自动覆盖新数据）、
  `tests/unit/test_lang_asm.c`、`tests/golden/expected/lang_listing.lst`、
  `docs/syntax-v0.1.md` §9.5.1、`docs/03-requirements.md`、
  `docs/07-traceability.md`
- **前置**：ADR-0028（清单附录）、ADR-0062（`行:列`）、ADR-0063/0064
  （源坐标映射与展开链）

## 1. 背景与问题

`; xref` 现在只回答「**哪里**引用了这个符号」：

```
; xref (2)
symbol            refs
msg               4:13, 5:14, 6:10, 7:15
```

`msg` 在 6:10 是被写的（`mov [msg], bx`），在 5:14 是被读的
（`mov bx, [msg]`），清单看不出来。目标文件里 `nm`/`objdump` 一类工具同样
不给这个信息，读反汇编的人只能回头查指令语义——而清单的用途正是「不用
回头查」。

### 1.1 摸底时发现的既有缺陷：obj 格式的 xref 是**残缺**的

同一份源文件（`msg` 被读 2 次、写 1 次、读改写 1 次）：

```
; -f bin    → ; xref (2): msg 4:13, 5:14, 6:10, 7:15 / done 8:9
; -f elf64  → ; xref (1): done 10:9                     ← msg 的 4 处全丢
```

原因：引用记录点只有一个，`asm_eval()` 的 `LANG_EXPR_IDENT` 分支
（`src/lang_asm.c:726`）。而 6 个 obj 格式里带符号的操作数在**第一趟**
走 `eval_maybe_symbol()` 的符号短路（`lang_asm.c:1248`，直接返回 0）、
**第二趟**走 `eval_write()` → `asm_eval_refs()`，两条路都不调用
`asm_note_ref()`。所以 obj 格式下只有分支目标（走 `asm_eval`）留下了引用。

这不是本次要做的功能的一部分，但它是**前置**：不补，访问分类在六个 obj
格式上全是空白，等于只对 `-f bin` 生效。

## 2. 决策

### D1 先补齐 obj 格式的引用记录（缺陷修复，独立可验）

在 `asm_eval_refs()` 的 `LANG_EXPR_IDENT` 分支补一次 `asm_note_ref()`。
去重键仍是 `(名字, 行, 列)`（ADR-0034 D1），两趟重复命中同一位置只留一条；
`-f bin` 路径不经过 `asm_eval_refs`，因此既有 bin golden 零改动。

先补这一条、单独提交并用上表的 elf64 例子验收，再动访问分类——否则
「分类做了没有」在 obj 格式上无法用清单自证。

### D2 四类访问，字母 `R` / `W` / `RW` / `A`

| 标记 | 含义 | 典型 |
| --- | --- | --- |
| `R` | 读该操作数指向的内存 | `mov eax, [msg]`、`cmp [msg], 1`、`push [msg]` |
| `W` | 写该内存，且指令不读它 | `mov [msg], eax`、`pop [msg]`、`setz [msg]` |
| `RW` | 先读后写（读改写） | `add [msg], 1`、`inc [msg]`、`xchg [msg], eax` |
| `A` | 只取地址/取值，**不访存** | `lea rax, [msg]`、`mov eax, msg`、`dq msg`、`jmp msg` |

`A` 是这次要单独列一档的原因：`lea rax, [msg]` 与 `mov eax, [msg]` 在
xref 里若都标 `R`，读者会以为前者也访存了。`A` 覆盖的四种来源——`lea`
的内存操作数、立即数里的符号、数据伪指令的初值、分支/调用目标——都不是
内存读写。

`W` 的定义刻意排除「指令也读它」的情形：`add [msg], 1` 标 `W` 会掩盖
「这里读了 msg 的旧值」这件事，所以它有单独的 `RW`。

### D3 分类的数据源是新增的 `tools/xref_access.dat`，**覆盖率由生成器强制**

键是 `(助记符, 操作数个数)`，值是每个操作数一个字母：

```
# 助记符[:操作数个数]   每个操作数一个字母：r 读、w 写、x 读改写、a 取地址、- 不适用
add          x r
cmp          r r
mov          w r
lea          w a
push         r
imul:1       r
imul:2       x r
imul:3       w r r
```

- 字母只描述**该操作数作为内存操作数时**的访问；该位置在**同 `(助记符,
  操作数个数)` 的所有形式里都不可访存**时写 `-`（立即数位置就是这种）。
  运行时立即数一律记 `A`（D4），不查表。
- 为什么按 `(助记符, 操作数个数)` 而不是逐形式：`insns.dat` 的**操作数
  顺序就是源序（目的在前）**，而访问类只取决于「这个位置是目的还是源、
  目的读不读」，与宽度/前缀无关。实测全表 2462 形式只对应 **1244 个
  `(助记符, 操作数个数)` 组合**，其中只有 **33 个**助记符在不同形式下
  操作数个数不同（`imul`、`fadd`、`retn`、`extrq`…）——那 33 个用
  `助记符:个数` 单独写，其余写裸助记符一行。
- **只登记「至少有一个操作数可访存」的组合**：1244 个组合里另外 307 个
  全是立即数与纯寄存器（`nop`、`rdtsc`、`faddp st, st` 一类），它们的符号
  引用只可能来自立即数，由 D4 的「立即数一律 `A`」处理，表里不必出现。
  落地时表长 **937 行**。
- **生成器强制覆盖**：`gen_insn_tables.py` 遇到 `insns.dat` 里任何
  `(助记符, 操作数个数)` 在表里找不到、字母个数不等于操作数个数、或某个
  「至少有一个形式该位置可访存」的位置写了 `-`，**直接报错退出**，不出表。
  于是「新加一条指令忘了分类」变成构建失败而不是静默 `W`。
  `tests/check_insn_tables.py`（既有门禁：重生成 + 比对）顺带兜住
  「改了表忘了重生成」。

### D4 访问类**作为参数**贯穿求值链，不靠全局状态

`asm_eval` / `asm_eval_refs` / `eval_write` / `eval_maybe_symbol` /
`mem_analyze` 各加一个 `RefAccess` 参数，`asm_note_ref` 从参数取类。
理由：这些函数的调用点约 15 处，**用参数能让编译器逐个点名**；用
`a->ref_access` 一类字段则会「漏设一处、静默继承上一处的类」——那正是
本项目反复栽过的坑（`nops` 靠调用点自觉、`def_of_form` 缓存失效）。

各调用点的类由所在位置决定，与指令无关的四类固定：

| 求值点 | 类 |
| --- | --- |
| 内存操作数的位移（7 处 `mem_analyze`） | 查表：`形式.acc` 里该操作数序号 |
| 指令立即数（`imm_idx`/`port.imm`/`frame.imm`…） | `A` |
| 分支/调用目标（`BranchRec`） | `A` |
| 远指针的 offset/segment | `A` |
| 数据伪指令的初值（`db`/`dw`/…/`dq`、`float`/`double`） | `A` |
| `times`/`org`/`align`/`%rep` 计数里的符号 | `A` |
| `lea` 的内存操作数 | 查表得 `a` |

`InsnForm` 加 `unsigned short acc`（4 个操作数 × 3 位：0=不适用、
1=`R`、2=`W`、3=`RW`、4=`A`），由生成器填。操作数序号到位的解码只有
一处（`form_op_access()`），`>4` 个操作数的形式不存在（`ops[4]` 上限已定）。

### D5 显示：`行:列 R`（空格 + 字母）

```
; xref (2)
symbol            refs
msg               4:13 A, 5:14 R, 6:10 W, 7:15 RW
done              8:9 A
```

- 位置仍过源坐标映射（ADR-0063/0064 不变），宏体内仍只到行：
  `9 R`。
- 去重键扩成 `(行, 列, 访问)`：宏体里 `mov [x],1` 与 `mov eax,[x]`
  两处引用会映射到**同一个调用点行**，按旧键会丢掉一条；扩键后两条并存，
  排序键也在 `(行, 列)` 之后加访问序号，输出因此确定。
- 同一 `.pp` 位置的去重（`asm_note_ref` 的开放寻址表）**不加**访问：
  一个记号只有一种角色，同位置出现两种类就是缺陷。
- 表头、列宽、附录节次序一律不变。

### D6 不覆盖

- **隐式操作数**：字符串指令的 `[rsi]`/`[rdi]`、`push`/`pop`/`call` 的栈、
  `mul`/`div` 的 `rdx:rax`——xref 只记源码里**出现过的符号**，这些位置
  没有符号可记。
- **寄存器操作数**：不产生引用，表里写 `-`。
- **访问的时序/次数**：`rep movsb` 读几次不表达，只有「读」。
- **`x87` 栈顶的隐含读写**：`fadd [m]` 只记 `[m]` 的 `R`，`st(0)` 的
  读改写不记（它没有名字）。
- **样式开关**：不加（沿用 ADR-0028 D1 / ADR-0060 / ADR-0062 / 0063 / 0064）。

## 3. 备选与否决

| 备选 | 否决理由 |
| --- | --- |
| **从 iced-x86 的 `OpAccess` 抄一张表** | 本机未安装（`ModuleNotFoundError: iced_x86`，`iced_check.py` 在 CTest 记 SKIP），且它是**别人的观点**：ADR-0018 拿 iced 的 `Code`/漏看 `memory_size` 当事实用了两年。判据层级（ADR-0054 0.5）里解码器排最后 |
| **只按编码方向自动推导**（`/r` vs `/s`、`NDS`/`NDD`） | 能定「谁是目的」，定不了「目的读不读」。`mov r,[m]` 与 `add r,[m]` 的 `/r` 完全相同，一个是 `W` 一个是 `RW`。推导不出来的部分仍要语义表，反而多一层间接 |
| **不查表，按「先读后写两次记录合成 RW」** | 求值是一次性的，读改写没有两次记录可合；且会把 `mov [m],1` 的一次写也合不出来 |
| **省掉 `A`，取地址并入 `R`** | `lea rax,[msg]` 与 `mov eax,[msg]` 混为一谈，正是本 ADR 要区分的事（用户在卡片里选的是四类） |
| **只分「写/非写」两档** | `add [m],1` 既写又读，标「写」比不标更误导 |
| **缺项默认 `W`，不做覆盖率门禁** | 漏一个就静默错标，而且没人会发现——覆盖门禁是这张表唯一的正确性护栏（正确性本身仍需逐条复核，见 §4） |
| **把访问另起一节 `; access` 汇总** | 同一份数据印两处，且要判断「第 5 行这个位置是谁写的」还得跨节跳转 |
| **每条形式单独写字母**（不按 `(助记符, 个数)` 归并） | 2462 行 vs 1244 行，归并的键（操作数序=源序）由 `insns.dat` 的既有约定保证；逐形式写会把 8 种宽度/前缀的同一语义重复 8 遍，改一处要改 8 处 |

## 4. 后果

**正面**

- 清单能回答「这个符号被读还是被写」，不用回头查指令语义；
- obj 格式的 xref 从「只有分支目标」补成完整（D1 的既有缺陷收掉）；
- 新增一张 937 行的**数据**表而不是散在代码里的分类逻辑，review 一次
  就是一次全量口径确认；以后补指令必须同时补分类，否则门禁红。

**负面**

- **正确性只能靠逐条复核**：门禁保证「不漏」，不保证「对」。`movaps`
  是 `W`、`punpcklbw` 是 `RW`、`shufps` 是 `RW` 而 `pshufd` 是 `W`——
  这类同族不同义的地方是错标的主要来源，靠 §6 的单测把已知的难点钉住。
- 清单行变宽（每个引用 +2 字符），xref 节在长符号名 + 多引用时更宽；
  清单不折行（既有取舍）。
- `InsnForm` 多 2 字节（2462 形式约 5 KB），`lang_insn_tables.h` 的 diff
  会整表重写一次。
- `lang_listing` golden 的 xref 行要改（每个引用多一个字母）——本 ADR 唯一
  会动到的既有 golden。

## 5. 依据

- `src/lang_asm.c`：`asm_note_ref`（646）、`asm_eval`（684）、
  `asm_eval_refs`（815）、`eval_write`（1002）、`eval_maybe_symbol`（1247）、
  `mem_analyze`（2506，7 个调用点：3522/3598/3759/3875/3960/4389/4608）、
  xref 渲染（8054 起）。
- `src/lang_insn_tables.h`：`InsnForm`（字段说明见文件头）、
  `InsnOpDesc.mem_w`（`0` = 不允许内存，生成器据此校验 `-`）。
- `tools/insns.dat` + `tools/gen_insn_tables.py`：`parse()` 实测
  **2462 形式 / 1204 助记符 / 1244 个 `(助记符, 操作数个数)` 组合**，
  33 个助记符有多种操作数个数。
- 实测（`build/bin/Release/tatum.exe`）：§1.1 的两份清单输出。

## 6. 验证计划（落地时）

1. **D1 单独验收**：§1.1 的 elf64 例子，`; xref` 里 `msg` 的 4 处全在，
   `-f bin` 的同一份源输出逐字节不变；
2. 单测 `test_lang_asm.c`：`mov [m],r` 得 `W`、`mov r,[m]` 得 `R`、
   `add [m],i` 得 `RW`、`cmp [m],i` 得 `R`、`push [m]` 得 `R`、
   `lea r,[m]` 得 `A`、`jmp m` 得 `A`、`xchg`/`bts`/`cmpxchg` 得 `RW`、
   `bt` 得 `R`、`imul:1` 得 `R` 与 `imul:2` 得 `RW`、x87 的
   `fld/fstp/fadd` 三种、SSE 的 `movaps`(W) / `punpcklbw`(RW) /
   `pshufd`(W) / `shufps`(RW)、AVX 的 `vaddps`(W)；
3. 宏体内的两处不同类引用映射到同一调用点行时两条都保留（`9 R, 9 W`）；
4. `lang_listing` golden 更新；Debug/Release ctest 各 262/262；
   七道门禁全绿（`check_insn_tables` 必须能发现「表里少一条」）。
