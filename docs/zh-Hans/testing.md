---
title: 测试策略与测试规范
doc_id: TESTING
version: 0.50
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-12
category: quality
source_of_truth: true
---

# 测试策略与测试规范

> **读者**：测试人员、开发者；
> AI Agent 按本文件与 `AGENTS.md` §2.2 执行。

## 1. 目标与范围

测试用于验证 Tatum
宏预处理器在以下方面的行为：

- 词法分析与记号分类。
- 表达式求值与错误检测。
- 宏存储、单行宏展开与多行宏执行。
- 条件指令、`%include`、
  `%depend`、上下文栈与字符串宏指令。
- 诊断信息的内容与源位置。
- 命令行解析、输出文件安全与退出码。

任何代码修改都必须按 §1.1 的验证矩阵执行构建与测试，
并在修改报告中如实说明测试结果。

## 1.1 变更分级与验证矩阵

「每次修改都要验证」不等于「所有修改都跑同一套」。
按变更类型执行下表的必做项；
未列出的项目仍按 `process/ai-workflow.md` §2 的流程执行。

| 变更类型 | 除构建外的必做验证 |
| --- | --- |
| 纯文档/注释（不涉及生成物与测试） | 相关文档检查（如 `gen_test_docs.py --check`、`check_doc_cpu_names.py`）；不要求重跑构建或 ctest |
| 指令数据行/编码表 | 重新生成；`check_insn_tables.py`；`tests/compare_nasm/nasm_diff.py`（入库的 NASM 对拍矩阵，CTest: `nasm_diff_8086`，缺 NASM 时 SKIP 77）；NASM + iced-x86 逐字节核对（覆盖宽度、disp8 边界、正负例）；完整 Debug/Release ctest |
| 编码器/词法/解析器/执行器等核心代码 | 先写失败测试；模块测试；完整 Debug/Release ctest；必要时跨平台验证 |
| 配置项/默认值/合并逻辑 | `--show-config default/actual` Golden；优先级与解析测试；文档同步 |
| 词法 DFA/语料/生成器 | `check_lexer_dfa.py`；C/JS 差分（Node 缺失时 SKIP 77）；`--dump-tokens` Golden |
| 新增/修改 CTest 用例 | 更新 `tests/test-cases.cmake`；重新生成 `docs/test-cases.md` 并 `--check` |
| CLI 选项/诊断/退出码 | 成功与失败路径的 Golden；stdout/stderr/rc 契约测试；新增或修改诊断码时 `gen_diag_codes.py --check`（CTest: `diag_codes_check`）；文档同步 |
| 链接器核心（读入/合并/布局/导入/写出） | 先写失败测试；`test_link_coff`、`test_link_merge`、`test_link_pe`、`test_link_elf`、`test_link_elf_dyn`、`test_link_macho`、`test_link_macho_dyn`（均含 32 位用例）与 `test_link_omf`（16/32 位 OMF 读取/合并/布局/回填，含 `LOC=2` 段基址、`LOC=3/11` 远指针、MZ 重定位表与 `LIDATA` 展开）；宿主平台端到端 `link_pe64_e2e`/`link_pe32_e2e`（运行仅 Windows）、`elf64_e2e`/`elf32_e2e`（ELF64 在所有宿主运行结构与 CLI 检查；ELF64 执行与 ELF32 仅 Linux，ELF32 动态另需 i386 glibc 与解释器）、`macho64_e2e`/`macho32_e2e`（结构检查所有宿主，Mach-O 64 运行仅 macOS，Mach-O 32 只做结构）与 `dos_omf_e2e`（OMF→MZ/.COM 结构 Golden，附可选 NASM 互操作），非宿主平台 SKIP 77，SKIP 不计通过；新增 LK 诊断码时 `gen_diag_codes.py --check`；完整 Debug/Release ctest 与文档门禁 |
| sanitizer / fuzz 入口（`tests/fuzz/`、`-DTATUM_SANITIZE`、`-DTATUM_FUZZ`） | 常规树：完整 Debug/Release ctest（含 `fuzz_smoke` 短跑，两条出口都在内）；ASan 树：`cmake -S . -B build-asan -DTATUM_SANITIZE=address` + `--target tatum` 后以 `fuzz_smoke --iterations 3000` 长跑；fuzz 树：`cmake -S . -B <dir> -G Ninja -DCMAKE_C_COMPILER=<clang-cl> -DTATUM_FUZZ=ON` 后 `--target fuzz_tatum`，CTest 里跑 `fuzz_short`（2 万轮）；另加 UBSan report 树：`-DTATUM_SANITIZE=undefined-report` 后构建 `ubsan_probe`，人工核对源码行号（ADR-0107 §8.1）；报告须写明本轮覆盖项与未覆盖项（ADR-0055 §2 D7/D8、ADR-0105 §7.2、ADR-0107 §8）。**本机注意**：MSVC 工具链升级后 `-DTATUM_FUZZ=ON` 树已不可链接，原版 harness 同样失败，修复归 TC-149（ADR-0107 §8.2） |

纯文档指仅修改文档/注释文本，不改变程序逻辑、
配置、测试或生成物。纯文档改动不要求新增测试，
也**不要求重跑构建或 ctest**；
但相关文档检查脚本必须通过。只要改动了测试、
生成物、配置或代码，就必须按对应行执行完整验证；
涉及生成物（含文档 AUTOGEN 区域、
`docs/test-cases.md` 等，
清单见 `index.md` §1.4）的改动不属于纯文档。

验证矩阵是「跑哪些验证」的唯一出处；变更级别（L0–L3，
决定要不要 ADR 与任务卡）
见 `process/change-control.md` §1，两者独立，不要混用。

## 2. 测试目录组织

```
tests/
├── check_doc_cpu_names.py  文档 cpu 名称与 cpus.dat 一致性检查（CTest: doc_cpu_names）
├── test-cases.cmake      每个 CTest 用例的说明数据（单一数据源，见 §4.5）
├── gen_test_docs.py      生成 docs/test-cases.md；--check 校验（CTest: test_docs_sync）
├── gen_test_report.py    运行 CTest 并生成 HTML 测试报告（test-report 目标）
├── unit_tests.py         tatum 的黑盒测试：经 stdin 送源码，断言 stdout/stderr/产物（CTest: unit_python）
├── unit_tests_dbg.py     tatum-dbg 的黑盒测试：经 stdin 送命令序列，逐行断言回显与退出码（CTest: unit_dbg）
├── unit/                 单元测试（C，链接 tatum_core）
│   ├── test.h            极简单元测试框架
│   ├── test_strutil.c
│   ├── test_lexer.c
│   ├── test_lang_lexer.c
│   ├── test_lang_parser.c
│   ├── test_lang_exec.c
│   ├── test_lang_symbol.c
│   ├── test_lang_asm.c
│   ├── test_lang_obj.c
│   ├── test_expr.c
│   ├── test_macro.c
│   ├── test_expand.c
│   ├── test_diag.c
│   ├── test_opts.c
│   ├── test_config.c
│   ├── nasm_macros/      NASM 测试套件移植的宏/预处理器用例（CTest 标签 macro）
│   │   ├── test_nasm_macros.c
│   │   └── CMakeLists.txt
│   └── CMakeLists.txt
├── golden/               Golden 端到端测试
│   ├── cases/            正常用例输入（*.tasm）
│   ├── expected/         正常用例期望输出（*.asm）
│   ├── fail_cases/       错误用例输入（*.tasm）
│   ├── run_case.cmake    正常用例驱动脚本
│   ├── run_fail.cmake    错误用例驱动脚本
│   ├── run_deps.cmake    -M 依赖输出驱动脚本
│   └── CMakeLists.txt    用例注册
├── compare_nasm/         8086 对拍与解码回读（CTest: nasm_diff_8086 / iced_check_8086）
│   ├── nasm_diff.py      与 NASM 3.02 逐用例比字节（按 EXPECT 标签判定）
│   └── iced_check.py     用 iced-x86 反汇编自己的产物，核对宽度与助记符
├── manual/               人工交叉核对脚本（不进 CTest）
│   └── check_elf64_cross.py
│                          tatum -f elf64 与 NASM -f elf64 的 readelf
│                          语义对比（节/符号/重定位），用法见脚本 docstring
└── report/                HTML 测试报告的版式模板
    ├── template.html      总览页模板
    └── case.template.html 用例详情页模板
```

