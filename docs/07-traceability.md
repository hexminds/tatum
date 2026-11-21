---
title: 追踪矩阵
doc_id: TRACE
version: 0.55
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-21
source_of_truth: true
---

# 追踪矩阵

> 需求（[`03-requirements.md`](./03-requirements.md)）→ 设计 → ADR → 实现 → 测试
> 的全链路对照，对应 lucia 的 `07-traceability`。
>
> **校验**：`tests/check_docs.py` 要求 `03-requirements.md` 中定义的每个
> FR / NFR 在本文件有一行，缺行即失败。状态列必须与需求表一致。
| FR-90 | `syntax` §9.7、`guide-user-manual` §8.3、ADR-0060 | ADR-0060（Accepted，2026-11-21；D1 默认追加不加开关、D2 一列字节三列「条」不混单位、D3 类别在分派点标注、D4 `nobits` 与空段照列、D5 位置与列宽、§4 清单哨兵改按节头定位） | `src/lang_asm.c`（`LST_KIND_*`、`LstRec.kind`、`Asm.cur_kind`、`asm_stmt_inner` 十二个分派点、`render_listing_stats`）、`tests/unit/test_lang_asm.c`（`list_find_section` + 5 处哨兵改造 + 统计断言）、`tests/golden/expected/lang_listing.lst`（追加一节） | `test_lang_asm`（8588 → **8611**）、`golden_lang_listing`、Debug/Release ctest 262/262 | 已实现 |
| FR-91 | `syntax` §9.7、ADR-0061 | ADR-0061（Accepted，2026-11-21；D1 三条句法（必须占满）、D2 按元素宽度取低位、D3 六条边界、D4 新码 `AS239` 一类三文案、D5 与 `strict` 不交叉、D6 与 `& 0xFF` 同字节） | `src/lang_asm.c`（`asm_data` 的 `trunc(...)` 外壳剥离、`emit_data_value`/`emit_value` 的 `wrap`、`diag_codes.def` 的 `AS239`）、`tests/unit/test_lang_asm.c`（四宽度与算术写法并列 + 七条边界 + `db foo(1)` 回归） | `test_lang_asm`（8629 → **8657**）、Debug/Release ctest 262/262 | 已实现 |
| FR-92 | `syntax` §9.7、`guide-user-manual` §8.3、ADR-0062 | ADR-0062（Accepted，2026-11-21；D1 `行:列` 格式、D2 列号取标识符起始列、D3 去重键扩到列（修订 ADR-0034 D1）、D4 两级排序同步、D5 槽位零增长、D6 不兼容范围、D7 仍不覆盖读写区分） | `src/lang_asm.c`（`XrefRec`/`XrefSlot`/`XrefOrder`/`XrefAgg` 加列、`xref_hash`、`asm_note_ref` 调用点、两个比较器、xref 渲染 `%d:%d`）、`tests/unit/test_lang_asm.c`（16 位 bin 的 `4:13` + ADR-0034 三条性质改写）、`tests/golden/expected/lang_listing.lst` | `test_lang_asm`（8657 → **8656**，删掉「\`7, 7\` 不存在」一条）、`golden_lang_listing`、Debug/Release ctest 262/262 | 已实现 |

## 1. 功能需求矩阵

缩写：`insn` = `design-insn-tables.md`，`syntax` = `syntax-v0.1.md`，
`kw` = `keywords.md`，`macro` = `macro-system.md`，`asm` = `05-high-level-design.md`，
`obj` = `design-object-files.md`，`roadmap` = `plan/roadmap.md`。

| FR | 设计出处 | ADR | 实现 | 测试 | 状态 |
| --- | --- | --- | --- | --- | --- |
| FR-01 | `kw` §1；`syntax` §2 | — | `src/lexer.c`、`src/lang_lexer.c` | `test_lexer`、`test_lang_lexer`、`golden_escape`、`golden_comment` | 已实现 |
| FR-02 | `kw` §3 | ADR-0004 | `src/preproc.c`、`src/macro.c` | `test_macro`、`golden_define_basic`、`golden_define_param`、`golden_define_paren_zero` | 已实现 |
| FR-03 | `kw` §3 | ADR-0004 | `src/preproc.c` | `golden_xdefine`、`golden_icase` | 已实现 |
| FR-04 | `kw` §3 | — | `src/preproc.c`、`src/strutil.c` | `golden_concat`、`golden_str_defstr`、`golden_str_deftok`、`golden_str_strcat` | 已实现 |
| FR-05 | `kw` §1 | — | `src/lexer.c` | `golden_continuation`、`golden_comment_block`、`golden_comment_block_scope`、`golden_comment_nesting_default` | 已实现 |
| FR-06 | `kw` §4；`macro` §2–§4 | — | `src/preproc.c`、`src/macro.c` | `test_expand`、`golden_macro_basic`、`golden_macro_args`、`golden_fail_macro_recursive` | 已实现 |
| FR-07 | `kw` §4；`macro` §3.3 | ADR-0004 | `src/preproc.c` | `golden_macro_local`、`golden_macro_rotate`、`golden_macro_rep`、`golden_max_rep_cli` | 已实现 |
| FR-08 | `kw` §4 | — | `src/preproc.c` | `golden_ctx_stack`、`golden_fail_pop_empty` | 已实现 |
| FR-09 | `kw` §3 | — | `src/strutil.c`、`src/preproc.c` | `golden_str_strlen`、`golden_str_substr`、`golden_str_str`、`golden_fail_substr_range` | 已实现 |
| FR-10 | `kw` §6 | — | `src/preproc.c`、`src/expr.c` | `golden_if_basic`、`golden_if_nested`、`golden_ifidn`、`golden_cond_env` | 已实现 |
| FR-11 | `kw` §5 | — | `src/preproc.c`、`src/lang_lexer.c` | `golden_include_rel`、`golden_include_path`、`golden_pathsearch`、`golden_depend` | 已实现 |
| FR-12 | `kw` §4 | — | `src/preproc.c` | `golden_macro_overload`、`golden_fail_macro_overload_overlap`、`golden_macro_default_expr` | 已实现 |
| FR-13 | `kw` §3–§4 | — | `src/preproc.c` | `golden_namespace`、`golden_unmacro`、`golden_macro_name_refs` | 已实现 |
| FR-14 | `syntax` §9.1 | — | `src/lang_parser.c`、`src/lang_symbol.c` | `golden_lang_asm`、`golden_lang_asm_duplicate`、`golden_lang_asm_undefined` | 已实现 |
| FR-15 | `syntax` §9.2 | — | `src/lang_asm.c`、`src/lang_ir.c` | `golden_lang_bin`、`golden_lang_align_invalid`、`test_lang_asm` | 已实现 |
| FR-16 | `syntax` §9.3 | — | `src/lang_asm.c`、`src/lang_symbol.c` | `golden_lang_elf64_org`、`test_directives`、`doc_cpu_names` | 已实现 |
| FR-17 | `syntax` §7；`kw` §2 | — | `src/expr.c`、`src/lang_eval.c` | `test_expr`、`golden_fail_divzero`、`golden_fail_param_range` | 已实现 |
| FR-18 | `syntax` §9.4 | — | `src/lang_symbol.c` | `test_lang_symbol`、`golden_lang_redefinition`、`golden_lang_trace` | 已实现 |
| FR-19 | `syntax` §9 | — | `src/lang_parser.c`、`src/lang_ir.c` | `test_lang_parser`、`test_lang_exec`、`golden_lang_asm_insn` | 已实现 |
| FR-20 | `insn` §2–§3 | ADR-0001 | `tools/insns.dat`、`src/lang_insn_tables.h`（生成） | `insn_tables_gen`、`test_lang_asm` | 已实现 |
| FR-21 | `insn` §3 | ADR-0002 | `src/lang_asm.c` | `test_lang_asm`、`golden_lang_asm_range` | 已实现 |
| FR-22 | `insn` §4；`syntax` §9.6 | ADR-0001 | `tools/insns.dat`、`src/lang_asm.c` | `insn_tables_gen`、`test_lang_asm` | 已实现 |
| FR-23 | `insn` §5（B1） | ADR-0001 | `tools/insns.dat`、`src/lang_asm.c` | `test_lang_asm` | 已实现 |
| FR-24 | `insn` §5（C1） | ADR-0001 | `src/lang_asm.c` | `test_lang_asm` | 已实现 |
| FR-25 | `insn` §5（C2） | ADR-0001 | `src/lang_asm.c` | `test_lang_asm` | 已实现 |
| FR-26 | `insn` §5（B1.6） | ADR-0001 | `tools/insns.dat` | `test_lang_asm` | 已实现 |
| FR-27 | `insn` §5（B2.1–B2.2） | ADR-0001 | `tools/insns.dat` | `test_lang_asm` | 已实现 |
| FR-28 | `insn` §5（B2.3–B2.4） | ADR-0001 | `tools/insns.dat` | `test_lang_asm` | 已实现 |
| FR-29 | `insn` §5（B1.5） | ADR-0001 | `tools/insns.dat` | `test_lang_asm` | 已实现 |
| FR-30 | `insn` §5（B3）、`syntax` §9.3 | — | `src/lang_asm.c`、`tools/insns.dat` | `test_lang_asm`（VL 负例 + 标量豁免 + VEX 回退） | 已实现 |
| FR-31 | `insn` §5（B2.5）、`syntax` §9.7 | — | `tools/insns.dat`、`src/lang_asm.c` | `test_lang_asm`（F 族 + DQ 族 + vfpclass 广播 + 数量反例） | 已实现 |
| FR-32 | `insn` §4.1、`syntax` §9.6/§9.7 | — | `src/lang_asm.c`、`tools/insns.dat`、`tools/gen_insn_tables.py` | `test_lang_asm`（16 助记符 × 三宽度 + 寻址 + 高位寄存器 + 11 条反例） | 已实现 |
| FR-33 | `roadmap` §6（D1–D5） | — | `tools/insns.dat`（FMA3/F16C/AES-NI/BMI2/SSE4a） | `test_lang_asm`（明细见 FR-56/FR-58/FR-60/FR-62/FR-63） | 已实现 |
| FR-64 | `roadmap` §6（D6） | — | `tools/insns.dat`、`tools/regs.dat`（MMX 70 助记符 / mm 寄存器类） | `test_lang_asm`（明细见 FR-64 行） | 已实现 |
| FR-65 | `roadmap` §8（G1） | — | `tools/insns.dat`、`tools/regs.dat`、`tools/gen_cpu_tables.py`、`src/lang_asm.c`（`bits` 伪指令 / 16 位寻址 / 段寄存器） | `test_lang_asm`（16 位正反例 94 项，明细见 FR-65 行） | 已实现 |
| FR-34 | `syntax` §9.6 | ADR-0001 | `tools/insns.dat` | `test_lang_asm`、`golden_lang_asm_insn` | 已实现 |
| FR-35 | `syntax` §9.6 | — | `src/lang_asm.c` | `test_lang_asm`、`golden_lang_asm_range` | 已实现 |
| FR-36 | `syntax` §9.3；`kw` §7 | — | `tools/cpus.dat`、`src/lang_cpu_tables.h`（生成） | `doc_cpu_names`、`test_lang_asm` | 已实现 |
| FR-47 | `insn` §5（B4）、`syntax` §9.5 | ADR-0001 | `src/lang_asm.c`、`tools/insns.dat`、`tools/gen_insn_tables.py` | `test_lang_asm`（ER/SAE 权限矩阵 + 位置反例 + 尾部独立装饰符 + 广播位置） | 已实现 |
| FR-48 | `insn` §5（B4）、`syntax` §9.7 | ADR-0001 | `tools/insns.dat` | `test_lang_asm`（ER 族打包/标量 + 16 个 PF 助记符 + cpu 门控反例） | 已实现 |
| FR-49 | `insn` §5（B5）、`syntax` §9.7 | ADR-0001 | `tools/insns.dat` | `test_lang_asm`（VEX 回退 + 掩码/零合并 + disp8 压缩 + W1 差异 + 广播最小宽度 + VL/cpu 门控反例） | 已实现 |
| FR-50 | `insn` §5（B5）、`syntax` §9.7 | ADR-0001 | `tools/insns.dat` | `test_lang_asm`（16 助记符 × 三宽度 + dword `T4`/qword `T8` 广播 + disp8 压缩比例 + `vpsadbw` 无掩码反例 + 整宽内存反例 + cpu 门控反例） | 已实现 |
| FR-51 | `insn` §5（B5）、`syntax` §9.7 | ADR-0001 | `tools/insns.dat` | `test_lang_asm`（imm8 与寄存器控制两形态 + 广播矩阵 + `vpslldq` 无掩码反例 + 字广播反例 + 立即数移位的内存/广播 + cpu 门控） | 已实现 |
| FR-52 | `insn` §5（B5）、`syntax` §9.7 | ADR-0001 | `tools/insns.dat` | `test_lang_asm`（12 助记符 × 三宽度寄存器源 + 六种元组刻度的 disp8 + disp32 回退 + 高位寄存器 + 半宽源反例 + 广播反例 + 内存宽度反例 + BW/F 门控） | 已实现 |
| FR-53 | `insn` §5（B5）、`syntax` §9.7 | ADR-0001 | `tools/insns.dat`、`src/lang_asm.c`、`tools/gen_insn_tables.py` | `test_lang_asm`（VEX 回退字节 + 高编号寄存器 + T4/T8 的 disp8 + 尾部独立 `{sae}` + 等价挂目的写法 + 掩码/广播/ER 舍入/宽度/参数五类反例 + LIG 免 VL 门控） | 已实现 |
| FR-54 | `insn` §5（B5）、`syntax` §9.7 | ADR-0001 | `tools/insns.dat`、`src/lang_asm.c` | `test_lang_asm`（VEX 回退字节 + 高编号寄存器与 GPR 源 + 掩码 + SAE/ER 两族四模式 + 内存源 disp8 与 disp32 回退 + 舍入需寄存器源 + 宽度/参数反例 + LIG 免 VL 门控） | 已实现 |
| FR-55 | `insn` §5（B5）、`syntax` §9.6/§9.7 | ADR-0001 | `tools/insns.dat`、`src/lang_asm.c` | `test_lang_asm`（三宽度寄存器源 + VEX 回退字节 + full/广播/标量三套元组的 disp8 与 disp32 回退 + 写掩码与 `{z}` 反例 + imm8 值域 + `{sae}` 宽度与寄存器源约束 + 高编号源 + `{sae}` 三种等价写法 + 广播数量/内存宽度/参数个数反例 + F/VL 门控） | 已实现 |
| FR-56 | `insn` §5（D1）、`syntax` §9.6/§9.7 | ADR-0001 | `tools/insns.dat` | `test_lang_asm`（60 助记符 × VEX 128/256 与 EVEX 三宽 + 掩码与 `{z}` + 三序操作码 + ps/pd 的 W 位 + ss/sd 的 +1 偏移 + 四模式舍入 + 打包广播与标量无广播反例 + 内存宽度的 disp8 各刻度与 disp32 回退 + 高位寄存器 + 裸 `{sae}`/越界舍入/舍入配内存源/掩码挂源/参数个数反例 + 双舍入装饰符严格段 + fma/avx512f/avx512vl 三 cpu 门控） | 已实现 |
| FR-57 | `insn` §5（D1）、`syntax` §9.7 | ADR-0001 | `src/lang_asm.c` | `test_lang_asm`（`cpu avx512f` 下 EVEX 打包与标量 FMA 通过、`cpu avx512vl` 下高位寄存器通过、`cpu avx2` 与 `cpu avx512f` 下 128 位打包被拒）+ 10 个历史对拍套件零回归 | 已实现 |
| FR-58 | `insn` §5（D2）、`syntax` §9.6/§9.7 | ADR-0001 | `tools/insns.dat` | `test_lang_asm`（两助记符 × VEX 128/256 与 EVEX 三宽 + 掩码与 `{z}` + `hvm` 三档元组的 disp8 与 disp32 回退 + 高位寄存器 + 存储形式的寄存器/内存目的 + 存储 512 位 `{sae}` 与掩码并存 + 内存目的配舍入的反例 + 同宽/跨档宽度反例 + 广播反例 + `{rn-sae}` 反例 + 缺 imm8 反例 + f16c/avx512f/avx512vl 三 cpu 门控）+ NASM 3.02 对拍 76 例 | 已实现 |
| FR-59 | `insn` §5（D2）、`syntax` §9.6 | ADR-0001 | `src/lang_asm.c` | `test_lang_asm`（`vcvtps2ph` 存储形式的 `{sae}` 三种落点字节一致；`{rn-sae}` 被拒、舍入要求寄存器源、掩码挂源被拒）+ 10 个历史对拍套件零回归 | 已实现 |
| FR-60 | `insn` §5（D3）、`syntax` §9.3/§9.6/§9.7 | ADR-0001 | `tools/insns.dat`、`tools/cpus.dat`（`vaes` 键与型号行） | `test_lang_asm`（传统六条 + VEX 128/256 + EVEX 三宽度 + 高位寄存器 + disp8 64 字节刻度与 disp32 回退 + 型号门控 + `haswell`/`skylake-avx512`/`zen3` 无 VAES 反例 + 装饰符一律被拒）+ NASM 3.02 对拍 75 例 | 已实现 |
| FR-61 | `insn` §5（D3）、`syntax` §9.3 | ADR-0001 | `tools/gen_cpu_tables.py`、`tools/gen_insn_tables.py`、`src/lang_asm.c` | `test_lang_asm`（`cpu vaes` 同时编出 VAES 与传统 AES-NI、`cpu avx512f` 缺 VAES、组合诊断 `requires AVX-512F and VAES`）+ `check_doc_cpu_names.py`（42 个 isa 键） | 已实现 |
| FR-62 | `insn` §5（D4）、`syntax` §9.6/§9.7 | ADR-0001 | `tools/insns.dat`、`tools/gen_insn_tables.py`、`src/lang_asm.c` | `test_lang_asm`（八助记符 × W0/W1 + 寄存器/内存源 + 高编号寄存器 + disp8 与 disp32 回退 + BZHI 一族的 rm/vvvv 位序 + 省略内存尺寸 + 16 位与宽度混用反例 + vvvv 位置给内存的反例 + imm8 越界 + bmi1/sse42 门控）+ NASM 3.02 对拍 91 例 + iced-x86 1.22.0 解码 24 例 | 已实现 |
| FR-63 | `insn` §5（D5）、`syntax` §9.6/§9.7 | ADR-0001 | `tools/insns.dat`、`tools/gen_insn_tables.py`、`src/lang_asm.c` | `test_lang_asm`（四助记符的两形态 + 双立即数顺序与值域 + 高编号寄存器 + 存储形式的 m32/m64 与 disp8/disp32 + 省略内存尺寸 + `strict byte` 双立即数 + 无 EVEX/无 16 位/无内存源/操作数个数/strict 宽度反例 + sse3/sse41 门控）+ NASM 3.02 对拍 74 例 + iced-x86 1.22.0 解码 20 例 | 已实现 |
| FR-64 | `insn` §5（D6）、`syntax` §9.7 | ADR-0001 | `tools/insns.dat`、`tools/gen_insn_tables.py`、`tools/regs.dat`、`tools/gen_cpu_tables.py`、`src/lang_asm.c` | `test_lang_asm`（35 正例：mm 寄存器/内存、r8 基址的 REX.B、disp8 与 disp32、GPR 两个方向、imm8 移位、pextrw/pinsrw/pmovmskb、mm↔xmm 转换、emms；24 反例：mm/xmm 互换、mm8、内存宽度、movd+64 位 GPR、操作数个数与立即数范围、maskmovq/movntq 形状、k↔mm 双向误用、门控）+ NASM 3.02 对拍 188 例 + iced-x86 1.22.0 解码 25 例 | 已实现 |
| FR-65 | `insn` §5（G1）、`syntax` §9.3/§9.6/§9.7 | ADR-0001 | `src/lang_asm.c`（`bits` 伪指令、16 位 `mem_analyze`/`emit_modrm`、操作数大小前缀、rel16 分支、`build_rex` 拒绝、`asm_cpu` 位宽门控）、`tools/insns.dat`、`tools/regs.dat`（段寄存器）、`tools/gen_insn_tables.py`（`o16`/`o32`/`m64`、`B16`/`B64`、`K_SREG`/`K_SFIX`、`BR.sjmp`）、`tools/gen_cpu_tables.py`（`sreg`） | `test_lang_asm`（正例：默认 16 位操作数、8 种 16 位 rm 形态、disp8/disp16 边界、`[bp]` 强制 disp8=0、`push imm` 的 iw、rel16 与 rel8 松弛、`loop`/`jcxz`、字符串与端口指令无 66、段寄存器 8C/8E 与 push/pop、8086 无操作数指令、模式切换、`cpu 8086` 门控；反例：`bits 32`/`bits 128`/无值/多值、32/64 位操作数、`[eax]`/`[ax]`/`[bx*2]`/`[si+di]`/`[bx+bp]`、`[rel]`、`spl`/`r8w`、`movsq`、`cdqe`/`cqo`/`swapgs`、`[es]`）+ NASM 3.02 `[BITS 16]` 逐条对拍 122 例（114 例字节相同，7 例为 tatum 统一使用通用形式的等价编码、1 例为 tatum 不支持的 `short` 关键字） | 已实现 |
| FR-65 | `roadmap` §8（G5）、`insn` §5（G5）、`syntax` §9.6/§9.7 | ADR-0010 | `tools/insns.dat`（`shift4`/`rot` 各两条 `n1` 行、`rot` 组加 `rcl`/`rcr`、`sal` 与 `xlatb` 行）、`tools/gen_insn_tables.py`（`IMM_CODES` 追加 `n1`、`IMM_RANK` 秩表、`B16` 限定）、`src/lang_asm.c`（`IMM_N1` 的可选性判定与零字节发射、`prefix_kind` 的 `repz`/`repnz` 别名） | `test_lang_asm`（8 正例：`shl`/`shr`/`sar`/`rol`/`ror` 的 8/16 位 `,1` 编 `D0`/`D1`；5 反例：`cl`、其他常量、`strict byte`、符号计数落回 `C0`/`C1`；TC-005 追加 8 正例：`rcl`/`rcr` 的 `D1`/`D0` 与 `cl` 形式、`sal` 的 `D0`/`C1`、`xlatb`、`repz`/`repnz` 别名，2 条前缀反例用规范名报错）、`insn_tables_gen`（`n1` 行排在 `ibu` 行之后被拒绝 / 在前被接受）+ NASM 3.02 对拍 31 例 | 已实现 |
| FR-67 | `roadmap` §8（G2）、ADR-0009 §2、ADR-0024 §8、`syntax` §9.6/§9.7、`insn` §2/§5 | ADR-0009（类型词 `ptrfar` 的偏移宽度随模式见 ADR-0024 §8.2） | `src/lang_asm.c`（`Operand.seg`/`far`/`OP_FARPTR`、`parse_operand` 的修饰符与远指针分支、`emit_seg_prefix`、`emit_far_form`（偏移宽度按模式）、`OPF_MEM_MODE` 的宽度解析）、`tools/insns.dat`（`jmp`/`call` 的 `FAR` 与 `mfar` 行、`les`/`lds`）、`tools/gen_insn_tables.py`（`FAR` 规格、`ptrfar`/`mfar`/`mfarld` 类型词、`F_FAR`/`F_NOSHARE`/`F_MEM_MODE`、`D16`） | `test_lang_asm`（19 正例 + 10 负例 + S5b 的远指针/远间接段）、`golden_lang_seg_override`、`golden_lang_far_ptr` + NASM 3.02 与 iced-x86 1.22.0（16 位）双重核对 | 已实现 |
| FR-68 | `roadmap` §8（G5）、ADR-0010 §2(1)(2)、`syntax` §9.3/§9.7 | ADR-0010 | `tools/cpus.dat`（`[isa]` 追加 `i80186`、`i286.parent` 改指它、`80186`/`80188` 叶子改 `i80186`）、`tools/insns.dat`（17 条 186 专有行登记 `feat=i80186`） | `test_lang_asm`（8 反例：`cpu 8086` 下 `pusha`/`popa`/`insb`/`outsb`/`leave`/`push 0x10`/`imul bx, 3`/`shl ax, 3` 报 `requires 80186`；4 正例：`cpu 80186` 与 `cpu 286` 正常编码、`shl ax, cl` 与 `shl ax, 1` 不受影响；1 条反越权：`cpu 8086` 下 `movzx` 仍可编）、`insn_tables_gen`（拼错的扩展键被拒）+ NASM 3.02 对拍 12 例 | 已实现 |
| FR-69 | `roadmap` §8（G2）、`syntax` §9.6/§9.7、`insn` §2/§5 | —（纯数据补行，按 `adr/README` §1 免 ADR；见 TC-006） | `tools/insns.dat`（4 条近间接行 + `mfar`/`m16` 的行序约束）、`tools/gen_insn_tables.py`（`mfar`/`mfarld` 的 `mem_w` 4 → 2）、`src/lang_insn_tables.h`（生成） | `test_lang_asm`（22 正例 + 4 负例 + 5 条 64 位基线）、`golden_lang_indirect_near` + NASM 3.02 的 28 例逐字节对拍 + iced-x86 1.22.0（16 位）反汇编核对 | 已实现 |
| FR-70 | `syntax` §9.6/§9.7、`insn` §2/§5 | —（纯数据改标志位，按 `adr/README` §1 免 ADR；见 TC-007） | `tools/insns.dat`（`push`/`pop` 各 2 行：`m64` 加 `B64`、`m16` 加 `D16`）、`src/lang_insn_tables.h`（生成） | `test_lang_asm`（15 正例 + 4 负例 + 7 条 64 位基线）、`golden_lang_push_pop_16` + NASM 3.02 的 27 例逐字节对拍 + iced-x86 1.22.0（16 位）反汇编核对 | 已实现 |
| FR-71 | `syntax` §9.6/§9.7、`insn` §5、ADR-0011 | ADR-0011（Accepted，2026-11-18） | `src/lang_asm.c`（`enc_desc_rm`：`size_pfx` 与 64 位守卫）、`tests/unit/test_lang_asm.c`、`tests/golden/cases/lang_desc_rm_prefix.tasm` | `test_lang_asm`（18 正例 + 7 负例）、`golden_lang_desc_rm_prefix`（62 字节，bits 16/bits 64 两段） + NASM 3.02 逐字节对拍 + iced-x86 1.22.0 按对应位宽反汇编核对（18 条指令逐条还原） | 已实现 |
| FR-72 | `syntax` §9.6/§9.7、`insn` §2/§5、ADR-0012、ADR-0025 | ADR-0012（Accepted，2026-11-18；D1 短编码、D4 别名、D5 moffs 只接受常量偏移）+ ADR-0025（Accepted，2026-11-18；D1 短形式三模式、D2 `ibs` 符号扩展判据、D3 `push imm` 的 `iz`） | `tools/gen_insn_tables.py`（`K_MOFFS`/`E_AL`/`ENC_MOFFS_RE`/`/f` 后缀/3 个类型词/组宏串联运算；`ibs`/`n1` 的说明）、`tools/insns.dat`（+30 行；13 条短形式行去 `B16`、`$incdec gpr16` 改 `N64`、`push imm` 的 `68` 三行合一为 `iz`）、`src/lang_asm.c`（`match_moffs_desc`/`emit_moffs_form`/`/o` 取号；`imm8_ext_fits`/`imm_target_width`、`insn_imm_selectable` 的 `IBS` 分支、`emit_insn_form` 的 `ibs` 与 `iz.sgn`）、`src/lang_insn_tables.h`（生成）、`tests/golden/cases/lang_8086_short.tasm` | `test_lang_asm`（46 正例 + 2 负例 + bits 64 基线；TC-026 段 30 正例 + 2 负例，7810 → **7886** 项）、`golden_lang_8086_short`（**103 字节**）、`nasm_diff_8086`（306 例：same 279 / bytes 1 / tatum_err 10 / both_err 16）、`iced_check_8086`（276 例解码回读）+ NASM 3.02 三模式 sweep 213 例 | 已实现 |
| FR-73 | `syntax` §9.6/§9.7、`05` 前端分层、ADR-0013 | ADR-0013（Accepted，2026-11-18；修正 ADR-0009 §2(1) 的适用范围） | `src/lang_asm.c`（`PrefixKind` 扩 `PFX_ES/CS/SS/DS`、`prefix_kind` 走 `regs.dat`、`prefix_name` 改穷举、`prefix_byte` 补 4 个前缀字节、`validate_prefix` 加段前缀分支、新增 `is_seg_prefix`/`seg_overridable`/`seg_fixed_es`）、`tests/unit/test_lang_asm.c` | `test_lang_asm`（6 正例 + 10 负例）、`nasm_diff_8086`（299 例：same 249 / tatum_err 8 / … / mismatch 0，`cs stosb` 登记为刻意更严格）、`iced_check_8086`（278 例解码回读，0 mismatch） | 已实现 |
| FR-74 | `syntax` §9.6（长条件分支的展开、`0F` 映射的能力边界）/§9.7、`insn` §5、ADR-0012 | ADR-0012（Accepted，2026-11-18；D2 映射级门控、D3 展开而非报错） | `src/lang_asm.c`（`enc_insn_db` 的 `map != 0 && br == 0` 映射级门控、`cpu_allows` 的 286 专用文案、`enc_desc_rm`/`enc_desc_mem` 入口门控、`BranchRec.expand`、`branch_near` 三态、`emit_branch_form` 的展开分支）、`tools/insns.dat`（42 行 feature 列）、`src/lang_insn_tables.h`（生成）、`tests/golden/cases/lang_8086_branch.tasm` | `test_lang_asm`（门控矩阵 8086/286/386 三段 + 展开矩阵 7 条，7060 项）、`golden_lang_8086_branch`（220 字节）、`nasm_diff_8086`（299 例：same 275 / bytes 1 / tatum_err 8 / both_err 15 / mismatch 0）、`iced_check_8086`（276 例回读，0 mismatch） | 已实现 |
| FR-75 | `syntax` §9.3（`bits 16|32|64`）/§9.6（`bits 32` 模式小节）/§9.7、`insn` §5、ADR-0024 | ADR-0024（Accepted，2026-11-18；D1 只 flat binary、D2 三个默认值、D3 `B32`、D4 `pusha` 模式默认、D5 判据三态、D6 四件不做、§8 S5b 三处宽度随模式）；另有 ADR-0041（Accepted，2026-11-19；寄存器可用性校验从 `build_rex` 收到 `emit_insn_form` 唯一入口，覆盖 reg 字段与 SSE/MMX/x87/FIXED 形式，TC-043 修掉 `bits 32` 的静默错码） | `src/lang_asm.c`（`bits` 接受 32 + 格式约束、`build_rex`/`rel`/`enc_string`/宽度 8 的判据改三态、解析层地址寄存器三套、段超越与段前缀词放行、`f->b32` 过滤、`mode_skip`（BUG-021）、`emit_branch_form` 的 `ia` 与 `0x67`、`emit_moffs_form` 的偏移宽度与 `want_size_prefix`、`emit_far_form` 的偏移宽度、`OPF_MEM_MODE` 的宽度解析、`n64` 覆盖 `kind == 8`）、`tools/gen_insn_tables.py`（`B32` 旗标、`BR.A16|A32|A64` + `Form.ia`/`InsnForm.ia`、`F_MEM_MODE`、`ptrfar` 改名、`MOFFS` 去 `o32`/`B16` 改 `n64`）、`tools/insns.dat`（`push imm` 的 `68 iz`、`pusha`/`popa` 去 `o16`、`jcxz`/`jecxz`/`jrcxz`、`les`/`lds` 改 `gprW`+`N64`、6 条 MOFFS 行、`mfar` 去 `D16`/`B16`）、`src/lang_insn_tables.h`（生成，1058 助记符 / **2263** 形式） | `test_lang_asm`（S5a 段 40 正例 + 10 负例 + 6 回归；S5b 段 18 正例 + 3 负例 + 5 条清单断言，7764 → **7810** 项）、与 NASM 3.02 `bits 32` 逐例对拍 22 例（含 2 条负例）+ S5b 13 例、`nasm_diff_8086` 306 例、`iced_check_8086` 276 例（均 0 mismatch） | 已实现 |
| FR-76 | `syntax` §9.7、`insn` §5、ADR-0026 | ADR-0026（Accepted，2026-11-18；D1 只补三条、D2 `rm16s` 类型词、D3 `arpl` 的 `N64`+`N66`、D4 `invlpg` 门控 BUG-022、D5 三处偏离 NASM、§6 的缺口统计更正） | `tools/insns.dat`（`lar`/`lsl`/`arpl` 4 行 + 该节头注释）、`tools/gen_insn_tables.py`（类型词 `rm16s`）、`src/lang_insn_tables.h`（生成，1061 助记符 / **2266** 形式 / 81 类型词）、`src/lang_asm.c`（`enc_desc_mem` 增加 `feat` 参数、`invlpg` 传 `CPU_FEAT_I386`） | `test_lang_asm`（TC-027 段 15 正例 + 7 负例，7886 → **7940** 项）、与 NASM 3.02 三模式逐例对拍 66 例（含 2 条偏离）、`nasm_diff_8086` 306 例、`iced_check_8086` 276 例（均 0 mismatch） | 已实现 |
| FR-77 | `syntax` §9.7、ADR-0027 | ADR-0027（Accepted，2026-11-18；D1 偏移侧收符号、D2 段侧仍须常量、D3 不引入重定位、D4 值域留在发射期、§5 覆盖 ELF32/16 位目标的边界） | `src/lang_asm.c`（`parse_operand` 的远指针分支只拒 `se` 的符号、新文案；`emit_far_form` 的求值与值域不变）、`tests/unit/test_lang_asm.c`（TC-028 段 5 正例 + 3 负例，并改写原 `far pointer operands must be constants` 断言） | `test_lang_asm`（7940 → **7954** 项）、NASM 3.02 `-f bin` 五例逐字节（`bits 16` 三例 + 无 `org` 一例 + `bits 32` 一例） | 已实现 |
| FR-78 | `syntax` §9.5.1/§9.7、`guide-user-manual` §8.3、ADR-0028 | ADR-0028（Accepted，2026-11-18；D1 默认追加不加开关、D2 符号表定义序与地址同口径、D3 xref 只列有引用的、D4 唯一入口收集、D5 只写清单文件、D6 空表只留计数） | `src/lang_asm.c`（`XrefRec`/`Asm.xrefs`、`asm_note_ref`、`render_listing_symbols`、`asm_init`/`asm_dispose` 的初始化与释放）、`tests/unit/test_lang_asm.c`（4 处「清单结束」哨兵改造 + TC-029 段）、`tests/golden/expected/lang_listing.lst`（追加两节） | `test_lang_asm`（7954 → **7980**）、`golden_lang_listing`、Debug/Release ctest 232/232 | 已实现 |
| FR-79 | `syntax` §9.2/§9.7、ADR-0030 | ADR-0030（Accepted，2026-11-19；D1 `xchg r64` 短形式、D2 `les`/`lds` 显式宽度须与目的一致、D3 不做`xchg` 定向、D4 不做 `rep` 位次、D5 清单 `seg:off`） | `tools/insns.dat`（`xchg gpr64,rax` / `rax,gpr64` 两行）、`tools/gen_insn_tables.py`（新类型词 `rax`；`mfarld` 的 `mem_w = -3`）、`src/lang_asm.c`（`-3` 的宽度一致性判据、`lst_stmt_src` 的 `seg:off`）、`tests/unit/test_lang_asm.c`（TC-031 段） | `test_lang_asm`（7980 → **8008**）、NASM 3.02 `-f bin` 逐例、Debug/Release ctest 232/232 | 已实现 |
| FR-80 | `syntax` §2.4/§9.2/§9.3/§9.6/§9.7、`obj` §3.2/§5、`insn` §5 | ADR-0031（Accepted，2026-11-19；D1 `B8 io` 行、D2 32→64 立即数往返判据、D3 累加器短形式、D4 别名、D5 FS/GS 超越、D6 节对齐、D7 多字节字符常量、D8 `%assign` 静默） | `tools/insns.dat`（+5 行）、`src/lang_insn_tables.h`（生成）、`src/lang_asm.c`（`insn_imm_selectable` 三态 + 往返检查、`imm8_ext_fits` 宽度口径、`emit_gpr_form` 的越界文案、`x87_name_index`、64 位段超越门控、`decode_char_const`、`asm_data` 的字符串填充、`sec_default_attrs`）、`src/preproc.c`（`%assign` 告警条件）、`tests/unit/test_lang_asm.c`、`tests/unit/test_lang_obj.c`、`tests/unit/test_directives.c`、`tests/golden/expected/lang_elf64_basic.hex` | `test_lang_asm`（8008 → **8062**）、`test_lang_obj`（新增 obj6/obj7 的节对齐）、`test_directives`（`%assign` 静默重定义）、NASM 3.02 `-f bin` 60 例逐字节、`golden_lang_elf64_basic` 重生成、Debug/Release ctest 232/232 | 已实现 |
| FR-81 | `syntax` §9.3/§9.6/§9.7、`insn` §5 | ADR-0032（Accepted，2026-11-19；D1 `idz` 零扩展短形式、D2 `[reg*s]` 地址压缩、D3 不做通用择优层） | `tools/insns.dat`（`mov gpr64,imm` 增 `B8/o+idz` 一行）、`tools/gen_insn_tables.py`（`IMM_CODES`/`IMM_RANK` 增 `idz`；`ENC_GPR_RE` 接受 `idz`）、`src/lang_insn_tables.h`（生成）、`src/lang_asm.c`（`IMM_IDZ`、`imm_code_width`、`insn_imm_selectable` 的 `idz` 分支、发射 switch、`build_rex` 的 REX.W 抑制、`eval_scale` 白名单、地址项的 `[reg*s]` 改写）、`tests/unit/test_lang_asm.c`、`tests/golden/expected/lang_basic.hex` | `test_lang_asm`（8062 → **8094**）、20 例 `mov`/寻址与 NASM 3.02 逐字节、`golden_lang_cli_default_asm` 重生成、Debug/Release ctest 232/232 | 已实现 |
| FR-82 | `insn` 不涉及；设计记录见 ADR-0033 | ADR-0033（Accepted，2026-11-19；D1 桶数动态扩容、D2 global 排序二分、D3 重定位排序二分、D4 四项另立卡） | `src/lang_symbol.h`（`buckets` 改指针 + `nbuckets`）、`src/lang_symbol.c`（堆桶、`rehash`）、`src/lang_asm.c`（`NameIdx`/`name_idx_build`/`name_idx_find`；global 应用与 `asm_finalize_obj` 的重定位循环）、`tests/unit/test_lang_symbol.c` | `test_lang_symbol`（扩容后旧符号可查 + 查重不变）、全量 ctest Debug/Release 232/232（产物零变化的直接证据）、三档大输入耗时实测 | 已实现 |
| FR-83 | `insn` 不涉及；设计记录见 ADR-0034 | ADR-0034（Accepted，2026-11-19；D1 `(名字,行)` 开放寻址散列集、D2 排序分组、D3 聚合排序键含首次引用序、D4 三项不做） | `src/lang_asm.c`（`XrefSlot`/`xref_slots_grow`/`asm_note_ref`；`XrefOrder`/`XrefAgg` 与 `render_listing_symbols` 的聚合段）、`tests/unit/test_lang_asm.c` | `test_lang_asm`（同一行引用多符号的次序、重复引用只出现一次、组内行号升序）、`golden_lang_listing` 未改（清单逐字节不变的直接证据）、全量 ctest Debug/Release 232/232、10 万引用的 xref 开销 10.658s → 0.212s | 已实现 |
| FR-84 | `lang_exec` 的作用域；设计记录见 ADR-0035 | ADR-0035（Accepted，2026-11-19；D1 混合策略、D2 索引不复制名字、D3 沿父链逐层、D4 三项不做） | `src/lang_exec.c`（`ScopeSlot`/`Scope.tab`；`scope_hash`/`scope_tab_probe`/`scope_tab_find`/`scope_tab_grow`/`scope_tab_build`/`scope_tab_put`；`scope_*` 四个函数）、`tests/unit/test_lang_exec.c` | `test_lang_exec`（40 个常量跨建表与翻倍、大作用域内层遮蔽、大作用域重定义仍报错）、全量 ctest Debug/Release 232/232（解析结果零变化）、16k 常量 0.713s → 0.042s | 已实现 |
| FR-85 | 设计契约见 [`design-assembler-passes.md`](./design-assembler-passes.md) §3；决策记录见 ADR-0036 | ADR-0036（Accepted，2026-11-19；六条复用前提 + `--branch-relax none` 走原路径） | `src/lang_asm.c`（`relax_check_branches`/`relax_step` 交出 `Asm`；`lang_asm_assemble` 持有末轮布局、第二趟前集中重置）、`tests/unit/test_lang_asm.c` | `test_lang_asm`（`$` 在第二趟按自身位置求值、rel8→rel16 升级后清单字节与符号地址一致）、全量 ctest Debug/Release 232/232（产物零变化的直接证据）、20 万行无分支 0.498s → 0.382s、有分支 0.470s → 0.361s | 已实现 |
| FR-86 | 设计契约见 [`design-text-pool.md`](./design-text-pool.md) §2；决策记录见 ADR-0037 | ADR-0037（Accepted，2026-11-19；D1 池=去重+arena、D2 文本改借用、D3 `merge_local_refs` 降级指针复制、D4 三项不做） | `src/lang_pool.{h,c}`（新建）、`src/lang_lexer.{h,c}`（`LangTok.text` 改 `const char *`、`lang_lex` 增池参数、`lang_tokvec_free` 只放数组）、`src/lang_ast.{h,c}`（文本字段 const 化、删 `free`）、`src/lang_parser.c`（13 处 `str_dup` 改借用）、`src/lang_exec.{h,c}`（`Exec.pool`、8 处 `str_dup` 改借用/驻留、`lval_free` 与 `scope_free` 不释放文本、新鲜名驻留）、`src/lang_asm.{h,c}`（`Asm.pool`、`merge_local_refs` 快路径零分配 + `local_full_name` 驻留、`last_label` 借用）、`src/lang_run.c`（建池与释放）、`src/CMakeLists.txt`、`tests/unit/test_lang_pool.c`（新建）、另 5 个单测补池参数 | `test_lang_pool`（去重、长度口径含内嵌 NUL、跨块与超块长串、3000 项扩容后全部命中）、`test_lang_asm`（8112 → **8120**，局部引用合并的操作数/数据两种用法 + 与 NASM 逐字节一致）、全量 ctest Debug/Release 232/232（产物零变化的直接证据）、20 万行峰值内存 159 → **131 MB**、`--dump-tokens` 87 → **69 MB**、`--emit-asm` 156 → **128 MB** | 已实现 |
| FR-87 | 设计契约见 [`design-text-pool.md`](./design-text-pool.md) §2.2/§2.3；决策记录见 ADR-0038 | ADR-0038（Accepted，2026-11-19；D1 AST 别名词法向量、D2 精确容量实测否决、D3 IR 别名 AST、D4 `owned` 标志、D5 释放顺序硬约束） | `src/lang_ast.{h,c}`（`LangStmt.u.raw.owned`、`LangModule.toks`）、`src/lang_parser.{h,c}`（`lang_parse` 接管向量、`parse_raw` 记切片、`Parser.borrow_raw`）、`src/lang_ir.{h,c}`（`LangIrStmt.owned`、`lang_ir_push_slice`）、`src/lang_exec.c`（`subst_tokens` 的 `changed`、`exec_raw` 零改动快路径） | `test_lang_parser` 243 项、`test_lang_exec` 144 项、`test_lang_asm` 8120 项全部通过（产物零变化的直接证据）、全量 ctest Debug/Release 各 233/233、20 万行峰值内存 130.9 → **74.3 MB**、`--emit-asm` 128.1 → **71.0 MB**、耗时 0.262 → **0.221s** | 已实现 |
| FR-88 | `syntax` §8.4、`guide-user-manual` §2.2/§9.1、`kw` §3.1 | ADR-0039（Accepted，2026-11-19，v0.2；D1 层内继续/层间不级联、D2 词法恢复、D3 语句级同步、D4 执行跳过、D5 第一趟收全+跳出松弛轮仍跑第二趟、D6 `--max-errors`） | `src/diag.{h,c}`（`max_errors`/`over_limit`、`diag_set_max_errors`、`diag_over_limit`）、`include/tatum/tatum.h`（`TatumOptions.max_errors`、`TATUM_DEFAULT_MAX_ERRORS`）、`src/cli.c`（`--max-errors`、`parse_limit_allow_zero`）、`src/preproc.c`（`bind_diag` 传递上限）、`src/lang_lexer.c`（`scan_number`/`scan_string`/`scan_block_comment`/`scan_source` 四处恢复）、`src/lang_parser.c`（`sync_stmt`/`skip_brace_group`、`parse_stmt_list` 失败后同步）、`src/lang_exec.c`（`exec_list` 跳过失败语句）、`src/lang_asm.c`（`failed_stmt[]`、`asm_pass` 继续、`asm_validate_decls` 累计、`relax_check_branches` 累计、`list_new` 的 `sec = -1`） | `test_diag`（64 项，含上限与 `over_limit`）、`test_lang_lexer`（264 项，含恢复后的记号数）、`test_lang_parser`（251 项，含三错各报一条 + 好语句仍进 AST）、`test_lang_exec`（146 项）、`test_lang_asm`（8125 项，含清单回归）、`golden_lang_multi_{lex,parse,exec,asm}`、`golden_lang_max_errors{,_off}`、`golden_lang_dump_tokens_err` 重生成、`lexer_dfa_diff`（出错见证只比前缀）、全量 ctest Debug 239/239 | 已实现 |
| FR-89 | `diagnostics.md`（生成）、`design-disassembler.md` §8/§9、`reference/tatum-dbg.md` §6、`09-operations` §7 | ADR-0056（0.2，码与分级）、ADR-0057（按码抑制）、ADR-0058（`DS`/`DB` 与门禁第 7 条）、ADR-0059（作用域复审与 `CL020`） | `src/diag.c`（码兜底、抑制表、按码计数槽、`diag_report_suppressed`）、`src/diag.h`、`src/diag_suppress.h`、`src/diag_codes.def`、`src/diag_codes_table.h`（生成）、`src/disasm_cmd.c`（`disasm_sink`、`DS001`–`DS005`）、`src/dbg.c`（`dbg_sink`、`DB001`–`DB008`）、`src/cli.c`（`--suppress`/`--show-suppressed`/`--disasm`）、`src/config.c`、`src/preproc.c`（`bind_diag`/`finish_diag`） | `test_diag`（124 项）、`gen_diag_codes.py`（7 条校验 + `--self-test` 8/8）、`unit_dbg`（30 项）、`golden_cli_suppress_{warn,warn_keep,env,error}`、`golden_cli_show_suppressed`、`golden_disasm_*`（8 个）、全量 ctest 262/262 | 已实现 |
| FR-37 | `syntax` §9.5 | — | `src/lang_asm.c` | `golden_lang_basic`、`golden_lang_bin` | 已实现 |
| FR-38 | `obj` §2–§5 | — | `src/lang_obj.c` | `test_lang_obj`、`golden_lang_elf64_basic`、`golden_lang_elf64_cross_diff` | 已实现 |
| FR-39 | `kw` §7 | — | `src/cli.c`、`src/opts.c` | `test_opts`、`golden_cli_help`、`golden_cli_unknown_option` | 已实现 |
| FR-40 | `kw` §7–§8 | — | `src/config.c`、`src/opts.c` | `test_config`、`golden_config_default`、`golden_show_config_actual_merged` | 已实现 |
| FR-41 | `syntax` §9.5；`testing` §1 | — | `src/diag.c` | `test_diag`、`golden_fail_location`、`golden_fail_fatal` | 已实现 |
| FR-42 | `kw` §7 | ADR-0006 | `src/cli.c`、`src/lang_run.c` | `golden_lang_cli_branch_auto`、`golden_lang_cli_branch_none`、`golden_lang_cli_invalid_frontend` | 已实现 |
| FR-43 | `syntax` §9.5 | — | `src/cli.c`、`src/config.c` | `golden_cli_duplicate_output`、`golden_cli_empty_output`、`golden_cli_same_file`、`golden_cli_output_unwritable` | 已实现 |
| FR-66 | `syntax` §9.5/§9.5.1；`kw` §7 | — | `src/lang_asm.c`（清单记录与渲染）、`src/lang_run.c`（写出清单）、`src/cli.c`（`-l/--list` 与选项校验）、`src/outfile.c`（`outfile_same_path` 同名校验）、`include/tatum/tatum.h`（`list_file`） | `test_lang_asm`（清单文本结构、地址/字节/续行/段标记、空源码与 align/多段 62 项检查）、`golden_lang_listing`、`golden_lang_list_preproc`、`golden_lang_list_emit_asm`、`golden_lang_list_stdout`、`golden_lang_list_same_output`、`golden_lang_list_dump_tokens`、`golden_lang_list_duplicate`、`golden_lang_list_empty_name` | 已实现 |
| FR-44 | `insn` §6；`00-index.md` §1.4 | ADR-0003 | `tools/gen_insn_tables.py`、`tools/gen_cpu_tables.py`、`tests/gen_test_docs.py` | `insn_tables_gen`、`doc_cpu_names`、`test_docs_sync` | 已实现 |
| FR-45 | `syntax` §2.5 | ADR-0003 | `tools/gen_lexer_dfa.py`、`docs/web/js/lexer-dfa.js`（生成） | `lexer_dfa_gen`、`lexer_dfa_diff`、`golden_lang_dump_tokens` | 已实现 |
| FR-46 | `00-index`；`process/document-versioning.md` | ADR-0003 | `tests/check_docs.py`、`tests/doc_version.py`、`.githooks/pre-commit` | `check_docs`、`test_docs_sync` | 已实现 |

## 2. 非功能需求矩阵

| NFR | 设计出处 | 实现/约束 | 验收 | 状态 |
| --- | --- | --- | --- | --- |
| NFR-01 | `05-high-level-design.md` §7 | `CMakeLists.txt` 平台分支 | 各平台构建 + 完整 ctest（当前仅 Windows 实测） | 部分 |
| NFR-02 | `04-tech-selection.md` §4 | 无常量依赖；`compat.h` 隔离平台差异 | 依赖清单审查 | 已实现 |
| NFR-03 | `c-coding-style.md` §2.2 | `/W4`、`-Wall -Wextra -Wpedantic` | 构建日志零 warning | 已实现 |
| NFR-04 | `00-index.md` §1.4 | 各生成器 `--check` | `insn_tables_gen`、`doc_cpu_names`、`test_docs_sync`、`lexer_dfa_gen` | 已实现 |
| NFR-05 | `testing.md` §7 | 用例注释记录 NASM / iced-x86 版本 | 抽查用例注释与 `development-log.md` | 已实现 |
| NFR-06 | `syntax` §9.5 | `src/diag.c` | `golden_fail_location`、`test_diag` | 已实现 |
| NFR-07 | `adr/0029` §4 | `tools/bench_assemble.py`、`src/lang_asm.c`（`reg_lookup`） | 基线脚本人工核对（不入 CTest） | 已实现 |

## 3. 覆盖缺口

以下条目在需求表里是「未实现」或「部分」，此处集中说明影响，避免在矩阵
里被当成已完成：

| 条目 | 缺口 | 影响 | 去向 |
| --- | --- | --- | --- |
| NFR-01 | 仅 Windows + MSVC 有完整实测记录；Linux/macOS 未在近期验证 | 跨平台结论缺少证据 | 择机补跑 |

## 4. 维护规则

1. `03-requirements.md` 新增 FR/NFR 后，必须在本文件加一行；`check_docs.py`
   会检查覆盖。
2. 状态变更两处同时改；只改一处即视为文档不一致。
3. 测试列写**用例名**，不写「已测试」。新增用例覆盖旧缺口时同步更新。
4. 「未实现」条目的去向必须在 `plan/roadmap.md` 有对应任务组。
5. 本文件不复制用例说明——用例语义在 `test-cases.md`（生成物）。
