---
title: 架构评审与整改计划
doc_id: PLAN-ARCH-REMEDIATION
version: 0.10
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
category: plan
source_of_truth: false
---
# 架构评审与整改计划

> **状态：完成。** 全部七个批次——A（`TC-417`）到 G（`TC-423`）——均已结束（`status: Done`）。
> 在所有者确认某张卡（`status: Confirmed`）之前，不得编写任何实现代码，依据
> [`AGENTS.md`](../../AGENTS.md) §2.1（编码前先出设计提案）与 §4（权限层级）。
> 本批次不改变任何行为、不新增任何代码、不触碰任何生成产物。
>
> **测量快照**：工作树位于提交 `fa89e23`（2026-12-24）。当本文档与受控文档不一致时，
> 以受控文档为准（AGENTS.md §1）——§9 列出本次评审发现它们已与代码不一致的两处。

## 1. 范围与方法

范围：本仓库的五个交付物（`tatum`、`tatum-dbg`、`tatum-link`、`tatum-ar`、`tatum-nm`）、
共享的 `tatum_core` 库、构建接线，以及文档框架。

方法——本文档中的每一个数字都由 §9 中的脚本产出，没有一个是被估算的：

1. **包含图抽取**——解析 `src/` 中的每一条 `#include "..."`，按模块聚类分组，
   并与 [`high-level-design.md`](../high-level-design.md) §1 声明的依赖方向比对。
2. **函数形态指标**——用花括号匹配的函数范围及其行数与 `if` 分支数。分支数是复杂度代理，
   而非严格的圈复杂度。
3. **跨文件重复**——文件经过剥离注释与字符串、规范化为空白折叠行后，跨文件比较 8 行 shingle；
   一个出现在多个文件中的 shingle 计为一个重复块。
4. **归属追踪**——对寄存器/助记符词表、对象格式编解码器与解释器，定位每个公开符号的定义位置
   并列出其依赖方。

## 2. 测量基线

| 项目 | 测量值 |
| --- | --- |
| C 源文件 | 149 个文件、85,987 行、5.5 MB（`src/`） |
| 最大翻译单元 | `src/lang_insn_tables.c` — 2,743 KB（生成物；4,243 个形式 / 1,873 个助记符） |
| 共享库 | `tatum_core` — 67 个翻译单元，被全部五个可执行文件链接 |
| 诊断码 | 生成的 `src/diag_codes_table.h` 中 606 条 |
| 测试面 | 38 个 C 单元测试程序、312 个 Golden 文件、325 个 CTest 用例 |
| 文档 | 706 个 Markdown 文件 / 12.9 MB，其中 `docs/zh-Hans/` 为 351 个文件 / 6.1 MB |
| 构建 / 测试状态 | `python tools/build.py -c release` 退出码 0；`ctest` 325/325 通过，含 2 个预期 Windows 跳过 |

## 3. 发现

### F-01 — `src/exec.c` 中并排维护着两个解释器（TC-418）

**证据。** 16 位路径（`exec_step16`，第 309–693 行）与 64 位路径
（`exec_step_wide`，第 897–1268 行）各自携带自己的辅助层：`add_flags/sub_flags`
（96–121）对 `wadd_flags/wsub_flags`（777–803），`decode_modrm`（208）对 `wmodrm`（804），
`mem8/mem16`（61–76）对 `wmem_get/wmem_put`（763–775），`rm_read/rm_write`（284–307）
对 `wrm_get/wrm_put`（867–895）。

**风险。** 标志语义（CF/PF/AF/ZF/SF/OF）与 ModRM 解码被实现了两遍。一条路径中的缺陷对另一条
路径的测试不可见。这是对 INV-01（规范、实现与测试描述同一行为）最直接的威胁。

**建议。** 一个以宽度参数化的执行核心（`width ∈ {16, 32, 64}`）配两个薄薄的入口垫片；
一个标志辅助函数与一个 ModRM 解码器。

### F-02 — 三处依赖违背声明的分层（TC-419）