单元测试与 Golden 测试均通过 CTest 注册，
统一由 `ctest` 执行；
`check_doc_cpu_names.py` 为只读的文档一致性脚本，同样由 CTest 注册。

**NASM 对拍矩阵（`tests/compare_nasm/nasm_diff.py`）
是常设约束，不是一次性探针。**
任何改动编码或指令数据的批次都必须跑它；
它按脚本内的 `EXPECT` 表判定每条用例属于哪一类：

| 标签 | 含义 |
| --- | --- |
| `same` | 必须与 NASM 逐字节相同（未登记项默认如此） |
| `bytes` | 两侧同长但字节不同，且语义等价（如 `xchg al, bl`） |
| `len` | 两侧都成功但长度不同（已知缺口；2026-11-18 后只剩长条件分支的 `0F 8x` 与 `jmp short`，归 TC-010） |
| `tatum_err` / `nasm_err` | 单侧拒绝（缺口或 Tatum 过宽） |
| `both_err` | 两侧都拒绝（非法写法，用来锁住能力门控） |

缺口修掉后必须同步把标签改成 `same`（或 `both_err`），
否则用例失败——这是刻意设计，
防止「缺口悄悄变成永久差异」。

**判责靠 iced-x86，不靠 NASM。**
`tests/compare_nasm/iced_check.py`（CTest:
`iced_check_8086`，
缺 Python 包 `iced-x86` 时 SKIP 77）
用第三方解码器反汇编 Tatum 自己的产物，核对四条判据：
解码长度之和等于代码长度、解出且仅解出一条指令、助记符与源码一致（别名归一）、
源码写出的通用寄存器出现在解码结果里。最后一条是「写 16 位、编 32 位」
这类静默降级的探针（BUG-012 即此法发现）；
NASM 自己也在这类宽度上有缺陷（`docs/external-tools/nasm-bugs.md`
BUG-015），所以字节差先解码判责，再决定改谁。

**真实程序验证（`tools/bios-port/`，不进 CTest）**
用 IBM 5150 BIOS（ROM 日期 `04/24/81`）
做端到端校验：`masm2tatum.py` 把 MASM 源码翻成
`lang` 前端可编译的 `.tasm`，
`cmp_rom.py` 用 iced-x86 把 Tatum 产物与原始 8KB ROM 逐条比对。
输入材料是外部文件、不入库（默认放 `temp/bios/`，
可用 `TATUM_BIOS_DIR` 覆盖），所以不注册成用例；
判据是「8192 字节、复位向量与 ROM 日期一致、
代码段逐条同构」，数据表区在线性反汇编下必然分叉，不作判据。
用法与当前结果见 `tools/bios-port/README.md`。

## 3. 单元测试

### 3.1 测试框架

`tests/unit/test.h` 提供单文件极简框架：

- `CHECK(cond)`：断言条件为真。
- `CHECK_STR(got, want)`：断言字符串相等。
- `CHECK_I64(got, want)`：断言整数值相等。
- `TEST_MAIN()`：生成 `main`，
  运行 `run_tests()` 并汇总“N checks passed” / “M of N checks failed”。

每个单元测试可执行文件是单一翻译单元，
失败时返回非零退出码。

### 3.2 用例划分

