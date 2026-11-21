---
title: 抑制的作用域复审与 --show-suppressed（ADR-0057 §6 条件 2/3）
doc_id: ADR-0059
adr_id: ADR-0059
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-21
source_of_truth: true
---

# ADR-0059 抑制的作用域复审与 `--show-suppressed`

- 状态：Accepted（2026-11-21，三项取向经用户卡片确认）
- 相关：`ADR-0057`（按码抑制，本节复审它的 §6 条件 2/3）、
  `ADR-0056`（诊断码与分级）、`09-operations.md` §7、
  `guide-user-manual.md` §2.2/§6、`diagnostics.md`
- 上游：ADR-0057 §6 把「按文件/按规则抑制」与「`--show-suppressed`」
  列为复审触发条件，并写明**届时要新立 ADR**。本 ADR 就是那份复审记录。

## 1. 背景

ADR-0057 把抑制定为「按码或按前缀、全局生效、完全丢弃」，并在 §3 明确否决了
「用文件名 glob 做作用域」，理由是「抑制与哪个文件正交，用户要的是『这个告警
我不关心』而不是『这个文件里的告警都不关心』」。

§6 同时留了两个复审口子：

1. 条件 2：需要按文件/按规则抑制（`--suppress AS014:file.s`）；
2. 条件 3：需要 `--show-suppressed`（看得见但不算数），届时评估是否把抑制
   实现为「降级为 note」而非「丢弃」。

本次把两个口子一并复审。

## 2. 决策

**D1 条件 2「按文件抑制」维持不做。**

ADR-0057 §3 的判断仍然成立，并补上一条当时没写出来的关键事实：

> **tatum 一次只编一个输入文件。** `tatum --frontend lang -f bin -o a.bin a.s`
> 的抑制表属于这一次运行，所以 `--suppress PP` 已经天然是「只对 `a.s`
> 生效」——换个文件就是另一条命令。

「按文件抑制」在 gcc/clang 那种「一次编 20 个 `.c`」的模型里才有意义：那时
必须说清「`A.c` 里关、`B.c` 里不关」。tatum 没有这个模型，加一层路径匹配等于
给一个已经按文件隔离的开关再套一层文件匹配。

代价那边也不小：要新定义「相对谁（cwd 还是配置文件所在目录）、大小写
（Windows 不敏感、Linux 敏感）、是否 glob、`-`（stdin）怎么算、配置里的路径
换机后还匹配不匹配」。每一条都能造出「以为抑制了其实没有」，而 ADR-0057 D3
已经把这类偏差列为最危险的一类。

三个常被举出的场景在 tatum 下都有更简单的答案：第三方语料（逐文件跑对拍，
命令上带 `--suppress`）、老代码迁移（要「一次编整个目录」才需要，tatum 不做）、
单仓多规则（靠构建脚本按命令区分，比 glob 更清楚）。

**D2 条件 3 做，但只做「计数」，不做「降级」。**

打开 `--show-suppressed` 后，运行末尾在 stderr 补一条 note：

```text
tatum: note[CL020]: suppressed 15 diagnostics: AS014 x3, PP072 x12
```

被抑制的诊断**仍然完全丢弃**（ADR-0057 D4 不变）：不进 `errors`/`warnings`、
不触发回溯钩子、不参与 `--max-errors`、不改变退出码。新增的只是「丢弃了多少」
这个统计。

**D3 汇总行绕过抑制表，直接走 sink。**

它是**自查**手段。若按 note 常规路径走 `report()`，用户写了 `--suppress CL`
（或 `--suppress CL020`）会把自查本身也关掉——那时「为什么看不见抑制统计」
和「为什么看不见诊断」会叠成一个死结。实现上直接调 `diag.c` 内部的
`emit()`，不经抑制判定。

**D4 计数按「实际命中的码」，不按「用户写的规格」。**

`--suppress PP` 命中 `PP071` 三条、`PP072` 十二条时，汇总报
`PP071 x3, PP072 x12`，不报 `PP x15`。理由：这个汇总回答的问题是
「**哪些**码被丢了」——只报前缀等于把用户自己写过的规格复述一遍，没有新信息。

- 顺序按**首次命中**排列（不排序）：诊断序列本身是确定的，首次命中顺序
  反而能说明「哪类问题先出现」。
