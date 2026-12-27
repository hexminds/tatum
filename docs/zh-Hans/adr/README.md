---
title: 架构决策记录（ADR）索引与规则
doc_id: ADR-INDEX
version: 1.202
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-15
source_of_truth: false
---

# 架构决策记录（ADR）

ADR 记录**为什么这样设计**，而不是「设计了什么」。设计内容在 `design-insn-tables.md`、`high-level-design.md`、`syntax-v0.1.md`；规则在 `../AGENTS.md`。ADR 只负责决策与理由。

> **读法**：§3 主表只给编号、标题、状态与分卷锚点；完整摘要在 [`digests/`](digests/) 按编号区间分卷。先在主表定位，再点「摘要」进分卷；决策权威始终是对应的 ADR 文件本身。主表已加入 `development-status.md` 的「禁止整读」清单。

## 1. 何时必须新开 ADR

按 `../process/change-control.md` 的分级，**L2 / L3 变更一律需要 ADR**。本项目的具体触发条件：

- 语言可见行为变化：`syntax-v0.1.md` 中的规范性条款、语法或语义调整，新增/删除助记符的**语义**（纯数据补行不算）。
- 公共契约变化：`include/tatum/tatum.h` 的 API、诊断格式（`file:line:col: error|warning|note:`）、CLI 选项、stdout/stderr 分工、退出码语义。
- 指令表三层边界变化：新增编码种类（需要改 `lang_asm.c`）、类型词语义调整、寄存器类扩展机制变化。
- 生成物契约变化：新增生成物、改变生成器与检查脚本的对应关系、允许手改生成物。
- 验证与门禁策略变化：验证矩阵（`../testing.md` §1.1）、跳过语义（如 Node 缺失 → SKIP 77）、外部核对工具引入或版本要求。
- 构建与跨平台策略变化：构建系统、编译器选项基线、平台抽象层边界、换行/编码策略。
- 引入新的**运行时**依赖（测试期/生成期工具不算，但必须在 `testing.md` 登记版本与缺失时的跳过语义）。

**不需要 ADR**：修 bug、第一层纯数据补行（只改 `insns.dat`）、补测试、文档措辞、不改变契约的内部重构（L0/L1）。

> 判断不清时开 ADR。写一份被否决的 ADR 几乎没有成本；漏记一个决策造成的漂移很难回收。

## 2. 状态机

```
Proposed ──▶ Accepted ──▶ Superseded（由新 ADR 明确指向）
    │              └────▶ Deprecated（不再适用，但无替代）
    └──────▶ Rejected（记录否决理由，编号不回收）
```

- 只有 `Accepted` 的 ADR 具有约束力。
- `Superseded` / `Deprecated` 的 ADR **不删除**，正文顶部必须写明替代者。
- 编号四位递增、全局唯一、**永不复用**；被否决的提案也保留编号。
- 修改 `Accepted` ADR 的实质内容应新开 ADR 并把旧的标为 `Superseded`，而不是原地改写。

## 3. 索引