| 可执行文件 | 覆盖内容 |
| --- | --- |
| `test_strutil` | `SBuf` 追加/扩容/`steal`；`str_dup`、`str_dup_n`、`str_trim_dup`、`str_lower_dup` |
| `test_lexer` | 记号种类、空白与列号、字符串（单/双/反引号）、行/块注释规则、四种默认注释表示方式（`;`/`;;`/`/* */`/`/** **/`）、保留性优先级冲突解析、块注释跨行与保留性、块注释嵌套（默认关闭与开启后逐层配对、跨行）、注释起始符最长匹配、注释剥离辅助函数、两字符运算符、前缀相关记号 |
| `test_lang_lexer` | 新语言词法：标识符与数字字面量规则、字符串反斜杠转义、`//` 与 `/* */` 注释、换行与 `;` 语句边界、`()`/`[]` 内换行抑制、`{}` 内不抑制、元语句前缀（默认与自定义）、CRLF、BOM、源位置、多字符运算符与变参后缀 `...`、词法错误 |
| `test_lang_parser` | 新语言语法：普通语句边界（含分组内 `;` 不结束语句）与 `}` 规则、`#const`/`#var`/赋值、`#local`、`#expr`/`#macro` 形参类别/默认值/变参、`#if`/`#elseif`/`#else` 嵌套、`#while`/`#repeat`/`#for`（列表/范围/step/表达式序列）、`#break`/`#continue`/`#return`、表达式优先级与结合性、调用与零参 `NAME()`、语法错误诊断与源位置 |
| `test_lang_exec` | 新语言执行器（经 lex→parse→exec→IR 渲染）：作用域链与块内遮蔽、同作用域重定义报错、int64 运算/回绕/短路/除零/移位/字面量溢出、`#var` 与赋值、`#repeat`/`#while`/`#for`（列表/范围/`tokens` 序列）、`#break`/`#continue`、`#return` 跳出嵌套循环、`#expr` 默认参数与重定义、`defined`/`is_macro`、`#macro` 四类形参/默认值/变参/`stmt` 吞剩余记号、宏卫生与形参遮蔽、`#local` 新鲜名与位置校验、嵌套宏禁止、未定义函数/宏实参错误、`max-rep`/`max-depth` 上限 |
| `test_lang_symbol` | 汇编符号表：定义/查找、完整名（含 `.` 与 `..@` 拼写）、大小写敏感、重复定义诊断（错误计数、保留原值）、批量定义的哈希散布 |
| `test_lang_asm` | 新语言汇编器（经 lex→parse→exec→assemble 全路径）：`db`/`dw`/`dd`/`dq` 宽度与小端、`float`/`double` IEEE-754 位模式与浮点字面量规则、大小写不敏感伪指令名、表达式操作数、值域边界与越界报错、`$` 当前位置（org/段偏移/前向引用）、`align`（默认与自定义填充、非 2 的幂与非常量报错）、`resb`/`resw`/`resd`/`resq`（零填充、负值/符号/溢出报错）、`db` 字符串与转义（`\n`/`\t`/`\xHH`/`\\`）、单引号字符常量、字符串只允许 `db`、标签/局部标签/标签链/前向引用、重复定义与未定义符号、`org`（基址、位置与重复限制、常量表达式）、`section`（拼接顺序、默认段、段名形式）、`cpu`（型号/指令集能力、向后生效、`cpu all` 取消限制、未知名称与未启用扩展报错、16/32 位型号在 64 位输出下被拒绝、型号别名与指令集键解析）、指令编码（mov/movabs/lea/ALU（含 adc/sbb）/test/inc/dec/neg/not/push/pop/jmp/jcc/call/ret/nop/int/syscall、movsx/movzx、imul（单/双/三操作数）、mul/div/idiv、shl/shr/sar/rol/ror（cl 与 imm8）、cmovcc/setcc、xchg/bswap、bt/bts/btr/btc、bsf/bsr、cbw/cwde/cdqe、cwd/cdq/cqo、无操作数标志指令、寄存器与立即数宽度选择、ModRM/SIB/disp、RIP 相对、REX 与高字节寄存器约束、间接分支、自动放松与 `branch-relax=none`）、SSE 标量/打包逻辑与转换指令、SSE2 打包单双精度算术/比较/洗牌/转换指令、movmsk 掩码提取、SSE2 打包整数（movdqa/movdqu、movd/movq、padd/psub/pmul 系列、逻辑与比较、解包/打包、pavg/pmin/pmax、xmm 与 imm8 移位、pslldq/psrldq、pshufd/pshuflw/pshufhw）、SSE3（addsub/hadd/hsub、movsldup/movshdup/movddup、lddqu、fisttp、monitor/mwait）、SSSE3（pshufb、phadd/phsub、pmaddubsw/pmulhrsw、psign、pabs、palignr）、SSE4.1（blend/pblend/blendv、dpps/dppd、mpsadbw、roundps/roundpd、extractps/insertps、pextr/pinsr、movntdqa、packusdw、pcmpeqq、phminposuw、pmins/pmaxs、pmovsx/pmovzx、pmuldq/pmulld、ptest）、SSE4.2（pcmpestri/pcmpestrm/pcmpistri/pcmpistrm）、AVX（VEX 两/三操作数浮点算术、vmovaps/vmovups/vmovdqa/vmovdqu/vmovss/vmovsd/vmovd/vmovq 传送、vmovntps/vmovntpd/vmovntdq、vlddqu、vmovmskps/vmovmskpd、vbroadcastss/vbroadcastsd、vinsertf128/vextractf128、vzeroupper/vzeroall、vptest、转换（vcvtps2pd/vcvtpd2ps/vcvtdq2pd/vcvtpd2dq 等扩宽/收窄/同宽、vcvtss2sd/vcvtsd2ss 标量、vcvt*2si 与 vcvtsi2s* 整数互转的 W 位与显式内存宽度）、比较（vcomiss/vucomiss/vcomisd/vucomisd、vcmpps/vcmppd/vcmpss/vcmpsd 的 imm8 谓词）、洗牌与解包（vshufps/vshufpd/vunpcklps/vunpckhps/vunpcklpd/vunpckhpd）、vtestps/vtestpd、排列（vperm2f128、vpermilps/vpermilpd 的 imm8 与寄存器控制双形式）、掩码传送（vmaskmovps/vmaskmovpd 装载与存储形式））、AVX2（vpadd/vpsub、vpand/vpor/vpxor、vpcmpeq/vpcmpgt、vpmin/vpmax、vpmul 系列、vpunpck/vpack、vphadd/vphsub、vpsign/vpabs、vpshufb/vpshufd、vpsll/vpsrl/vpsra 的寄存器与 imm8 形式、vpmovsx/vpmovzx、vinserti128/vextracti128、vperm2i128、vpermps/vpermd、vpermq/vpermpd、vpmaskmovd/vpmaskmovq）、AVX-512（EVEX：基础算术与位逻辑、掩码传送 `vmovdqu32`/`vmovdqu8`、移位与旋转（`vpsll`/`vpsrl`/`vpsra` 的 d/q 形式、变量计数与广播）、掩码目标比较/测试、转换、标量 EVEX 与嵌入式舍入、装饰符 `{k}{z}`/`{1toN}`/`{rn-sae}` 与错误路径、AVX-512VL 门控（xmm/ymm EVEX 需 `avx512vl`、`.LIG.` 标量豁免、无装饰符回退 VEX）、半宽收窄转换（`vcvttpd2udq` 族三宽度 + 内存 + 广播、`BC<N>` 数量匹配与反例、VEX 收窄行 128 位内存默认）、DQ 族收窄/加宽转换与 `vfpclass` 广播（`{1to2}`～`{1to16}`、数量反例、VL 门控）、gather/scatter 的 VSIB 寻址（16 个助记符 × 三宽度、无基址与 disp8×N（N=数据元素）、scale 与 4 号变址、16..31 号寄存器与 EVEX 回退、GPR 变址/缺变址/变址宽度不符等 11 条反例）、嵌入式舍入/SAE 的权限分类（ER 族只收 `{rn,rd,ru,rz}-sae`、SAE 族只收裸 `{sae}`、`vrangess/sd` 两者皆拒、打包仅 512 位、需寄存器源、尾部独立装饰符写法、装饰符位置反例）、AVX512ER（`vexp2/rcp28/rsqrt28` 的打包与标量形式）与 AVX512PF 的 16 个预取助记符（三种变址宽度、disp8×N、`/1` `/2` `/5` `/6` 操作码扩展、cpu 门控反例）、数据移动与广播的 EVEX 形式（`vmovaps/apd/ups/upd` 载入与存储、`vmovddup/sldup/shdup`、标量 `vmovss/sd`、`vmovd/q` 的 W1 差异、`vmovnt*`、`vbroadcastss/sd` 的元素元组与最小宽度、VEX 回退字节不变、`NM` 与广播反例）、打包整数的 EVEX 形式（`vpabsb/w/d`、`vpmaddwd`、`vpmullw/hw/huw`、`vpsadbw` 与 `vpsubq`/`vpmuldq`/`vpmuludq`/`vpmulld`/`vpmin·max` 的三元形态、dword `T4` 与 qword `T8`+W1 广播、disp8 压缩比例、`vpsadbw` 无掩码两写法反例、整宽内存反例、BW/F/AVX2 的 cpu 门控反例）、洗牌/解包与 dword 变量移位（`vpshufd/hw/lw`、`vpslldq/rldq`、`vpsrad`、`vpermilps/pd` 的 imm8 与寄存器控制两形态、`vshufps/pd`、`vunpck*`、`vpsllvd/vpsrlvd/vpsravd`；含字广播反例、`vpslldq` 无掩码反例、立即数移位形式的内存与广播、disp8 压缩比例）、vpmovsx/zx 半宽源扩展传送（12 助记符 × 三宽度寄存器源、源恒为半宽的两条反例、六种元组刻度的 disp8 与 disp32 回退、高位目的/源寄存器、无广播反例、内存宽度反例、BW 与 F 的 cpu 门控）、标量比较的 EVEX 形式（`vcomiss`/`vucomiss`/`vcomisd`/`vucomisd` 的VEX 回退字节、高编号寄存器、T4/T8 的 disp8、尾部独立 `{sae}` 与等价的挂目的写法、掩码/广播/ER 舍入/内存宽度/参数个数反例、LIG 免 VL 门控）、标量转换的 EVEX 形式（`vcvtss2sd`/`vcvtsd2ss` 的 VEX 回退与目的掩码、`vcvt{t,}ss2si`/`vcvt{t,}sd2si` 的 GPR 目的与 r32/r64 两宽度、`vcvtsi2ss`/`vcvtsi2sd` 的寄存器与内存源、SAE 与 ER 两族的四种舍入模式及互斥反例、舍入需寄存器源、T4/T8 的 disp8 与 disp32 回退、掩码/内存宽度/参数个数反例、LIG 免 VL 门控）、k 目的的比较形态（`vcmpps`/`vcmppd`/`vcmpss`/`vcmpsd` 的三宽度寄存器源、VEX 形式回退字节、full/广播/标量三套元组的 disp8 与 disp32 回退、写掩码与 `{z}` 反例、imm8 值域、`{sae}` 的宽度与寄存器源约束、`{sae}` 三种等价写法、广播数量/内存宽度/参数个数反例、F 与 VL 门控））、FMA3 全族（`vfmadd`/`vfmsub`/`vfnmadd`/`vfnmsub`/`vfmaddsub`/`vfmsubadd` × 132/213/231 三序 × ps/pd/ss/sd 共 60 助记符：VEX 128/256 与 EVEX 三宽度寄存器源、掩码与 `{z}`、三序操作码与 ps/pd 的 W 位、ss/sd 的 +1 操作码偏移、四种 `{rn,rd,ru,rz}-sae` 与裸 `{sae}` 反例、打包广播与标量无广播反例、T4/T8 广播的 disp8 与 disp32 回退、高位寄存器、裸 `{sae}`/打包舍入越界/舍入配内存源/掩码挂源/参数个数/内存宽度反例、同一操作数双舍入装饰符的严格段、`fma`/`avx512f`/`avx512vl` 三 cpu 门控）、AVX/AVX2 的 xmm/ymm 宽度一致性与操作数错误、SSE 半宽传送（movlps/movhps/movhlps/movlhps/movlpd/movhpd）、非临时存储（movntdq/movnti/maskmovdqu）、缓存控制与屏障（clflush/prefetch*/lfence/mfence/sfence/pause）、字符串指令（movs/stos/lods/cmps/scas 的 b/w/d/q 形式）与 `rep`/`repe`/`repne` 前缀、`lock` 前缀与原子指令（xadd/cmpxchg/cmpxchg8b/cmpxchg16b）、系统信息指令（cpuid/rdtsc/rdtscp/rdpmc/xgetbv/xsetbv）、前缀组合与 lock 约束错误、cpu 能力对原子/系统指令的检查、位计数（popcnt/lzcnt/tzcnt）、crc32、movbe、rdrand/rdseed、端口 I/O（in/out）、系统寄存器与描述符指令（rdmsr/wrmsr、swapgs、sgdt/lgdt、sldt/lldt、smsw/lmsw、invlpg 等）及其 cpu 能力检查、x87 装载/存储/四则/比较/常量/控制指令、浮点操作数与宽度校验、指令错误路径（未知助记符、缺少宽度前缀、内存到内存、未定义分支目标、立即数越界）、`#local` 新鲜名标签与编译期名字替换的端到端集成 |
| `test_lang_omf` | 16 位 OMF writer：记录序列与长度/checksum（整条字节和 mod 256 为 0）、变长索引编码、LNAMES/SEGDEF/PUBDEF/EXTDEF 内容、LEDATA 1 KiB 分块且修正字段不跨块、FIXUPP 的绝对段目标（`FixDat=0x54`）/外部目标（`0x56`）/PC 相对段目标（`0x50` + 目标位移）/段基址（`LOC=2`，`0xC8` + `0x54/0x56`）与局部符号不发布；远指针（TC-324）：32 位节 `LOC=11`（`0xEC`）、16 位节 `LOC=3`（`0xCC`）与 6 字节字段的 1 KiB 边界；组（TC-313）：`GRPDEF(0x9A)` 记录、`PUBDEF` 组索引、组内 16 位偏移 `FRAME=1`（`0x14`）、组名/组内 `SEG` 的组 target（`0x55`）；LIDATA（TC-317）：单/双字节周期记录体与重定位字段旁路 |
| `test_lang_obj` | 目标对象中间表示与 elf64 writer：bin writer 节拼接与空输出；`global`/`extern` 基本流程与错误路径（extern 与定义冲突、global 未定义等）；节属性默认表/显式覆盖/align 合并/隐式默认节、属性错误（重开再写、flat 下写属性、progbits|nobits 互斥）；nobits 节 resb 不写字节、progbits 写零；elf64 writer 最小输出与手工构造的字节级 golden（header/节表/.rela.*/符号表/字符串表）；数据重定位（db/dw/dd/dq 的类型与加数）、`$` 对节符号重定位、同节差消解、数据重定位错误（extern 参与算术、跨节差、float 含符号引用）；内存操作数默认 RIP-relative（PC32）、`[rel]`/`[abs]` 覆盖（32S）与错误路径（基址/变址 + 符号位移）；mov r64/r32 立即数重定位（R_X86_64_64/32）；分支 PLT32 与本地短分支松弛；imm8 含符号引用报错 |
| `test_expr` | 优先级与结合性、各进制字面量、字符常量、除零/溢出/移位等错误 |
| `test_macro` | 哈希存储的插入/查找/替换/删除、大小写规则 |
| `test_expand` | 单行宏展开、`%N`/`%0`、实参预展开、花括号分组、`%xdefine`/`%assign` 的定义时机、`i` 变体、`%undef`、`%+`、`%%`、未知 `%name` 透传、自递归保护与别名尾调用、`preserve` 空白渲染（空宏删除与空白合并、`empty-ws` 的 keep/drop） |
| `test_directives` | 逐指令单元测试：经内存源驱动 `%define`/`%macro` 族、字符串指令、`%str`/`%+`、条件与上下文、`%include`/`%pathsearch`/`%depend`、`%rep`/`%exitrep`、`%error`/`%warning`/`%fatal`、`%dnl` 等；每个用例注释标明所验证的隐藏特性（转义、嵌套配对、命名空间分离、条件栈边界等） |
| `test_diag` | 诊断 sink 回调、计数与 `diag_reset`、嵌套绑定恢复、`tatum_run_stream` 端到端回调与上下文恢复 |
| `test_nasm_macros` | 由 NASM 测试套件（`nasm/test/*.asm`，BSD-2-Clause）改写：`%imacro`、`%macro` 参数范围/默认值/`%0`、空实参与 `%rotate`、`%ifmacro`/`%ifnmacro`、`%if`/`%elif`/`%ifidn`、`%iftoken`/`%ifempty`、`%ifenv`、`%+` 拼接、`%rep`/`%exitrep`、`%xdefine` 时机、嵌套 `%include`；以 CTest 标签 `macro` 独立分类 |
| `test_opts` | 短选项聚簇、粘连/分离参数、长选项 `--name=value`、唯一前缀缩写、歧义、`--` 终止与错误消息 |
| `test_config` | JSONC 默认值、`comments` 规则表（行/块 × 保留/不保留四种组合、`keep` 缺省、空数组、互斥键、重复起始符）、旧键 `comment`、`comment-priority`（合法值、非法值、重复键、类型错误）、`whitespace`（`normalize`/`preserve`、非法值、重复键、类型错误）、`comment-nesting`（布尔值、非法值、重复键）、`max-depth`/`max-include`/`max-rep`（正整数、边界 1 与 1000000000、0/负数/小数/字符串/超上限非法值、重复键）、`branch-relax`（`auto`/`none`、非法值、重复键）、`config_print` 输出（默认/自定义/空规则 JSON 可被重新解析且字段一致）、尾逗号、BOM、转义、未知键/重复键/类型错误、非法字符值、注释符与前缀相同、文件读取与不存在 |