**证据。** `src/theme.c:13` 包含 `lang_asm.h`，仅为语法高亮分类标识符
（`theme.c:747–753`）。`src/lang_exec_expr.c:3` 与 `src/lang_exec_macro.c:3` 包含
`lang_asm.h` 以使用 `lang_is_register`、`lang_is_segment_register`、`lang_reg_width`、
`lang_reg_class`、`lang_reg_id` 与 `lang_is_mnemonic`，这些都定义在
`src/lang_asm_names.c:376–440`。`high-level-design.md` §1 声明的依赖集既没有列出
`theme → lang_asm`，也没有列出 `lang_exec → lang_asm`。

**风险。** 一个表现层模块与编译期执行器都依赖汇编器，因此汇编器的公开头文件已变成事实上的
共享词表注册表，汇编器重构会波及无关模块。

**建议。** 把寄存器 / 段寄存器 / 助记符词表抽取到一个叶子模块（`src/lang_vocab.{h,c}`），
使 `lang_asm`、`lang_exec` 与 `theme` 都向下依赖它。同一轮修改还修复一个归属错位：
`REGS[]` 生成在 `lang_cpu_tables.c:224`（ADR-0029），而 `reg_lookup` 却在
`lang_asm_parse.c:352`。

### F-03 — 对象格式知识被多次实现（TC-421）

**证据。** 跨 39 个文件有 238 个重复的 8 行块。同一条编码规则出现在两个独立实现中：
OMF 变长索引在 `src/ar/ar_omf.c:60–88` 与 `src/link/link_omf.c:95–105`；COMDEF 公共长度
解码在 `ar_omf.c:90–117` 与 `link_omf.c:165–180`。ELF 节与符号表布局同时存在于对象写出器
（`lang_obj_elf.c:175–296`）与可执行文件写出器（`link_elf_out.c:588–851`）。最大的重复簇：
`link_elf_dyn ↔ link_macho_dyn` 49 块，`codeview ↔ dwarf` 24，`ar_main ↔ link_main` 20，
`lang_run ↔ preproc_dep` 16，`link_bin ↔ link_elf_out / link_pe` 24，`link_coff ↔ link_omf` 12。

**风险。** 在一处应用的格式修复会在另一处被静默遗漏。NASM / iced-x86 差分测试装置
（[`testing.md`](../testing.md) §1.1）门禁的是汇编器，而非链接器与归档器的读/写对，
所以那里的漂移不会被现有门禁捕获。

**建议。** 两层共享层：一层格式**读**层（记录、变长索引与重定位解码），由 `link`、`ar` 与
`nm` 消费；以及一层格式**写**层，把已集中到 `src/lang_obj_internal.h` 的原语扩展到 `link` 侧。

### F-04 — `tatum-nm` 链接了 PE 写出器与合并引擎（TC-420）

**证据。** `src/CMakeLists.txt:194–205` 把 `link/link_elf.c`、`link/link_merge.c` 与
`link/link_pe.c` 编译进 `tatum-nm`。ADR-0262 §D1 规定的是一个只读符号检查器；实现却拖入了
无关的链接器机制。

**风险。** 一个只读列表工具继承了链接器的写入与合并依赖，因此链接器变更会破坏 `tatum-nm`，
ADR 的「薄层」意图被稀释。

**建议。** 把 `link_elf.c` 拆分为「将 ET_REL 解析成对象模型」与「链接 / 合并策略」；
`tatum-nm` 只链接解析那一半。

### F-05 — 六个函数成为评审瓶颈（TC-422）

**证据。** `link_main_run`（`link/link_main.c:432`）658 行 / 126 分支；`cli_parse_args`
（`src/cli_args.c`）510 / 94；`asm86_stmt`（`lang_asm_directive.c:2246`）495 / 104；
`emit_gpr_form`（`lang_asm_encode.c`）490 / 92；`parse_operand`（`lang_asm_parse.c`）480 / 80；
`parse_mem_flat`（`lang_asm_mem.c`）477 / 74。`asm86_stmt` 还通过一串线性方言测试复用了四种方言。

**风险。** 这些函数每一个都必须整体阅读才能评审；`asm86_stmt` 中的方言链使最小的方言改动
触碰最大的函数。

**建议。** 沿现有接缝逐一拆分；对 `asm86_stmt`，在共享前奏之上按方言（`tatum` / `asm86` /
`masm`）分派。