| 编号 | 标题 | 状态 | 全文摘要 |
| --- | --- | --- | --- |
| [ADR-0001](0001-instruction-table-three-layers.md) | 指令表采用三层数据驱动边界 | Accepted | [摘要](digests/0001-0050.md#adr-0001) |
| [ADR-0002](0002-first-match-ordering.md) | 指令匹配采用首匹配，用数据行序表达优先级 | Accepted | [摘要](digests/0001-0050.md#adr-0002) |
| [ADR-0003](0003-generated-artifacts.md) | 生成物必须由生成器产出且逐字节一致 | Accepted | [摘要](digests/0001-0050.md#adr-0003) |
| [ADR-0004](0004-macro-arg-splitting.md) | 宏实参按 depth/brace 规则分解，在语法层之前完成 | Accepted | [摘要](digests/0001-0050.md#adr-0004) |
| [ADR-0005](0005-docs-only-verification.md) | 纯文档改动免于重跑构建，仅跑文档检查 | Accepted | [摘要](digests/0001-0050.md#adr-0005) |
| [ADR-0006](0006-two-frontends-one-binary.md) | 预处理器与汇编器共用一个可执行程序、两个前端 | Accepted | [摘要](digests/0001-0050.md#adr-0006) |
| [ADR-0007](0007-agents-slimming.md) | ADR-0007 契约瘦身以章节编号不变为前提 | Superseded | [摘要](digests/0001-0050.md#adr-0007) |
| [ADR-0008](0008-agents-contract-form-and-task-cards.md) | AGENTS.md 改为契约摘要形态，并引入任务卡门禁 | Accepted | [摘要](digests/0001-0050.md#adr-0008) |
| [ADR-0009](0009-seg-override-and-far-pointer.md) | 16 位段超越与远指针的语法与编码边界 | Accepted | [摘要](digests/0001-0050.md#adr-0009) |
| [ADR-0010](0010-8086-encoding-correctness.md) | 8086 目标的编码正确性：能力边界与隐式 1 形式 | Accepted | [摘要](digests/0001-0050.md#adr-0010) |
| [ADR-0011](0011-desc-insn-operand-size-prefix.md) | 描述符类指令的 16 位操作数必须发射 0x66 | Accepted | [摘要](digests/0001-0050.md#adr-0011) |
| [ADR-0012](0012-8086-completeness.md) | 8086 目标的功能全集：短编码、0F 门控与长条件分支展开 | Accepted | [摘要](digests/0001-0050.md#adr-0012) |
| [ADR-0013](0013-seg-prefix-word-implicit-memory.md) | 隐含内存访问指令的段前缀词 | Accepted | [摘要](digests/0001-0050.md#adr-0013) |
| [ADR-0014](0014-fixed-non-64-mode-qualifier.md) | FIXED 规格补「非 64 位」模式限定，收口段寄存器 push/pop 的静默放行 | Accepted | [摘要](digests/0001-0050.md#adr-0014) |
| [ADR-0015](0015-label-name-reserved-words.md) | 标签定义处拒绝「操作数位置被优先吃掉」的名字 | Accepted | [摘要](digests/0001-0050.md#adr-0015) |
| [ADR-0016](0016-moffs-symbol-offset.md) | `moffs` 绝对地址接受符号偏移（修订 ADR-0012 D5） | Accepted | [摘要](digests/0001-0050.md#adr-0016) |
| [ADR-0017](0017-fs-gs-segment-registers.md) | `fs`/`gs` 段寄存器与「寄存器级 CPU 层级」 | Accepted | [摘要](digests/0001-0050.md#adr-0017) |
| [ADR-0018](0018-mov-sreg-operand-width.md) | `mov` 与段寄存器（`8C`/`8E`）的操作数宽度语义 | Accepted | [摘要](digests/0001-0050.md#adr-0018) |
| [ADR-0019](0019-enter-double-immediate.md) | `enter` 指令的双立即数形式（`imm16` + `imm8`） | Accepted | [摘要](digests/0001-0050.md#adr-0019) |
| [ADR-0020](0020-386-32bit-operand-size.md) | 80386 指令集补完（阶段一：32 位操作数尺寸） | Accepted | [摘要](digests/0001-0050.md#adr-0020) |
| [ADR-0021](0021-386-new-instructions.md) | 80386 指令集补完（阶段二：386 新增指令） | Accepted | [摘要](digests/0001-0050.md#adr-0021) |
| [ADR-0022](0022-control-debug-test-registers.md) | 80386 指令集补完（阶段三：控制/调试/测试寄存器） | Accepted | [摘要](digests/0001-0050.md#adr-0022) |
| [ADR-0023](0023-32bit-addressing.md) | 80386 指令集补完（阶段四：32 位地址） | Accepted | [摘要](digests/0001-0050.md#adr-0023) |
| [ADR-0024](0024-bits-32.md) | 80386 指令集补完（阶段五：bits 32） | Accepted | [摘要](digests/0001-0050.md#adr-0024) |
| [ADR-0025](0025-short-form-selection.md) | 短形式与立即数宽度择优 | Accepted | [摘要](digests/0001-0050.md#adr-0025) |
| [ADR-0026](0026-sys-286-family.md) | 80286 系统指令族：LAR / LSL / ARPL（其余 13 条已在手写路径） | Accepted | [摘要](digests/0001-0050.md#adr-0026) |
| [ADR-0027](0027-far-pointer-symbol.md) | 远指针的符号求值（bin）与「不做重定位」的边界 | Accepted | [摘要](digests/0001-0050.md#adr-0027) |
| [ADR-0028](0028-listing-symbols-xref.md) | 清单的符号表与交叉引用附录 | Accepted | [摘要](digests/0001-0050.md#adr-0028) |
| [ADR-0029](0029-perf-reg-lookup.md) | 性能：寄存器查找改为生成期排序索引 + 二分 | Accepted | [摘要](digests/0001-0050.md#adr-0029) |
| [ADR-0030](0030-small-fixes.md) | 既有编码/清单小问题清理（xchg 短形式、les 显式宽度、清单 seg:off） | Accepted | [摘要](digests/0001-0050.md#adr-0030) |
| [ADR-0031](0031-correctness-gaps.md) | 正确性补口（imm64、rax 累加器、别名、64 位段超越、ELF 对齐、字符常量） | Accepted | [摘要](digests/0001-0050.md#adr-0031) |
| [ADR-0032](0032-length-optimization.md) | 编码长度择优（mov imm32 零扩展短形式、[reg*s] 地址压缩） | Accepted | [摘要](digests/0001-0050.md#adr-0032) |
| [ADR-0033](0033-name-lookup-scaling.md) | 按名查表的规模化（符号表扩容、global 与重定位的排序二分） | Accepted | [摘要](digests/0001-0050.md#adr-0033) |
| [ADR-0034](0034-listing-xref-scaling.md) | 清单交叉引用的规模化（(名字,行) 哈希集 + 排序分组） | Accepted | [摘要](digests/0001-0050.md#adr-0034) |
| [ADR-0035](0035-const-scope-lookup.md) | `#const` 作用域查找的规模化（小作用域线性、大作用域哈希） | Accepted | [摘要](digests/0001-0050.md#adr-0035) |
| [ADR-0036](0036-relax-pass-merge.md) | 末轮松弛结果复用为第一趟 | Accepted | [摘要](digests/0001-0050.md#adr-0036) |
| [ADR-0037](0037-text-interning.md) | 文本驻留池（记号文本改为借用） | Accepted | [摘要](digests/0001-0050.md#adr-0037) |
| [ADR-0038](0038-slice-aliasing.md) | 记号数组改为切片别名（AST 别名词法向量、IR 别名 AST） | Accepted | [摘要](digests/0001-0050.md#adr-0038) |
| [ADR-0039](0039-multi-error-recovery.md) | 多错误恢复：层内继续、层间不级联，并引入 --max-errors | Accepted | [摘要](digests/0001-0050.md#adr-0039) |
| [ADR-0040](0040-preproc-nasm-parity.md) | 接受 .nolist 修饰，并把单行宏重定义与 %undef 未定义改为静默 | Accepted | [摘要](digests/0001-0050.md#adr-0040) |
| [ADR-0041](0041-32bit-register-availability-check.md) | 把 16/32 位模式的寄存器可用性校验收到形式发射统一入口 | Accepted | [摘要](digests/0001-0050.md#adr-0041) |
| [ADR-0042](0042-vmovq-wig-encoding.md) | vmovq 的内存形式改用 WIG 编码，拆开 GPR 与内存源的数据行 | Accepted | [摘要](digests/0001-0050.md#adr-0042) |
| [ADR-0043](0043-3dnow-suffix-encoding.md) | 3DNow! 采用「0F 0F /r + 后缀 imm8」的独立编码种类（kind=10） | Accepted | [摘要](digests/0001-0050.md#adr-0043) |
| [ADR-0044](0044-prefetchw-feature-bits.md) | PREFETCHW / PREFETCHWT1 改用各自的特征位，不再挂在 sse 上 | Accepted | [摘要](digests/0001-0050.md#adr-0044) |
| [ADR-0045](0045-win64-coff-output.md) | 新增 win64（COFF AMD64）目标文件输出 | Accepted | [摘要](digests/0001-0050.md#adr-0045) |
| [ADR-0046](0046-symbol-type-directive.md) | 符号 type 指令（STT_FUNC / STT_OBJECT） | Accepted | [摘要](digests/0001-0050.md#adr-0046) |
| [ADR-0047](0047-macho64-output.md) | 新增 macho64（Mach-O x86-64）目标文件输出 | Accepted | [摘要](digests/0001-0050.md#adr-0047) |
| [ADR-0048](0048-32bit-object-formats.md) | 新增 32 位目标文件输出（elf32 / win32 / macho32） | Accepted | [摘要](digests/0001-0050.md#adr-0048) |
| [ADR-0049](0049-lang-macro-parity-decisions.md) | P13 语言侧对齐：`%rotate` / `%00` / `%?` 不纳入 lang 语法 | Accepted | [摘要](digests/0001-0050.md#adr-0049) |
| [ADR-0050](0050-assign-charconst-preserve.md) | `%assign` 遇到纯字符常量时保留原文 | Superseded | [摘要](digests/0001-0050.md#adr-0050) |
| [ADR-0051](0051-assign-charconst-numeric-warning.md) | `%assign` 恢复纯数值语义，字符常量折叠处告警 | Accepted | [摘要](digests/0051-0100.md#adr-0051) |
| [ADR-0052](0052-interactive-assembler-frontend.md) | 新增 `tatum-dbg` 交互式汇编前端（DOS DEBUG 式 A 模式） | Accepted | [摘要](digests/0051-0100.md#adr-0052) |
| [ADR-0053](0053-disassembler-shared-tables.md) | 反汇编器与汇编器共享 insns.dat 单一数据源 | Accepted | [摘要](digests/0051-0100.md#adr-0053) |
| [ADR-0054](0054-match-select-encode-layering.md) | 匹配 / 选择 / 编码三层职责与宽度默认的取证方式 | Accepted | [摘要](digests/0051-0100.md#adr-0054) |
| [ADR-0055](0055-memory-safety-sanitizer-fuzz.md) | 内存安全验证：ASan 构建配置与变异 fuzz 冒烟入口 | Accepted | [摘要](digests/0051-0100.md#adr-0055) |
| [ADR-0056](0056-diagnostic-codes.md) | 诊断分级与稳定错误码 | Accepted | [摘要](digests/0051-0100.md#adr-0056) |
| [ADR-0057](0057-diagnostic-suppression.md) | 按码抑制诊断 | Accepted | [摘要](digests/0051-0100.md#adr-0057) |
| [ADR-0058](0058-disassembler-dbg-diagnostics.md) | 反汇编与交互前端的诊断（DS / DB） | Accepted | [摘要](digests/0051-0100.md#adr-0058) |
| [ADR-0059](0059-suppress-scope-review-and-show-suppressed.md) | 抑制的作用域复审与 --show-suppressed（ADR-0057 §6 条件 2/3） | Accepted | [摘要](digests/0051-0100.md#adr-0059) |
| [ADR-0060](0060-listing-stats.md) | 清单的统计信息附录 | Accepted | [摘要](digests/0051-0100.md#adr-0060) |
| [ADR-0061](0061-data-trunc.md) | 数据伪指令的显式截断构造 | Accepted | [摘要](digests/0051-0100.md#adr-0061) |
| [ADR-0062](0062-xref-columns.md) | 清单交叉引用精确到列 | Accepted | [摘要](digests/0051-0100.md#adr-0062) |
| [ADR-0063](0063-listing-macro-origin.md) | 清单标注宏展开来源（位置通道：`%line` 携带宏名） | Accepted | [摘要](digests/0051-0100.md#adr-0063) |
| [ADR-0064](0064-listing-trace-chain.md) | 清单的展开链与 %rep 迭代序号 | Accepted | [摘要](digests/0051-0100.md#adr-0064) |
| [ADR-0065](0065-xref-access.md) | 清单 xref 的访问分类（读/写/读改写/取地址） | Accepted | [摘要](digests/0051-0100.md#adr-0065) |
| [ADR-0066](0066-disasm-throughput-nfr.md) | 反汇编吞吐的判据（NFR-08）与输出文本生成的改造 | Accepted | [摘要](digests/0051-0100.md#adr-0066) |
| [ADR-0067](0067-clang-baseline-ubsan.md) | 引入 clang-cl 验证基线并落地 UBSan（陷阱模式） | Accepted | [摘要](digests/0051-0100.md#adr-0067) |
| [ADR-0068](0068-number-overflow-mode.md) | 收窄点的语义与 --number-overflow 两档 | Accepted | [摘要](digests/0051-0100.md#adr-0068) |
| [ADR-0069](0069-quote-escape-semantics.md) | 引号字面量的转义语义对齐 NASM（单/双引号不转义，反引号转义） | Accepted | [摘要](digests/0051-0100.md#adr-0069) |
| [ADR-0070](0070-preproc-listing.md) | 传统前端（preproc）也支持 -l，输出预处理清单 | Accepted | [摘要](digests/0051-0100.md#adr-0070) |
| [ADR-0071](0071-assemble-pipeline.md) | 传统前端一条命令走完「宏替换 + 汇编」，-E 单出宏替换结果 | Accepted | [摘要](digests/0051-0100.md#adr-0071) |
| [ADR-0072](0072-default-frontend-assemble.md) | 默认前端改为汇编流水线：一条命令即出产物 | Accepted | [摘要](digests/0051-0100.md#adr-0072) |
| [ADR-0073](0073-times-directive.md) | 引入 times 伪指令与 $$ 段首偏移：让布局按当前位置反算重复次数 | Accepted | [摘要](digests/0051-0100.md#adr-0073) |
| [ADR-0074](0074-nasm-syntax-mode.md) | 引入 --syntax=nasm：在预处理器之上提供 NASM 兼容语法 | Accepted | [摘要](digests/0051-0100.md#adr-0074) |
| [ADR-0075](0075-nasm-single-line-macros.md) | 单行宏与表达式向 NASM 对齐（%[...]、%? 族、%defalias、`%substr` 语义与 `=`/`<>`） | Accepted | [摘要](digests/0051-0100.md#adr-0075) |
| [ADR-0076](0076-nasm-macro-param-specs.md) | 多行宏参数规格向 NASM 对齐（`MIN+`/`MIN-*` 贪婪与无上界、`%{A:B}` 范围、`%+N`/`%-N` 条件码、`%unimacro`、默认值补齐口径） | Accepted | [摘要](digests/0051-0100.md#adr-0076) |
| [ADR-0077](0077-nasm-preprocessor-functions.md) | 预处理器函数向 NASM 对齐（25 个函数 + `%is*()` 谓词族） | Accepted | [摘要](digests/0051-0100.md#adr-0077) |
| [ADR-0078](0078-cond-misc-directives.md) | 条件与杂项指令补齐（`%ifdirective`/`%iffile`/`%note`/`%pragma`/`%line`） | Accepted | [摘要](digests/0051-0100.md#adr-0078) |
| [ADR-0079](0079-context-locals-and-stackframe.md) | 上下文局部名与栈帧指令（`%$`/`%$$`、`%pop name`、`%stacksize`/`%arg`/`%local`） | Accepted | [摘要](digests/0051-0100.md#adr-0079) |
| [ADR-0080](0080-standard-macros.md) | 标准宏（`__?…?__` 内置宏族、`struc NAME, base`、`alignb`、`sectalign`） | Accepted | [摘要](digests/0051-0100.md#adr-0080) |
| [ADR-0081](0081-standard-macro-packages.md) | 标准宏包（`%use`、能力谓词与六个内嵌包） | Accepted | [摘要](digests/0051-0100.md#adr-0081) |
| [ADR-0082](0082-bin-section-align.md) | `-f bin` 多节按 NASM 对齐拼接 | Accepted | [摘要](digests/0051-0100.md#adr-0082) |
| [ADR-0083](0083-default-rel-abs.md) | NASM `default rel\|abs` 全局寻址默认值 | Accepted | [摘要](digests/0051-0100.md#adr-0083) |
| [ADR-0084](0084-bracket-seg-override.md) | NASM 方括号内段超越 `[es:di]` | Accepted | [摘要](digests/0051-0100.md#adr-0084) |
| [ADR-0085](0085-incbin.md) | NASM incbin 读入外部二进制文件 | Accepted | [摘要](digests/0051-0100.md#adr-0085) |
| [ADR-0086](0086-bin-global-untyped.md) | NASM -f bin 下接受无类型 global/extern | Accepted | [摘要](digests/0051-0100.md#adr-0086) |
| [ADR-0087](0087-db-dw-floats.md) | NASM db/dw 的 8/16 位浮点字面量 | Accepted | [摘要](digests/0051-0100.md#adr-0087) |
| [ADR-0088](0088-dw-ties-to-even.md) | db/dw 浮点舍入改为 round-half-even | Accepted | [摘要](digests/0051-0100.md#adr-0088) |
| [ADR-0089](0089-obj-global-sym-type.md) | 对象格式下接受 NASM global sym:function | Accepted | [摘要](digests/0051-0100.md#adr-0089) |
| [ADR-0090](0090-wrt-gotpc.md) | NASM ELF wrt ..gotpc 修饰 | Accepted | [摘要](digests/0051-0100.md#adr-0090) |
| [ADR-0091](0091-nasm-opt-level.md) | NASM -O 优化级别开关 | Accepted | [摘要](digests/0051-0100.md#adr-0091) |
| [ADR-0092](0092-wrt-family.md) | NASM ELF wrt 远端修饰（..gotoff/..got/..plt/..sym） | Accepted | [摘要](digests/0051-0100.md#adr-0092) |
| [ADR-0093](0093-obj-sym-bind-vis.md) | 对象格式符号 bind/visibility 与 Mach-O private_extern | Accepted | [摘要](digests/0051-0100.md#adr-0093) |
| [ADR-0094](0094-macho-subsections-via-symbols.md) | Mach-O %pragma macho subsections_via_symbols 与跳转短形择优的联动 | Accepted | [摘要](digests/0051-0100.md#adr-0094) |
| [ADR-0095](0095-srcmap-diagnostic-remap.md) | 诊断位置的源映射（把 lang 阶段的行号换成源行） | Accepted | [摘要](digests/0051-0100.md#adr-0095) |
| [ADR-0096](0096-preproc-stream-read-buffer.md) | 预处理器可切换流式读入与缓冲区扩容 | Accepted | [摘要](digests/0051-0100.md#adr-0096) |
| [ADR-0097](0097-lx-diagnostic-source-map.md) | 让词法诊断报源坐标（补 ADR-0095 的 LX… gap） | Accepted | [摘要](digests/0051-0100.md#adr-0097) |
| [ADR-0098](0098-macro-definition-note.md) | 宏体诊断补宏定义处附注（补 ADR-0095 的 D5 gap） | Accepted | [摘要](digests/0051-0100.md#adr-0098) |
| [ADR-0099](0099-dwarf-debug-info.md) | 汇编前端 -g DWARF 调试信息（第一阶段：ELF32/ELF64） | Accepted | [摘要](digests/0051-0100.md#adr-0099) |
| [ADR-0100](0100-warning-error-policy.md) | 警告分级（-W/-w 选项族与 warning→error 提升） | Accepted | [摘要](digests/0051-0100.md#adr-0100) |
| [ADR-0101](0101-debug-info-other-formats.md) | 汇编前端 -g 调试信息的其它目标格式（Mach-O DWARF / win CodeView 8） | Accepted | [摘要](digests/0101-0150.md#adr-0101) |
| [ADR-0102](0102-debug-consumer-compatibility.md) | 调试产物消费者兼容性修复（ELF aranges / COFF 符号表 / CodeView） | Accepted | [摘要](digests/0101-0150.md#adr-0102) |
| [ADR-0103](0103-terminal-color-theme.md) | 为 tatum 与 tatum-dbg 增加终端配色与可配置主题 | Accepted | [摘要](digests/0101-0150.md#adr-0103) |
| [ADR-0104](0104-dbg-raw-mode-line-editor.md) | tatum-dbg 的 raw-mode 行编辑器与实时语法高亮 | Accepted | [摘要](digests/0101-0150.md#adr-0104) |
| [ADR-0105](0105-coverage-guided-fuzz.md) | 覆盖率引导 fuzz：libFuzzer 的进程内 harness | Accepted | [摘要](digests/0101-0150.md#adr-0105) |
| [ADR-0106](0106-listing-chain-and-nobits-size.md) | 清单（-l）的展开链与空字节行增强 | Accepted | [摘要](digests/0101-0150.md#adr-0106) |
| [ADR-0107](0107-ubsan-location-and-structured-mutation.md) | UBSan 源码行定位与 libFuzzer 结构化变异 | Accepted | [摘要](digests/0101-0150.md#adr-0107) |
| [ADR-0108](0108-windows-vt-input-bracketed-paste.md) | Windows raw 输入改用 VT 字节流以支持括号粘贴 | Accepted | [摘要](digests/0101-0150.md#adr-0108) |
| [ADR-0109](0109-multiline-paste-line-queue.md) | 多行粘贴按行排队，不再合并为一行 | Accepted | [摘要](digests/0101-0150.md#adr-0109) |
| [ADR-0110](0110-paste-line-position-hint.md) | 粘贴排队行显示行首位置提示（1/3） | Accepted | [摘要](digests/0101-0150.md#adr-0110) |
| [ADR-0111](0111-paste-queue-saturation.md) | 粘贴队列饱和时整行丢弃并显式告知 | Accepted | [摘要](digests/0101-0150.md#adr-0111) |
| [ADR-0112](0112-execution-engine-scope.md) | 界定机器码执行引擎的范围与启动条件 | Accepted | [摘要](digests/0101-0150.md#adr-0112) |
| [ADR-0113](0113-db-debug-command-set.md) | tatum-dbg 调试命令集扩展（内存、断点、标志位） | Accepted | [摘要](digests/0101-0150.md#adr-0113) |
| [ADR-0114](0114-db-conditional-breakpoints-watchpoints.md) | tatum-dbg 条件断点与内存观察点 | Accepted | [摘要](digests/0101-0150.md#adr-0114) |
| [ADR-0115](0115-insn-coverage-audit.md) | 指令覆盖审计的判据与语料 | Accepted | [摘要](digests/0101-0150.md#adr-0115) |
| [ADR-0116](0116-sse-predicate-alias.md) | SSE 谓词比较助记符别名 | Accepted | [摘要](digests/0101-0150.md#adr-0116) |
| [ADR-0117](0117-sse-reciprocal-family.md) | SSE/VEX 近似倒数与倒数平方根补码 | Accepted | [摘要](digests/0101-0150.md#adr-0117) |
| [ADR-0118](0118-vcmp-predicate-family.md) | vcmp 谓词别名全族（解析式别名入口） | Accepted | [摘要](digests/0101-0150.md#adr-0118) |
| [ADR-0119](0119-pcmpgtq-family.md) | pcmpgtq 全族（SSE4.2 与 VEX）补码 | Accepted | [摘要](digests/0101-0150.md#adr-0119) |
| [ADR-0120](0120-size-hint-diagnostic-priority.md) | 内存操作数缺显式尺寸时的诊断优先级 | Accepted | [摘要](digests/0101-0150.md#adr-0120) |
| [ADR-0121](0121-pclmul-alias-family.md) | PCLMULQDQ 别名族（4 个传统名与 4 个 VEX 名） | Accepted | [摘要](digests/0101-0150.md#adr-0121) |
| [ADR-0122](0122-x87-cw-bcd-int-compare.md) | x87 控制字与 BCD/整数比较族（含 WAIT 前缀序与 m80 类型词） | Accepted | [摘要](digests/0101-0150.md#adr-0122) |
| [ADR-0123](0123-vex-legacy-moves-mxcsr.md) | VEX 遗留移动与 MXCSR 状态族（vmovhlps 等 10 个助记符） | Accepted | [摘要](digests/0101-0150.md#adr-0123) |
| [ADR-0124](0124-system-new-instructions.md) | 系统新指令小族（rdpid/cldemote/movdiri/ptwrite/senduipi/umwait/tpause/lkgs，8 个助记符） | Accepted | [摘要](digests/0101-0150.md#adr-0124) |
| [ADR-0125](0125-cpu-feat-128-bit-mask.md) | CpuFeat 能力掩码扩容到 128 位（两个字） | Accepted | [摘要](digests/0101-0150.md#adr-0125) |
| [ADR-0126](0126-address-operand-instructions.md) | 操作数即地址的三条指令（umonitor、movdir64b、enqcmd/enqcmds） | Accepted | [摘要](digests/0101-0150.md#adr-0126) |
| [ADR-0127](0127-change-level-glossary.md) | 变更级别术语入表 | Accepted | [摘要](digests/0101-0150.md#adr-0127) |
| [ADR-0128](0128-roles-and-process-glossary.md) | 文档角色模型与流程术语表 | Accepted | [摘要](digests/0101-0150.md#adr-0128) |
| [ADR-0129](0129-avx512-integer-gap.md) | AVX-512 整数补口（VNNI、VBMI2、BITALG/VPOPCNTDQ、DQ 位逻辑与 vpermw） | Accepted | [摘要](digests/0101-0150.md#adr-0129) |
| [ADR-0130](0130-avx512-fp-gap.md) | AVX-512 浮点补口（vinsert/vextract 通道族、vfixupimmps/pd、标量 vrcp14/vrsqrt14） | Accepted | [摘要](digests/0101-0150.md#adr-0130) |
| [ADR-0131](0131-avx512-scalar-fp-gap.md) | AVX-512 标量浮点补口（vfixupimmss/sd、vfpclassss/sd、vgetmantss/sd）与 vrcp28sd/vrsqrt28sd 元组修正 | Accepted | [摘要](digests/0101-0150.md#adr-0131) |
| [ADR-0132](0132-vround-and-unsigned-convert.md) | P20 第十二批补口：VEX 修约（vroundss/sd、vroundps/pd）与 EVEX 无符号转换（vcvt{t,}{ss,sd}2usi） | Accepted | [摘要](digests/0101-0150.md#adr-0132) |
| [ADR-0133](0133-avx10-fp16-bf16-map5-6.md) | P20 第十三批：EVEX map 5/6 地基与 AVX10 FP16/BF16 基础算术 | Accepted | [摘要](digests/0101-0150.md#adr-0133) |
| [ADR-0134](0134-avx10-fp16-convert-fma.md) | P20 第十四批：AVX512-FP16 向量转换与 FMA 族 | Accepted | [摘要](digests/0101-0150.md#adr-0134) |
| [ADR-0135](0135-avx10-fp16-scalar-convert.md) | P20 第十五批：AVX512-FP16 标量转换 | Accepted | [摘要](digests/0101-0150.md#adr-0135) |
| [ADR-0136](0136-avx10-fp8-saturating-convert.md) | P20 第十六批：AVX10.1/10.2 FP16/FP8 转换扩展 | Accepted | [摘要](digests/0101-0150.md#adr-0136) |
| [ADR-0137](0137-avx512-bf16-convert-ne-convert.md) | P20 第十七批：AVX512-BF16 转换与 AVX-NE-CONVERT | Accepted | [摘要](digests/0101-0150.md#adr-0137) |
| [ADR-0138](0138-avx10-2-nonconvert-fp.md) | P20 第十八批：AVX10.2 浮点非转换专用项 | Accepted | [摘要](digests/0101-0150.md#adr-0138) |
| [ADR-0139](0139-avx10-2-vnni-media.md) | P20 第十九批：AVX10.2 整数 VNNI 与媒体指令 | Accepted | [摘要](digests/0101-0150.md#adr-0139) |
| [ADR-0140](0140-avx512-fp16-nonconvert-leftovers.md) | P20 第二十批：AVX-512 FP16 遗留非转换指令 | Accepted |
| [ADR-0141](0141-hint-nop-family.md) | P20 第二十一批：HINT_NOP 保留多字节 NOP 族 | Accepted |
| [ADR-0142](0142-xsave64-movrs-prefetch-small.md) | P20 第二十二批：XSAVE64 遗留与 MOVRS/PREFETCHI 访存小族 | Accepted |
| [ADR-0143](0143-nasm-vex-prefix.md) | P20 前置决策：NASM {vex} 语句前缀 | Accepted |
| [ADR-0144](0144-avx-vnni-vex-family.md) | P20 第二十三批：AVX-VNNI VEX 族 | Accepted |
| [ADR-0145](0145-zero-extending-partial-vector-copy.md) | P20 第二十四批：零扩展部分向量拷贝 | Accepted |
| [ADR-0146](0146-avx512-fp16-nonconvert-second.md) | P20 第二十五批：AVX-512 FP16 遗留非转换（第二批） | Accepted |
| [ADR-0147](0147-fp16-getmant-compare.md) | P20 第二十六批：AVX-512 FP16 收尾补码（getmant / compare） | Accepted |
| [ADR-0148](0148-avx10-2-saturating-conversions.md) | P20 第二十七批：AVX10.2 饱和转换与 AVX-512F 无符号转换补码 | Accepted |
| [ADR-0149](0149-hint-nop-first-half.md) | P20 第二十八批：HINT_NOP 保留 NOP 族补口（hint_nop1～hint_nop20） | Accepted |
| [ADR-0150](0150-masked-vmovw-load.md) | P20 第二十九批：掩码 VMOVW 加载形式 | Accepted | [摘要](digests/0101-0150.md#adr-0150) |
| [ADR-0151](0151-x87-implicit-zero-operand.md) | P20 第三十批：x87 零操作数隐式形式 | Accepted | [摘要](digests/0151-0200.md#adr-0151) |
| [ADR-0152](0152-hint-nop-second-half.md) | P20 第三十一批：HINT_NOP 保留 NOP 族收尾（hint_nop0 与 hint_nop44～hint_nop63） | Accepted | [摘要](digests/0151-0200.md#adr-0152) |
| [ADR-0153](0153-xop-encoding-and-tbm-lwp.md) | P20 第三十二批：XOP 编码种类地基与 TBM/LWP 指令族 | Accepted | [摘要](digests/0151-0200.md#adr-0153) |
| [ADR-0154](0154-xop-vector-family.md) | P20 第三十三批：XOP 向量族（VFRCZ/VPHADD/VPHSUB/VPROT/VPSHA/VPSHL） | Accepted | [摘要](digests/0151-0200.md#adr-0154) |
| [ADR-0155](0155-xop-vpcom.md) | P20 第三十四批：XOP 比较族（VPCOM） | Accepted | [摘要](digests/0151-0200.md#adr-0155) |
| [ADR-0156](0156-xop-is4.md) | P20 第三十五批：XOP /is4 四操作数族（VPCMOV/VPPERM/VPMAC） | Accepted | [摘要](digests/0151-0200.md#adr-0156) |
| [ADR-0157](0157-tbm-bextr.md) | P20 第三十六批：TBM 的 BEXTR 立即数形式（XOP +id） | Accepted | [摘要](digests/0151-0200.md#adr-0157) |
| [ADR-0158](0158-keylocker.md) | P20 第三十七批：Intel Key Locker（kl/aeskle/widekl） | Accepted | [摘要](digests/0151-0200.md#adr-0158) |
| [ADR-0159](0159-amx.md) | P20 第三十八批：Intel AMX（tile 寄存器与 7 个子族） | Accepted | [摘要](digests/0151-0200.md#adr-0159) |
| [ADR-0160](0160-amx-complex-tf32.md) | P20 第三十九批：Intel AMX-COMPLEX 与 AMX-TF32 | Accepted | [摘要](digests/0151-0200.md#adr-0160) |
| [ADR-0161](0161-amx-avx512.md) | P20 第四十批：Intel AMX-AVX512（6 个助记符 / 12 个形式） | Accepted | [摘要](digests/0151-0200.md#adr-0161) |
| [ADR-0162](0162-asm86-rom-byte-identical.md) | 原生编译 IBM 5150 BIOS：--syntax asm86、绝对段 ROM 映像与 ASM86 兼容编码 | Accepted | [摘要](digests/0151-0200.md#adr-0162) |
| [ADR-0163](0163-asm86-v2-compat-profile.md) | ASM86 V2.0 兼容档 --compat asm86-v2 | Accepted | [摘要](digests/0151-0200.md#adr-0163) |
| [ADR-0164](0164-avx512-evex-tail.md) | P20 第四十一批：AVX-512 EVEX 尾差（审计候选收口） | Accepted | [摘要](digests/0151-0200.md#adr-0164) |
| [ADR-0165](0165-sha512-sm3-sm4.md) | P20 第四十二批：SHA512 / SM3 / SM4 指令族 | Accepted | [摘要](digests/0151-0200.md#adr-0165) |
| [ADR-0166](0166-rao-int.md) | P20 第四十三批：Intel RAO-INT 指令族 | Accepted | [摘要](digests/0151-0200.md#adr-0166) |
| [ADR-0167](0167-nasm-aliases-movsxd.md) | P20 第四十四批：NASM 别名与 movsxd r32 补口 | Accepted | [摘要](digests/0151-0200.md#adr-0167) |
| [ADR-0168](0168-empty-data-and-standalone-oprefix.md) | P20 第四十五批：空数据声明、空 org 与独立 o16/o32 前缀 | Accepted | [摘要](digests/0151-0200.md#adr-0168) |
| [ADR-0169](0169-future-isa-msr-and-bitrev.md) | P20 第四十六批：URDMSR/UWRMSR 与 AVX512BMM VBITREV | Accepted | [摘要](digests/0151-0200.md#adr-0169) |
| [ADR-0170](0170-apx-push2-pop2-prelude.md) | APX PUSH2/POP2 族前置方案与首批 EVEX map4 补码 | Accepted | [摘要](digests/0151-0200.md#adr-0170) |
| [ADR-0171](0171-apx-rex2-push-pop.md) | APX REX2 PUSH/POP 两条补码（ADR-0170 批次二） | Accepted | [摘要](digests/0151-0200.md#adr-0171) |
| [ADR-0172](0172-apx-egpr.md) | APX EGPR R16–R31 接入（ADR-0170 批次三） | Accepted | [摘要](digests/0151-0200.md#adr-0172) |
| [ADR-0173](0173-movsx-movzx-r16-dest.md) | movsx / movzx 的 r16 目的形式 | Accepted | [摘要](digests/0151-0200.md#adr-0173) |
| [ADR-0174](0174-apx-integer-nf-add.md) | APX 整数提升族前置方案与 `add` 首批（含 NF 与 `{evex}` 选择） | Accepted | [摘要](digests/0151-0200.md#adr-0174) |
| [ADR-0175](0175-apx-add-three-operand-nd.md) | APX 三操作数 ND 形式（add 批次二：role=4/5 与 NOOPT 行标志） | Accepted | [摘要](digests/0151-0200.md#adr-0175) |
| [ADR-0176](0176-apx-add-immediate-shapes.md) | APX 批次三：`add` 的立即数形状（EVEX map4 的 `ibs`/`iz` 尾随立即数） | Accepted | [摘要](digests/0151-0200.md#adr-0176) |
| [ADR-0177](0177-apx-rex2-egpr-auto.md) | APX 批次四：`{rex2}` 与 EGPR 自动选择（前缀模式与 R2OK 行标志） | Accepted | [摘要](digests/0151-0200.md#adr-0177) |
| [ADR-0178](0178-apx-arith-batch5.md) | APX 批次五：`arith` 其余成员的 EVEX 形式与 REX2 扩面 | Accepted | [摘要](digests/0151-0200.md#adr-0178) |
| [ADR-0179](0179-apx-unary-shift-batch6.md) | APX 批次六：一元与移位整数提升的 EVEX 形式 | Accepted | [摘要](digests/0151-0200.md#adr-0179) |
| [ADR-0180](0180-apx-rex2-mov-jmp-call.md) | APX 批次七：`mov`/`jmp`/`call` 的 REX2 扩面 | Accepted | [摘要](digests/0151-0200.md#adr-0180) |
| [ADR-0181](0181-apx-rex2-push-pop.md) | APX 批次八：传统 `push`/`pop` 的 REX2 扩面 | Accepted | [摘要](digests/0151-0200.md#adr-0181) |
| [ADR-0182](0182-apx-rex2-0f-map-families.md) | APX 批次九：`test`/`imul`/`mul`/`div`/`idiv` 与 `mov cr/dr` 的 REX2 扩面 | Accepted | [摘要](digests/0151-0200.md#adr-0182) |
| [ADR-0183](0183-apx-rex2-unary-shift.md) | APX 批次十：传统一元与移位指令的 REX2 扩面 | Accepted | [摘要](digests/0151-0200.md#adr-0183) |
| [ADR-0184](0184-apx-egpr-memory-push-imm.md) | APX 批次十一：EGPR 内存基址/变址与 push 立即数 | Accepted | [摘要](digests/0151-0200.md#adr-0184) |
| [ADR-0185](0185-apx-lea-bt-shift-rex2.md) | APX 批次十二：lea 与 shld/shrd/bt 族的 REX2 扩面 | Accepted | [摘要](digests/0151-0200.md#adr-0185) |
| [ADR-0186](0186-apx-rex2-segment-push-pop.md) | APX 批次十三：push/pop 段寄存器（fs/gs）的 REX2 支持 | Accepted | [摘要](digests/0151-0200.md#adr-0186) |
| [ADR-0187](0187-apx-egpr-32bit-address.md) | APX 批次十四：32 位 EGPR 地址（r16d–r31d 与 0x67） | Accepted | [摘要](digests/0151-0200.md#adr-0187) |
| [ADR-0188](0188-apx-egpr-8bit-16bit-names.md) | APX 批次十五：8/16 位 EGPR 名字（r16w–r31w、r16b–r31b） | Accepted | [摘要](digests/0151-0200.md#adr-0188) |
| [ADR-0189](0189-apx-bt-no-evex-nf.md) | APX 批次十六：bt 族没有 EVEX/NF 形状（关闭留白） | Accepted | [摘要](digests/0151-0200.md#adr-0189) |
| [ADR-0190](0190-apx-rex2-vex-conflict.md) | APX 批次十七：`{rex2}` 与 `{vex}`/`{evex}`/`{nf}` 的冲突诊断（关闭留白） | Accepted | [摘要](digests/0151-0200.md#adr-0190) |
| [ADR-0191](0191-vcmp-eq-oq-k-target.md) | NASM 方言：`vcmpeq_oq*` 的 k 目标形式（关闭接受缺口） | Accepted | [摘要](digests/0151-0200.md#adr-0191) |
| [ADR-0192](0192-vgetexp-scalar-nds.md) | 标量 `vgetexpss`/`vgetexpsd` 改为 SDM 的三操作数 NDS | Accepted | [摘要](digests/0151-0200.md#adr-0192) |
| [ADR-0193](0193-scalar-reduce-rndscale-nds.md) | 标量 `vreduce*`/`vrndscale*` 改为三操作数 NDS，并收口标量 `vgetmant*`/`vgetexpsh` 的省略中位 | Accepted | [摘要](digests/0151-0200.md#adr-0193) |
| [ADR-0194](0194-vpclmulqdq-evex-128-256.md) | 补齐 VPCLMULQDQ 的 EVEX 128/256 位形式 | Accepted | [摘要](digests/0151-0200.md#adr-0194) |
| [ADR-0195](0195-disasm-evex-short-forced.md) | 反汇编对 EVEX 128/256 位强制形式输出 {evex} | Accepted | [摘要](digests/0151-0200.md#adr-0195) |
| [ADR-0196](0196-apx-ccmp-ctest-map4-scc.md) | APX 条件比较与条件测试 ccmp/ctest（map4 SCC 编码） | Accepted | [摘要](digests/0151-0200.md#adr-0196) |
| [ADR-0197](0197-amd-fma4-is4.md) | 补齐 AMD FMA4 无数字助记符（VEX /is4 四操作数） | Accepted | [摘要](digests/0151-0200.md#adr-0197) |
| [ADR-0198](0198-wide-data-directives.md) | 宽数据伪指令 dt/do/dy/dz 与保留伪指令 rest/reso/resy/resz | Accepted | [摘要](digests/0151-0200.md#adr-0198) |
| [ADR-0199](0199-wide-float-initializers.md) | dt/do 的 80/128 位浮点初值 | Accepted | [摘要](digests/0151-0200.md#adr-0199) |
| [ADR-0200](0200-avx512-general-family.md) | AVX-512 通用族补口（VPCMP/VPTEST/VPERM/BLEND/最值/广播） | Accepted | [摘要](digests/0151-0200.md#adr-0200) |
| [ADR-0201](0201-fp16-4fmaps-amx-jmpabs.md) | FP16 复数/4FMAPS/4VNNIW/AMX 转置与 APX JMPABS | Accepted | [摘要](digests/0201-0232.md#adr-0201) |
| [ADR-0202](0202-system-vendor-scope.md) | 系统/虚拟化/厂商扩展的支持范围 | Accepted | [摘要](digests/0201-0232.md#adr-0202) |
| [ADR-0203](0203-external-tool-bug-log-location.md) | 外部工具缺陷台账移入 docs/external-tools | Accepted | [摘要](digests/0201-0232.md#adr-0203) |
| [ADR-0204](0204-form-audit-remaining-scope.md) | 形式级审计剩余 reject 的口径修正 | Accepted | [摘要](digests/0201-0232.md#adr-0204) |
| [ADR-0205](0205-vex-map7-msr-immediate.md) | VEX MAP7 与 MSR imm32 形式的编码支持 | Accepted | [摘要](digests/0201-0232.md#adr-0205) |
| [ADR-0206](0206-explicit-implicit-operands.md) | 显式写出隐式操作数的 24 条形式（blendv/mwait 族） | Accepted | [摘要](digests/0201-0232.md#adr-0206) |
| [ADR-0207](0207-key-locker-wide-scope.md) | 勘误 Key Locker 宽形式的范围陈述（已实现，不再列为非目标） | Accepted | [摘要](digests/0201-0232.md#adr-0207) |
| [ADR-0208](0208-bracket-pseudo-instructions.md) | NASM 方括号伪指令（映射型 7 个）在 --syntax=nasm 下支持 | Accepted | [摘要](digests/0201-0232.md#adr-0208) |
| [ADR-0209](0209-absolute-space.md) | NASM `[absolute]` 绝对空间在 --syntax=nasm 下支持（常量式实现） | Accepted | [摘要](digests/0201-0232.md#adr-0209) |
| [ADR-0210](0210-bracket-list.md) | NASM `[list]` 清单开关在 --syntax=nasm 下支持 | Accepted | [摘要](digests/0201-0232.md#adr-0210) |
| [ADR-0211](0211-bracket-warning.md) | NASM `[warning]` 汇编期警告开关在 --syntax=nasm 下支持 | Accepted | [摘要](digests/0201-0232.md#adr-0211) |
| [ADR-0212](0212-bracket-map.md) | NASM `[map]` 映射文件在 --syntax=nasm 下支持 | Accepted | [摘要](digests/0201-0232.md#adr-0212) |
| [ADR-0213](0213-opt-levels.md) | NASM -O0/-O1 编码档次（三档择优模型） | Accepted | [摘要](digests/0201-0232.md#adr-0213) |
| [ADR-0214](0214-push-imm-operand-size.md) | `push imm` 的显式操作数尺寸（word/dword/qword） | Accepted | [摘要](digests/0201-0232.md#adr-0214) |
| [ADR-0215](0215-push-imm-size-syntax-roundtrip.md) | `push imm` 的操作数尺寸表达与反汇编往返 | Accepted | [摘要](digests/0201-0232.md#adr-0215) |
| [ADR-0216](0216-cmake-minimum-3.23.md) | 最低 CMake 版本升至 3.23 | Accepted | [摘要](digests/0201-0232.md#adr-0216) |
| [ADR-0217](0217-masm-syntax-dialect.md) | 新增 --syntax masm 独立 MASM 兼容方言（首批） | Accepted | [摘要](digests/0201-0232.md#adr-0217) |
| [ADR-0218](0218-masm-simplified-segments.md) | --syntax masm 简化段模型（首批 tiny/small） | Accepted | [摘要](digests/0201-0232.md#adr-0218) |
| [ADR-0219](0219-linker-introduction.md) | 引入 tatum-link 链接器（L3） | Accepted | [摘要](digests/0201-0232.md#adr-0219) |
| [ADR-0220](0220-elf64-linking.md) | ELF64 可执行文件链接（静态与 glibc 动态） | Accepted | [摘要](digests/0201-0232.md#adr-0220) |
| [ADR-0221](0221-macho64-linking.md) | Mach-O 64 可执行文件链接（静态与 libSystem 动态） | Accepted | [摘要](digests/0201-0232.md#adr-0221) |
| [ADR-0222](0222-32bit-linking.md) | tatum-link 32 位三格式链接（PE32 / ELF32 / Mach-O 32）（L2） | Accepted | [摘要](digests/0201-0232.md#adr-0222) |
| [ADR-0223](0223-omf-dos-linking.md) | 16 位 OMF 目标文件与 DOS MZ/COM 链接（L2） | Accepted | [摘要](digests/0201-0232.md#adr-0223) |
| [ADR-0224](0224-omf32-writer.md) | 32 位 OMF 目标文件写出（L2） | Accepted | [摘要](digests/0201-0232.md#adr-0224) |
| [ADR-0225](0225-omf32-linking.md) | 32 位 OMF 读入与 PE32 链接（L2） | Accepted | [摘要](digests/0201-0232.md#adr-0225) |
| [ADR-0226](0226-ar-archive-writer.md) | OMF 归档工具 tatum-ar（L2） | Accepted | [摘要](digests/0201-0232.md#adr-0226) |
| [ADR-0227](0227-ar-incremental.md) | tatum-ar 增量操作：r 合并与 d 删除（L2） | Accepted | [摘要](digests/0201-0232.md#adr-0227) |
| [ADR-0228](0228-charter-capability-calibration.md) | 宪章能力表现状校准与反汇编非目标修正（L3） | Accepted | [摘要](digests/0201-0232.md#adr-0228) |
| [ADR-0229](0229-omf-far-pointers.md) | OMF 远指针重定位：LOC=11 / LOC=3（L2） | Accepted | [摘要](digests/0201-0232.md#adr-0229) |
| [ADR-0230](0230-omf-seg32-loc13.md) | OMF 32 位段基址重定位：LOC=13（L2） | Accepted | [摘要](digests/0201-0232.md#adr-0230) |
| [ADR-0231](0231-masm-completeness.md) | MASM 方言完整化：批次计划与边界（L2/L3） | Accepted | [摘要](digests/0201-0232.md#adr-0231) |
| [ADR-0232](0232-docs-index-architecture.md) | 文档索引架构治理（L3 结构改进） | Accepted | [摘要](digests/0201-0232.md#adr-0232) |
| [ADR-0233](0233-doc-names-no-numbering.md) | 移除基线文档数字编号，改用语义化文档名 | Accepted | [摘要](digests/0233-0282.md#adr-0233) |
| [ADR-0234](0234-bilingual-docs-english-source.md) | 双语文档站：英文为事实源 | Accepted | [摘要](digests/0233-0282.md#adr-0234) |
| [ADR-0235](0235-format-gate-and-generated-ai-indexes.md) | 提交门禁强制 clang-format，并生成 .ai 索引 | Accepted | [摘要](digests/0233-0282.md#adr-0235) |
| [ADR-0236](0236-masm-b6-segments-and-objects.md) | MASM B6：段模型、启动伪指令与目标文件输出（L3） | Accepted | [摘要](digests/0233-0282.md#adr-0236) |
| [ADR-0237](0237-masm-hll-option-seh.md) | MASM 第四阶段：HLL 控制流、OPTION 开关与 ML64 SEH（L2） | Accepted | [摘要](digests/0233-0282.md#adr-0237) |
| [ADR-0238](0238-coff-archive-and-import-lib.md) | COFF `.lib` 静态归档与导入库支持（L2） | Accepted | — |
| [ADR-0239](0239-masm-typed-ptr-member.md) | 补全 MASM 类型化指针成员访问 `(type PTR mem).field`（L2） | Accepted | — |
| [ADR-0240](0240-baremetal-elf-kernel-linking.md) | 裸机 ELF 内核链接：地址溢出护栏与 `--lma-base` VMA/LMA 分离（L2） | Accepted | — |
| [ADR-0241](0241-lang-include-and-import.md) | Lang 前端多文件包含：`#include` 片段嵌入与 `#import` 编译期命名空间（L2） | Accepted | — |
| [ADR-0242](0242-lang-macro-expansion-chain.md) | Lang `#macro` 展开链池与回溯传播到汇编诊断、列表与调试行表（L2） | Accepted | — |
| [ADR-0243](0243-lang-operand-parameter-categories.md) | Lang 操作数语义参数类别与编译期谓词（L2） | Accepted | — |
| [ADR-0244](0244-lang-ident-synthesis-not-included.md) | P27-M4：卫生标识符合成（`#ident(...)`）不纳入，设计冻结 | Superseded | — |
| [ADR-0245](0245-linker-synthesized-boundary-symbols.md) | 在静态 ELF 与 PE 输出中合成链接器边界符号（L2） | Accepted | — |
| [ADR-0246](0246-flat-binary-output-and-section-ordering.md) | tatum-link 平坦二进制输出与轻量节排序（L2） | Accepted | — |
| [ADR-0247](0247-elf64-symtab-dwarf-passthrough.md) | tatum-link ELF64 `.symtab`/`.strtab` 生成与 DWARF `.debug_*` 透传（L2） | Accepted | — |
| [ADR-0248](0248-elf64-static-archives.md) | tatum-ar 中的 ELF64 `.a` 静态归档与 tatum-link 中的按需拉取（L2） | Accepted | — |
| [ADR-0249](0249-o64-prefix-statement.md) | 引入 `o64` 前缀语句并退役 `sysretq` 别名（L2） | Accepted | — |
| [ADR-0250](0250-assembly-time-introspection.md) | 带三层求值纪律的汇编期内省原语（L2） | Accepted | — |
| [ADR-0251](0251-runtime-introspection-metadata.md) | 可选的运行时内省元数据节（L2） | Accepted | — |
| [ADR-0252](0252-utf8-cross-platform-support.md) | UTF-8 端到端跨平台支持：路径、命令行与控制台（L2） | Accepted | — |
| [ADR-0253](0253-lang-doc-comments.md) | 为 lang 前端添加 Javadoc 风格文档注释（L2） | Accepted | — |
| [ADR-0254](0254-ar-quick-append-and-reindex.md) | tatum-ar 快速追加（`q`）与符号索引重建（`s`）（L2） | Accepted | — |
| [ADR-0255](0255-lang-introspection-symbol-meta-and-section-attrs.md) | 扩展 lang 前端内省：符号元数据、助记符与段寄存器查询、`__CPU__` 与节属性（L2） | Accepted | — |
| [ADR-0256](0256-lang-introspection-format-org-section-size-symbol.md) | 补全 lang 前端内省面：输出格式、org 基址、节类型/位宽/大小与剩余符号元数据（L2） | Accepted | — |
| [ADR-0257](0257-linker-scope-non-goals-fr104-closeout.md) | 宣告剩余 tatum-link 边界项为非目标并关闭 FR-104（L2） | Accepted | — |
| [ADR-0258](0258-frontends-doc-split.md) | 把输出/CLI 与三前端契约从 syntax-v0.1 拆出到 design-frontends.md（L2） | Accepted | — |
> 0001 ~ 0006 为 2026-11-15 **回溯型 ADR**：记录的是既有实现中已经生效的决策，出处见各文件「依据」节。回溯型 ADR 不改变任何行为，只把分散在设计与规范文档中的理由集中留痕。此后的新决策走 `Proposed → Accepted` 流程。

## 4. 编写规则

1. **必须写备选方案与否决理由**。没有备选的 ADR 只是通知，不是决策记录。
2. **必须写负面后果**。只列好处的 ADR 会让后来者无法判断何时该推翻它。
3. **必须写复审触发条件**（可观测、可判定），不能写「必要时」。
4. **必须引用出处**：设计文档章节、`AGENTS.md` 条款或提交哈希。
5. 结论要可证伪：写「因为 X 所以选 A」，而不是「A 是业界最佳实践」。
6. frontmatter 字段齐全；`status` 属于 §2 状态机中的合法值。

## 5. 与其他文档的关系

```
规范/需求(syntax-v0.1) ──产生──▶ ADR(本目录) ──约束──▶ 设计(architecture /
                                                         design-*) ──落地──▶ 代码
                                     │                                    │
                                     └──────── development-log 记录批次 ───┘
```

`tests/check_docs.py` 会验证：ADR 编号连续、frontmatter 完整、状态合法、索引与实际文件一致、正文引用的 `ADR-NNNN` 都能在索引中找到。