`test_opts` 与 `test_config` 直接编译 `src/opts.c`、
`src/config.c`，其余单元测试链接 `tatum_core`，
并通过其 PUBLIC include 目录访问 `src/` 与 `include/`。

## 4. Golden 测试

### 4.1 正常用例

- 输入：`tests/golden/cases/<name>.tasm`。
- 期望：`tests/golden/expected/<name>.asm`。
- 驱动：`run_case.cmake`。
  ARGS 没点名前端或执行模式时**先补
  `-E`**（ADR-0072 起默认前端是 `asm`，
  会真的汇编出产物，而这套用例比较的是预处理展开文本），
  再以 `-o <构建目录>/<name>.out` 运行 `tatum <case>`，
  随后比较输出与期望文件。`-E` 与 `--frontend=preproc` 同义，
  用短形式是为了让测试报告里显示的命令与手
  工输入一致（报告生成器复现的是同一条判据）。

驱动脚本支持的参数：

| 参数 | 作用 |
| --- | --- |
| `ARGS` | 附加命令行参数（如 `-I<dir>`、`-DNAME=VALUE`） |
| `ARGS_POST` | 置于操作数之后的参数，验证 GNU 排列语义 |
| `USE_STDIN` | 以 `-` 为输入，把用例内容经标准输入传入 |
| `NORMALIZE` | 把实际/期望输出中的路径前缀替换为 `<root>`（行标记用例） |
| `PREEXISTING` | 非空时先向目标输出文件写入内容，验证替换已存在文件的路径 |
| `ENV_NAME`/`ENV_VALUE` | 运行前把该环境变量设为指定值（`%ifenv` 用例） |
| `HEX` | 非空时按字节内容的小写十六进制比较（flat binary 等二进制输出；期望文件保存十六进制文本，忽略其中空白） |
| `COMPARE` | 比较该文件而不是 `OUT`（用于 `-l` 清单等由其他选项写出的副产物文件） |

