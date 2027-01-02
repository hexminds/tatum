# Task Cards Index

> 生成物：`python tools/gen_ai_index.py`。**不要手工编辑**——卡片状态改完后重跑生成器。
> 本索引只读 `status` 字段，不改变任何卡的状态。
> 收录 565 张：Done 565。

## By Status

### Done（565）

| Card | Title | Level | Created | Location |
| --- | --- | --- | --- | --- |
| TC-001 | AGENTS.md 改为契约摘要形态并引入任务卡门禁 | L3 | 2026-11-18 | [TC-001-agents-contract-alignment.md](TC-001-agents-contract-alignment.md) |
| TC-002 | 16 位段超越前缀与远指针（G2） | L2 | 2026-11-18 | [TC-002-seg-override-and-far-pointer.md](TC-002-seg-override-and-far-pointer.md) |
| TC-003 | i80186 能力档与 186 专有形式的门控 | L2 | 2026-11-18 | [TC-003-i80186-capability-and-gating.md](TC-003-i80186-capability-and-gating.md) |
| TC-004 | 8086 隐式 1 形式（D0/D1）与 n1 立即数后缀 | L2 | 2026-11-18 | [TC-004-8086-implicit-one-forms.md](TC-004-8086-implicit-one-forms.md) |
| TC-005 | 补齐 8086 缺失助记符与别名（rcl/rcr/sal/xlatb/repz/repnz） | L1 | 2026-11-18 | [TC-005-8086-missing-mnemonics.md](TC-005-8086-missing-mnemonics.md) |
| TC-006 | 16 位近间接 jmp/call（FF /4、FF /2） | L1 | 2026-11-18 | [TC-006-16bit-near-indirect-jmp-call.md](TC-006-16bit-near-indirect-jmp-call.md) |
| TC-007 | bits 16 下 push/pop 的裸内存操作数（BUG-013） | L1 | 2026-11-18 | [TC-007-push-pop-16bit-bare-memory.md](TC-007-push-pop-16bit-bare-memory.md) |
| TC-008 | 描述符类指令 16 位操作数的 0x66 前缀（BUG-012） | L2 | 2026-11-18 | [TC-008-desc-insn-16bit-66-prefix.md](TC-008-desc-insn-16bit-66-prefix.md) |
| TC-009 | 8086 短编码形式与别名（G3） | L2 | 2026-11-18 | [TC-009-8086-short-encodings.md](TC-009-8086-short-encodings.md) |
| TC-010 | cpu 8086 的 0F 门控与长条件分支展开 | L2 | 2026-11-18 | [TC-010-8086-cpu-gate-branch-expand.md](TC-010-8086-cpu-gate-branch-expand.md) |
| TC-011 | 16/32 位位移按位宽接受无符号值（修 BUG-016） | L2 | 2026-11-18 | [TC-011-disp16-unsigned-range.md](TC-011-disp16-unsigned-range.md) |
| TC-012 | 隐含内存访问指令的段前缀词（cs xlatb / cs movsb） | L2 | 2026-11-18 | [TC-012-implicit-seg-prefix.md](TC-012-implicit-seg-prefix.md) |
| TC-013 | BIOS 移植器把 XLAT CS:表 直译成 cs xlatb | L1 | 2026-11-18 | [TC-013-bios-xlat-seg-prefix.md](TC-013-bios-xlat-seg-prefix.md) |
| TC-014 | FIXED 规格的「非 64 位」模式限定（修 BUG-014） | L2 | 2026-11-18 | [TC-014-fixed-not64-mode-qualifier.md](TC-014-fixed-not64-mode-qualifier.md) |
| TC-015 | 标签名不得是寄存器或宽度词（修 BUG-018 问题 a） | L2 | 2026-11-18 | [TC-015-label-name-validation.md](TC-015-label-name-validation.md) |
| TC-016 | `moffs` 绝对地址接受符号偏移（修订 ADR-0012 D5） | L2 | 2026-11-18 | [TC-016-moffs-symbol-offset.md](TC-016-moffs-symbol-offset.md) |
| TC-017 | `fs`/`gs` 段寄存器与寄存器级 CPU 层级 | L2 | 2026-11-18 | [TC-017-fs-gs-segment-registers.md](TC-017-fs-gs-segment-registers.md) |
| TC-018 | `mov` 与段寄存器（`8C`/`8E`）的操作数宽度语义 | L2 | 2026-11-18 | [TC-018-mov-sreg-operand-width.md](TC-018-mov-sreg-operand-width.md) |
| TC-019 | `enter` 指令的双立即数形式 | L2 | 2026-11-18 | [TC-019-enter-double-immediate.md](TC-019-enter-double-immediate.md) |
| TC-020 | 80386 阶段一：32 位操作数尺寸（`0x66`） | L2 | 2026-11-18 | [TC-020-386-32bit-operand-size.md](TC-020-386-32bit-operand-size.md) |
| TC-021 | 80386 阶段二：386 新增指令（S2） | L2 | 2026-11-18 | [TC-021-386-new-instructions.md](TC-021-386-new-instructions.md) |
| TC-022 | 80386 阶段三：控制/调试/测试寄存器（S3） | L2 | 2026-11-18 | [TC-022-control-debug-test-registers.md](TC-022-control-debug-test-registers.md) |
| TC-023 | 80386 阶段四：32 位地址（S4） | L2 | 2026-11-18 | [TC-023-32bit-addressing.md](TC-023-32bit-addressing.md) |
| TC-024 | 80386 阶段五 A：bits 32 模式地基（S5a） | L2 | 2026-11-18 | [TC-024-bits-32-mode.md](TC-024-bits-32-mode.md) |
| TC-025 | 80386 阶段五 B：bits 32 边角（S5b） | L2 | 2026-11-18 | [TC-025-bits-32-edges.md](TC-025-bits-32-edges.md) |
| TC-026 | 短形式与立即数宽度择优 | L2 | 2026-11-18 | [TC-026-short-form-selection.md](TC-026-short-form-selection.md) |
| TC-027 | 80286 系统指令族收尾（LAR / LSL / ARPL + invlpg 门控） | L2 | 2026-11-18 | [TC-027-sys-286-family.md](TC-027-sys-286-family.md) |
| TC-028 | 远指针的符号求值（偏移侧收符号、段侧拒绝） | L2 | 2026-11-18 | [TC-028-far-pointer-symbol.md](TC-028-far-pointer-symbol.md) |
| TC-029 | 清单的符号表与交叉引用附录 | L2 | 2026-11-18 | [TC-029-listing-symbols-xref.md](TC-029-listing-symbols-xref.md) |
| TC-030 | 性能基线脚本与寄存器查找二分 | L2 | 2026-11-19 | [TC-030-perf-reg-lookup.md](TC-030-perf-reg-lookup.md) |
| TC-031 | 既有小问题清理（xchg 短形式、les 显式宽度、清单 seg:off） | L2 | 2026-11-19 | [TC-031-small-fixes.md](TC-031-small-fixes.md) |
| TC-032 | 正确性补口（imm64、rax 累加器、别名、64 位段超越、ELF 对齐、字符常量） | L2 | 2026-11-19 | [TC-032-correctness-gaps.md](TC-032-correctness-gaps.md) |
| TC-033 | 编码长度择优（mov imm32 零扩展短形式、[reg*s] 地址压缩） | L2 | 2026-11-19 | [TC-033-length-optimization.md](TC-033-length-optimization.md) |
| TC-034 | 按名查表的规模化（符号表动态扩容、global 与重定位的排序二分） | L2 | 2026-11-19 | [TC-034-name-lookup-scaling.md](TC-034-name-lookup-scaling.md) |
| TC-035 | 清单交叉引用的规模化（(名字,行) 哈希集 + 排序分组） | L2 | 2026-11-19 | [TC-035-listing-xref-scaling.md](TC-035-listing-xref-scaling.md) |
| TC-036 | `#const` 作用域查找的规模化（小作用域线性、大作用域哈希） | L2 | 2026-11-19 | [TC-036-const-scope-lookup.md](TC-036-const-scope-lookup.md) |
| TC-037 | 末轮松弛结果复用为第一趟 | L2 | 2026-11-19 | [TC-037-relax-pass-merge.md](TC-037-relax-pass-merge.md) |
| TC-038 | 文本驻留池（记号文本改为借用） | L2 | 2026-11-19 | [TC-038-text-interning.md](TC-038-text-interning.md) |
| TC-039 | 记号数组改为切片别名（AST 别名词法向量、IR 别名 AST） | L2 | 2026-11-19 | [TC-039-slice-aliasing.md](TC-039-slice-aliasing.md) |
| TC-040 | 多错误恢复：四层各就地继续，新增 --max-errors | L2 | 2026-11-19 | [TC-040-multi-error-recovery.md](TC-040-multi-error-recovery.md) |
| TC-041 | 接受 .nolist 修饰，单行宏重定义与 %undef 未定义改为静默 | L2 | 2026-11-19 | [TC-041-preproc-nasm-parity.md](TC-041-preproc-nasm-parity.md) |
| TC-042 | 补 SSE xmm 形式的 pinsrw / pextrw / pmovmskb | L1 | 2026-11-19 | [TC-042-sse-xmm-forms.md](TC-042-sse-xmm-forms.md) |
| TC-043 | 16/32 位模式的寄存器可用性校验收到形式发射统一入口 | L2 | 2026-11-19 | [TC-043-32bit-register-check.md](TC-043-32bit-register-check.md) |
| TC-044 | vmovq 内存形式改用 WIG 编码（拆开 GPR 与内存源的数据行） | L2 | 2026-11-19 | [TC-044-vmovq-wig-encoding.md](TC-044-vmovq-wig-encoding.md) |
| TC-045 | 指令覆盖补口第一批：PCLMULQDQ / SHA / ADX / BMI1 | L1 | 2026-11-19 | [TC-045-insn-coverage-batch1.md](TC-045-insn-coverage-batch1.md) |
| TC-046 | 指令覆盖补口第二批：系统/特权、虚拟化与 CET | L1 | 2026-11-19 | [TC-046-sys-vmx-cet.md](TC-046-sys-vmx-cet.md) |
| TC-047 | x87 环境/状态块、FCMOVcc 与 FXSAVE/MXCSR | L1 | 2026-11-19 | [TC-047-x87-env-fxsave.md](TC-047-x87-env-fxsave.md) |
| TC-048 | AVX-512 补口：广播、压缩/扩展、IFMA/VBMI 与标量舍入族 | L1 | 2026-11-19 | [TC-048-avx512-coverage.md](TC-048-avx512-coverage.md) |
| TC-049 | 3DNow! 后缀编码种类与 26 个助记符（T7 收口） | L2 | 2026-11-19 | [TC-049-3dnow-suffix.md](TC-049-3dnow-suffix.md) |
| TC-050 | PREFETCHW / PREFETCHWT1 拆出独立特征位（含 knl 型号行） | L2 | 2026-11-19 | [TC-050-prefetchw-feature-bits.md](TC-050-prefetchw-feature-bits.md) |
| TC-051 | GFNI（Galois 域仿射变换）三条补登 | L1 | 2026-11-19 | [TC-051-gfni.md](TC-051-gfni.md) |
| TC-052 | 构建脚本固化并行度与环境清理 | L1 | 2026-11-19 | [TC-052-build-script.md](TC-052-build-script.md) |
| TC-053 | 新增 -f win64（COFF AMD64）目标文件输出 | L2 | 2026-11-19 | [TC-053-win64-coff.md](TC-053-win64-coff.md) |
| TC-054 | 符号 type 指令（STT_FUNC / STT_OBJECT） | L2 | 2026-11-19 | [TC-054-symbol-type.md](TC-054-symbol-type.md) |
| TC-055 | 新增 -f macho64（Mach-O x86-64）目标文件输出 | L2 | 2026-11-19 | [TC-055-macho64.md](TC-055-macho64.md) |
| TC-056 | 新增 32 位目标文件输出（elf32 / win32 / macho32） | L2 | 2026-11-19 | [TC-056-32bit-formats.md](TC-056-32bit-formats.md) |
| TC-057 | P13 语言侧对齐项定案（`%rotate` / `%00` / `%?` 不纳入 lang 语法） | L2 | 2026-11-20 | [TC-057-lang-macro-parity.md](TC-057-lang-macro-parity.md) |
| TC-058 | `%assign` 遇到纯字符常量时保留原文 | L2 | 2026-11-20 | [TC-058-assign-charconst.md](TC-058-assign-charconst.md) |
| TC-059 | 测试报告生成脚本由 CMake 改为 Python | L1 | 2026-11-20 | [TC-059-test-report-python.md](TC-059-test-report-python.md) |
| TC-060 | `%assign` 恢复纯数值语义并在折叠处告警 | L2 | 2026-11-20 | [TC-060-assign-charconst-numeric-warning.md](TC-060-assign-charconst-numeric-warning.md) |
| TC-061 | 新增 `tatum-dbg` 交互式汇编前端 | L2 | 2026-11-20 | [TC-061-interactive-assembler-frontend.md](TC-061-interactive-assembler-frontend.md) |
| TC-062 | 构建目录统一为仓库根 build/ | L1 | 2026-11-20 | [TC-062-build-dir-unify.md](TC-062-build-dir-unify.md) |
| TC-063 | 反汇编器首批（传统映射）与 tatum-dbg 的 U 命令 | L2 | 2026-11-20 | [TC-063-disassembler-legacy.md](TC-063-disassembler-legacy.md) |
| TC-064 | 反汇编器第二批之一：VEX（C4/C5） | L2 | 2026-11-20 | [TC-064-disassembler-vex.md](TC-064-disassembler-vex.md) |
| TC-065 | 反汇编器第二批之二：EVEX（62） | L2 | 2026-11-20 | [TC-065-disassembler-evex.md](TC-065-disassembler-evex.md) |
| TC-066 | 反汇编器传统映射的尺寸/前缀缺陷清口 | L2 | 2026-11-20 | [TC-066-disasm-legacy-widths.md](TC-066-disasm-legacy-widths.md) |
| TC-067 | 段寄存器传送的 32/64 位形式（ADR-0018 D3/D4 落地） | L2 | 2026-11-20 | [TC-067-sreg-32-64-forms.md](TC-067-sreg-32-64-forms.md) |
| TC-068 | `8C` 的内存形式收回 `m16`（BUG-023 修复） | L2 | 2026-11-20 | [TC-068-sreg-mem-width-m16.md](TC-068-sreg-mem-width-m16.md) |
| TC-069 | 宽度唯一的内存操作数放开显式标注（setcc 与 fldcw/fnstcw） | L2 | 2026-11-20 | [TC-069-mem-width-unique-no-explicit-size.md](TC-069-mem-width-unique-no-explicit-size.md) |
| TC-070 | 反汇编对长立即数形式输出 strict，恢复往返 | L2 | 2026-11-20 | [TC-070-disasm-strict-imm-roundtrip.md](TC-070-disasm-strict-imm-roundtrip.md) |
| TC-071 | 通用寄存器类型词的宽度冲突诊断订正 | L2 | 2026-11-20 | [TC-071-diag-width-nonvec-words.md](TC-071-diag-width-nonvec-words.md) |
| TC-072 | ASan 构建配置与变异 fuzz 冒烟入口 | L2 | 2026-11-21 | [TC-072-sanitizer-fuzz.md](TC-072-sanitizer-fuzz.md) |
| TC-073 | 诊断分级与稳定错误码（机制 + CLI/IO 全量打码） | L2 | 2026-11-21 | [TC-073-diagnostic-codes.md](TC-073-diagnostic-codes.md) |
| TC-074 | 诊断码推进第二批：LX / PA / EX 直接调用点 | L2 | 2026-11-21 | [TC-074-diagnostic-codes-lx-pa-ex.md](TC-074-diagnostic-codes-lx-pa-ex.md) |
| TC-075 | 诊断码推进第三批：三个格式化辅助出口（fail / exec_fail / perr） | L2 | 2026-11-21 | [TC-075-diagnostic-codes-helper-exits.md](TC-075-diagnostic-codes-helper-exits.md) |
| TC-076 | 诊断码推进第四批：SY / OB 两个前缀清零 | L2 | 2026-11-21 | [TC-076-diagnostic-codes-sy-ob.md](TC-076-diagnostic-codes-sy-ob.md) |
| TC-077 | 诊断码推进第五批：PP 前缀清零（预处理器 109 处） | L2 | 2026-11-21 | [TC-077-diagnostic-codes-pp.md](TC-077-diagnostic-codes-pp.md) |
| TC-078 | 诊断码推进第六批：AS 前缀（解析 / 语句 / 求值 / 匹配）192 处 | L2 | 2026-11-21 | [TC-078-diagnostic-codes-as-parse.md](TC-078-diagnostic-codes-as-parse.md) |
| TC-079 | 诊断码推进第七批：AS 前缀清零（编码发射侧 105 处，覆盖率到 100%） | L2 | 2026-11-21 | [TC-079-diagnostic-codes-as-encode.md](TC-079-diagnostic-codes-as-encode.md) |
| TC-080 | 诊断码收紧 D2：码从「可选契约」变为「必需」，删除无码输出路径 | L2 | 2026-11-21 | [TC-080-diagnostic-codes-mandatory.md](TC-080-diagnostic-codes-mandatory.md) |
| TC-081 | 按码抑制诊断（--suppress / 配置项 / TATUM_SUPPRESS，ADR-0057） | L2 | 2026-11-21 | [TC-081-diagnostic-suppression.md](TC-081-diagnostic-suppression.md) |
| TC-082 | 反汇编诊断（DS001–DS005，reason 上报 + 聚合，ADR-0058） | L2 | 2026-11-21 | [TC-082-disasm-diagnostics.md](TC-082-disasm-diagnostics.md) |
| TC-083 | 交互前端 tatum-dbg 的诊断打码（DB001–DB008，ADR-0058） | L2 | 2026-11-21 | [TC-083-dbg-diagnostics.md](TC-083-dbg-diagnostics.md) |
| TC-084 | --show-suppressed 抑制统计（CL020，ADR-0059） | L2 | 2026-11-21 | [TC-084-show-suppressed.md](TC-084-show-suppressed.md) |
| TC-085 | 把 --disasm 维度并进 fuzz_smoke | L2 | 2026-11-21 | [TC-085-fuzz-disasm-dimension.md](TC-085-fuzz-disasm-dimension.md) |
| TC-086 | 补压力基线（T-02）：峰值内存与超长行实测 | L1 | 2026-11-21 | [TC-086-memory-pressure-baseline.md](TC-086-memory-pressure-baseline.md) |
| TC-087 | 量化 --disasm 吞吐：已知编码与未知字节分开量 | L1 | 2026-11-21 | [TC-087-disasm-throughput-baseline.md](TC-087-disasm-throughput-baseline.md) |
| TC-088 | 候选循环的等价剪枝（形式索引实验的落点） | L1 | 2026-11-21 | [TC-088-disasm-candidate-pruning.md](TC-088-disasm-candidate-pruning.md) |
| TC-089 | 候选循环的隔离实验：4 倍差距落在 def_of_form 的线性扫描 | L1 | 2026-11-21 | [TC-089-disasm-def-lookup-experiment.md](TC-089-disasm-def-lookup-experiment.md) |
| TC-090 | form→def 平坦表：替掉 def_of_form 的线性扫描 | L1 | 2026-11-21 | [TC-090-disasm-form-def-table.md](TC-090-disasm-form-def-table.md) |
| TC-091 | 清单统计信息附录（`; stats`） | L2 | 2026-11-21 | [TC-091-listing-stats.md](TC-091-listing-stats.md) |
| TC-092 | 数据伪指令的 trunc(…) 显式截断构造 | L2 | 2026-11-21 | [TC-092-data-trunc.md](TC-092-data-trunc.md) |
| TC-093 | 清单交叉引用精确到列 | L2 | 2026-11-21 | [TC-093-xref-columns.md](TC-093-xref-columns.md) |
| TC-094 | 清单标注宏展开来源（源行号 + 来自宏） | L2 | 2026-11-21 | [TC-094-macro-origin.md](TC-094-macro-origin.md) |
| TC-095 | 清单的展开链与 %rep 迭代序号 | L2 | 2026-11-21 | [TC-095-trace-chain.md](TC-095-trace-chain.md) |
| TC-096 | 清单 xref 的访问分类与 obj 格式引用补齐 | L2 | 2026-11-21 | [TC-096-xref-access.md](TC-096-xref-access.md) |
| TC-097 | 隔离实验：random 档 3.4 MB/s 之后被什么限住 | L1 | 2026-11-22 | [TC-097-disasm-random-limit.md](TC-097-disasm-random-limit.md) |
| TC-098 | 反汇编整行输出改为手写拼接 + 单次 fwrite | L1 | 2026-11-22 | [TC-098-print-row-render.md](TC-098-print-row-render.md) |
| TC-099 | 引入 clang-cl 验证基线并补 UBSan | L2 | 2026-11-22 | [TC-099-clang-baseline-ubsan.md](TC-099-clang-baseline-ubsan.md) |
| TC-100 | 修正 assign 用例：不钉不可汇编的中间产物，并补端到端越界负例 | L1 | 2026-11-22 | [TC-100-assign-golden-invalid-intermediate.md](TC-100-assign-golden-invalid-intermediate.md) |
| TC-101 | assign 用例去掉「假修复」：字符常量的字节等价改由真汇编用例断言 | L1 | 2026-11-22 | [TC-101-assign-charconst-bytes.md](TC-101-assign-charconst-bytes.md) |
| TC-102 | 收窄点两族与 --number-overflow 两档 | L2 | 2026-11-22 | [TC-102-number-overflow-mode.md](TC-102-number-overflow-mode.md) |
| TC-103 | 引号转义语义对齐 NASM（单/双不转义、反引号转义） | L2 | 2026-11-22 | [TC-103-quote-escape-semantics.md](TC-103-quote-escape-semantics.md) |
| TC-104 | 传统前端支持 -l，输出预处理清单 | L2 | 2026-11-22 | [TC-104-preproc-listing.md](TC-104-preproc-listing.md) |
| TC-105 | 传统前端一条命令走完宏替换与汇编，-E 单出展开结果 | L2 | 2026-11-22 | [TC-105-assemble-pipeline.md](TC-105-assemble-pipeline.md) |
| TC-106 | 默认前端改为汇编流水线，无 -o 时按输入名派生 | L2 | 2026-11-22 | [TC-106-default-frontend-assemble.md](TC-106-default-frontend-assemble.md) |
| TC-107 | 引入 times 伪指令与 $$ 段首偏移，让布局按当前位置反算重复次数 | L2 | 2026-11-22 | [TC-107-times-directive.md](TC-107-times-directive.md) |
| TC-108 | 落地 --syntax=nasm：NASM 词法、equ、section 属性、裸内存默认宽度与 align 填充 | L2 | 2026-11-23 | [TC-108-nasm-syntax-mode.md](TC-108-nasm-syntax-mode.md) |
| TC-109 | 落地 NASM 的 struc 一族（struc/endstruc/istruc/at/iend），把语料推到 71/71 | L2 | 2026-11-23 | [TC-109-nasm-struc.md](TC-109-nasm-struc.md) |
| TC-110 | 把 NASM 宏/预处理器差距转正为常设判据（nasm_macro_matrix + EXPECT + CTest） | L1 | 2026-11-23 | [TC-110-nasm-macro-matrix.md](TC-110-nasm-macro-matrix.md) |
| TC-111 | 单行宏机制补齐（%[...]、%? 族、%,、%clear、%defalias 家族、%idefstr/ideftok、%substr 语义、=/<> 比较） | L2 | 2026-11-23 | [TC-111-single-line-macros.md](TC-111-single-line-macros.md) |
| TC-112 | 多行宏参数规格补齐（MIN+ 贪婪、MIN-* 无上界、%{A:B} 范围、%+N/%-N 条件码、%unimacro、默认值补齐口径） | L2 | 2026-11-23 | [TC-112-macro-param-specs.md](TC-112-macro-param-specs.md) |
| TC-113 | 预处理器函数补齐（25 个函数 + %is*() 谓词族） | L2 | 2026-11-23 | [TC-113-preprocessor-functions.md](TC-113-preprocessor-functions.md) |
| TC-114 | 条件与杂项指令补齐（%ifdirective / %iffile / %note / %pragma / %line / %! 引号形态） | L2 | 2026-11-23 | [TC-114-cond-misc-directives.md](TC-114-cond-misc-directives.md) |
| TC-115 | 上下文局部名与栈帧指令（%$/%$$、%pop name、%stacksize/%arg/%local） | L2 | 2026-11-23 | [TC-115-context-locals-stackframe.md](TC-115-context-locals-stackframe.md) |
| TC-116 | 标准宏（__?…?__ 内置宏族、struc NAME, base、alignb、sectalign） | L2 | 2026-11-23 | [TC-116-standard-macros.md](TC-116-standard-macros.md) |
| TC-117 | 标准宏包（`%use`、能力谓词与六个内嵌包） | L2 | 2026-11-23 | [TC-117-standard-macro-packages.md](TC-117-standard-macro-packages.md) |
| TC-118 | `-f bin` 多节按 NASM 对齐拼接 | L2 | 2026-11-23 | [TC-118-bin-section-align.md](TC-118-bin-section-align.md) |
| TC-119 | NASM `default rel\|abs` 全局寻址默认值 | L2 | 2026-11-23 | [TC-119-default-rel-abs.md](TC-119-default-rel-abs.md) |
| TC-120 | NASM 方括号内段超越 `[es:di]` | L2 | 2026-11-24 | [TC-120-bracket-seg-override.md](TC-120-bracket-seg-override.md) |
| TC-121 | NASM incbin 读入外部二进制文件 | L2 | 2026-11-24 | [TC-121-incbin.md](TC-121-incbin.md) |
| TC-122 | NASM -f bin 下接受无类型 global/extern | L2 | 2026-11-24 | [TC-122-bin-global-untyped.md](TC-122-bin-global-untyped.md) |
| TC-123 | NASM db/dw 的 8/16 位浮点字面量 | L2 | 2026-11-24 | [TC-123-db-dw-floats.md](TC-123-db-dw-floats.md) |
| TC-124 | db/dw 浮点舍入改为 round-half-even | L2 | 2026-11-24 | [TC-124-dw-ties-to-even.md](TC-124-dw-ties-to-even.md) |
| TC-125 | 对象格式接受 global sym:function | L2 | 2026-11-24 | [TC-125-obj-global-sym-type.md](TC-125-obj-global-sym-type.md) |
| TC-126 | NASM ELF wrt ..gotpc | L2 | 2026-11-24 | [TC-126-wrt-gotpc.md](TC-126-wrt-gotpc.md) |
| TC-127 | NASM -O 优化级别开关 | L2 | 2026-11-24 | [TC-127-nasm-opt-level.md](TC-127-nasm-opt-level.md) |
| TC-128 | NASM ELF wrt 远端修饰（..gotoff/..got/..plt/..sym） | L2 | 2026-11-24 | [TC-128-wrt-family.md](TC-128-wrt-family.md) |
| TC-129 | 对象格式符号 bind/visibility 与 Mach-O private_extern | L2 | 2026-11-24 | [TC-129-obj-sym-bind-vis.md](TC-129-obj-sym-bind-vis.md) |
| TC-130 | Mach-O %pragma macho subsections_via_symbols 与跳转短形择优 | L2 | 2026-11-25 | [TC-130-macho-ssvs.md](TC-130-macho-ssvs.md) |
| TC-131 | 诊断位置的源映射（修 BUG-025：lang 阶段的行号/文件归属） | L2 | 2026-11-25 | [TC-131-srcmap-diag-remap.md](TC-131-srcmap-diag-remap.md) |
| TC-132 | 预处理器可切换流式读入与可配置缓冲区 | L2 | 2026-11-25 | [TC-132-preproc-stream-read-buffer.md](TC-132-preproc-stream-read-buffer.md) |
| TC-133 | 让词法诊断（LX…）报源坐标 | L2 | 2026-11-25 | [TC-133-lex-diag-source-map.md](TC-133-lex-diag-source-map.md) |
| TC-134 | 宏体诊断补宏定义处附注 | L2 | 2026-11-25 | [TC-134-macro-definition-note.md](TC-134-macro-definition-note.md) |
| TC-135 | vpclmulqdq 的 EVEX 512 位形式补登 | L1 | 2026-11-26 | [TC-135-vpclmulqdq-evex.md](TC-135-vpclmulqdq-evex.md) |
| TC-136 | 汇编前端 ELF32/ELF64 的 -g DWARF 调试信息（T8 第一阶段） | L2 | 2026-11-26 | [TC-136-elf-dwarf.md](TC-136-elf-dwarf.md) |
| TC-137 | 警告分级：-W/-w 选项族与 warning→error 提升（T8 收尾） | L2 | 2026-11-26 | [TC-137-warning-error-policy.md](TC-137-warning-error-policy.md) |
| TC-138 | -g 调试信息第二阶段：Mach-O 的 __debug_*（DWARF 2） | L2 | 2026-11-27 | [TC-138-macho-dwarf.md](TC-138-macho-dwarf.md) |
| TC-139 | -g 调试信息第二阶段：win32/win64 的 CodeView 8 | L2 | 2026-11-27 | [TC-139-win-codeview.md](TC-139-win-codeview.md) |
| TC-140 | ELF .debug_aranges 消费者兼容性修复 | L1 | 2026-11-27 | [TC-140-elf-aranges-consumer-fix.md](TC-140-elf-aranges-consumer-fix.md) |
| TC-141 | win COFF 符号表与 CodeView 消费者兼容性修复 | L2 | 2026-11-27 | [TC-141-win-coff-codeview-consumer-fix.md](TC-141-win-coff-codeview-consumer-fix.md) |
| TC-142 | tatum / tatum-dbg 终端配色与可配置主题 | L2 | 2026-11-27 | [TC-142-dbg-color-theme.md](TC-142-dbg-color-theme.md) |
| TC-143 | tatum-dbg raw-mode 行编辑器与实时语法高亮 | L2 | 2026-11-27 | [TC-143-dbg-live-highlight.md](TC-143-dbg-live-highlight.md) |
| TC-144 | Tab 制表位宽度可配置与助记符默认配色修订 | L2 | 2026-11-27 | [TC-144-tab-width-and-mnemonic-color.md](TC-144-tab-width-and-mnemonic-color.md) |
| TC-145 | 覆盖率引导 fuzz：libFuzzer 进程内 harness | L2 | 2026-11-27 | [TC-145-libfuzzer-harness.md](TC-145-libfuzzer-harness.md) |
| TC-146 | 清单（-l）展开链调用点、循环序号与 nobits 占用 | L2 | 2026-11-27 | [TC-146-listing-chain-nobits.md](TC-146-listing-chain-nobits.md) |
| TC-147 | Windows 控制台代码页对齐 UTF-8（修 BUG-026 中文乱码） | L1 | 2026-11-28 | [TC-147-console-codepage-utf8.md](TC-147-console-codepage-utf8.md) |
| TC-148 | UBSan 源码行定位与 libFuzzer 结构化变异 | L2 | 2026-11-28 | [TC-148-ubsan-location-and-structured-fuzz.md](TC-148-ubsan-location-and-structured-fuzz.md) |
| TC-149 | 修复 clang-cl fuzz 树链接并验证结构化变异 | L1 | 2026-11-28 | [TC-149-fuzz-tree-link-repair.md](TC-149-fuzz-tree-link-repair.md) |
| TC-150 | 修复折行重绘时旧行残影（BUG-027） | L1 | 2026-11-28 | [TC-150-wrap-redraw-residue.md](TC-150-wrap-redraw-residue.md) |
| TC-151 | 清理词法 DFA 计划的四条 deferred minors | L1 | 2026-11-28 | [TC-151-lexer-dfa-deferred-minors.md](TC-151-lexer-dfa-deferred-minors.md) |
| TC-152 | Windows raw 输入改用 VT 字节流以支持括号粘贴（BUG-028） | L2 | 2026-11-28 | [TC-152-win-vt-input-bracketed-paste.md](TC-152-win-vt-input-bracketed-paste.md) |
| TC-153 | 粘贴按行排队：多行粘贴切分为逐行提交 | L2 | 2026-11-28 | [TC-153-paste-line-queue.md](TC-153-paste-line-queue.md) |
| TC-154 | 粘贴排队行显示行首位置提示（1/3） | L2 | 2026-11-28 | [TC-154-paste-line-position-hint.md](TC-154-paste-line-position-hint.md) |
| TC-155 | 清理两条陈旧编译警告（C4090 / C4456） | L1 | 2026-11-29 | [TC-155-stale-compiler-warnings.md](TC-155-stale-compiler-warnings.md) |
| TC-156 | 粘贴队列饱和时整行丢弃并显式告知 | L2 | 2026-11-29 | [TC-156-paste-queue-saturation.md](TC-156-paste-queue-saturation.md) |
| TC-157 | 用现行三判据复核 16/32/64 指令与反汇编覆盖 | L0 | 2026-11-29 | [TC-157-instruction-coverage-probe.md](TC-157-instruction-coverage-probe.md) |
| TC-158 | 界定 tatum-dbg 机器码执行引擎的候选范围（仅方案，待 L3 批准） | L3 | 2026-11-29 | [TC-158-execution-engine-scope.md](TC-158-execution-engine-scope.md) |
| TC-159 | 实现 16 位整数执行引擎与 tatum-dbg 单步/寄存器命令 | L2 | 2026-11-29 | [TC-159-execution-engine-16bit.md](TC-159-execution-engine-16bit.md) |
| TC-160 | 扩展执行引擎到 32/64 位整数并实现 G 连续执行 | L2 | 2026-11-29 | [TC-160-exec-32-64-and-go.md](TC-160-exec-32-64-and-go.md) |
| TC-161 | tatum-dbg 调试命令集扩展（E/P/F 与 D 数据源统一） | L2 | 2026-11-29 | [TC-161-db-debug-command-set.md](TC-161-db-debug-command-set.md) |
| TC-162 | tatum-dbg 条件断点与内存观察点 | L2 | 2026-11-29 | [TC-162-db-conditional-breakpoints-watchpoints.md](TC-162-db-conditional-breakpoints-watchpoints.md) |
| TC-163 | 指令覆盖审计的判据、脚本与报告 | L2 | 2026-11-29 | [TC-163-insn-coverage-audit.md](TC-163-insn-coverage-audit.md) |
| TC-164 | SSE 谓词比较助记符别名 | L2 | 2026-11-30 | [TC-164-sse-predicate-alias.md](TC-164-sse-predicate-alias.md) |
| TC-165 | SSE/VEX 近似倒数与倒数平方根补码 | L2 | 2026-11-30 | [TC-165-sse-reciprocal-family.md](TC-165-sse-reciprocal-family.md) |
| TC-166 | vcmp 谓词别名全族（解析式别名入口） | L2 | 2026-11-30 | [TC-166-vcmp-predicate-family.md](TC-166-vcmp-predicate-family.md) |
| TC-167 | pcmpgtq 全族（SSE4.2 与 VEX）补码 | L2 | 2026-11-30 | [TC-167-pcmpgtq-family.md](TC-167-pcmpgtq-family.md) |
| TC-168 | 内存操作数缺显式尺寸时的诊断优先级 | L2 | 2026-11-30 | [TC-168-size-hint-diagnostic-priority.md](TC-168-size-hint-diagnostic-priority.md) |
| TC-169 | PCLMULQDQ 别名族（8 个名字） | L2 | 2026-11-30 | [TC-169-pclmul-alias-family.md](TC-169-pclmul-alias-family.md) |
| TC-170 | x87 控制字与 BCD/整数比较族（含 WAIT 前缀序与 m80 类型词） | L2 | 2026-11-30 | [TC-170-x87-cw-bcd-int-compare.md](TC-170-x87-cw-bcd-int-compare.md) |
| TC-171 | VEX 遗留移动与 MXCSR 状态族（10 个助记符） | L2 | 2026-11-30 | [TC-171-vex-legacy-moves-mxcsr.md](TC-171-vex-legacy-moves-mxcsr.md) |
| TC-172 | 系统新指令小族（8 个助记符） | L2 | 2026-11-30 | [TC-172-system-new-instructions.md](TC-172-system-new-instructions.md) |
| TC-173 | CpuFeat 能力掩码扩容到 128 位 | L2 | 2026-11-30 | [TC-173-cpu-feat-128-bit-mask.md](TC-173-cpu-feat-128-bit-mask.md) |
| TC-174 | 操作数即地址的三条指令（umonitor、movdir64b、enqcmd/enqcmds） | L2 | 2026-11-30 | [TC-174-address-operand-instructions.md](TC-174-address-operand-instructions.md) |
| TC-175 | 文档角色模型、流程术语与新人上手 | L2 | 2026-11-30 | [TC-175-docs-roles-onboarding.md](TC-175-docs-roles-onboarding.md) |
| TC-176 | 移除现行文档中的外部模板对照 | L1 | 2026-11-30 | [TC-176-remove-template-references.md](TC-176-remove-template-references.md) |
| TC-177 | 重排文档地图 1.3–1.8 | L1 | 2026-11-30 | [TC-177-reorganize-doc-map.md](TC-177-reorganize-doc-map.md) |
| TC-178 | tools 目录物理整理 | L1 | 2026-11-30 | [TC-178-tools-physical-reorg.md](TC-178-tools-physical-reorg.md) |
| TC-179 | tests 目录地图与孤立文件核实 | L1 | 2026-11-30 | [TC-179-tests-map-and-orphans.md](TC-179-tests-map-and-orphans.md) |
| TC-180 | 新人入门手册与 30 天 tutorial | L1 | 2026-11-30 | [TC-180-onboarding-handbook.md](TC-180-onboarding-handbook.md) |
| TC-181 | 文档中心统一发布到 hexminds.com | L1 | 2026-11-30 | [TC-181-docs-publish-hexminds.md](TC-181-docs-publish-hexminds.md) |
| TC-182 | 社区说明文档：行为准则、支持、安全与入口 | L1 | 2026-11-30 | [TC-182-community-docs.md](TC-182-community-docs.md) |
| TC-183 | 社区平台配置：私密漏洞报告与 Issue 模板 | L1 | 2026-11-30 | [TC-183-issue-templates.md](TC-183-issue-templates.md) |
| TC-184 | 文档中心正文宽度自适应 | L1 | 2026-11-30 | [TC-184-wide-layout.md](TC-184-wide-layout.md) |
| TC-185 | AVX-512 整数补口（VNNI、VBMI2、BITALG/VPOPCNTDQ、DQ 位逻辑与 vpermw） | L2 | 2026-11-30 | [TC-185-avx512-integer-gap.md](TC-185-avx512-integer-gap.md) |
| TC-186 | AVX-512 浮点补口（vinsert/vextract 通道族、vfixupimmps/pd、标量 vrcp14/vrsqrt14） | L2 | 2026-11-30 | [TC-186-avx512-fp-gap.md](TC-186-avx512-fp-gap.md) |
| TC-187 | AVX-512 标量浮点补口（vfixupimmss/sd、vfpclassss/sd、vgetmantss/sd）与 vrcp28sd/vrsqrt28sd 元组修正 | L2 | 2026-11-30 | [TC-187-avx512-scalar-fp-gap.md](TC-187-avx512-scalar-fp-gap.md) |
| TC-188 | P20 第十二批：VEX 修约（vroundss/sd、vroundps/pd）与 EVEX 无符号转换（vcvt{t,}{ss,sd}2usi） | L2 | 2026-11-30 | [TC-188-vround-unsigned-convert.md](TC-188-vround-unsigned-convert.md) |
| TC-189 | P20 第十三批：EVEX map 5/6 地基与 AVX10 FP16/BF16 基础算术 | L2 | 2026-11-30 | [TC-189-avx10-fp16-bf16.md](TC-189-avx10-fp16-bf16.md) |
| TC-190 | P20 第十四批：AVX512-FP16 向量转换族 | L2 | 2026-11-30 | [TC-190-avx10-fp16-convert.md](TC-190-avx10-fp16-convert.md) |
| TC-191 | P20 第十四批：AVX512-FP16 FMA 族 | L2 | 2026-11-30 | [TC-191-avx10-fp16-fma.md](TC-191-avx10-fp16-fma.md) |
| TC-192 | P20 第十五批：AVX512-FP16 标量转换 | L2 | 2026-11-30 | [TC-192-avx10-fp16-scalar-convert.md](TC-192-avx10-fp16-scalar-convert.md) |
| TC-193 | P20 第十六批：AVX10.1/10.2 FP16/FP8 转换扩展 | L2 | 2026-11-30 | [TC-193-avx10-fp8-saturating-convert.md](TC-193-avx10-fp8-saturating-convert.md) |
| TC-194 | P20 第十七批：AVX512-BF16 转换与 AVX-NE-CONVERT | L2 | 2026-11-30 | [TC-194-avx512-bf16-convert-ne-convert.md](TC-194-avx512-bf16-convert-ne-convert.md) |
| TC-195 | P20 第十八批：AVX10.2 浮点非转换专用项 | L2 | 2026-11-30 | [TC-195-avx10-2-nonconvert-fp.md](TC-195-avx10-2-nonconvert-fp.md) |
| TC-196 | P20 第十九批：AVX10.2 整数 VNNI 与媒体指令 | L2 | 2026-11-30 | [TC-196-avx10-2-vnni-media.md](TC-196-avx10-2-vnni-media.md) |
| TC-197 | P20 第二十批：AVX-512 FP16 遗留非转换指令 | L2 | 2026-11-30 | [TC-197-avx512-fp16-nonconvert.md](TC-197-avx512-fp16-nonconvert.md) |
| TC-198 | P20 第二十一批：HINT_NOP 保留多字节 NOP 族 | L2 | 2026-11-30 | [TC-198-hint-nop-family.md](TC-198-hint-nop-family.md) |
| TC-199 | P20 第二十二批：XSAVE64 遗留与 MOVRS/PREFETCHI 访存小族 | L2 | 2026-11-30 | [TC-199-xsave64-movrs-prefetch-small.md](TC-199-xsave64-movrs-prefetch-small.md) |
| TC-200 | P20 前置任务：NASM {vex} 语句前缀 | L2 | 2026-12-01 | [TC-200-nasm-vex-prefix.md](TC-200-nasm-vex-prefix.md) |
| TC-201 | P20 第二十三批：AVX-VNNI VEX 族 | L2 | 2026-12-01 | [TC-201-avx-vnni-vex-family.md](TC-201-avx-vnni-vex-family.md) |
| TC-202 | P20 第二十四批：零扩展部分向量拷贝 | L2 | 2026-12-01 | [TC-202-zero-extending-partial-vector-copy.md](TC-202-zero-extending-partial-vector-copy.md) |
| TC-203 | P20 第二十五批：AVX-512 FP16 遗留非转换（第二批） | L2 | 2026-12-01 | [TC-203-avx512-fp16-nonconvert-second.md](TC-203-avx512-fp16-nonconvert-second.md) |
| TC-204 | P20 第二十六批：AVX-512 FP16 收尾补码（getmant / compare） | L2 | 2026-12-01 | [TC-204-fp16-getmant-compare.md](TC-204-fp16-getmant-compare.md) |
| TC-205 | P20 第二十七批：AVX10.2 饱和转换与 AVX-512F 无符号转换补码 | L2 | 2026-12-01 | [TC-205-avx10-2-saturating-conversions.md](TC-205-avx10-2-saturating-conversions.md) |
| TC-206 | P20 第二十八批：HINT_NOP 保留 NOP 族补口（hint_nop1～hint_nop20） | L2 | 2026-12-01 | [TC-206-hint-nop-first-half.md](TC-206-hint-nop-first-half.md) |
| TC-207 | P20 第二十九批：掩码 VMOVW 加载形式 | L2 | 2026-12-01 | [TC-207-masked-vmovw-load.md](TC-207-masked-vmovw-load.md) |
| TC-208 | P20 第三十批：x87 零操作数隐式形式 | L2 | 2026-12-01 | [TC-208-x87-implicit-zero-operand.md](TC-208-x87-implicit-zero-operand.md) |
| TC-209 | P20 第三十一批：HINT_NOP 保留 NOP 族收尾（hint_nop0 与 hint_nop44～hint_nop63） | L2 | 2026-12-01 | [TC-209-hint-nop-second-half.md](TC-209-hint-nop-second-half.md) |
| TC-210 | P20 第三十二批：XOP 编码种类地基与 TBM/LWP 指令族 | L2 | 2026-12-01 | [TC-210-xop-tbm-lwp.md](TC-210-xop-tbm-lwp.md) |
| TC-211 | 修复 bits 32/16 下 64 位通用寄存器被 VEX/XOP 形式接受 | L0 | 2026-12-01 | [TC-211-r64-mode-gate.md](TC-211-r64-mode-gate.md) |
| TC-212 | P20 第三十三批：XOP 向量族（VFRCZ/VPHADD/VPHSUB/VPROT/VPSHA/VPSHL） | L2 | 2026-12-01 | [TC-212-xop-vector-family.md](TC-212-xop-vector-family.md) |
| TC-213 | P20 第三十四批：XOP 比较族（VPCOM） | L2 | 2026-12-01 | [TC-213-xop-vpcom.md](TC-213-xop-vpcom.md) |
| TC-214 | P20 第三十五批：XOP /is4 四操作数族（VPCMOV/VPPERM/VPMAC） | L2 | 2026-12-01 | [TC-214-xop-is4.md](TC-214-xop-is4.md) |
| TC-215 | P20 第三十六批：TBM 的 BEXTR 立即数形式（XOP +id） | L2 | 2026-12-01 | [TC-215-tbm-bextr.md](TC-215-tbm-bextr.md) |
| TC-216 | P20 第三十七批：Intel Key Locker（kl/aeskle/widekl） | L2 | 2026-12-01 | [TC-216-keylocker.md](TC-216-keylocker.md) |
| TC-217 | P20 第三十八批：Intel AMX（tmm 寄存器与 7 个子族） | L2 | 2026-12-01 | [TC-217-amx.md](TC-217-amx.md) |
| TC-218 | P20 第三十九批：Intel AMX-COMPLEX 与 AMX-TF32 | L2 | 2026-12-01 | [TC-218-amx-complex-tf32.md](TC-218-amx-complex-tf32.md) |
| TC-219 | P20 第四十批：Intel AMX-AVX512（6 个助记符 / 12 个形式） | L2 | 2026-12-01 | [TC-219-amx-avx512.md](TC-219-amx-avx512.md) |
| TC-220 | ASM86 方言词法（--syntax asm86） | L2 | 2026-12-01 | [TC-220-asm86-lexer.md](TC-220-asm86-lexer.md) |
| TC-221 | ASM86（MASM 兼容）语法子集、绝对段与 ROM 映像 | L2 | 2026-12-01 | [TC-221-asm86-syntax-absolute-segments-rom-image.md](TC-221-asm86-syntax-absolute-segments-rom-image.md) |
| TC-222 | ASM86 兼容编码、分支布局与 PCBIOS 逐字节验收 | L2 | 2026-12-01 | [TC-222-asm86-compat-encoding-byte-identical.md](TC-222-asm86-compat-encoding-byte-identical.md) |
| TC-223 | ASM86 V2.0 兼容档与 1982 PCBIOS 逐字节验收 | L2 | 2026-12-01 | [TC-223-asm86-v2-compat-1982-bios.md](TC-223-asm86-v2-compat-1982-bios.md) |
| TC-224 | P20 第四十一批：AVX-512 EVEX 尾差（6 行扩宽 + 4 行新增） | L2 | 2026-12-01 | [TC-224-avx512-evex-tail.md](TC-224-avx512-evex-tail.md) |
| TC-225 | P20 第四十二批：SHA512 / SM3 / SM4 指令族 | L2 | 2026-12-01 | [TC-225-sha512-sm3-sm4.md](TC-225-sha512-sm3-sm4.md) |
| TC-226 | P20 第四十三批：Intel RAO-INT 指令族 | L2 | 2026-12-01 | [TC-226-rao-int.md](TC-226-rao-int.md) |
| TC-227 | P20 第四十四批：NASM 别名与 movsxd r32 补口 | L2 | 2026-12-01 | [TC-227-nasm-aliases.md](TC-227-nasm-aliases.md) |
| TC-228 | P20 第四十五批：空数据声明、空 org 与独立 o16/o32 前缀 | L2 | 2026-12-01 | [TC-228-empty-data-and-oprefix.md](TC-228-empty-data-and-oprefix.md) |
| TC-229 | P20 第四十六批：URDMSR/UWRMSR 与 AVX512BMM VBITREV | L2 | 2026-12-01 | [TC-229-future-isa-msr-and-bitrev.md](TC-229-future-isa-msr-and-bitrev.md) |
| TC-230 | P20 第四十七批（首批）：APX PUSH2/POP2 的 EVEX map4 四形式 | L3 | 2026-12-02 | [TC-230-apx-push2-evex-map4.md](TC-230-apx-push2-evex-map4.md) |
| TC-231 | P20 第四十七批（批次二）：APX PUSH/POP 的 REX2 两形式 | L3 | 2026-12-02 | [TC-231-apx-rex2-push-pop.md](TC-231-apx-rex2-push-pop.md) |
| TC-232 | P20 第四十七批（批次三）：APX EGPR R16–R31 接入 | L3 | 2026-12-02 | [TC-232-apx-egpr.md](TC-232-apx-egpr.md) |
| TC-233 | P20 第四十八批：movsx / movzx 的 r16 目的形式 | L2 | 2026-12-02 | [TC-233-movsx-movzx-r16.md](TC-233-movsx-movzx-r16.md) |
| TC-234 | BUG-049：APX map4 四形式补 NM（禁掩码与广播） | L1 | 2026-12-02 | [TC-234-apx-map4-nomask.md](TC-234-apx-map4-nomask.md) |
| TC-235 | APX 首批：add 的 EVEX 两操作数形式与 {evex}/{nf} 装饰符 | L2 | 2026-12-02 | [TC-235-apx-add-evex-nf.md](TC-235-apx-add-evex-nf.md) |
| TC-236 | APX 批次二：add 的三操作数 ND 形式（role=4/5 与 NOOPT） | L2 | 2026-12-02 | [TC-236-apx-add-three-operand.md](TC-236-apx-add-three-operand.md) |
| TC-237 | APX 批次三：add 的立即数形状（EVEX map4 的 ibs/iz） | L2 | 2026-12-02 | [TC-237-apx-add-immediate-shapes.md](TC-237-apx-add-immediate-shapes.md) |
| TC-238 | 会话启动上下文瘦身：status 压降、context-map、会话归档与体积门禁 | L2 | 2026-12-02 | [TC-238-context-budget-reduction.md](TC-238-context-budget-reduction.md) |
| TC-239 | P21 批次四：APX `{rex2}` 与 EGPR 自动选择 | L2 | 2026-12-02 | [TC-239-apx-rex2-egpr-auto.md](TC-239-apx-rex2-egpr-auto.md) |
| TC-240 | P21 批次五：`arith` 其余成员的 EVEX 形式与 REX2 扩面 | L2 | 2026-12-02 | [TC-240-apx-arith-batch5.md](TC-240-apx-arith-batch5.md) |
| TC-241 | P21 批次六：一元与移位整数提升的 EVEX 形式 | L2 | 2026-12-02 | [TC-241-apx-unary-shift-batch6.md](TC-241-apx-unary-shift-batch6.md) |
| TC-242 | P21 批次七：APX `mov`/`jmp`/`call` 的 REX2 扩面 | L2 | 2026-12-02 | [TC-242-apx-rex2-mov-jmp-call.md](TC-242-apx-rex2-mov-jmp-call.md) |
| TC-243 | P21 批次八：传统 `push`/`pop` 的 REX2 扩面 | L2 | 2026-12-02 | [TC-243-apx-rex2-push-pop.md](TC-243-apx-rex2-push-pop.md) |
| TC-244 | P21 批次九：REX2 的 M0=1 0F 映射与 test/imul/mul/div/idiv、mov cr/dr 扩面 | L2 | 2026-12-02 | [TC-244-apx-rex2-0f-map.md](TC-244-apx-rex2-0f-map.md) |
| TC-245 | P21 批次十：传统一元与移位指令的 REX2 扩面 | L2 | 2026-12-02 | [TC-245-apx-rex2-unary-shift.md](TC-245-apx-rex2-unary-shift.md) |
| TC-246 | P21 批次十一：EGPR 内存基址/变址与 push 立即数 | L2 | 2026-12-02 | [TC-246-apx-egpr-memory-push-imm.md](TC-246-apx-egpr-memory-push-imm.md) |
| TC-247 | P21 批次十二：lea 与 shld/shrd/bt 族的 REX2 扩面 | L2 | 2026-12-02 | [TC-247-apx-lea-bt-shift-rex2.md](TC-247-apx-lea-bt-shift-rex2.md) |
| TC-248 | P21 批次十三：push/pop 段寄存器（fs/gs）的 REX2 支持 | L2 | 2026-12-02 | [TC-248-apx-rex2-segment-push-pop.md](TC-248-apx-rex2-segment-push-pop.md) |
| TC-249 | P21 批次十四：32 位 EGPR 地址（r16d–r31d 与 0x67） | L2 | 2026-12-02 | [TC-249-apx-egpr-32bit-address.md](TC-249-apx-egpr-32bit-address.md) |
| TC-250 | P21 批次十五：8/16 位 EGPR 名字（r16w–r31w、r16b–r31b） | L2 | 2026-12-02 | [TC-250-apx-egpr-8bit-16bit-names.md](TC-250-apx-egpr-8bit-16bit-names.md) |
| TC-251 | P21 批次十六：bt 族没有 EVEX/NF 形状（关闭留白） | L2 | 2026-12-02 | [TC-251-apx-bt-no-evex-nf.md](TC-251-apx-bt-no-evex-nf.md) |
| TC-252 | P20 批次：指令覆盖审计剩余 10 条候选定性 | L1 | 2026-12-02 | [TC-252-nasm-audit-candidates-triage.md](TC-252-nasm-audit-candidates-triage.md) |
| TC-253 | P21 批次十七：`{rex2}` 与 `{vex}`/`{evex}`/`{nf}` 冲突诊断收口 | L2 | 2026-12-02 | [TC-253-apx-rex2-vex-conflict.md](TC-253-apx-rex2-vex-conflict.md) |
| TC-254 | `vcmpeq_oq*` 的 k 目标形式（关闭 ADR-0118 D3 接受缺口） | L2 | 2026-12-02 | [TC-254-vcmp-eq-oq-k-target.md](TC-254-vcmp-eq-oq-k-target.md) |
| TC-255 | 标量 `vgetexpss`/`vgetexpsd` 改为 SDM 的三操作数 NDS | L2 | 2026-12-02 | [TC-255-vgetexp-scalar-nds.md](TC-255-vgetexp-scalar-nds.md) |
| TC-256 | 标量 `vreduce*`/`vrndscale*` 改为三操作数 NDS，并收口标量 `vgetmant*`/`vgetexpsh` 的省略中位 | L2 | 2026-12-02 | [TC-256-scalar-reduce-rndscale-nds.md](TC-256-scalar-reduce-rndscale-nds.md) |
| TC-257 | 补齐 VPCLMULQDQ 的 EVEX 128/256 位形式 | L2 | 2026-12-02 | [TC-257-vpclmulqdq-evex-128-256.md](TC-257-vpclmulqdq-evex-128-256.md) |
| TC-258 | 反汇编对 EVEX 128/256 位强制形式输出 {evex} | L2 | 2026-12-02 | [TC-258-disasm-evex-short-forced.md](TC-258-disasm-evex-short-forced.md) |
| TC-259 | APX 条件比较/测试 ccmp/ctest（map4 SCC） | L2 | 2026-12-02 | [TC-259-apx-ccmp-ctest.md](TC-259-apx-ccmp-ctest.md) |
| TC-260 | 拆分 lang_asm.c 为职责单一的模块 | L1 | 2026-12-02 | [TC-260-lang-asm-module-split.md](TC-260-lang-asm-module-split.md) |
| TC-261 | 拆分 preproc.c 为职责单一的模块 | L1 | 2026-12-02 | [TC-261-preproc-module-split.md](TC-261-preproc-module-split.md) |
| TC-262 | 按输出格式拆分 lang_obj.c | L1 | 2026-12-02 | [TC-262-lang-obj-module-split.md](TC-262-lang-obj-module-split.md) |
| TC-263 | 按解码/渲染拆分 lang_disasm.c | L1 | 2026-12-02 | [TC-263-lang-disasm-module-split.md](TC-263-lang-disasm-module-split.md) |
| TC-264 | 按值/表达式/宏/语句拆分 lang_exec.c | L1 | 2026-12-02 | [TC-264-lang-exec-module-split.md](TC-264-lang-exec-module-split.md) |
| TC-265 | 拆解 cli.c 的巨型 cli_main | L1 | 2026-12-02 | [TC-265-cli-decompose.md](TC-265-cli-decompose.md) |
| TC-266 | 抽取 config/theme 共享的扁平 JSONC 扫描器 | L1 | 2026-12-02 | [TC-266-jsonc-shared-scanner.md](TC-266-jsonc-shared-scanner.md) |
| TC-267 | 统一三份内存分配器为一份实现 | L1 | 2026-12-02 | [TC-267-shared-allocator.md](TC-267-shared-allocator.md) |
| TC-268 | 合并 quote.c 与 lineedit.c 的 UTF-8 编码器 | L1 | 2026-12-02 | [TC-268-utf8-encode-merge.md](TC-268-utf8-encode-merge.md) |
| TC-269 | 把 lang_asm_parse.c 的内存寻址解析拆成独立编译单元 | L1 | 2026-12-02 | [TC-269-lang-asm-mem-split.md](TC-269-lang-asm-mem-split.md) |
| TC-270 | 把 preproc_string.c 的预处理器函数族拆成独立编译单元 | L1 | 2026-12-02 | [TC-270-preproc-func-split.md](TC-270-preproc-func-split.md) |
| TC-271 | 把 lineedit.c 的按键解析与平台层拆成独立编译单元 | L1 | 2026-12-02 | [TC-271-lineedit-input-split.md](TC-271-lineedit-input-split.md) |
| TC-272 | 把 lang_asm_encode.c 的内存编码与地址前缀拆成独立编译单元 | L1 | 2026-12-02 | [TC-272-encode-mem-split.md](TC-272-encode-mem-split.md) |
| TC-273 | NASM 方言未实现助记符不再静默输出 0 字节 | L1 | 2026-12-02 | [TC-273-nasm-silent-mnemonic-swallow.md](TC-273-nasm-silent-mnemonic-swallow.md) |
| TC-274 | 补齐 x87 无操作数、MOVNTPS/PD 与 VEX 化的旧 SSE | L1 | 2026-12-02 | [TC-274-standard-x87-sse-vex-gaps.md](TC-274-standard-x87-sse-vex-gaps.md) |
| TC-275 | 补齐 AVX-512 通用族（VPCMP/VPTEST/VPERM/BLEND/最值/广播） | L2 | 2026-12-02 | [TC-275-avx512-general-gaps.md](TC-275-avx512-general-gaps.md) |
| TC-276 | 补齐 FP16/4FMAPS/4VNNIW、AMX 转置/复数与 APX JMPABS | L2 | 2026-12-02 | [TC-276-fp16-amx-apx-gaps.md](TC-276-fp16-amx-apx-gaps.md) |
| TC-277 | 系统/虚拟化/厂商扩展：先定支持范围再补码 | L2 | 2026-12-02 | [TC-277-system-vendor-scope.md](TC-277-system-vendor-scope.md) |
| TC-278 | 补齐 FMA 置换别名与杂项别名 | L1 | 2026-12-02 | [TC-278-fma-and-misc-aliases.md](TC-278-fma-and-misc-aliases.md) |
| TC-279 | 实现 DT/DO/DY/DZ 与 REST/RESO/RESY/RESZ | L2 | 2026-12-02 | [TC-279-wide-data-directives.md](TC-279-wide-data-directives.md) |
| TC-280 | 实现 AMD FMA4 无数字助记符（VEX /is4） | L2 | 2026-12-03 | [TC-280-fma4-nondigit-mnemonics.md](TC-280-fma4-nondigit-mnemonics.md) |
| TC-281 | 实现 DT/DO 的 80/128 位浮点初值 | L2 | 2026-12-03 | [TC-281-wide-float-initializers.md](TC-281-wide-float-initializers.md) |
| TC-282 | 补齐普查残余的 VEX blend/is4、3DNow、x87 与 AVX512BMM | L1 | 2026-12-03 | [TC-282-census-residual-blend-3dnow-bmm.md](TC-282-census-residual-blend-3dnow-bmm.md) |
| TC-283 | 形式级缺口审计（NASM 每个操作数签名 vs tatum） | L1 | 2026-12-03 | [TC-283-form-level-gap-audit.md](TC-283-form-level-gap-audit.md) |
| TC-284 | 补齐 SSSE3/SSE2 指令的 MMX 形式 | L1 | 2026-12-03 | [TC-284-mmx-forms.md](TC-284-mmx-forms.md) |
| TC-285 | 补 x87 显式操作数与 XOP 省略源形式 | L1 | 2026-12-03 | [TC-285-x87-explicit-operands.md](TC-285-x87-explicit-operands.md) |
| TC-286 | 补 AVX2 VEX 变量移位与修正 VEX 源内存宽度 | L1 | 2026-12-03 | [TC-286-avx2-vex-forms.md](TC-286-avx2-vex-forms.md) |
| TC-287 | 补 AVX-512 残余形式（变量移位/SM4/vcmpph/宽度前缀） | L1 | 2026-12-03 | [TC-287-avx512-residual-forms.md](TC-287-avx512-residual-forms.md) |
| TC-288 | 剩余 reject 收口（XOP 长形式/VEX-256/标量三操作数/32 位系统） | L1 | 2026-12-03 | [TC-288-remaining-rejects.md](TC-288-remaining-rejects.md) |
| TC-289 | 外部工具缺陷台账移入 docs/external-tools | L3 | 2026-12-03 | [TC-289-external-tool-bug-log.md](TC-289-external-tool-bug-log.md) |
| TC-290 | 补 7 条形式审计残留缺口（APX ND 别名 + MSR imm32） | L2 | 2026-12-03 | [TC-290-form-audit-seven-forms.md](TC-290-form-audit-seven-forms.md) |
| TC-291 | 补 24 条显式写出隐式操作数的形式（blendv/mwait 族） | L2 | 2026-12-03 | [TC-291-explicit-implicit-operands.md](TC-291-explicit-implicit-operands.md) |
| TC-292 | 修复 Linux 严格 C11 下被 Windows 遮蔽的跨平台缺陷 | L0 | 2026-12-05 | [TC-292-linux-strict-c11-fileno.md](TC-292-linux-strict-c11-fileno.md) |
| TC-293 | 修正 Key Locker 宽形式范围陈述并登记方括号伪指令 | L3 | 2026-12-10 | [TC-293-doc-scope-corrections.md](TC-293-doc-scope-corrections.md) |
| TC-294 | 在 --syntax=nasm 下支持 7 个映射型方括号伪指令 | L2 | 2026-12-10 | [TC-294-bracket-directives.md](TC-294-bracket-directives.md) |
| TC-295 | 修正 roadmap 中 P18 的过时状态 | L0 | 2026-12-10 | [TC-295-roadmap-p18-status.md](TC-295-roadmap-p18-status.md) |
| TC-296 | 修正 roadmap 中 P19/P20 的过时状态 | L0 | 2026-12-10 | [TC-296-roadmap-p19-p20-status.md](TC-296-roadmap-p19-p20-status.md) |
| TC-297 | 在 --syntax=nasm 下支持 [absolute] 绝对空间 | L2 | 2026-12-10 | [TC-297-absolute-space.md](TC-297-absolute-space.md) |
| TC-298 | 在 --syntax=nasm 下支持 [list] 清单开关 | L2 | 2026-12-10 | [TC-298-bracket-list.md](TC-298-bracket-list.md) |
| TC-299 | 在 --syntax=nasm 下支持 [warning] 警告开关 | L2 | 2026-12-10 | [TC-299-bracket-warning.md](TC-299-bracket-warning.md) |
| TC-300 | 在 --syntax=nasm 下支持 [map] 映射文件 | L2 | 2026-12-10 | [TC-300-bracket-map.md](TC-300-bracket-map.md) |
| TC-301 | 实现 NASM -O0/-O1 的三档编码择优 | L2 | 2026-12-10 | [TC-301-opt-levels.md](TC-301-opt-levels.md) |
| TC-302 | 补 push imm 的显式操作数尺寸（word/dword/qword） | L2 | 2026-12-10 | [TC-302-push-imm-operand-size.md](TC-302-push-imm-operand-size.md) |
| TC-303 | push imm 的操作数尺寸表达与反汇编往返 | L2 | 2026-12-10 | [TC-303-push-imm-size-roundtrip.md](TC-303-push-imm-size-roundtrip.md) |
| TC-304 | 网页演示器无头冒烟接入 CTest | L1 | 2026-12-10 | [TC-304-web-demo-smoke.md](TC-304-web-demo-smoke.md) |
| TC-305 | 最低 CMake 版本改为 3.21，CMakePresets 改为 schema 版本 3 | L2 | 2026-12-10 | [TC-305-cmake-minimum-321.md](TC-305-cmake-minimum-321.md) |
| TC-306 | --syntax masm 基础兼容批 | L2 | 2026-12-10 | [TC-306-masm-syntax-dialect.md](TC-306-masm-syntax-dialect.md) |
| TC-307 | --syntax masm 简化段模型（tiny/small） | L2 | 2026-12-10 | [TC-307-masm-simplified-segments.md](TC-307-masm-simplified-segments.md) |
| TC-308 | tatum-link 首批：Windows PE32+ 链接器 | L3 | 2026-12-10 | [TC-308-tatum-link-pe64.md](TC-308-tatum-link-pe64.md) |
| TC-309 | tatum-link 第 2 阶段：ELF64 静态与 glibc 动态链接 | L2 | 2026-12-10 | [TC-309-tatum-link-elf64.md](TC-309-tatum-link-elf64.md) |
| TC-310 | tatum-link 第 3 阶段：Mach-O 64 静态与 libSystem 动态链接 | L2 | 2026-12-10 | [TC-310-tatum-link-macho64.md](TC-310-tatum-link-macho64.md) |
| TC-311 | tatum-link 第 4 阶段：PE32 / ELF32 / Mach-O 32 链接 | L2 | 2026-12-10 | [TC-311-tatum-link-32bit.md](TC-311-tatum-link-32bit.md) |
| TC-312 | 16 位 OMF 目标文件与 DOS MZ/COM 链接 | L2 | 2026-12-11 | [TC-312-omf-dos-link.md](TC-312-omf-dos-link.md) |
| TC-313 | 16 位 OMF 组（GRPDEF / DGROUP） | L2 | 2026-12-11 | [TC-313-omf-group.md](TC-313-omf-group.md) |
| TC-314 | 16 位 OMF 组自动重排 | L2 | 2026-12-11 | [TC-314-omf-group-reorder.md](TC-314-omf-group-reorder.md) |
| TC-315 | 16 位 OMF COMDEF 公共符号 | L2 | 2026-12-11 | [TC-315-omf-common.md](TC-315-omf-common.md) |
| TC-316 | 16 位 OMF 唯一组时公共符号并入组 | L2 | 2026-12-11 | [TC-316-omf-common-group.md](TC-316-omf-common-group.md) |
| TC-317 | 16 位 OMF LIDATA 读写 | L2 | 2026-12-11 | [TC-317-omf-lidata.md](TC-317-omf-lidata.md) |
| TC-318 | 16 位 OMF Microsoft Library 按需拉取 | L2 | 2026-12-11 | [TC-318-omf-lib.md](TC-318-omf-lib.md) |
| TC-319 | 32 位 OMF 目标文件写出（writer 批次） | L2 | 2026-12-11 | [TC-319-omf32-writer.md](TC-319-omf32-writer.md) |
| TC-320 | 32 位 OMF 读入与 PE32 链接 | L2 | 2026-12-11 | [TC-320-omf32-link.md](TC-320-omf32-link.md) |
| TC-321 | OMF 归档工具 tatum-ar | L2 | 2026-12-11 | [TC-321-ar-archive-writer.md](TC-321-ar-archive-writer.md) |
| TC-322 | tatum-ar 增量操作（r 合并 / d 删除） | L2 | 2026-12-11 | [TC-322-ar-incremental.md](TC-322-ar-incremental.md) |
| TC-323 | 宪章能力表现状校准与反汇编非目标修正 | L3 | 2026-12-11 | [TC-323-charter-calibration.md](TC-323-charter-calibration.md) |
| TC-324 | OMF 远指针重定位 LOC=11 / LOC=3 | L2 | 2026-12-11 | [TC-324-omf-far-pointers.md](TC-324-omf-far-pointers.md) |
| TC-325 | OMF 32 位段基址重定位 LOC=13 | L2 | 2026-12-11 | [TC-325-omf-seg32-loc13.md](TC-325-omf-seg32-loc13.md) |
| TC-326 | MASM 诊断归口：.FARDATA? 与语句头保留字 | L1 | 2026-12-11 | [TC-326-masm-diagnosis-routing.md](TC-326-masm-diagnosis-routing.md) |
| TC-327 | MASM 可重定义等价与匿名标号 | L2 | 2026-12-11 | [TC-327-masm-equate-anon-labels.md](TC-327-masm-equate-anon-labels.md) |
| TC-328 | MASM 预处理器（宏、条件汇编、重复块、文本等价） | L2 | 2026-12-11 | [TC-328-masm-preprocessor.md](TC-328-masm-preprocessor.md) |
| TC-329 | MASM 嵌套 DUP（`n DUP(m DUP(...))`） | L2 | 2026-12-11 | [TC-329-masm-nested-dup.md](TC-329-masm-nested-dup.md) |
| TC-330 | MASM DF/DT/DO/DY/DZ 宽度与浮点字面量 | L2 | 2026-12-11 | [TC-330-masm-wide-data-float.md](TC-330-masm-wide-data-float.md) |
| TC-331 | MASM STRUCT/STRUC/UNION/RECORD/TYPEDEF 类型与结构 | L2 | 2026-12-11 | [TC-331-masm-struct-union-record-typedef.md](TC-331-masm-struct-union-record-typedef.md) |
| TC-332 | MASM COMM 公共变量（未初始化存储） | L2 | 2026-12-12 | [TC-332-masm-common.md](TC-332-masm-common.md) |
| TC-333 | 文档门禁扩展到全子目录与自述一致性 | L2 | 2026-12-12 | [TC-333-check-docs-full-coverage.md](TC-333-check-docs-full-coverage.md) |
| TC-334 | 依据层归一与增补文档分组 | L3 | 2026-12-12 | [TC-334-evidence-layer-unification.md](TC-334-evidence-layer-unification.md) |
| TC-335 | 文档状态语义补齐与 ADR 索引分层 | L3 | 2026-12-12 | [TC-335-doc-status-semantics.md](TC-335-doc-status-semantics.md) |
| TC-336 | 移除基线文档编号并迁移引用 | L3 | 2026-12-12 | [TC-336-doc-rename.md](TC-336-doc-rename.md) |
| TC-337 | 文档中心侧栏与导航重构 | L2 | 2026-12-12 | [TC-337-docs-center-refactor.md](TC-337-docs-center-refactor.md) |
| TC-338 | Track clang-format baseline and generate the .ai indexes | L2 | 2026-12-13 | [TC-338-format-gate-and-ai-indexes.md](TC-338-format-gate-and-ai-indexes.md) |
| TC-340 | Translate ADR 0020-0029 to English | L1 | 2026-12-13 | [TC-340-adr-batch-3.md](TC-340-adr-batch-3.md) |
| TC-341 | Translate ADR 0030-0039 to English | L1 | 2026-12-13 | [TC-341-adr-batch-4.md](TC-341-adr-batch-4.md) |
| TC-342 | Translate ADR 0040-0049 to English | L1 | 2026-12-13 | [TC-342-adr-batch-5.md](TC-342-adr-batch-5.md) |
| TC-343 | Translate ADR 0050-0059 to English | L1 | 2026-12-13 | [TC-343-adr-batch-6.md](TC-343-adr-batch-6.md) |
| TC-344 | Translate ADR 0060-0069 to English | L1 | 2026-12-13 | [TC-344-adr-batch-7.md](TC-344-adr-batch-7.md) |
| TC-345 | Translate ADR 0070-0079 to English | L1 | 2026-12-13 | [TC-345-adr-batch-8.md](TC-345-adr-batch-8.md) |
| TC-346 | Translate ADR 0080-0089 to English | L1 | 2026-12-13 | [TC-346-adr-batch-9.md](TC-346-adr-batch-9.md) |
| TC-347 | Translate ADR 0090-0099 to English | L1 | 2026-12-13 | [TC-347-adr-batch-10.md](TC-347-adr-batch-10.md) |
| TC-348 | Translate ADR 0100-0109 to English | L1 | 2026-12-13 | [TC-348-adr-batch-11.md](TC-348-adr-batch-11.md) |
| TC-349 | Translate ADR 0110-0119 to English | L1 | 2026-12-13 | [TC-349-adr-batch-12.md](TC-349-adr-batch-12.md) |
| TC-350 | Translate ADR 0120-0129 to English | L1 | 2026-12-13 | [TC-350-adr-batch-13.md](TC-350-adr-batch-13.md) |
| TC-351 | Translate ADR 0130-0139 to English | L1 | 2026-12-14 | [TC-351-adr-batch-14.md](TC-351-adr-batch-14.md) |
| TC-352 | ADR English translation batch 15 (0140-0149) | L1 | 2026-12-14 | [TC-352-adr-batch-15.md](TC-352-adr-batch-15.md) |
| TC-353 | ADR English translation batch 16 (0150-0159) | L1 | 2026-12-14 | [TC-353-adr-batch-16.md](TC-353-adr-batch-16.md) |
| TC-354 | ADR English translation batch 17 (0160-0169) | L1 | 2026-12-14 | [TC-354-adr-batch-17.md](TC-354-adr-batch-17.md) |
| TC-355 | ADR English translation batch 18 (0170-0179) | L1 | 2026-12-14 | [TC-355-adr-batch-18.md](TC-355-adr-batch-18.md) |
| TC-356 | ADR English translation batch 19 (0180-0189) | L1 | 2026-12-14 | [TC-356-adr-batch-19.md](TC-356-adr-batch-19.md) |
| TC-357 | ADR English translation batch 20 (0190-0199) | L1 | 2026-12-14 | [TC-357-adr-batch-20.md](TC-357-adr-batch-20.md) |
| TC-358 | ADR English translation batch 21 (0200-0209) | L1 | 2026-12-14 | [TC-358-adr-batch-21.md](TC-358-adr-batch-21.md) |
| TC-359 | ADR English translation batch 22 (0210-0219) | L1 | 2026-12-15 | [TC-359-adr-batch-22.md](TC-359-adr-batch-22.md) |
| TC-360 | ADR English translation batch 23 (0220-0229) | L1 | 2026-12-15 | [TC-360-adr-batch-23.md](TC-360-adr-batch-23.md) |
| TC-361 | ADR English translation batch 24 (0230-0233, 0235) | L1 | 2026-12-15 | [TC-361-adr-batch-24.md](TC-361-adr-batch-24.md) |
| TC-362 | ADR English translation batch 25 (0068, 0127) and program closure | L1 | 2026-12-15 | [TC-362-adr-batch-25.md](TC-362-adr-batch-25.md) |
| TC-363 | Restore Chinese titles in the zh-Hans ADR index | L1 | 2026-12-15 | [TC-363-zh-index-titles.md](TC-363-zh-index-titles.md) |
| TC-364 | MASM B5 procedure model (PROC params, LOCAL, USES, PROTO, INVOKE) | L2 | 2026-12-15 | [TC-364-masm-b5-proc-model.md](TC-364-masm-b5-proc-model.md) |
| TC-365 | MASM B6 segment models, startup directives, and object output | L3 | 2026-12-15 | [TC-365-masm-b6-segments-and-objects.md](TC-365-masm-b6-segments-and-objects.md) |
| TC-366 | MASM Stage 4 HLL control flow, OPTION switches, and ML64 SEH | L2 | 2026-12-15 | [TC-366-masm-hll-option-seh.md](TC-366-masm-hll-option-seh.md) |
| TC-367 | MASM CLI object-format gate and typed data directives | L2 | 2026-12-15 | [TC-367-masm-cli-and-typed-data.md](TC-367-masm-cli-and-typed-data.md) |
| TC-368 | Fix COFF64 REL32_1..5 for trailing immediates and MASM win64 bare-symbol RIP-relative | L0 | 2026-12-15 | [TC-368-coff64-rel32n-and-masm-lea-rip.md](TC-368-coff64-rel32n-and-masm-lea-rip.md) |
| TC-369 | Fix use-after-free in resolve_dll() when -L matches <dir>/<name>.dll | L0 | 2026-12-15 | [TC-369-link-resolve-dll-uaf.md](TC-369-link-resolve-dll-uaf.md) |
| TC-370 | Regenerate docs/diagnostics.md and update obsolete .model compact rejection test | L0 | 2026-12-15 | [TC-370-sync-diag-docs-and-model-test.md](TC-370-sync-diag-docs-and-model-test.md) |
| TC-371 | P23-M2 audit and fix bare -l <name>.dll search in PE/COFF linking | L0 | 2026-12-15 | [TC-371-link-dll-suffix-and-import-audit.md](TC-371-link-dll-suffix-and-import-audit.md) |
| TC-372 | P23-M3 emit PE32+ Exception Directory for .pdata/.xdata SEH and fix SECTION reloc | L0 | 2026-12-15 | [TC-372-pe64-exception-dir-and-seh.md](TC-372-pe64-exception-dir-and-seh.md) |
| TC-373 | P23-M4 regression unit test, test-cases doc sync, and close Phase P23 | L0 | 2026-12-15 | [TC-373-p23-m4-regression-and-closeout.md](TC-373-p23-m4-regression-and-closeout.md) |
| TC-374 | P24-M5 COFF .lib static archives and import libraries (tatum-link & tatum-ar) | L2 | 2026-12-15 | [TC-374-coff-archive-and-import-lib.md](TC-374-coff-archive-and-import-lib.md) |
| TC-375 | Replace CRT tmpfile() with tatum_tmpfile() using GetTempPathA on Windows | L0 | 2026-12-15 | [TC-375-win32-tatum-tmpfile.md](TC-375-win32-tatum-tmpfile.md) |
| TC-376 | P24-M6 COFF64 COMDAT selection and large-frame SEH unwind codes | L1 | 2026-12-15 | [TC-376-coff64-comdat-and-large-seh.md](TC-376-coff64-comdat-and-large-seh.md) |
| TC-377 | P24-M8 rom8086 16-bit regression and Phase P24 Windows close-out | L0 | 2026-12-15 | [TC-377-p24-m8-rom8086-closeout.md](TC-377-p24-m8-rom8086-closeout.md) |
| TC-378 | Add iretw, iretd, and iretq instruction forms to insns.dat | L1 | 2026-12-16 | [TC-378-iretq-iretd-iretw.md](TC-378-iretq-iretd-iretw.md) |
| TC-379 | Complete MASM typed-PTR member access (type PTR mem).field | L2 | 2026-12-17 | [TC-379-masm-typed-ptr-member.md](TC-379-masm-typed-ptr-member.md) |
| TC-380 | P25-M3 linker stress & edge-case coverage (L0) | L0 | 2026-12-17 | [TC-380-p25-m3-linker-stress-coverage.md](TC-380-p25-m3-linker-stress-coverage.md) |
| TC-381 | P25-M1 downstream regression & docs site sync (L0) | L0 | 2026-12-17 | [TC-381-p25-m1-downstream-regression-site-sync.md](TC-381-p25-m1-downstream-regression-site-sync.md) |
| TC-382 | Bare-metal ELF kernel linking — address overflow guard and `--lma-base` VMA/LMA split | L2 | 2026-12-17 | [TC-382-baremetal-elf-kernel-linking.md](TC-382-baremetal-elf-kernel-linking.md) |
| TC-383 | Reply to matum iretq inbox request and sync stale status/doc numbers | L0 | 2026-12-17 | [TC-383-iretq-inbox-reply-and-status-sync.md](TC-383-iretq-inbox-reply-and-status-sync.md) |
| TC-384 | P27-M1a: lang frontend `#include`, multi-file source attribution, and `-M` dependency output | L2 | 2026-12-17 | [TC-384-p27-m1a-lang-include.md](TC-384-p27-m1a-lang-include.md) |
| TC-385 | P27-M1b: lang `#import` isolated compile-time namespaces, `::` scope token, and declaration-only guardrail | L2 | 2026-12-17 | [TC-385-p27-m1b-lang-import.md](TC-385-p27-m1b-lang-import.md) |
| TC-386 | P27-M2: lang `#macro` expansion-chain pool and traceback propagation into asm diagnostics, listings, and `-g` line tables | L2 | 2026-12-17 | [TC-386-p27-m2-lang-macro-expansion-chain.md](TC-386-p27-m2-lang-macro-expansion-chain.md) |
| TC-387 | P27-M3: lang operand parameter categories (`reg`/`mem`/`imm`) and compile-time predicates (`is_reg`/`is_mem`/`is_imm`) | L2 | 2026-12-17 | [TC-387-p27-m3-lang-operand-categories-and-predicates.md](TC-387-p27-m3-lang-operand-categories-and-predicates.md) |
| TC-388 | P27-M5 infrastructure optimizations — single-definition tables, in-memory SBuf preproc→lang pipeline, expansion statement cap | L1 | 2026-12-17 | [TC-388-p27-m5-infrastructure-optimizations.md](TC-388-p27-m5-infrastructure-optimizations.md) |
| TC-389 | P27-M4 closure — `#ident(...)` hygienic identifier synthesis not included (decision-only ADR) | L2 | 2026-12-17 | [TC-389-p27-m4-ident-not-included.md](TC-389-p27-m4-ident-not-included.md) |
| TC-390 | P28-M1 — register `sysretq` and audit 64-bit FPU/XSAVE context instructions | L1 | 2026-12-17 | [TC-390-p28-m1-sysretq-64bit-context.md](TC-390-p28-m1-sysretq-64bit-context.md) |
| TC-391 | P28-M2 — linker-synthesized boundary symbols in static ELF and PE output | L2 | 2026-12-17 | [TC-391-p28-m2-linker-boundary-symbols.md](TC-391-p28-m2-linker-boundary-symbols.md) |
| TC-392 | P28-M3 — tatum-link flat binary output and light section ordering | L2 | 2026-12-17 | [TC-392-p28-m3-flat-binary-section-order.md](TC-392-p28-m3-flat-binary-section-order.md) |
| TC-393 | P28-M4 — tatum-link ELF64 .symtab/.strtab emission and DWARF .debug_* passthrough | L2 | 2026-12-17 | [TC-393-p28-m4-elf64-symtab-dwarf.md](TC-393-p28-m4-elf64-symtab-dwarf.md) |
| TC-394 | P28-M5 — ELF64 .a static archives in tatum-ar and on-demand pulling in tatum-link | L2 | 2026-12-18 | [TC-394-p28-m5-elf64-static-archives.md](TC-394-p28-m5-elf64-static-archives.md) |
| TC-395 | P29-M1 — cross-repo reconciliation and completion receipts (matum T-19e and the T-20–T-22 toolchain matrix) | L0 | 2026-12-18 | [TC-395-p29-m1-cross-repo-reconciliation-receipts.md](TC-395-p29-m1-cross-repo-reconciliation-receipts.md) |
| TC-396 | P29-M2 — downstream consumption regression guard (one consolidated bare-metal link fixture) | L1 | 2026-12-18 | [TC-396-p29-m2-downstream-consumption-regression-guard.md](TC-396-p29-m2-downstream-consumption-regression-guard.md) |
| TC-397 | P29-M3 — toolchain-gap intake & standby batch protocol close-out (L0, docs only) | L0 | 2026-12-18 | [TC-397-p29-m3-gap-intake-standby-protocol.md](TC-397-p29-m3-gap-intake-standby-protocol.md) |
| TC-398 | Introduce the `o64` prefix statement and retire the `sysretq` alias | L2 | 2026-12-18 | [TC-398-o64-prefix-and-sysretq-retire.md](TC-398-o64-prefix-and-sysretq-retire.md) |
| TC-399 | Stabilize web_demo_smoke under parallel CTest | L0 | 2026-12-18 | [TC-399-web-demo-smoke-ctest-stability.md](TC-399-web-demo-smoke-ctest-stability.md) |
| TC-400 | Add Tier A assembly-time operand and target introspection builtins | L2 | 2026-12-19 | [TC-400-assembly-time-operand-and-target-introspection.md](TC-400-assembly-time-operand-and-target-introspection.md) |
| TC-401 | Add Tier B/C introspection and zero-byte layout assertions | L2 | 2026-12-19 | [TC-401-assembly-time-layout-introspection-and-static-assert.md](TC-401-assembly-time-layout-introspection-and-static-assert.md) |
| TC-402 | Emit opt-in label-range metadata sections and boundary symbols | L2 | 2026-12-19 | [TC-402-runtime-introspection-metadata-sections.md](TC-402-runtime-introspection-metadata-sections.md) |
| TC-403 | Return operand widths in bits from op_size | L2 | 2026-12-19 | [TC-403-op-size-bits.md](TC-403-op-size-bits.md) |
| TC-404 | Add `reflect` to the `%ifdirective` assembly-directive table | L1 | 2026-12-19 | [TC-404-ifdirective-reflect-sync.md](TC-404-ifdirective-reflect-sync.md) |
| TC-405 | Add lang-only documentation comments and --emit-doc | L2 | 2026-12-20 | [TC-405-lang-doc-comments.md](TC-405-lang-doc-comments.md) |
| TC-406 | Align test_console with the ADR-0252 console contract | L0 | 2026-12-20 | [TC-406-lang-console-test.md](TC-406-lang-console-test.md) |
| TC-407 | Extend lang-frontend introspection with symbol metadata, mnemonic/segment-register queries, __CPU__ and section attributes | L2 | 2026-12-20 | [TC-407-lang-introspection-symbol-meta-and-section-attrs.md](TC-407-lang-introspection-symbol-meta-and-section-attrs.md) |
| TC-408 | Close FR-104 and record the remaining tatum-link boundary items as non-goals | L2 | 2026-12-21 | [TC-408-fr104-linker-scope-closeout.md](TC-408-fr104-linker-scope-closeout.md) |
| TC-409 | Split the output/CLI and three-frontend contract out of syntax-v0.1 into design-frontends.md | L2 | 2026-12-21 | [TC-409-frontends-doc-split.md](TC-409-frontends-doc-split.md) |
| TC-410 | Standardize source extensions on .asm/.ttm and warn on .ttm with a NASM/MASM dialect | L2 | 2026-12-22 | [TC-410-file-extension-asm-ttm.md](TC-410-file-extension-asm-ttm.md) |
| TC-411 | Unify CLI around --syntax dialects, remove --frontend/-a/--assemble, add native -D/-E/--no-preprocess | L2 | 2026-12-23 | [TC-411-unify-cli-dialects.md](TC-411-unify-cli-dialects.md) |
| TC-412 | Auto-configure cross-platform git hooks via CMake, bootstrap script, and CI parity | L1 | 2026-12-23 | [TC-412-auto-configure-git-hooks.md](TC-412-auto-configure-git-hooks.md) |
| TC-413 | Fix MASM 32/64-bit indirect register call/jmp misparsed as AS012 (BUG-061) | L0 | 2026-12-23 | [TC-413-masm-indirect-branch-reg.md](TC-413-masm-indirect-branch-reg.md) |
| TC-414 | Fix MASM 64-bit unary NOT truncation (BUG-062) and PROC/LOCAL/USES frame generation (BUG-063) | L0 | 2026-12-23 | [TC-414-masm-64bit-not-and-proc-frame.md](TC-414-masm-64bit-not-and-proc-frame.md) |
| TC-415 | Unify cross-platform Ninja CMake presets and flat bin/ output | L1 | 2026-12-23 | [TC-415-unify-cmake-presets.md](TC-415-unify-cmake-presets.md) |
| TC-416 | Implement `tatum-nm` Phase 1 — ELF64/ELF32 object symbol-table listing | L3 | 2026-12-24 | [TC-416-tatum-nm-elf-symbols.md](TC-416-tatum-nm-elf-symbols.md) |
| TC-417 | Align architecture documentation with the code and add a zh-Hans mirror version gate | L1 | 2026-12-24 | [TC-417-align-docs-and-gates.md](TC-417-align-docs-and-gates.md) |
| TC-418 | Unify the 16-bit and 64-bit instruction interpreters in src/exec.c into one width-parameterised core | L1 | 2026-12-24 | [TC-418-unify-exec-interpreter.md](TC-418-unify-exec-interpreter.md) |
| TC-419 | Extract the register and mnemonic vocabulary into a leaf module so theme and lang_exec stop depending on lang_asm | L1 | 2026-12-24 | [TC-419-extract-lang-vocab-module.md](TC-419-extract-lang-vocab-module.md) |
| TC-420 | Decouple tatum-nm from the linker write path by splitting the ELF object reader | L1 | 2026-12-24 | [TC-420-decouple-tatum-nm-from-link.md](TC-420-decouple-tatum-nm-from-link.md) |
| TC-421 | Share the object-format read and write primitives between link, ar and lang_obj | L1 | 2026-12-24 | [TC-421-share-object-format-codec.md](TC-421-share-object-format-codec.md) |
| TC-422 | Split the six oversized functions that dominate review load | L1 | 2026-12-24 | [TC-422-split-hotspot-functions.md](TC-422-split-hotspot-functions.md) |
| TC-423 | Split the tatum_core build library and the two monolithic test files | L1 | 2026-12-24 | [TC-423-split-build-and-test-layout.md](TC-423-split-build-and-test-layout.md) |
| TC-424 | Add ELF archive traversal to tatum-nm | L2 | 2026-12-25 | [TC-424-nm-elf-archives.md](TC-424-nm-elf-archives.md) |
| TC-425 | Add static KEX output to tatum-link | L2 | 2026-12-25 | [TC-425-static-kex-linker.md](TC-425-static-kex-linker.md) |
| TC-426 | Add COFF object inspection to tatum-nm | L2 | 2026-12-25 | [TC-426-nm-coff-objects.md](TC-426-nm-coff-objects.md) |
| TC-427 | Pin NASM 3.02 in Linux CI to match the differential baseline | L1 | 2026-12-25 | [TC-427-ci-nasm-3-02.md](TC-427-ci-nasm-3-02.md) |
| TC-428 | Optimize dev/test workflow, doc_version.py, and parallel NASM matrices | L1 | 2026-12-26 | [TC-428-dev-test-workflow-optimization.md](TC-428-dev-test-workflow-optimization.md) |
| TC-429 | Unify developer environment sanitization, local config, and doctor.py | L1 | 2026-12-26 | [TC-429-developer-env-doctor.md](TC-429-developer-env-doctor.md) |
| TC-430 | Align tri-repo governance tooling (verify.py, notify.py, tools/*.py gates) | L1 | 2026-12-26 | [TC-430-tri-repo-governance-alignment.md](TC-430-tri-repo-governance-alignment.md) |
| TC-431 | Tri-repo governance Wave E alignment in tatum | L1 | 2026-12-26 | [TC-431-tri-repo-wave-e-alignment.md](TC-431-tri-repo-wave-e-alignment.md) |
| TC-432 | Upgrade tatum dev-test-playbook to 8-step lifecycle with Code Review and Push order | L0 | 2026-12-26 | [TC-432-8-step-playbook-and-code-review.md](TC-432-8-step-playbook-and-code-review.md) |
| TC-433 | Wave 1 controlled-doc drift alignment, snapshot slimming and red-zone ADR drafts | L0 | 2026-12-27 | [TC-433-wave1-doc-drift-and-adr-drafts.md](TC-433-wave1-doc-drift-and-adr-drafts.md) |
| TC-434 | Unify pre-commit documentation gates through verify.py --docs-only | L1 | 2026-12-27 | [TC-434-precommit-verify-docs-only.md](TC-434-precommit-verify-docs-only.md) |
| TC-435 | Share bounded COFF symbol/section Name codec in objfmt and fix divergent readers | L1 | 2026-12-27 | [TC-435-shared-coff-name-codec.md](TC-435-shared-coff-name-codec.md) |
| TC-436 | Replace linear string/mnemonic alias scans with ASCII binary search | L1 | 2026-12-27 | [TC-436-vocab-binary-lookup.md](TC-436-vocab-binary-lookup.md) |
| TC-437 | Point TATUM_NASM_INSNS at CI NASM 3.02 source so nasm_unimplemented_gen does not skip | L1 | 2026-12-27 | [TC-437-ci-nasm-insns-env.md](TC-437-ci-nasm-insns-env.md) |
| TC-438 | Multi-platform CI matrix (Windows/macOS/Linux) and scheduled sanitizer/fuzz workflow | L2 | 2026-12-27 | [TC-438-ci-multiplatform-and-sanitizers.md](TC-438-ci-multiplatform-and-sanitizers.md) |
| TC-439 | Enable native tatum incbin and record incbin binary assets in -M dependencies | L2 | 2026-12-27 | [TC-439-native-incbin-and-asset-deps.md](TC-439-native-incbin-and-asset-deps.md) |
| TC-440 | Add -MD, -MF, and -MT compile-and-emit dependency options | L2 | 2026-12-27 | [TC-440-md-mf-mt-dependencies.md](TC-440-md-mf-mt-dependencies.md) |
| TC-441 | Add tools/check_arch_docs.py architecture-doc drift gate | L1 | 2026-12-27 | [TC-441-check-arch-docs-gate.md](TC-441-check-arch-docs-gate.md) |
| TC-442 | Decouple tatum_preproc from tatum_asm by extracting top-level pipeline orchestration | L1 | 2026-12-27 | [TC-442-decouple-preproc-from-asm.md](TC-442-decouple-preproc-from-asm.md) |
| TC-443 | Split oversized functions body_substitute, enc_insn_db, and emit_insn_form along existing seams | L1 | 2026-12-27 | [TC-443-split-oversized-functions.md](TC-443-split-oversized-functions.md) |
| TC-444 | Version TatumOptions with struct_size ABI guard and grouped sub-structs (ADR-0269) | L2 | 2026-12-27 | [TC-444-tatum-options-abi-versioning.md](TC-444-tatum-options-abi-versioning.md) |
| TC-445 | ADR-0270 Slice A: COFF short-import ordinal imports and Hint propagation | - | 2026-12-27 | [TC-445-coff-ordinal-imports.md](TC-445-coff-ordinal-imports.md) |
| TC-446 | ADR-0270 Slice B: ELF32 .a static archives in tatum-ar and tatum-link | - | 2026-12-27 | [TC-446-elf32-static-archives.md](TC-446-elf32-static-archives.md) |
| TC-447 | ADR-0270 Slice C: COFF COMDAT selection rules | - | 2026-12-27 | [TC-447-coff-comdat-selection.md](TC-447-coff-comdat-selection.md) |
| TC-448 | ADR-0270 Slice D: ELF64 GOT-family relocations and .got synthesis | - | 2026-12-27 | [TC-448-elf-got-relocs.md](TC-448-elf-got-relocs.md) |
| TC-449 | Make Python scripts compatible with Python 3.9 by replacing write_text(newline=) | L0 | 2026-12-27 | [TC-449-python39-compat.md](TC-449-python39-compat.md) |
| TC-450 | Eliminate all AppleClang 11 compilation warnings across C sources and unit tests | L1 | 2026-12-27 | [TC-450-appleclang-zero-warnings.md](TC-450-appleclang-zero-warnings.md) |
| TC-451 | Align Mach-O LC_SEGMENT[_64].fileoff to maximum section alignment | L2 | 2026-12-27 | [TC-451-macho-seg-fileoff.md](TC-451-macho-seg-fileoff.md) |
| TC-452 | Emit empty LC_DYLD_INFO_ONLY in static MH_EXECUTE images for macOS dyld | L2 | 2026-12-27 | [TC-452-static-macho-dyld-info.md](TC-452-static-macho-dyld-info.md) |
| TC-453 | Resolve macOS system libraries from SDK .tbd text stubs | L2 | 2026-12-27 | [TC-453-macho-sdk-tbd-stub.md](TC-453-macho-sdk-tbd-stub.md) |
| TC-454 | Support internal dots in tatum/masm section names | L2 | 2026-12-27 | [TC-454-dotted-section-names.md](TC-454-dotted-section-names.md) |
| TC-455 | Clear ADR-0270 doc drift in design-linker.md and remove the GCC 15 warning set | L1 | 2026-12-27 | [TC-455-doc-drift-gcc15-warnings.md](TC-455-doc-drift-gcc15-warnings.md) |
| TC-456 | Wire check_arch_docs into the T0 gate and add sharded parallelism to unit_python | L1 | 2026-12-27 | [TC-456-t0-gate-and-unit-shards.md](TC-456-t0-gate-and-unit-shards.md) |
| TC-457 | Promote ADR-0256 and ADR-0261 to Accepted, supersede ADR-0244, and sync the lang specification with the delivered #ident/#sym and compile-time string features | L2 | 2026-12-27 | [TC-457-adr-promotion-and-lang-doc-sync.md](TC-457-adr-promotion-and-lang-doc-sync.md) |
| TC-458 | Deliver the native `#struct` layout directive — field offset constants, size/alignment, packing and nesting | L2 | 2026-12-28 | [TC-458-native-struct-layout-directive.md](TC-458-native-struct-layout-directive.md) |
| TC-459 | Make the 3-OS CI matrix and the sanitizer job green — UTF-8 stdout on the Windows runners and no static link in the sanitizer tree | L1 | 2026-12-28 | [TC-459-ci-green-windows-utf8-and-sanitizer-dynamic-link.md](TC-459-ci-green-windows-utf8-and-sanitizer-dynamic-link.md) |
| TC-460 | Fix the three memory-safety defects the CI sanitizer job surfaced — nobits out-of-bounds read, %undefalias use-after-free, and an over-long test fixture | L1 | 2026-12-28 | [TC-460-fix-asan-memory-safety-defects.md](TC-460-fix-asan-memory-safety-defects.md) |
| TC-461 | Sync the P30 plan document — batch outcomes, the TC-459/TC-460 card-number collision, and the real forward card numbers | L1 | 2026-12-28 | [TC-461-p30-plan-sync-and-batch-outcomes.md](TC-461-p30-plan-sync-and-batch-outcomes.md) |
| TC-462 | P30 Batch 2C - float constant expressions and COFF COMDAT declarations | L2 | 2026-12-28 | [TC-462-p30-2c-ergonomics-bundle.md](TC-462-p30-2c-ergonomics-bundle.md) |
| TC-463 | Add a declarative linker script subset and --keep-section to tatum-link | L2 | 2026-12-28 | [TC-463-p30-3a-linker-script.md](TC-463-p30-3a-linker-script.md) |
| TC-464 | P30 Batch 3B — PE ASLR / DLL exports and ELF64 PIE / -shared in tatum-link | L2 | 2026-12-28 | [TC-464-p30-3b-pie-aslr-shared.md](TC-464-p30-3b-pie-aslr-shared.md) |
| TC-465 | P30 Batch 3C — CFI unwind tables (.eh_frame) and multi-format -g debug passthrough in tatum-link | L2 | 2026-12-29 | [TC-465-p30-3c-cfi-unwind-and-debug-passthrough.md](TC-465-p30-3c-cfi-unwind-and-debug-passthrough.md) |
| TC-466 | P30 Batch 3D — data/TLS imports and Mach-O/OMF binary tool coverage | L2 | 2026-12-29 | [TC-466-p30-3d-data-tls-imports-and-macho-omf-tools.md](TC-466-p30-3d-data-tls-imports-and-macho-omf-tools.md) |
| TC-467 | Teach the --emit-doc model to document native #struct declarations | L2 | 2026-12-28 | [TC-467-struct-doc-comments.md](TC-467-struct-doc-comments.md) |
| TC-468 | Defer COFF section merges so IMAGE_COMDAT_SELECT_LARGEST emits exactly one copy | L1 | 2026-12-28 | [TC-468-link-comdat-largest-deferred-layout.md](TC-468-link-comdat-largest-deferred-layout.md) |
| TC-469 | Fix Mach-O __LINKEDIT vmaddr overlap with __DATA when __bss zerofill is present | L0 | 2026-12-28 | [TC-469-macho-bss-linkedit-overlap.md](TC-469-macho-bss-linkedit-overlap.md) |
| TC-470 | Sync python min version >=3.10 from matum TC-0195 | L0 | 2026-12-28 | [TC-470-python-min-version-sync.md](TC-470-python-min-version-sync.md) |
| TC-471 | Enforce python>=3.10 startup gate in all tools entry points (sync matum ab8387f) | L1 | 2026-12-28 | [TC-471-enforce-python-startup-gate.md](TC-471-enforce-python-startup-gate.md) |
| TC-472 | Fix Mach-O PC32 addend writeback for RIP-relative operands with trailing immediates | L0 | 2026-12-28 | [TC-472-macho-pc32-addend-tail.md](TC-472-macho-pc32-addend-tail.md) |
| TC-473 | Eliminate redundant full test runs via --gates-only and .verify_stamp.json cache | L1 | 2026-12-28 | [TC-473-verify-gates-only-and-stamp-cache.md](TC-473-verify-gates-only-and-stamp-cache.md) |
| TC-474 | Replace manual development-status.md closeout with auto-generated .ai/STATUS.md | L1 | 2026-12-28 | [TC-474-auto-status-board.md](TC-474-auto-status-board.md) |
| TC-475 | Headless C11 embedding API Phase 1 (tatum_embed target, in-memory asm/disasm, flat-memory ExecCpu and write tracking) | L2 | 2026-12-28 | [TC-475-headless-c11-embedding-api-phase1.md](TC-475-headless-c11-embedding-api-phase1.md) |
| TC-476 | P30 closeout doc sync — plan outcomes, design-frontends wrt ..tpoff, roadmap P26-M2/P30, milestone status snapshot | L1 | 2026-12-29 | [TC-476-p30-closeout-doc-sync.md](TC-476-p30-closeout-doc-sync.md) |
| TC-477 | Headless C11 embedding API Phase 2 (encoding anatomy, CPU profile gating/CPUID, segmented real mode and A20) | L2 | 2026-12-29 | [TC-477-headless-c11-embedding-api-phase2.md](TC-477-headless-c11-embedding-api-phase2.md) |
| TC-478 | Headless C11 embedding API Phase 3 (port I/O hooks, real-mode traps, IRQ injection, counters and state snapshot) | L2 | 2026-12-29 | [TC-478-headless-c11-embedding-api-phase3.md](TC-478-headless-c11-embedding-api-phase3.md) |
| TC-479 | Headless C11 embedding API Phase 4 (real-mode #UD delivery, flag/segment instructions and integer ALU completion) | L2 | 2026-12-29 | [TC-479-headless-c11-embedding-api-phase4.md](TC-479-headless-c11-embedding-api-phase4.md) |
| TC-480 | Headless C11 embedding API Phase 5 (real-mode arithmetic, rotates, string/REP and loop completion with #DE delivery) | L2 | 2026-12-29 | [TC-480-headless-c11-embedding-api-phase5.md](TC-480-headless-c11-embedding-api-phase5.md) |
| TC-481 | Headless C11 embedding API Phase 6 (8086 baseline extras, 186/386 integer forms and per-instruction CPU profile gating) | L2 | 2026-12-29 | [TC-481-headless-c11-embedding-api-phase6.md](TC-481-headless-c11-embedding-api-phase6.md) |
| TC-482 | Headless C11 embedding API Phase 7 (386/486/686 bit-manipulation, conditional and exchange integer groups with per-instruction CPU profile gating) | L2 | 2026-12-29 | [TC-482-headless-c11-embedding-api-phase7.md](TC-482-headless-c11-embedding-api-phase7.md) |
| TC-483 | Headless C11 embedding API Phase 8 (LOCK-prefixed atomic forms, CMPXCHG8B/CMPXCHG16B and RDRAND/RDSEED with per-instruction CPU profile gating) | L2 | 2026-12-29 | [TC-483-headless-c11-embedding-api-phase8.md](TC-483-headless-c11-embedding-api-phase8.md) |
| TC-484 | Headless C11 embedding API Phase 9 (deterministic timing counters, hint/UD2, XCR and legacy syscall entry, FXSAVE/FXRSTOR with per-instruction CPU profile gating) | L2 | 2026-12-29 | [TC-484-headless-c11-embedding-api-phase9.md](TC-484-headless-c11-embedding-api-phase9.md) |
| TC-485 | Fix BUG-078: mode-aware 0x66 operand-size prefix on legacy-SSE GPR rows | L0 | 2026-12-29 | [TC-485-bug078-bits16-legacy-sse-66.md](TC-485-bug078-bits16-legacy-sse-66.md) |
| TC-486 | Fix tools/cpus.dat fxsr/sse parent direction | L1 | 2026-12-29 | [TC-486-fix-cpus-dat-fxsr-parent.md](TC-486-fix-cpus-dat-fxsr-parent.md) |
| TC-487 | Fix BUG-079: exec.c decode_modrm misses disp32 for SIB mod=0, base=5 | L0 | 2026-12-29 | [TC-487-bug079-exec-sib-mod0-base5-disp32.md](TC-487-bug079-exec-sib-mod0-base5-disp32.md) |
| TC-488 | Headless C11 embedding API Phase 10 (0F AE fences/cache/MXCSR and POPCNT/TZCNT/LZCNT/MOVBE with per-instruction CPU profile gating) | L2 | 2026-12-29 | [TC-488-headless-c11-embedding-api-phase10.md](TC-488-headless-c11-embedding-api-phase10.md) |
| TC-489 | Headless C11 embedding API Phase 11 (CLFLUSHOPT/CLWB, CRC32, ADCX/ADOX with per-instruction CPU profile gating) | L2 | 2026-12-29 | [TC-489-headless-c11-embedding-api-phase11.md](TC-489-headless-c11-embedding-api-phase11.md) |
| TC-490 | Headless C11 embedding API Phase 12 (ENDBR32/64, SERIALIZE, RDPID and PREFETCH hints with per-instruction CPU profile gating) | L2 | 2026-12-29 | [TC-490-headless-c11-embedding-api-phase12.md](TC-490-headless-c11-embedding-api-phase12.md) |
| TC-491 | Add cet, serialize and rdpid to named CPU model rows and sync design-execution-engine.md §10 | L1 | 2026-12-29 | [TC-491-cpus-dat-cet-serialize-rdpid.md](TC-491-cpus-dat-cet-serialize-rdpid.md) |
| TC-492 | Headless C11 embedding API Phase 13 (multi-byte NOP 0F 1F /0, CLDEMOTE, 3DNow! PREFETCH and WAIT/FWAIT with per-instruction CPU profile gating) | L2 | 2026-12-29 | [TC-492-headless-c11-embedding-api-phase13.md](TC-492-headless-c11-embedding-api-phase13.md) |
| TC-493 | Headless C11 embedding API Phase 14 (VEX 3-byte GPR prefix decoder and BMI1 ANDN/BEXTR/BLSI/BLSMSK/BLSR) | L2 | 2026-12-29 | [TC-493-headless-c11-embedding-api-phase14.md](TC-493-headless-c11-embedding-api-phase14.md) |
| TC-494 | Headless C11 embedding API Phase 15 (VEX3 GPR map 0F3A/pp extension and BMI2 BZHI/MULX/PDEP/PEXT/RORX/SARX/SHLX/SHRX) | L2 | 2026-12-29 | [TC-494-headless-c11-embedding-api-phase15.md](TC-494-headless-c11-embedding-api-phase15.md) |
| TC-495 | Attach cldemote to the sapphirerapids named CPU model row | L1 | 2026-12-29 | [TC-495-cpus-dat-cldemote-sapphirerapids.md](TC-495-cpus-dat-cldemote-sapphirerapids.md) |
| TC-496 | Attach bmi2 to the excavator named CPU model row | L1 | 2026-12-29 | [TC-496-cpus-dat-bmi2-excavator.md](TC-496-cpus-dat-bmi2-excavator.md) |
| TC-497 | Attach avx2, fsgsbase and pclmul to the excavator named CPU model row | L1 | 2026-12-29 | [TC-497-cpus-dat-excavator-avx2-fsgsbase-pclmul.md](TC-497-cpus-dat-excavator-avx2-fsgsbase-pclmul.md) |
| TC-498 | Report FSGSBASE in CPUID leaf 7 EBX[0] (ADR-0298) | L2 | 2026-12-29 | [TC-498-cpuid-fsgsbase-ebx0.md](TC-498-cpuid-fsgsbase-ebx0.md) |
| TC-499 | PE UEFI subsystem values for tatum-link --subsystem (ADR-0299) | L2 | 2026-12-30 | [TC-499-link-uefi-subsystem.md](TC-499-link-uefi-subsystem.md) |
| TC-500 | Backfill pclmul and fsgsbase across named CPU model rows | L1 | 2026-12-30 | [TC-500-cpus-dat-pclmul-fsgsbase-backfill.md](TC-500-cpus-dat-pclmul-fsgsbase-backfill.md) |
| TC-501 | Audit the knl named CPU model row and attach eight existing ISA keys | L1 | 2026-12-30 | [TC-501-cpus-dat-knl-row-audit.md](TC-501-cpus-dat-knl-row-audit.md) |
| TC-502 | Scope ..-prefixed identifiers to NASM dialect and ..@ hygienic labels | L1 | 2026-12-31 | [TC-502-compact-range-operator.md](TC-502-compact-range-operator.md) |
| TC-503 | Fix two TinyCC C11 warnings in link_ehframe.c and lang_obj_macho.c | L0 | 2026-12-31 | [TC-503-tinycc-c11-warnings.md](TC-503-tinycc-c11-warnings.md) |
| TC-504 | Fix BUG-080: exec.c missing MOV moffs opcodes A0-A3 | L0 | 2026-12-31 | [TC-504-exec-moffs-a0-a3.md](TC-504-exec-moffs-a0-a3.md) |
| TC-505 | Zero-extend 32-bit GPR writes in 64-bit mode in exec.c (ADR-0300) | L2 | 2026-12-31 | [TC-505-exec-zero-extend-32bit-in-64bit.md](TC-505-exec-zero-extend-32bit-in-64bit.md) |
| TC-506 | Fix BUG-081: exec.c reg8_set() zeroes bits 16..63 on AH/CH/DH/BH writes | L0 | 2026-12-31 | [TC-506-exec-reg8-preserve-upper.md](TC-506-exec-reg8-preserve-upper.md) |
| TC-507 | Fix BUG-082: exec.c POP SP/ESP/RSP (0x5C) overwrites popped value with sp + step | L0 | 2026-12-31 | [TC-507-exec-pop-sp.md](TC-507-exec-pop-sp.md) |
| TC-508 | Fix BUG-083: exec.c CMOVcc does not zero-extend 32-bit dest when false in 64-bit mode | L0 | 2026-12-31 | [TC-508-exec-cmovcc-false-zero-extend.md](TC-508-exec-cmovcc-false-zero-extend.md) |
| TC-509 | Fix BUG-084: exec.c XADD writeback order loses sum when src and dst alias | L0 | 2026-12-31 | [TC-509-exec-xadd-alias-order.md](TC-509-exec-xadd-alias-order.md) |
| TC-510 | Fix BUG-085: exec.c ROL/ROR missing modulo operand-width reduction | L0 | 2026-12-31 | [TC-510-exec-rol-ror-mod.md](TC-510-exec-rol-ror-mod.md) |
| TC-511 | Fix BUG-086/BUG-087: 32-bit sp_w & ModRM EA wrap, remove dead RDPID block | L0 | 2026-12-31 | [TC-511-exec-32bit-sp-ea-and-rdpid-cleanup.md](TC-511-exec-32bit-sp-ea-and-rdpid-cleanup.md) |
| TC-512 | Fix BUG-088: exec_reg_set() zeroes bits 16..63 on high-byte writes | L0 | 2026-12-31 | [TC-512-exec-reg-set-preserve-upper.md](TC-512-exec-reg-set-preserve-upper.md) |
| TC-513 | Implement ADR-0301: configurable --max-input-bytes and --max-line-bytes ceilings | L2 | 2027-01-01 | [TC-513-configurable-input-line-limits.md](TC-513-configurable-input-line-limits.md) |
| TC-514 | Ignore local cross-repo handoff directory .ai/inbox/* | L0 | 2027-01-01 | [TC-514-gitignore-ai-inbox.md](TC-514-gitignore-ai-inbox.md) |
| TC-515 | Adopt Apache-2.0 LICENSE, NOTICE, and English two-line SPDX headers | L2 | 2027-01-01 | [TC-515-apache-2-spdx-headers.md](TC-515-apache-2-spdx-headers.md) |
| TC-516 | Fix BUG-089: MASM data directives drop relocations in object mode | L0 | 2027-01-01 | [TC-516-masm-data-reloc.md](TC-516-masm-data-reloc.md) |
| TC-517 | Add Mach-O / ELF / PE container auto-detection to tatum --disasm (slice 1) | L2 | 2027-01-01 | [TC-517-disasm-container-formats.md](TC-517-disasm-container-formats.md) |
| TC-518 | Fix data_import_e2e on macOS/Linux by synthesizing a minimal kernel32.dll stub | L0 | 2027-01-02 | [TC-518-macos-data-import-e2e-kernel32-stub.md](TC-518-macos-data-import-e2e-kernel32-stub.md) |
| TC-519 | Fix tools/doctor.py false OK for unimportable iced-x86 on macOS x86_64 and log BUG-090 | L0 | 2027-01-02 | [TC-519-macos-iced-doctor-import-check.md](TC-519-macos-iced-doctor-import-check.md) |
| TC-520 | Add opt-in --disasm-symbols label rows for Mach-O / ELF / PE(COFF) containers | L2 | 2027-01-02 | [TC-520-disasm-symbol-labels.md](TC-520-disasm-symbol-labels.md) |
| TC-521 | Extend tatum-link -g/--emit-symtab to static Mach-O images | L2 | 2027-01-02 | [TC-521-macho-emit-symtab.md](TC-521-macho-emit-symtab.md) |
| TC-522 | Extend tatum-link -g/--emit-symtab to dynamic Mach-O images | L2 | 2027-01-02 | [TC-522-macho-dyn-emit-symtab.md](TC-522-macho-dyn-emit-symtab.md) |
| TC-523 | Add PE export-directory labels to tatum --disasm --disasm-symbols | L2 | 2027-01-02 | [TC-523-pe-export-symbol-labels.md](TC-523-pe-export-symbol-labels.md) |
| TC-524 | Add PE CodeView S_LABEL32 labels to tatum --disasm --disasm-symbols | L2 | 2027-01-02 | [TC-524-pe-codeview-symbol-labels.md](TC-524-pe-codeview-symbol-labels.md) |
| TC-525 | Fix BUG-091: merge PE CodeView .debug$S/.debug$T subsections on multi-object -g links | L0 | 2027-01-02 | [TC-525-bug091-pe-codeview-merge.md](TC-525-bug091-pe-codeview-merge.md) |
| TC-526 | Fix BUG-092: emit S_LABEL32 in the canonical CodeView field order (writer + decoder) | L0 | 2027-01-02 | [TC-526-bug092-label32-layout.md](TC-526-bug092-label32-layout.md) |
| TC-527 | Add `tatum --explain` / `--explain-bytes` CLI encoding-anatomy and CPU-gate report (ADR-0310) | L2 | 2027-01-02 | [TC-527-tatum-explain-encoding-anatomy.md](TC-527-tatum-explain-encoding-anatomy.md) |
| TC-528 | Fix BUG-093: keep NOBITS `.bss` out of the ELF64 static output file stream | L0 | 2027-01-02 | [TC-528-bug093-elf64-bss-file-layout.md](TC-528-bug093-elf64-bss-file-layout.md) |
| TC-529 | Record the Windows PowerShell verification-shell convention in operations and handoff notes | L0 | 2027-01-02 | [TC-529-windows-powershell-verification-shell.md](TC-529-windows-powershell-verification-shell.md) |
| TC-530 | Fix macho_symtab_e2e on non-macOS hosts by synthesizing a minimal libSystem.B.tbd stub | L0 | 2027-01-02 | [TC-530-macho-symtab-e2e-syslib-stub.md](TC-530-macho-symtab-e2e-syslib-stub.md) |
| TC-531 | Implement --report-isa CLI minimum-ISA audit report (ADR-0311) | L2 | 2027-01-02 | [TC-531-isa-audit-report.md](TC-531-isa-audit-report.md) |
| TC-532 | Implement toolchain version identity (ADR-0312) | L2 | 2027-01-02 | [TC-532-toolchain-version-identity.md](TC-532-toolchain-version-identity.md) |
| TC-533 | Fix BUG-094: DWARF line-table file name follows the %line source marker | L0 | 2027-01-02 | [TC-533-dwarf-line-file-from-srcmark.md](TC-533-dwarf-line-file-from-srcmark.md) |
| TC-534 | Make .ai/handoff-practices.md the single cross-AI memory and reduce .workbuddy/memory/MEMORY.md to a pointer | L0 | 2027-01-02 | [TC-534-cross-ai-memory-home.md](TC-534-cross-ai-memory-home.md) |
| TC-535 | Add gitignored .local environment notes (AGENTS.local.md + host sheets) mirroring matum | L0 | 2027-01-02 | [TC-535-local-env-notes.md](TC-535-local-env-notes.md) |
| TC-536 | Raise AGENTS.md context budget to 20 KB and restore the .local/AGENTS.local.md entry (L3) | L3 | 2027-01-02 | [TC-536-agents-budget-20k-and-local-entry.md](TC-536-agents-budget-20k-and-local-entry.md) |
| TC-537 | tatum-objdump object inspector: headers, sections, symbols, relocations, hex dump and disassembly for ELF/PE-COFF/Mach-O/OMF/flat/archives (L3) | L3 | 2027-01-02 | [TC-537-objdump-object-inspector.md](TC-537-objdump-object-inspector.md) |
| TC-538 | Extend tatum-link -g/--emit-symtab to PE images with -l DLL imports (L2) | L2 | 2027-01-02 | [TC-538-pe-dyn-emit-symtab.md](TC-538-pe-dyn-emit-symtab.md) |
| TC-539 | Fix BUG-095: interactive Windows console crash caused by _O_U8TEXT in src/console.c | L0 | 2027-01-02 | [TC-539-fix-console-u8text-crash.md](TC-539-fix-console-u8text-crash.md) |
| TC-540 | tatum-objcopy core (P31 M2): ELF32/64 emitters, flat binary conversion, section payload ops, stripping, and OC diagnostics | L2 | 2027-01-02 | [TC-540-objcopy-elf-flat-and-sections.md](TC-540-objcopy-elf-flat-and-sections.md) |
| TC-541 | tatum-objcopy PE/COFF (P31 M3): lossless COFF/PE emitter, section/strip edits, and PE image header options | L2 | 2027-01-02 | [TC-541-objcopy-pe-coff.md](TC-541-objcopy-pe-coff.md) |
| TC-542 | tatum-objcopy Mach-O/OMF (P31 M4): lossless Mach-O 32/64 and OMF emitters, binary extraction, and archive rejection | L2 | 2027-01-02 | [TC-542-objcopy-macho-omf.md](TC-542-objcopy-macho-omf.md) |
| TC-543 | tatum-objcopy symbol ops, addresses/padding, and srec/ihex (P31 M5) | L2 | 2027-01-02 | [TC-543-objcopy-syms-addrs-hex.md](TC-543-objcopy-syms-addrs-hex.md) |
| TC-544 | P31 M6: tatum-objcopy manual, install/CPack/version-identity, and P30/P31 closure | L2 | 2027-01-02 | [TC-544-objcopy-docs-install-closure.md](TC-544-objcopy-docs-install-closure.md) |
| TC-545 | Fix ELF64 -shared missing DT_HASH (BUG-096) and P31 GCC/Clang warnings | L0 | 2027-01-02 | [TC-545-elf-dthash-and-objtools-warnings.md](TC-545-elf-dthash-and-objtools-warnings.md) |
| TC-546 | Embedding API Phase 16: FSGSBASE and 64-bit FS/GS segment bases | L2 | 2027-01-02 | [TC-546-headless-c11-embedding-api-phase16-fsgsbase.md](TC-546-headless-c11-embedding-api-phase16-fsgsbase.md) |
| TC-547 | Embedding API Phase 17: indirect CALL/JMP, PUSH/POP r/m and MOVSXD | L2 | 2027-01-02 | [TC-547-headless-c11-embedding-api-phase17-indirect-stack-movsxd.md](TC-547-headless-c11-embedding-api-phase17-indirect-stack-movsxd.md) |
| TC-548 | Embedding API Phase 18: 0x67 address-size override prefix | L2 | 2027-01-02 | [TC-548-headless-c11-embedding-api-phase18-addr-size-override.md](TC-548-headless-c11-embedding-api-phase18-addr-size-override.md) |
| TC-549 | Embedding API Phase 19: real-mode far CALL/JMP/RET | L2 | 2027-01-02 | [TC-549-headless-c11-embedding-api-phase19-far-control-flow.md](TC-549-headless-c11-embedding-api-phase19-far-control-flow.md) |
| TC-550 | Embedding API Phase 20: real-mode LDS/LES and INS/OUTS | L2 | 2027-01-02 | [TC-550-headless-c11-embedding-api-phase20-lds-les-ins-outs.md](TC-550-headless-c11-embedding-api-phase20-lds-les-ins-outs.md) |
| TC-551 | Embedding API Phase 21: 8086 BCD/decimal adjust | L2 | 2027-01-02 | [TC-551-headless-c11-embedding-api-phase21-bcd-adjust.md](TC-551-headless-c11-embedding-api-phase21-bcd-adjust.md) |
| TC-552 | Embedding API Phase 22: legacy 16/32-bit integer completion and real-mode LSS | L2 | 2027-01-02 | [TC-552-headless-c11-embedding-api-phase22-legacy-int-lss.md](TC-552-headless-c11-embedding-api-phase22-legacy-int-lss.md) |
| TC-553 | Embedding API Phase 23: near Jcc rel16, MOVNTI, and UD0/UD1 | L2 | 2027-01-02 | [TC-553-headless-c11-embedding-api-phase23-jcc16-movnti-ud.md](TC-553-headless-c11-embedding-api-phase23-jcc16-movnti-ud.md) |
| TC-554 | System-mode M1: split src/exec.c into internal modules and add optional Bochs diff harness | L1 | 2027-01-02 | [TC-554-exec-m1-modular-split-and-bochs-diff.md](TC-554-exec-m1-modular-split-and-bochs-diff.md) |
| TC-555 | System-mode M2a: 32-bit protected-mode state, CR0-CR4, GDTR/IDTR/LDTR/TR, and descriptor caches | L1 | 2027-01-02 | [TC-555-exec-m2a-protected-mode-state-and-descriptors.md](TC-555-exec-m2a-protected-mode-state-and-descriptors.md) |
| TC-556 | System-mode M2b: 32-bit IDT gates, unified exception delivery, TSS stack switching, and far transfers | L1 | 2027-01-02 | [TC-556-exec-m2b-idt-exceptions-tss-and-ring-transitions.md](TC-556-exec-m2b-idt-exceptions-tss-and-ring-transitions.md) |
| TC-557 | System-mode M3: 32-bit, PAE, and 4-level 64-bit paging with CR2, A/D rollback, and INVLPG | L1 | 2027-01-02 | [TC-557-exec-m3-paging-tlb-and-pf.md](TC-557-exec-m3-paging-tlb-and-pf.md) |
| TC-558 | System-mode M4: 64-bit long-mode system state, MSRs, IDT/IST, SWAPGS, SYSCALL/SYSRET, SYSENTER/SYSEXIT, IRETQ, PUSHFQ/POPFQ | L1 | 2027-01-02 | [TC-558-exec-m4-long-mode-system-state.md](TC-558-exec-m4-long-mode-system-state.md) |
| TC-559 | System-mode M5a: isolated src/emu/ deterministic device bus and core PC chipset (PIC, PIT, UART, CMOS/RTC, 8042 PS/2 + A20) | L1 | 2027-01-03 | [TC-559-emu-m5a-bus-and-core-chipset.md](TC-559-emu-m5a-bus-and-core-chipset.md) |
| TC-560 | System-mode M5b: headless VGA/Bochs VBE framebuffer, PCI Type-1 config space, and IDE/ATA PIO | L1 | 2027-01-03 | [TC-560-emu-m5b-vga-pci-ide.md](TC-560-emu-m5b-vga-pci-ide.md) |
| TC-561 | Fix 16-bit IN/OUT (0xE4-0xE7, 0xEC-0xEF) 0x66 operand-size override width (BUG-097) | L0 | 2027-01-03 | [TC-561-fix-exec-in-out-op66-width.md](TC-561-fix-exec-in-out-op66-width.md) |
| TC-562 | Local APIC (xAPIC) device under src/emu/ with ExecCpu MMIO routing (ADR-0324 M5 optional) | L1 | 2027-01-03 | [TC-562-emu-local-apic-mmio-routing.md](TC-562-emu-local-apic-mmio-routing.md) |
| TC-563 | TC-563 — I/O APIC (82093AA) with interrupt redirection | - | 2027-01-03 | [TC-563-emu-io-apic-redirection.md](TC-563-emu-io-apic-redirection.md) |
| TC-564 | TC-564 — `exec_inject_irq` in protected and long mode | - | 2027-01-03 | [TC-564-exec-inject-irq-pm-lm.md](TC-564-exec-inject-irq-pm-lm.md) |
| TC-565 | Embedding API Phase 24: SHLD/SHRD, LFS/LGS, and PUSH/POP FS/GS | L2 | 2027-01-03 | [TC-565-embedding-api-phase24-shld-shrd-fsgs.md](TC-565-embedding-api-phase24-shld-shrd-fsgs.md) |
| TC-566 | Embedding API Phase 25: FS/GS selector moves, PM32 LFS/LGS/LSS, and 64-bit segment-register stack semantics | L2 | 2027-01-03 | [TC-566-embedding-api-phase25-segment-register-completion.md](TC-566-embedding-api-phase25-segment-register-completion.md) |
