---
title: Mach-O %pragma macho subsections_via_symbols 与跳转短形择优的联动
adr_id: ADR-0094
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: true
---

# ADR-0094 Mach-O `%pragma macho subsections_via_symbols`

- **状态**：Accepted（2026-11-25；ADR-0074 §4.2 的 P16 最后一条缺口）
- **日期**：2026-11-25（TC-130）
- **影响范围**：`src/preproc.{c,h}`、`src/pragma.h`（新）、
  `src/lang_run.{c,h}`、`src/lang_asm.{c,h}`、`src/lang_obj.{c,h}`、
  `src/diag_codes.def`、`tests/unit_tests.py` 与文档。
- **相关**：ADR-0074（NASM 方言与逐字节判据）、ADR-0078 D5（`%pragma`
  的命名空间口径）、ADR-0091（`-O` 级别）、ADR-0047/0048（Mach-O writer）

## 1. 背景

ADR-0074 §4.2 把 `%pragma` 登记为「未实现」，但 2026-11-24 复核发现
`src/preproc.c` 的 `handle_pragma()` 早已接受 `ignore`/`preproc`/`limit`
三个命名空间，其余命名空间（`asm`/`list`/`output`/格式名）一律「接受并
忽略」。忽略对多数 pragma 无害，唯独 Mach-O 的
`%pragma macho subsections_via_symbols` 会在对象头里置
`MH_SUBSECTIONS_VIA_SYMBOLS`（`0x2000`），静默丢弃等于产出一个**链接器
行为不同**的对象——是最危险的 `diff`（两侧都通过、字节不同）。

它还带一个副作用：NASM 在这个 pragma 里同时置 `OPTIM_DISABLE_JMP_MATCH`
（`output/outmacho.c` 的 `macho_pragma()`），从此**所有 `jmp`/`jcc` 不再
择优成短形**。所以「只补头标志」并不足以做到逐字节相同。

## 2. 实测事实（NASM 3.02，2026-11-25）

探针：`temp/pragma/*.asm`，逐个用 `nasm -f macho32|macho64` 汇编后解析
头标志、节字节与 nlist。

### 2.1 头标志

| 源码 | macho64 头 flags | 其它字节 |
| --- | --- | --- |
| 无 pragma | `0x0000` | — |
| `%pragma macho subsections_via_symbols` | `0x2000` | 仅第 25 字节（flags 高字节）变 |
| 同上，`-f macho32` | `0x2000` | 同上 |
| 重复写两次 | `0x2000` | 幂等 |

### 2.2 命名空间与大小写

| 写法 | macho64 | macho32 | elf64 / bin |
| --- | --- | --- | --- |
| `%pragma macho …` | `0x2000` | `0x2000` | 静默、无效果 |
| `%pragma macho64 …` | `0x2000` | 无效果 | 静默、无效果 |
| `%pragma macho32 …` | 无效果 | `0x2000` | 静默、无效果 |
| `%pragma MACHO SUBSECTIONS_VIA_SYMBOLS` | `0x2000` | — | — |
| `%pragma nosuchns …` | 无效果 | — | 静默 |

命名空间必须与当前输出格式匹配（`macho` 是两者的通用名）；命名空间与
子指令都大小写不敏感。子指令拼错（`subsections_via_symbols_typo`）静默。

### 2.3 多余实参

`%pragma macho subsections_via_symbols 1` 报
``error: bad argument to %pragma macho subsections_via_symbols``，退出码 1，
不产对象。空 `%pragma macho`（只有命名空间）在 3.02 下**崩溃**
（`0xC0000005`，无诊断、无产物）。

### 2.4 跳转编码（jmp-match 关闭）

| 形态 | 不带 pragma | 带 pragma |
| --- | --- | --- |
| `jmp lbl`（前向，位移 1） | `EB 01` | `E9 01 00 00 00` |
| `jmp lbl`（后向） | `EB 00` | `E9 00 00 00 00` |
| `jz lbl`（前向） | `74 01` | `0F 84 01 00 00 00` |
| `jmp short lbl` | `EB 01` | `EB 01`（显式短形不受影响） |
| `jmp near lbl` | `E9 …` | `E9 …` |
| `call lbl` | `E8 …` | `E8 …` |
| `loop lbl` | `E2 FE` | `E2 FE` |
| `add eax, 1` / `push 1` / `inc eax` | `83 C0 01` / `6A 01` / `FF C0` | 同左（立即数择优不受影响） |

- 位置无关：pragma 写在文件中间时，**它前面**的跳转也是近形（实测
  `a: jmp a1` 在前、pragma 在后，仍出 `E9 00 00 00 00`）。是全局开关，
  不是「其后才生效」。
- `-O0`/`-O1`/`-O2`/`-Ox` 都不改变这个结果（四种 `-O` 的产物长度一致）。
- 只在 macho 格式生效：`-f bin` / `-f elf64` 下同一个 pragma 静默接受，
  跳转仍是 `EB 01`。

### 2.5 `no_dead_strip` 在 3.02 不可用

`%pragma macho no_dead_strip <sym>` 在 3.02 下对**任何**符号都报
``error: cannot parse contents after symbol``（定义了、未定义、`global`
声明过、数据符号，四种都试过）。主线 NASM 的
`macho_no_dead_strip()` 是按**节属性**（`S_ATTR_NO_DEAD_STRIP`）实现的，
3.02 的解析多走了一步，属该版本缺陷；没有可对拍的行为。