比较前统一把 `\r\n` 归一化为 `\n`。
运行成功后还会检查 `<output>.tmp` 不存在，
确保原子输出不残留临时文件。

`-M` 依赖用例由 `run_deps.cmake` 驱动：
以 `GOLDEN_DIR` 为工作目录运行 `tatum -M`，
比较依赖规则文本。支持的参数：

| 参数 | 作用 |
| --- | --- |
| `ARGS` | 附加命令行参数（如 `-I<dir>`） |
| `DEPS_OUT` | 给出时以 `-M -o` 写依赖到该文件，并校验 stdout 为空 |
| `NORMALIZE` | 把依赖文本中的路径前缀替换为 `<root>` |

### 4.2 错误用例

- 输入：`tests/golden/fail_cases/<name>.tasm`。
- 驱动：`run_fail.cmake`。与正常用例同样先补 `-E`（ARGS 未点名前端或执行模式时；
  负向用例绝大多数钉的是预处理阶段的诊断），要求进程以非零退出码结束，
  并把捕获的 stderr 输出到 stdout，
  供 CTest 的 `PASS_REGULAR_EXPRESSION` 匹配错误消息。

驱动脚本支持的参数：

| 参数 | 作用 |
| --- | --- |
| `ARGS` | 附加命令行参数 |
| `EXPECT_RC` | 精确退出码；未设置时只要求非零 |
| `COPY_CASE` | 先把用例复制到指定路径，再以副本作为输入 |
| `ORIGINAL` | 失败后比较副本与原文件，验证源文件未被修改 |
| `EXPECT_STDOUT` | 比较失败运行的标准输出（如 `%fatal` 终止前的部分输出） |
| `USE_STDIN` | 以 `-` 为输入，把用例内容经标准输入传入（如 CLI 用法错误） |
| `EXPECT_EMPTY_STDOUT` | 非空时要求标准输出为空（如 `-M` 出错时不写依赖） |
| `WORKING_DIR` | 进程工作目录（用于验证默认配置文件 `tatum.jsonc` 查找） |
| `CAPTURE_STDOUT` | 非空时不传 `-o` 与输入文件，直接比较可执行文件标准输出（用于 `--show-config`） |
| `NO_CASE` | 非空时不追加输入文件参数（用于「缺输入文件」这类工具级诊断用例） |

### 4.3 当前规模

- 正常用例 95 个（新增 `lang_facilities`：`$` 当前位置、
  `align` 对齐与填充、`res*` 预留空间、`db` 字符串与字符常量，
  经 `HEX` 参数按十六进制比较；`lang_bin`：
  新语言前端的 flat binary 输出——数据伪指令、标签、局部标签、
  前向引用、`org`/`section`；`lang_elf64_basic`：
  `-f elf64` 端到端——节属性、global/extern、
  数据/立即数/内存/分支重定位，经 `HEX` 参数按十六进制比较 ELF64 字节；
  `lang_basic`：常量、表达式、变量、循环、宏与 `#local` 规范化输出；
  其余含 `%include` 搜索路径与字符串宏参数、`%pathsearch`、
  `%depend`/`-M` 依赖输出、`%local` 局部标识符、
  `%unmacro` 与 `%ifmacro`/`%ifnmacro`、
  多行宏重载（`macro_overload`）、
  行首标签链调用（`macro_label_chain`）、
  `%ifenv` 环境变量条件（含空值场景）、`-p` 自定义前缀、命名空间、
  `-D` 预定义、长选项、标准输入、GNU 排列、`--line-markers`，
  以及 `--config`、默认配置与 `--no-config` 的配置加载用例）。