- 最多记 **32 个不同码**，超出后只累加总数并在末尾加 `, +N more codes`。
  真实运行时被抑制的不同码极少超过个位数，32 是防爆上界而非目标。
- 只统计 `warning`/`note`：`error` 不可抑制（ADR-0057 D1）。

**D5 位置：本该退出的最后一步，且在解绑 `Diag` 之前。**

- 批处理路径在 `tatum_run_file` / `tatum_run_stream` 返回前（那里持有
  `bind_diag` 建的上下文）；
- `--disasm` 在 `disasm_run_file` 返回前（它有自己的 `disasm_sink` 与
  「偏移承载在 `line` 上」的坐标约定）。

**D6 只做 CLI 开关。**

不加配置键、不加环境变量。`suppress` 需要三来源是因为它要**持久化**
（写进 `tatum.jsonc` 或 CI 环境就长期生效）；`--show-suppressed` 是排查时
临时看一眼的东西，长期开着等于每次构建都多一行噪音。

**D7 退出码不变。**

`CL020` 是 note，不计入 `errors`，`--disasm` 与批处理的退出码口径都不动。

## 3. 备选与否决

| 方案 | 否决理由 |
| --- | --- |
| 被抑制的诊断逐条降级为 note 重新输出 | ① 推翻 ADR-0057 D4 的「完全丢弃」；② `note` 在 ADR-0056 里是「回溯链」语义（说明错误是怎么来的），混进被抑制的 warning 会让这个级别分叉；③ 12 条 `PP072` 又把抑制本来要消掉的噪音放回来；④ 所有带抑制的 golden 期望都要重写 |
| 只进 `--show-config actual` 的 JSON | `--show-config actual` 是**干跑**：实测打印完配置就退出、不编译（`-o` 不产出任何文件），所以它拿不到「这次抑制了几条」。这是能力问题，不是风格问题 |
| 按文件抑制（条件 2） | 见 D1 |
| 给 `--show-suppressed` 也做三来源 | 见 D6：它不该持久化 |
| 汇总行与其它 note 一样受抑制 | 见 D3：会把自查关掉 |

## 4. 后果

- **新增码 `CL020`**（`note`）：抑制统计汇总。码表 437 → **438**。
- **新增 CLI 选项** `--show-suppressed`（只有长选项，无短名）；`TatumOptions`
  增加 `show_suppressed`，库调用方可编程打开。
- **`Diag` 增加按码计数槽**（32 个 `{code, n}` + 溢出计数）；`is_suppressed`
  命中时同步累加。内存开销 32 × 8 字节量级，可忽略。
  `Diag` 是栈上/嵌入结构（`dbg.c` 有文件级实例、`preproc.c` 有局部实例），
  因此**不动态分配**。
- **`disasm_run_file` 增加一个入参**（`show_suppressed`），与 `suppress` /
  `n_suppress` 并列。
- 文档：`09-operations.md` §7、`guide-user-manual.md` 选项表与排查节、
  `diagnostics.md`（生成）。
- 行为不变项：默认运行 stderr 一字不改；所有既有 golden 不需要改动。

## 5. 验证

- **机制级**（`test_diag`）：① 命中两个不同码时按码分别计数、顺序为首次
  命中；② 只被抑制的码不出现；③ 超过 32 个不同码时总数为真、末尾出现
  `+N more codes`；④ 汇总行在 `--suppress CL` 下**仍然输出**（D3）。
- **契约级**（golden）：`--suppress PP072 --show-suppressed` 时报出
  `note[CL020]: suppressed N diagnostics: PP072 xN`；不加开关时 stderr
  与今天逐字节相同。
- **交叉路径**：`--disasm --suppress DS --show-suppressed` 也要出汇总
  （验证 D5 的第二条路径）。
- **回归**：Debug + Release 完整 ctest；`check_docs` / `doc_version` /
  `gen_test_docs` / `diag_codes_check` 全绿。

## 6. 复审触发条件

1. tatum 变成「一次编多个输入文件」（多文件一次调用）：D1 的前提消失，
   按文件抑制重新评估。
2. 汇总行在 CI 里长期开着造成噪音：改为只进 `--show-config`，或给它加
   阈值（只在超过 N 条时输出）。
3. 真实输入上出现「被抑制的不同码超过 32 个」：提高上限或改成按需分配。
