---
title: 宏体诊断补宏定义处附注（补 ADR-0095 的 D5 gap）
adr_id: ADR-0098
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: false
---

# ADR-0098 宏体诊断补宏定义处附注

- **状态**：Accepted（TC-134 已批准实现）
- **日期**：2026-11-25
- **影响范围**：`src/macro.{c,h}`、`src/preproc.c`、`src/diag_codes.def`、
  `src/lang_ir.{c,h}`、`src/lang_exec.c`、`src/lang_run.c`、`tests/`、
  ADR-0095 的 D5 gap 登记与受控文档。
- **相关**：ADR-0095 D5/D6（链串不参与诊断、留下附注 gap）、ADR-0063/0064
  （`%line` 与展开链）、ADR-0097（位置判据仍只有一份）、NASM 3.02 实测。

## 1. 背景

ADR-0095 把默认前端的 `AS…`/`PA…`/`EX…` 与 ADR-0097 的 `LX…` 都改成
源坐标，但 D5 有意留下一条差异：NASM 在宏体里的诊断后面还会跟一条
`... from macro 'm' defined here`，指向**宏定义行**；Tatum 的 `%line`
链串只有名字（`%m <- @2 <- %outer`），没有定义位置，印出来等于重复
调用行，所以没有实现。路线图把它列为诊断位置最后一条 gap。

NASM 3.02 实测（本机 `nasm.exe`，`-f bin`）：

| 输入 | 主诊断 | 附注（顺序即输出顺序） |
| --- | --- | --- |
| `%macro m 0` / `nosuchinsn` / `%endmacro` / `m` | `t.asm:4: warning` | `t.asm:2: ... from macro 'm' defined here` |
| `%macro m 0` / 空行 / `nosuchinsn` / `%endmacro` / `m` | `t.asm:5: warning` | `t.asm:3`：跳过空行，指向**产生诊断的宏体行** |
| `%macro m 0` / `nop` / `nosuchinsn` / `%endmacro` / `m` | `t.asm:5: warning` | `t.asm:3`：不是宏体首行，是出错那一行 |
| `inner` 在 `outer` 体内调用，`outer` 在顶层调用 | `t.asm:7: warning` | `outer` 的调用行 5，然后 `inner` 的出错行 2 |
| `%include "defs.inc"` 定义 `m`，主文件调用 | `t.asm:2: warning` | `defs.inc:2: ... from macro 'm' defined here` |
| `%define m nosuchinsn` 后 `m` | 有主诊断 | **没有**定义处附注 |
| `%line 100 "virtual.asm"` 放在 `%macro` 前 | `virtual.asm:104: warning` | `virtual.asm:102`：出错宏体行按 `%line` 换算 |
| `%line` 只放在调用前 | 主诊断按 `%line` | 附注仍用定义体当时的真实路径与行号 |

结论：主位置是调用行；附注按**外层→内层**排列；只有多行宏有附注；
附注指向每一层宏体里**实际产生（或转交）诊断的那一行**，并按**定义
当时**生效的 `%line` 偏移换算成报告坐标——不是 `%macro` 指令行，调用
点之后再改 `%line` 也不该改写它。

Tatum 现状：`pp_diag_trace()` 只在预处理阶段的错误/警告后输出 `PP073`
「invoked from here」/「expanded from here」与 `PP074` `%rep` 附注，
指向调用点；lang 阶段完全没有 trace 钩子。用户看到的宏体错误只有
一行主诊断，没有定义处信息。

## 2. 决策

### D1 定义时记文件、执行时逐行记宏体坐标

`Macro` 增 `def_file`（ owns 字符串），在 `handle_macro_def()` 里存下
定义时已生效的报告文件名（`%line` 的文件名已由 `exec_line()` 替换）；
`%define` 等单行宏保持 NULL，与 NASM 3.02 的「单行宏不附注」一致。
`Macro` 另存 `def_off`（定义时的 `%line` 偏移快照），`TraceFrame` 增
`def_file`/`def_off`/`def_line`：多行宏帧创建时拷入前两项，`def_line`
随执行逐行刷新——`exec_source()` 每取一行就按
`src->def_line_nums[ip-1] + def_off` 算出该宏体行的报告行号，
写到当前最内层**多行宏帧**（跳过 `%rep` 帧）。外层的 `def_line` 停在
它调用内层宏的那一行，正好对应 NASM 的「外层→内层」链。

这里存的是**宏体行坐标**而不是 `%macro` 指令行：NASM 附注指向产生
诊断的宏体行（§1 的空行/两行宏体探针），定义文件里若 `%line` 已生效
就按当时的偏移换算。只记一个常量做不到这个口径。

### D2 预处理阶段直接沿回溯帧输出附注

`pp_diag_trace()` 在**现有** `PP073`/`PP074` 之后，沿帧链**由外向内**
（与 `pp->trace` 的 inner→outer 顺序相反）为有 `def_file` 且
`def_line > 0` 的多行宏帧输出新码 `PP105 note`：

```
<def_file>:<def_line>: note[PP105]: from macro '<name>' defined here
```

现有 `PP073`/`PP074` 的文案、顺序与码不变；新附注是叠加的，不替换
任何既有诊断。每行宏体错误的附注数等于多层宏帧数，`%rep` 帧不产生
附注但会让外层宏帧的坐标停在实际调用行。

### D3 lang 阶段把当行的定义坐标写进 `%line` 后缀

仅靠内存侧记录无法覆盖「先 `-E` 落 `.pp`、再 `--frontend=lang`」
两段工作流，也会让位置判据出现第二份真相。因此扩展 pp 写出的
`%line`，在既有链字段之后按**当前输出行**追加零到多个三元组：