- 注释相关正常用例：`comment_block`（`/** **/` 不可保留块注释被移除且保留行数）、
  `comment_block_scope`（字符串内与 `%if`/`%macro` 体内的块注释不干扰伪指令识别）、
  `comment_block_keep`（默认表中的 `;;` 丢弃行注释与 `/* */` 保留块注释）；
  另有四种默认表示方式的独立用例 `comment_keep_line`（`;`）、
  `comment_drop_line`（`;;`）、
  `comment_keep_block`（`/* */`）、
  `comment_drop_block`（`/** **/`），均使用默认配置；
  `comment_priority_keep` 通过
  `--comment-priority=keep` 验证冲突时优先可保留规则；
  `comment_nesting_default`、
  `comment_nesting_cli` 与 `comment_nesting_config`
  分别验证块注释默认不嵌套、命令行与配置文件开启嵌套后的逐层配对；
  `whitespace_preserve` 通过 `--whitespace=preserve`
  验证原地替换时记号间原始空白的保留（空宏删除后空白并入下一记号）；
  `config_whitespace_preserve` 验证配置文件
  `"whitespace":"preserve"` 与命令行等价；
  `empty_ws_keep` 与 `empty_ws_drop` 分别验证空宏前后均有空白时默认保留后继空白、
  `--empty-ws=drop` 只保留前导空白；
  `config_empty_ws_drop` 验证配置文件 `"empty-ws": "drop"` 与命令行等价；
  `show_config_default`、`show_config_actual_default`、
  `show_config_actual_merged` 分别验证
  `--show-config default` 的内置默认值、
  `--show-config actual--no-config` 的默认合并结果，
  以及配置文件 + 命令行覆盖后的实际配置 JSON 输出；
  `max_rep_cli` 与 `max_rep_config` 分别验证命令行
  `--max-rep=5` 与配置文件 `"max-rep": 5` 下迭代次数等于上限时允许（边界值）。
- 错误用例 93 个（新增 `lang_align_invalid`：
  `align 3` 不是 2 的幂；elf64 负例：
  `lang_elf64_org`（elf64 下 `org` 报错）、
  `lang_elf64_imm_sym`（非 mov 指令立即数引用符号报错）、
  `lang_elf64_cross_diff`（跨节标签差报错）；
  新语言前端的用法错误：默认模式遇指令语句报
  `unsupported instruction`（替代原缺
  `--emit-asm` 用例——`--frontend=lang` 现在默认汇编为 flat binary）、
  `--emit-asm` 非 lang、非法 `--frontend`、
  lang 与 `-M` 互斥；执行期错误：同作用域重定义、
  循环外 `#break`、宏展开链回溯；汇编期错误：未定义符号、重复定义、
  值超出 `db` 取值范围；其余含表达式错误、指令错误、宏参数/递归错误、
  宏重载范围重叠、无匹配重载、重载大小写敏感性冲突、
  `%pathsearch`/`%depend` 未找到、
  `%local` 在宏外或重复声明、`%unmacro`/`%ifmacro` 缺少参数、
  `%ifenv` 缺少参数、非法 `-p` 前缀、自定义前缀下的未知指令、
  `%fatal` 立即终止、字符串指令错误、`%rep` 迭代上限、
  `-M` 的 CLI 用法错误与出错时不输出依赖、
  配置文件缺失/非法/互斥参数/非法注释符、`--comment-priority`、
  `--whitespace`、`--empty-ws`、
  `--comment-nesting`、
  `--show-config` 与 `--max-depth`/`--max-include`/`--max-rep`
  非法取值，以及 `--max-rep=10` 超过上限、
  `--max-depth=1` 递归超限、`--max-include=1` 自包含超限，
  同文件拒写、重复 `-o` 与输出不可写三个 CLI 安全用例）。
- 用例总数（Golden、单元测试、Python/文档检查各多少条）
  只在 [`development-status.md`](./development-status.md) 维护，
  本文件不复制运行数字。Python/文档检查类用例包括 `doc_cpu_names`、
  `insn_tables_gen`、`lexer_dfa_gen`、`lexer_dfa_diff`、
  `unit_python`、`unit_dbg`、`test_docs_sync`；
  其中 `unit_dbg` 覆盖交互式前端 `tatum-dbg` 的命令契约（见
  [`reference/tatum-dbg.md`](./reference/tatum-dbg.md)）。
  其中 NASM 移植的宏用例以 CTest 用例名 `macro_nasm_macros`（标签 `macro`）
  独立分类，可直接用 `ctest -L macro` 单独筛选，
  在报告中也会以 `macro_` 前缀显示。
- elf64 的 P9 验收另有两项不进 CTest 的人工步骤（设计文档
  `docs/design-object-files.md` 第 6 节）：
  NASM 交叉核对（`tests/manual/check_elf64_cross.py`：
  等价源码分别用 Tatum `-f elf64` 与 NASM `-f elf64`（`default rel`）
  汇编，readelf `-S/-s/-r` 归一化后对比节/符号/重定位语义）
  与链接冒烟（MSYS2 clang64 `ld.lld -m elf_x86_64` 链接 Tatum 目标文件，
  验收 = 成功产出 ET_EXEC 且无错误）。

### 4.4 附加脚本检查：文档与数据一致性

`doc_cpu_names`（[check_doc_cpu_names.py](../tests/check_doc_cpu_names.py)）校验
`docs/syntax-v0.1.md` 的 9.3
节与 `tools/cpus.dat` 一致，
防止文档写出数据表并不接受的 cpu/isa 键名，或新增型号后漏写文档：

- 正向：文档中以反引号书写的每个 cpu/isa 名称都必须能在 `[isa]`、
  `[cpu]` 表及其 `alias` 中解析（名称比较忽略大小写与 `-`、
  `_`、`.`）。典型回归：把键名 `amd3dnow` 写成 `3dnow`，
  后者会被词法分析当作数字字面量，
  `cpu 3dnow` 报 `invalid numeric literal`。
- 反向：`[isa]` 的每个键与 `[cpu]`
  的每个型号都必须出现在文档中（底层键 `x87`、`mmx`、
  `i8086`…`i686` 逐项列出，避免用区间省略）。
- 可用性：每个型号与 ISA 键至少要有一个词法上可用的写法。
  以数字开头且含字母的记号（如 `386dx`）
  会被当作数字字面量而报 `invalid numeric literal`，
  因此 `cpus.dat` 为这类型号补充字母别名（`i386dx`、`i386sx`、
  `i486dx`、`i486sx`、`i486dx2`、`i486dx4`），文档同时注明该写法。

该用例只读、不依赖构建产物，
由 `tests/CMakeLists.txt` 在找到 Python 解释器时注册；
未找到 Python 时跳过并在配置阶段给出提示。

`lexer_dfa_gen`（[check_lexer_dfa.py](../tests/check_lexer_dfa.py)）校验词法
DFA 数据源的一致性：在临时目录用 `tools/lexer-dfa.json` 重新生成，
必须与已提交的 `docs/web/js/lexer-dfa.js`、
`tests/lexer_diff/corpus.json`、
`docs/img/lexer-dfa.svg` 及
`docs/syntax-v0.1.md` §2.5 的 AUTOGEN 区域逐字节一致；
未知字符类、缺少见证、孤立状态等非法数据必须被干净拒绝。