## 3. 决策

### D1 只做 `subsections_via_symbols`，落 `0x2000`

`--syntax=nasm` + `-f macho32|macho64` 下接受该 pragma，把
`MH_SUBSECTIONS_VIA_SYMBOLS`（`0x2000`）写进 `mach_header.flags`。重复
书写幂等，头里只置这一位。其它命名空间与子指令维持现状（静默）。

### D2 同时关闭跳转短形择优

pragma 生效时，**所有** `jmp`/`jcc` 一律按近形发射（`E9 rel32` /
`0F 8x rel32`），不做松弛、不缩成 rel8。实现上只改一处：`branch_near[]`
初值由 0 改为 1（`relax_check_branches()` 因此不会再升级也不会再降级）。
显式 `short`/`near`（`br_dist`）、`call`、`loop`/`jcxz` 一族与立即数择优
全部不动，与 §2.4 的实测一一对应。

不这么做的后果是「头对了、跳转字节全错」，比不做更糟：用户会以为产物
可用。

### D3 命名空间按格式匹配，大小写不敏感

`macho` 通吃 macho32/macho64；`macho32`/`macho64` 只在同名格式下生效。
非 macho 格式下静默接受、无效果（NASM 同款）。判定放在预处理层——那里
本来就知道 `pp->ofmt`（ADR-0080 D1）。

**与 `--syntax` 正交**：`%pragma` 是预处理指令，`subsections_via_symbols`
管的是**输出格式**而不是语法，所以默认 tatum 方言下写它同样生效（不打
`--syntax=nasm` 也一样）。不写它的源在任何方言下产物零变化——这一点由
`tests/unit_tests.py` 的 §「不带 pragma 仍是 0 / 短形」两组断言守住。

### D4 多余实参报新码 `PP104`

对齐 NASM 的 `bad argument to %pragma macho subsections_via_symbols`：
error 级、退出码 1、不产对象。这条与「未知 pragma 静默」不冲突：静默
针对**不认识的** pragma，实参写错针对**认识的**那一条。

### D5 空 `%pragma macho` 与 `no_dead_strip` 维持现状

两者都保持「静默忽略」，登记为 gap：前者在 NASM 3.02 里崩溃，后者恒报
错，复刻崩溃没有意义、复刻报错也没有对应产物可比。§2.5 的结论写进
ADR-0074 §4.2 的登记表。

### D6 跨段状态用显式结构体传递，不引全局

预处理与汇编是两段（ADR-0071 D3），中间的临时流只带文本，`%pragma` 在
第一段就被消费掉了。新增 `src/pragma.h`：

```c
typedef struct { bool macho_subsections_via_symbols; } TatumPragmas;
```

由 `run_pipeline()` 持有，穿过 `run_stream_into()` → `lang_run_stream()` →
`LangAsmOptions` → `LangObj`，最后落到 Mach-O writer。不传全局变量、不改
`include/tatum/tatum.h` 的公共 API。

## 4. 被否决的方案

| 方案 | 否决理由 |
| --- | --- |
| A. 只写头标志，跳转仍择优 | 跳转密集的源在用户侧静默产生不同字节（§2.4 的整张表），正是 ADR-0074 D4 要防的那类 `diff` |
| B. 在 lang 阶段重新扫 `%pragma` | 第一段已把指令消费掉；要么二次解析中间流，要么让预处理把 pragma 原样吐出来，两种都把「单向流水线」变成两处语义 |
| C. 用全局变量存开关 | 与 `diag_bind()` 不同，这个开关没有配对的解绑点；`tatum_run_stream()` 被库调用方连续调用时会串状态 |
| D. 借中间流的行标记携带 | 行标记是位置信息（`-E` 会原样输出），混进开关语义会污染 `-E` 的契约 |
| E. 复刻 `no_dead_strip` | 3.02 恒报错（§2.5），没有可对拍的行为；按主线实现等于自创语义 |
| F. pragma 生效时整份关掉松弛（`--branch-relax none` 那条路） | 那条路在 16 位 + 无 386 时会退化成报 `AS204`，而 macho 没有 16 位；用 `branch_near` 初值更窄、影响面更小 |

## 5. 负面后果

- **产物变大**：带这个 pragma 的源，每条 `jmp`/`jcc` 多 3–4 字节。这是
  NASM 的行为，用户显式写 pragma 才会触发，但不能当成「tatum 变差了」。
- **引入第二个编码档**：这是项目里第一次出现「同一份源码按开关产出不同
  长度的跳转」。将来做 `-O0`/`-O1`（TC-127 的登记 gap）时必须复用 D2 的
  开关，不要再立一套，否则两处语义会漂。
- **`%pragma` 的处理从纯文本层变成会改产物的层**：第一段现在有了输出，
  以后任何「格式名下会改字节的 pragma」都走 D6 的通道，不要各自造轮子。

## 6. 复审触发条件

1. NASM 修复 `no_dead_strip`（3.03+ 能产出 `S_ATTR_NO_DEAD_STRIP`）→ 重开
   本卡，按节属性补齐。
2. 出现 `-O0`/`-O1` 的真实需求 → 复用 D2 的开关，本 ADR 只补一句引用。
3. Mach-O 或其它格式新增会改产物的 `%pragma`（如 `build_version`）→ 同一
   通道扩展 `TatumPragmas`。
4. `TatumPragmas` 超过三个字段 → 复审是否该改成 `LangAsmOptions` 直接
   持有，避免两处并行结构。