### F-06 — 两处受控文档陈述不再匹配代码（TC-417）

**证据。** `high-level-design.md` §1（lang_disasm 条目）声称 `INSN_FORMS`「在每个编译单元中有
一份 `static` 拷贝，跨单元的指针相减会不匹配」，并因此把 `{evex}` 决策保留在 `lang_disasm.c`。
但 `src/lang_insn_tables.h:261–263` 声明了
`extern const InsnForm INSN_FORMS[INSN_FORMS_COUNT]`，只在 `src/lang_insn_tables.c` 中定义一次；
因此 `lang_disasm.c:79` 处的指针相减是安全的。同一节的 `lang_exec` 依赖集遗漏了 `lang_asm`
（见 F-02）。

**风险。** INV-01 —— 遵循设计文档的读者会得出一个已不存在的约束，而读代码的读者会发现文档错了。

**建议。** 修正 `high-level-design.md` 中的两处陈述（一轮 +0.1），并在开发日志中记录该修正。

### F-07 — 一个静态库把整个工具链连成一体（TC-423）

**证据。** `src/CMakeLists.txt:1–69` 由 67 个翻译单元构建 `tatum_core`；全部五个可执行文件
都链接它（`:96`、`:118`、`:152`、`:176`、`:201`）。

**风险。** 每次汇编器变更都会重新编译并重新链接链接器、归档器与 `tatum-nm`。静态链接只拉入
被引用的对象，所以二进制大小不是问题——编译图才是。

**建议。** 拆分为 `tatum_util` → `tatum_preproc` → `tatum_asm` → 各工具库，使
`high-level-design.md` §1 记载的单向依赖方向由构建物理强制，而非靠约定。

### F-08 — 两个庞然大物式测试文件（TC-423）

**证据。** `tests/unit/test_lang_asm.c` 在一个翻译单元中有 24,593 行 / 1.1 MB；
`tests/unit_tests.py` 有 6,766 行，混合了 unittest 类、裸 `cases = [...]` 列表、Golden 运行器、
报告生成器与过期临时目录清扫器。

**风险。** 评审与二分成本线性增长；汇编器测试文件无法隔离编译，也无法按主题导航。

**建议。** 按汇编器关注点拆分 `test_lang_asm.c`，并把 `unit_tests.py` 拆成一个
`tests/unit_tests/` 包，保持相同的 `unit_python` CTest 名字，使测试注册表不变。

### F-09 — 中文镜像没有版本对齐门禁（TC-417）

**证据。** `docs/zh-Hans/` 持有 351 个文件 / 6.1 MB——接近文档总量的一半。
`tests/check_docs.py:82–85` 把 `zh-Hans` 从事实源校验中豁免，并把其完整性交给 `prepare-docs`
加 `check_doc_links`；没有任何检查把镜像文件的 `version:` / `last_reviewed:` 与其英文源比对，
尽管 [`document-versioning.md`](../process/document-versioning.md) §4 要求镜像逐字复制它们。

2026-12-24 实测：**349** 对镜像中，**129 对对齐、220 对未对齐**，且有 5 份英文文档根本没有
镜像。漂移是系统性的而非偶然的——大多数不匹配的对都带着同一个镜像日期（2026-12-01）去对更新的
英文源，这正是「镜像一批一批地翻译」而没有任何东西追踪它时的样子。

**风险。** 镜像静默漂移：译文文件可能带着过期的版本，而英文源已经前移，且没有门禁报告。
漂移已经有 220 对宽，因此门禁必须先以报告模式引入——硬门禁会在第一天就让整棵树失败。

**建议。** 在 `check_docs.py` 家族中加入镜像版本对齐检查，注册为 CTest 用例，并分两步引入：
先**报告模式**（打印未对齐的对与计数），再加一个列出已知不匹配对的基线文件，使门禁只在
基线之外的对上失败。版本*超前*于其英文源的镜像永远是错误，因为那个方向无法用翻译滞后解释。

### F-10 — 派生的跨 AI 索引仍描述 TC-415 之前的构建布局（TC-417）