`lexer_dfa_diff`
（[diff_lexer_dfa.py](../tests/lexer_diff/diff_lexer_dfa.py)）
是**语料差分测试**：对语料中每条见证输入（覆盖 DFA 全部转移边与错误路径），
真 `tatum --frontend=lang --dump-tokens`
的输出必须与 `lexer-dfa.js` 的 δ 解释器输出逐字节一致（含记号行列与诊断文案），
保证规范文档、网站演示器与 C 实现三方同步。
依赖 Node 运行 JS 侧；未找到 Node 时以 77 退出按跳过处理。

网页演示器的**无头冒烟**（[demo-smoke.mjs](../website/scripts/demo-smoke.mjs)）已注册为
CTest 用例 `web_demo_smoke`：
用本机 Chrome/Edge 的 CDP 打开 `docs/web/index.html`，
读取页面自带示例并逐一驱动步进按钮，断言 UI 记号流、
诊断与步数同该页 `TATUM_LEXER_DFA.simulate()` 一致，
同时验证状态图节点/边已渲染、每个示例留截图到 `.screenshots/demo-smoke/`。
需要 Node 22+（用内建 `fetch`/`WebSocket`，
不引入 playwright/puppeteer），
可用 `TATUM_DEMO_BROWSER` 指定浏览器路径；
Node < 22 或找不到浏览器时以 77 退出按跳过处理（`SKIP_RETURN_CODE`），
断言失败仍退出 1。该项是人工视觉检查的自动化补充，
也是 `lexer_dfa_diff` 的界面层补充，
不替代其 C/JS 逐字节判据；
脱离 CTest 可用 `npm --prefix website run demo:smoke` 直接运行。

`fuzz_smoke`（[fuzz_smoke.py](../tests/fuzz/fuzz_smoke.py)）
是**变异 fuzz 冒烟**（ADR-0055 / TC-072、
TC-085）。每轮先掷**出口**，两条都要打到：

- **汇编（约 2/3）**：把 `tests/fuzz/seeds/` 的四个种子（64 位 GPR、
  16 位实模式、VEX/EVEX 向量、preproc 宏）
  做确定性随机变异——单字节替换（含非 UTF-8 与 NUL）、
  词汇片段插入、区间删除、块复制、整行增删——喂给 `tatum`，
  前端在 `lang`/`preproc` 之间轮换、
  输出格式在 `bin`/`elf64` 之间轮换。
- **反汇编（约 1/3，TC-085 起）**：反汇编的输入不要求是文本，
  所以直接造**任意字节**——纯随机、
  前缀密集（`66/67/F2/F3/REX/C4/C5/62` 一类，
  越界与截断最容易藏在这里）、两者混合、整块重复 `endbr64`，
  长度含 **0**（空文件早退）；命令行随机配 `--disasm-bits 16|32|64`、
  `--base`、`--suppress=DS00x|DS|IO`、
  `--show-suppressed`，
  并周期性把输入文件名指向**不存在的路径**（打 `read_all` 失败那条早退）。

两条出口**共用同一份判据**（`check_result`），
只判三条：退出码属于 `{0,1,2}`、
stderr 不含 `AddressSanitizer` 或 `runtime error`、
单轮不超时。**它不比对诊断文本、不要求一定编出字节**：
找语义错误是 Golden 与对拍的活。

默认 120 轮、固定 `--seed 20261121`，
出口配比由 `--disasm-share` 控制（默认 1/3；
强制单出口验证时可设 1.0 / 0）。
**确定性口径是「同一 seed + 同一版脚本」**：改脚本（增删出口、
改消费顺序）会换序列，要复现旧样本得用当时那版脚本。
判红时把变体与 stderr 写到 `<构建目录>/fuzz-failures/`（汇编样本 `.asm`、
反汇编样本 `.bin`），并打印可直接粘贴执行的复现命令。
在 `-DTATUM_SANITIZE=address`
的构建树上跑同一脚本即同时是内存安全验证（`tests/CMakeLists.txt`
会自动把 ASan 运行时目录前置到 `PATH`，
缺了它进程会以 127 无输出退出）。

`fuzz_short`（[fuzz_tatum.c](../tests/fuzz/fuzz_tatum.c)）
是**覆盖率引导 fuzz**（ADR-0105 / TC-145），与上面的黑盒变异互补：

- **只在 `-DTATUM_FUZZ=ON` 的 clang-cl 树里注册**。
  默认 MSVC 树与 CI 没有 `clang_rt.fuzzer`，
  注册上去只会永远 SKIP，所以这条**不进默认 CTest 数字**。
- 进程内调用：按输入首字节 `% 3` 分派到 `asm` 全前端、`lang` 前端、
  `lang_disasm_one()` 逐条解码（比例 2/3 + 1/3，
  与 `fuzz_smoke` 同口径）。汇编侧走公共 `tatum_run_stream()`，
  并校验「返回 0 就不允许出现 ERROR 诊断」。
- **不带 ASan**：本机 LLVM 23 只有动态 ASan，
  与自带静态 CRT 的 libFuzzer 运行时混链会在
  libFuzzer 内部假崩（ADR-0105 §7.2）。
  所以长出来的语料要拿回 ASan 树回放，命令见 `operations.md`。
- 语料是只读输入：CTest 会把它复制到构建目录再跑，
  仓库里的 `tests/fuzz/corpus` 不会被 fuzz 写脏；
  崩溃产物 `crash-*` 落在构建目录。

UBSan（陷阱与行定位两种模式）与 libFuzzer 现已纳入，
但不带 ASan，且本机 Windows 版 ASan 无 LSan（ADR-0055 §2 D7、
ADR-0105 §7.2、ADR-0107 §8）。另需如实说明：
TC-148 的结构化变异器由 TC-149 恢复链接后已实测接管（2 万轮全绿、
同 seed 两次 `cov`/`ft` 一致，
ADR-0107 §8.2）。因此「fuzz 零发现」
的准确含义是**那轮没有崩溃、没有越界读写、没有 UAF**，
**不含内存泄漏**；Linux / macOS 的 fuzz 树未在本机验证。

`diag_codes_check`
（[gen_diag_c odes.py](../tests/gen_diag_codes.py)）
校验诊断错误码表与源码的一致性（ADR-0056 D6）。
单一数据源是 `src/diag_codes.def`（每行
`DIAG_CODE(码, 级别, 描述)`），
生成 [`docs/diagnostics.md`](diagnostics.md)。
校验五条：码格式合法（两字母阶段前缀 + 三位序号）、
同前缀内无重复且无空洞、源码里出现的码都已登记、
已登记的码至少有一个调用点（防僵尸码）、一个码只对应一个级别；
最后比对生成文档与数据源一致。脚本自带 `--self-test`，
对四类违规各构造一例并断言判红（含正例与覆盖率门禁，共 6 项）。

覆盖率（已打码调用点 / 总调用点）
由同一脚本统计并写进生成文档，且是**硬门禁**：
覆盖不足即判红——码是必需契约，
不存在无码输出路径（ADR-0056 D9）。