```
%line <src_line> "<file>" "<chain1>" ... "#def" "<macro>" "<def_file>" "<def_line>"
```

三元组取自同一批回溯帧，顺序 inner→outer（打印时再逆序），所以同一
宏体里不同出错行会带各自的 `def_line`。`#def` 是不会与合法宏名/
`@<n>` 冲突的标记；`def_line` 为十进制正数。`lang_srcmark_parse()`
是解析的唯一判据：识别 `#def` 后吃掉三个字符串，驻留到 `LangPool`，
写进 `LangSrcMark.defs`；`#def` 不进入 `chain` 显示串，所以 `-l`
清单的链外观不变。数量上限 8（与 `MARK_CHAIN_MAX` 一致），形态错误
沿用 `LANG_SRCMARK_BAD` → `AS240`，不新增错误文案。

### D4 lang 阶段用 trace 钩子发同一条附注

`lang_diag_remap()` 在查表时把命中的 `LangSrcMark` 写入线程局部
`t_last_mark`；新 `lang_macro_defs_trace()` 在每次错误/警告上报之后
（note 不触发）读它，按 `defs` 的**逆序**发 `PP105`。钩子在
`lang_run_stream()`/`lang_run_image()` 的入口安装、出口清除；
早表窗口与正式表窗口共用同一个钩子，切换表时顺带更新 `t_last_mark`。
`diag_reset()` 同时清 trace 钩子与 `t_last_mark`，避免库内连跑两次时
残留上一轮的表指针。

### D5 判据与边界

- 主诊断的码、级别、消息、文件/行/列与对象产物逐字节不变。
- `PP073`/`PP074` 不变；`--suppress PP105` 与 `--suppress PP` 能隐藏
  新附注（note 走既有抑制表）。
- 单行宏、顶层 `%rep`、无展开链的普通输入不产生 `PP105`。
- 路径含引号或控制字符不在支持范围——现有 `%line` 的文件字段同样
  不转义，不为此新增文本协议。
- 三判据的 `same`/`diff`/`gap` 标签不因本决策变化； `-E` 行的宏展开
  部分会新增 `#def` 字段，golden 期望相应更新。

## 3. 被否决的方案

| 方案 | 否决理由 |
| --- | --- |
| 只在 pp→lang 之间传一个内存侧的 `TatumMacroDefs` 结构（仿 `TatumPragmas`） | 两段 `.pp` 工作流拿不到附注；位置信息出现「文本 `%line`」与「内存表」两份真相，与 ADR-0095 D2 的单一判据冲突 |
| 复用 `PP073` 改文案为「defined here」 | 会丢掉现有「invoked from here」调用链，且嵌套宏需要同时保留两类位置；改变既有诊断语义 |
| 把定义位置塞进 `chain` 显示串（如 `%m@2:file:line`） | 污染 `-l` 清单外观；链串在 ADR-0064 里是显示用字符串，解析它会让清单与诊断共用一份脆弱编码 |
| 在 lang 侧按宏名全局查「最后定义处」 | 重定义与同名重载会让附注指错定义；NASM 用的是本次调用实际命中的定义 |
| 不补，长期保留 gap | 宏体错误恰恰最需要知道定义在哪；主位置落在调用行，用户只能自己搜 `%macro` |

## 4. 后果

**正面**

- ADR-0095 D5 的最后一条诊断 gap 收口；默认前端与两段 `.pp` 工作流
  都能看到 NASM 同构的定义处附注。
- 附注按宏体行刷新，嵌套宏能分别指向各自的实际行，与 NASM 实测一致。
- 解析仍只有 `lang_srcmark_parse()` 一份；chain 显示串不变。

**负面**

- 新增 `PP105`（note）与两个输出点，`docs/diagnostics.md` 的调用点
  计数会 +2；码数 +1。
- 宏展开的 `-E` 文本变长：每个多行宏帧多 4 个引号字段。手写 `%line`
  的用户如果沿用旧格式仍工作（`#def` 是可选后缀），但 golden 与
  任何按整行比较 `-E` 的下游脚本需要更新。
- `Macro`/`LangSrcMark` 各多一组字段与一次分配/释放；宏定义密集的
  输入有小额内存与解析成本。
- trace 钩子从「pp 独占」变成「pp 与 lang 分阶段复用」，多了一个
  必须清钩子的出口；漏清会让附注挂到下一轮诊断上。

## 5. 复审触发条件

1. NASM 后续版本改变附注文案、顺序或触发条件（例如给单行宏也附注）
   → 重测并重审 D1/D2。
2. `%line` 语法扩展或新增第四字段 → 重审 D3 的 `#def` 编码，避免
   与官方字段冲突。
3. 需要超过 8 层多行宏链的附注 → 提高上限并同步 `MARK_CHAIN_MAX`
   与 `SRC_CHAIN_MAX`，或改用结构化列表。
4. 宏密集输入的基准显示附注使 lang 前端总耗时增加 10% 以上 →
   评估「只在有错误时查定义位置」的懒解析，但不得引入第二份判据。

## 6. 依据

- NASM 3.02 本机实测（2026-11-25）：见 §1 表；探针命令为
  `nasm -f bin t.asm -o t.bin` 与 `nasm -E t.asm`，未改任何语料。
- ADR-0095 §2.2/D5/§6：NASM 主位置在调用行、附注在定义行；D5 以
  「链里没有定义位置」为由留 gap。
- 代码：`src/preproc.c:732-749`（`pp_diag_trace`）、`:703-730`
  （`MacroFrame`/`TraceFrame`）、`:7263-7272`（多行宏帧）、`:7685-7711`
  （链文本）、`:7440-7478`（宏定义）、`src/lang_ir.c:192-299`
  （`lang_srcmark_parse`）、`src/lang_run.c:21-35`（remap）。