**证据。** [`.ai/handoff-practices.md`](../../.ai/handoff-practices.md) §1 仍然给出
`tools/build.sh -c debug|release|both --test`、产物路径 `build/bin/<Config>/` 以及要求
`ctest` 带 `-C <Config>`。TC-415 把该入口替换为 `python tools/build.py`，并迁移到 Ninja
单配置树 `build/debug/` 与 `build/release/`，产物为扁平 `bin/`；`docs/operations.md` §1.6
声明 `-C <Config>`「在 Ninja 下无效果」。还有一条过期的 bullet（「`build/bin/tatum.exe` 可能是
旧的 Release」）指向同一个已移除的布局。

**风险。** `handoff-practices.md` 是跨 AI 的「症状 → 判据 → 来源」索引。那里一条过期条目会把
下一个 agent 送到一个已不存在的二进制路径与一个在 Ninja 下无效的 `ctest` 标志——这恰恰是
这个文件存在的意义所要防止的错误诊断陷阱。

**建议。** 在同一批次（与 F-06、F-09 一起）按 `docs/operations.md` §1.6（单一事实源）重写
这两条 bullet。

### F-11 — 公开选项结构体是一个扁平的 40 字段契约（无卡——延后）

**证据。** `include/tatum/tatum.h` 定义的 `TatumOptions` 有约 40 个扁平字段，混着预处理上限、
输出格式、诊断策略与调试开关。

**风险。** 每个新选项都触碰公开头文件；没有分组，也没有 ABI 标记。

**建议。** 分组为带 ABI 版本标记的子结构——但这改变公开 API，属 **L2，需要 ADR 加所有者批准**。
该头文件仍「保留给库内部使用」，且没有外部消费者链接它，因此现在做的成本超过收益。
明确延后；见 §7。

## 4. 整改批次

| 批次 | 卡 | 发现 | 级别 | 范围 |
| --- | --- | --- | --- | --- |
| A | [TC-417](../../tracking/task-cards/TC-417-align-docs-and-gates.md) | F-06、F-09、F-10 | L1 | 文档措辞、一个新增检查脚本、派生索引修复——**Done** |
| B | [TC-418](../../tracking/task-cards/TC-418-unify-exec-interpreter.md) | F-01 | L1 | `src/exec.c` 解释器统一——**Done** |
| C | [TC-419](../../tracking/task-cards/TC-419-extract-lang-vocab-module.md) | F-02 | L1 | 新增 `src/lang_vocab` 叶子模块——**Done** |
| D | [TC-420](../../tracking/task-cards/TC-420-decouple-tatum-nm-from-link.md) | F-04 | L1 | `link_elf.c` 拆分；`tatum-nm` 链接集——**Done** |
| E | [TC-421](../../tracking/task-cards/TC-421-share-object-format-codec.md) | F-03 | L1 | 共享格式读/写层——**Done** |
| F | [TC-422](../../tracking/task-cards/TC-422-split-hotspot-functions.md) | F-05 | L1 | 六个函数拆分——**Done** |
| G | [TC-423](../../tracking/task-cards/TC-423-split-build-and-test-layout.md) | F-07、F-08 | L1 | 构建库拆分、测试文件拆分——**Done** |

全部七张卡都是内部重构：不得改变任何 CLI 契约、任何诊断文本、任何生成产物或任何发出的字节
（INV-07、INV-02、INV-08）。

## 5. 顺序

1. **先做 A。** 它是最便宜的批次，修复两条会误导执行 B–G 的工程师的陈述，并加入保护
   之后每一次文档编辑的镜像门禁。
2. **接着 B。** 它承载最高的正确性风险，且爆炸半径最小（一个文件、一个行为、一个已有的
   单元测试程序）。
3. **C，然后 D。** C 消除依赖倒置；D 依赖同一条 `link_elf.c` 接缝，并受益于 C 先修复了
   词表归属。
4. **E。** 最大的批次，内部分为读侧（E1）与写侧（E2）。它不得与 B–D 在同一个工作窗口内重叠，
   因为三者都触碰 `src/link/`。
5. **F** 可与 E 并行；它只触碰 `lang_asm*`。
6. **G 最后**，因为它重写 B–F 落地其上的构建图。

## 6. 验证矩阵

每张卡都引用 [`AGENTS.md`](../../AGENTS.md) §2.2 中验证矩阵的对应行：

