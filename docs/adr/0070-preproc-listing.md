---
title: 传统前端（preproc）也支持 -l，输出预处理清单
adr_id: ADR-0070
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-22
source_of_truth: true
---

# ADR-0070 传统前端（preproc）也支持 `-l`，输出预处理清单

- **状态**：Accepted（funnyddq 2026-11-22 选定：`-l` 两个前端都接受，
  传统前端输出「行号 + 展开后语句 + 宏展开链」的预处理清单，不含地址与
  机器码；不新增选项、不隐式切换前端。CLI 契约变更，按
  `process/change-control.md` §1 属 L2，要 ADR + 任务卡 TC-104）
- **日期**：2026-11-22
- **影响范围**：`src/cli.c`（`CL007` 拦截点、`-l` 与 `-M` 互斥、帮助文案）、
  `src/preproc.c` / `src/preproc.h`（来源状态与清单渲染）、
  `docs/keywords.md` §7、`docs/syntax-v0.1.md` §9.5.1、
  `docs/03-requirements.md`（FR-99）、`docs/07-traceability.md`
- **相关**：ADR-0064（`--line-markers` 的展开链形态与去重键）、
  ADR-0060（lang 清单的 stats 口径）、ADR-0028（清单的 symbols/xref）、
  ADR-0051 / FR-97

## 1. 背景

`-l` 现在硬性要求 `--frontend=lang`：

```
$ tatum -l out.lst a.tasm
tatum: error[CL007]: --list requires --frontend=lang      # rc=2，还打印整篇 usage
```

`docs/keywords.md` §7 把它写成有意契约：「`-l` 只在 lang 前端且真正汇编时
有效：输出逐语句的清单（行号、段内地址、机器码字节、规范化源码）」。

问题在于**这个契约把「清单」等同于「汇编清单」**，而传统前端（默认前端）
根本不是汇编器——它只做文本展开。用户的实际需求是「预处理完了，我想看
展开结果对应回源码哪一行」，这在传统前端上是常态诉求（宏差错、`%rep`
展开异常、`%include` 之后行号错位）。

传统前端**并不缺行号**，缺的是把它渲染成清单：

```
$ tatum --line-markers a.tasm
%line 5 "l3.tasm" "m"
    db 3
%line 6 "l3.tasm"
    db 1
```

`--line-markers` 已经给出「展开后文本 + 逻辑行号 + 展开链」，但它是
`%line` 指令形态（为喂给下游汇编器设计），不是可读清单；而且它是**去重**
的（同一 文件+行+链 只发一次，ADR-0064 D3），一对多的展开（`%rep` 一轮
多行、一行展开成多行）在 marker 上分不开。

## 2. 决策

### D1 `-l` 两个前端都接受，内容按前端分两类

| 前端 | 清单是 | 有地址/字节 | 有符号/交叉引用 |
| --- | --- | --- | --- |
| `lang` | 汇编清单（现状不变） | 有 | 有 |
| `preproc` | **预处理清单**（本 ADR 新增） | **无** | **无** |

删掉 `cli.c` 里 `--list requires --frontend=lang` 那条 `CL007` 调用点
（`--dump-tokens`、`--format` 两条**保留**）。不新增诊断码。

理由是**诚实优先于对称**：预处理阶段没有段布局、没有编码，编不出地址与
字节；给不出来就不假装给。两边同名同选项、内容按阶段如实不同，比新增
`--list-expanded` 少一个用户要记的开关（见 §4 被否方案）。

### D2 预处理清单的格式

```
; tatum preprocessed listing for <input>
; frontend preproc
; file <当前文件>
    1      bits 16
    2      start:
    4          db 3        ; "m"
    5      db 1
```

- 列：`%5d` 行号 + 两个空格 + **展开后语句原样**（保留其原有前导空白）。
- **文件切换打 `; file <path>`**：`%include` 之后行号从 1 重新开始，只有
  行号列会分不清是哪份文件。进 `%include` 与退回主文件各打一次，语义与
  `--line-markers` 的 `%line ... "<file>"` 同源。
- 行尾：仅当该语句处在宏/`%rep` 展开中时追加 `; <展开链>`，链文本沿用
  `marker_chain_text()` 的形态（`"m" "@2" "outer"`，最内层在前，
  ADR-0064 D1）。**行尾注释里只有一个 `;` 由清单自己写**，语句原文若带
  保留型注释会出现第二个 `;`——清单不是可重汇编的输入，允许这种歧义，
  但链用双引号包住，肉眼可分。
- 空行不列：清单列的是「语句」，与 lang 侧一致；因此行号可以跳跃，
  也会因 `%rep` / 宏展开而重复出现（**重复是正确行为**，不是 bug）。
- 无 `; symbols` / `; xref` / `; stats` 三节：预处理阶段没有符号表与
  交叉引用，一节都不写，不留空节。
- 头部第二行 `; frontend preproc` 是**区分两类清单的唯一标识**，下游脚本
  靠它分流，不靠文件名。

### D3 来源状态与 `--line-markers` 解耦