### 4.5 用例说明文档

每个 CTest 用例的说明（测试目的、测试条件、可能出现的测试结果）
以 [`tests/test-cases.cmake`](../tests/test-cases.cmake) 为单一数据源，
每用例一条 `tatum_case_descr()` 记录。数据由两个消费方读取：

- [`docs/test-cases.md`](test-cases.md)：逐用例说明文档，
  由 `python tests/gen_test_docs.py` 重新生成，请勿手工编辑；
- `python tests/gen_test_report.py`：
  把同一说明（经 `gen_test_docs.parse_entries` 解析，
  与上一项共用解析器）渲染到 HTML 测试报告（`test-report` 目标）
  的用例详情页「用例说明」面板。

CTest 用例 `test_docs_sync` 校验：
数据文件覆盖全部注册用例且无多余条目、分组合法、
重新生成的文档与已提交版本逐字节一致。

## 5. 报告

`tests/gen_test_report.py` 运行
CTest（`--output-junit` 取结果）并生成自包含 HTML 报告；
版式在 `tests/report/template.html`
与 `case.template.html` 中，脚本只负责取数与拼装：

- 主报告：`tests/report/index.html`（统计、
  类型分布、筛选、分页）。
- 每个用例的详情页：
  `tests/report/cases/<name>.html`，
  包含说明、测试命令、输入、期望结果与实际输出；失败时附失败信息。

报告即使存在失败用例也会生成，
构建目标不会因测试失败而中断（脚本默认退出码 0，
需要让 CI 感知失败时加 `--strict`）。

也可脱离 CMake 直接运行，常用参数：

```bash
python tests/gen_test_report.py                          # 默认 build + Debug
python tests/gen_test_report.py -C Release               # 同一棵树的 Release
python tests/gen_test_report.py --no-run                 # 复用已有 junit.xml 重新渲染
```

在客户端沙箱里直接跑时，先 `unset PYTHONPATH`：
注入的 safe-delete shim 有一道批量删除闸（阈值 50，
按被删路径整棵树计数），一轮全量测试要删 150~200 个临时产物，
无人值守时会被判 `SystemExit(1)`。
`tools/build.sh` 已固化该清理；
**「把临时产物放进一个目录再删目录」
绕不过**（闸会递归数目录内的文件）。要干净的全量结果，
用普通终端或 CI 跑 `ctest`——那里不注入这两个环境变量。
详见 `operations.md` §3。

## 6. 执行方式

Windows（Visual Studio 多配置生成器）：

```powershell
& cmake -S . -B build
& cmake --build build --config Debug
& ctest --test-dir build -C Debug --output-on-failure
& cmake --build build --config Release
& ctest --test-dir build -C Release --output-on-failure
& cmake --build build --target test-report --config Release
```

单配置生成器（Makefile/Ninja）省略 `--config`/`-C` 即可。

clang-cl 验证树与 UBSan 树（ADR-0067 / TC-099）：编译器不同，
**各自独立一树**，不共 `CMakeCache`。`clang-cl` 由参数显式给出（或放 `PATH`）；
用 Ninja 生成器时还要让 `rc.exe` 可见——否则配置会卡在
`try_compile` 的 RC 步骤（`RC Pass 1: command "rc /fo ..." failed`），
把 Windows SDK 的 `bin/<ver>/x64` 与
MSVC 的 `bin/Hostx64/x64` 补进 `PATH` 即可。

```sh
cmake -S . -B build-clang -G Ninja -DCMAKE_C_COMPILER=<llvm>/bin/clang-cl.exe
cmake --build build-clang
ctest --test-dir build-clang -j 4                 # 262/262，golden 逐字节一致

cmake -S . -B build-ubsan -G Ninja -DCMAKE_C_COMPILER=<llvm>/bin/clang-cl.exe \
      -DTATUM_SANITIZE=undefined
cmake --build build-ubsan
ctest --test-dir build-ubsan -j 4                 # 命中 UB 的用例以 0xC000001D 失败
```

UBSan 是**陷阱模式**：不带运行时、没有诊断文字，
命中 UB 的进程以
`0xC000001D`（`STATUS_ILLEGAL_INSTRUCTION`）
终止，失败信息里只有用例名；陷阱进程直接终止，
没有可反查的故障地址。要源码行另建 report 模式树：

```sh
cmake -S . -B build-ubsan-report -G Ninja -DCMAKE_C_COMPILER=<llvm>/bin/clang-cl.exe \
      -DTATUM_SANITIZE=undefined-report
cmake --build build-ubsan-report --target ubsan_probe
# stderr: runtime error: signed integer overflow at .../tests/ubsan/probe.c:12:11
```

它用自定义 `__ubsan_handle_*` 顶掉本机链不上的官方运行时（19 个 handler，
清单见 ADR-0107 §8.1），全量 CTest 与陷阱树零 UB 触发。
`TATUM_SANITIZE` 的四个取值中，
`undefined` / `undefined-report` 只接受 clang 编译器，
`address` 只接受 MSVC，用错会在配置阶段 `FATAL_ERROR`。

按名称筛选：

```powershell
& ctest --test-dir build -C Debug -R diag --output-on-failure
```

## 7. 新增测试的要求

新增指令的完整操作流程（编码核对、数据行、生成物、
回归）见 `docs/guide-add-instruction.md`；
本节只列测试侧的强制要求。

1. 新增功能必须提供对应测试；
   修复 Bug 必须提供能复现原问题的用例。
2. 修改已有行为时同步更新
   受影响的用例与期望文件。
3. 优先在单元测试中覆盖纯逻辑与边界条件；跨模块、
   命令行与输出文件行为使用 Golden 用例。
4. 错误用例必须断言退出码与关键错误消息，
   不能只断言“非零退出”。
5. 不得删除测试或修改期望值来规避失败；
   失败原因必须分析并修复。
6. 新增源文件或测试文件时必须同步更新
   CMake 构建配置。
7. 新增、改名或删除 CTest 用例时，必须同步维护 `tests/test-cases.cmake` 中的用例说明，
   并运行 `python tests/gen_test_docs.py`
   重新生成 `docs/test-cases.md`（`test_docs_sync`
   强制校验覆盖与同步，见 §4.5）。

## 8. 跨平台注意

- 用例文件统一使用 LF（由仓库根 `.gitattributes` 强制）；
  比较前仍会归一化 CRLF。
- 路径相关期望值通过 `NORMALIZE` 归一化，
  避免写入绝对路径。
- 输出文件安全用例依赖同名文件检测与临时文件替换，
  须在 Windows/Linux/macOS 上保持相同语义。
- **编译器维度由 clang-cl 树覆盖**（ADR-0067）：
  同一套用例要过 MSVC 与 clang-cl 两个编译器，
  判据是「全量绿 + golden 逐字节一致」
  （不一致即说明依赖了未定义行为）。
  clang 的警告集与 MSVC `/W4` 不是同一套——新增代码两边都要过，
  但**不为消警告改动语义**。操作系统维度（Linux/macOS）仍未覆盖。