| 批次 | 矩阵行 | 额外检查 |
| --- | --- | --- |
| A | 措辞修复用「纯文档/注释（不涉生成物与测试）」；新增镜像门禁用「新增/修改 CTest 用例」 | `python tests/check_docs.py`、`python tests/gen_test_docs.py --check`、`python tests/doc_version.py --check`、`python tools/check_context_budget.py` |
| B | 「编码器/词法/解析器/执行器核心代码」 | 先写失败测试、模块测试、完整 Debug 与 Release ctest |
| C | 「编码器/词法/解析器/执行器核心代码」 | 模块测试、完整 Debug 与 Release ctest |
| D | 「编码器/词法/解析器/执行器核心代码」 | `tatum-nm` Golden、`tatum-link` ctest 集 |
| E | 「编码器/词法/解析器/执行器核心代码」 | 对每个受影响的输出格式与重构前二进制逐字节比较 |
| F | 「编码器/词法/解析器/执行器核心代码」 | 模块测试、完整 Debug 与 Release ctest |
| G | 若 CTest 名字变化用「新增/修改 CTest 用例」 | 两棵树的完整 Debug 与 Release ctest |

INV-08（Windows / Linux / macOS 上字节相同）适用于 B、C、D、E、F 与 G：每个批次在关闭前都
必须展示三个平台字节完全相同的输出。

## 7. 明确不在范围内

- **F-11**（公开 `TatumOptions` 分组）——L2，需要 ADR 与所有者批准；今天没有消费者链接该库。
- **任何 CLI 选项、诊断码、诊断措辞或退出码的变更**——那是语言可见行为，需要自己的 ADR（INV-07）。
- **任何发出字节的变更**——每个批次按构造都保持字节不变；一个无法保持字节的批次必须重新定级并
  重新批准。
- **指令表内容**——`tools/insns.dat` 与生成的 `lang_insn_tables.c` 不被触碰（ADR-0003、INV-02）。
- **文档翻译**——新文档只有英文源；中文镜像在后续批次翻译，符合 AGENTS.md §1 的框架阶段策略。

## 8. 本次整改自身的风险

- **RISK-05（文档与实现漂移）** 适用于每个编辑文档的批次：每个被编辑的受控文档在同一提交中
  恰好走一轮 +0.1（`document-versioning.md` §5）。
- **RISK-06（范围蔓延）**——批次被刻意排序，使格式层工作（E）不吸收无关变更；一个漂移的批次
  会被重新划定范围，而非被扩展。
- **重构回归**是主要的新风险。缓解：每个批次都保持字节不变，由现有 325 用例 ctest 套件门禁，
  且对有行为的那几个（B、C、D、E）遵循 [`tdd-policy.md`](../process/tdd-policy.md) 的
  先红阶段策略。
- **无需注册新风险**：上述风险已存在于 [`risks.md`](./risks.md) 中，且不会被本计划退役。

## 9. 证据与复现

| 主张 | 如何复现 |
| --- | --- |
| 包含图与倒置 | 解析 `src/` 上的 `#include "..."`；与 `high-level-design.md` §1 比对 |
| 函数形态 | 在 `src/` 上用带行数与 `if` 分支数的花括号匹配范围 |
| 重复簇 | 剥离注释与字符串、规范化空白、跨文件比较 8 行 shingle |
| 基线数字 | `python tools/build.py -c release` 然后 `ctest --test-dir build/release` |
| 镜像对齐缺口 | 对全部 349 对镜像比较 `docs/x.md` 与 `docs/zh-Hans/x.md` 的 `version:` / `last_reviewed:`——129 对齐、220 未对齐、5 份英文文件无镜像；自 TC-417 起由 `tests/check_docs.py --mirror-parity`（基线文件）门禁 |
| 过期派生索引 | `.ai/handoff-practices.md` §1 对 `docs/operations.md` §1.6 |

相关：[`risks.md`](./risks.md)（风险登记册）、[`roadmap.md`](./roadmap.md)（阶段计划）、
[`high-level-design.md`](../high-level-design.md) §1（模块布局与依赖方向）、
[`testing.md`](../testing.md) §1.1（验证矩阵）。