`mark_output_line()` 现在第一件事就是 `if (!pp->line_markers) return;`，
清单要来源就不能搭在这条路径上。`PP` 新增三个字段
`src_line` / `src_file` / `src_chain`，在**每条输出语句渲染前**无条件更新
（**不去重**——去重键是 marker 的语义，不是清单的语义：`%rep` 同一行的
两轮在清单里必须是两行）。

`mark_output_line()` 改为读这三个字段再来决定要不要发 `%line`、要不要
去重。去重语义与去重键**一个字不动**（ADR-0064 D3 仍成立）。

### D4 `-l` 与 `-M` 互斥

`-M` 的语义是「出依赖规则、丢弃预处理结果」，清单没有可列的语句。
新增一条 `CL006: --list and --dependencies are mutually exclusive`。
`-l -` 与输出都到 stdout 的冲突**沿用现有 `CL010`**，不新增判据
（传统前端默认输出到 stdout，所以 `-l -` 不给 `-o` 时本来就该拒）。

### D5 失败不写清单

与 lang 一致：预处理失败（rc=1）不产出清单文件。半个清单比没有更坏——
它会让人以为「展开到这儿就结束了」。

**落地方式与 lang 同构**：清单先渲染进 `SBuf`，`pp_process_stream()` 返回
成功后一次性交给 `outfile_write_text()`（`"-"` 走 stdout）。不走
`run_stream()` 现有的「临时文件 + `outfile_commit`」两段式——那套是为
`.pp` 产物设计的（需要边展开边写），清单是纯追加、无中间状态。

### D6 格式与语言不新增配置键

清单形态不受 `--whitespace` / `--empty-ws` 影响：语句文本就是**已经按
那两条选项渲染完的结果**，清单只加行号前缀与链尾注，不二次规范化。

### D7 文档与帮助同步

- `--help`：`-l, --list <file>` 的描述去掉 `lang frontend:` 前缀，改成
  「write a source listing to `<file>`（lang：汇编清单含地址与字节；
  preproc：预处理清单含行号与展开链）」。
- `docs/keywords.md` §7 的 `-l` 条目按 D1 的表格重写。
- `docs/syntax-v0.1.md` §9.5.1 现有内容作为「lang 清单」保留，新增
  §9.5.2「预处理清单」。

## 3. 后果

**正面**

- 传统前端终于能一眼看出「这行是展开来的、来自第几行、经过哪几个宏」，
  不用再去读 `%line` 指令。
- `--line-markers` 与 `-l` 变成互补而非重叠：前者给机器（喂下游），
  后者给人。
- 两类清单靠头部标识分流，将来若要给反汇编出口加清单也不会打起来。

**负面**

- **同一个 `-l` 在两个前端产出结构不同的文件**。这是 D1 的代价，靠
  `docs/keywords.md` §7 的表格与头部 `; frontend` 行兜住；但它确实给
  「脚本按 `-l` 输出解析」的场景增加了分支。
- 清单里没有地址与字节，与 NASM 的 `-l` 不可比——**不要在 NASM 对拍里
  用它**，它只描述预处理阶段的事实。
- `PP` 多三个字段与一条「每条语句都要更新」的路径；`src_chain` 需要
  在链变化时复制字符串，热路径上有一次 `str_dup`。以 `--line-markers`
  现有实现为参照，成本同级。

## 4. 被否方案

1. **`-l` 隐式切到 lang**：用户给 `-l` 就当 `--frontend=lang` 跑完整流水线。
   否——预处理源码（`%define` / `%macro` / `%rep`）不一定是合法汇编，会
   平白报一堆 `AS` 错；`-o` 的产物也会从 `.pp` 文本变成二进制，语义塌方。
2. **新增 `--list-expanded <file>` 专给传统前端**：契约最干净、零歧义。
   否——用户要的是「传统前端不支持 `-l`」这件事被解决，多一个选项意味着
   使用前要先想「我这个前端该用哪个开关」，而两类清单靠头部行就能分清。
3. **两个前端出完全相同的清单格式（无地址/字节时留空列）**：否——给
   preproc 留一堆空白地址列，等于用格式暗示它本该有地址，误导比不写更强。
4. **把 `--line-markers` 的产物直接当清单**：否——`%line` 是给下游汇编器
   的指令，去重后一对多的展开无法表达（§1 末段）。

## 5. 验证方式

- 新增 golden `golden_pp_list`：传统前端 + `-l`，比清单文本（`run_case`
  风格，文本级）。
- 新增 golden `golden_pp_list_macro`：`%macro` + `%rep` 各一条，钉住
  「有链才写尾注」与「同源两轮在清单里是两行」。
- 单测（`tests/unit_tests.py` 的 `TestListing`）：传统前端 `-l` 出清单且
  头部是 `; frontend preproc`、`-l -` 无 `-o` 报 `CL010`、rc=1 时不产出
  清单文件。
- 回归：`golden_lang_listing` 与 `unit_python` 的 `test_pass_*_list*`
  必须字节不变（lang 清单零改动是硬判据）。
- 判据自检：把 D3 的「无条件更新」改回「marker 开着才更新」，
  `golden_pp_list` 必须红（行号全变成 0 或错位）。
