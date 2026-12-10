---
title: 当前开发状态
doc_id: STATUS
version: 2.205
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: true
---

# 当前开发状态

> **快照日期：2026-12-10**。本文件是**当前状态快照**，只保留仍然有效的事实；每完成一个批次后整体重写。
> 完整历史见 [`development-log.md`](./development-log.md)（append-only，**禁止整读**，用 `grep -n '^## '` 定位）；文档定位见 [`context-map.md`](./context-map.md)；文档地图仅由 [`00-index.md`](./00-index.md) 维护。
>
> **会话启动阅读（P0）**：**先跑** `python tools/check_context_budget.py --boot`（估算加载 token；>20,000 时退出码 1，超限先把数字报给用户）→ 本文件全文 → `.ai/sessions/` 最新一份（先看 [`INDEX.md`](../.ai/sessions/INDEX.md)）→ 用 `context-map.md` 定位任务相关章节 → 只读 1–3 段。禁止整读 `development-log.md`、`test-cases.md`、`tools/insns.dat`、`src/lang_*tables.h` 与任何生成物；单次 `Read` 不超过 150 行。

## 当前阶段：P22（可维护性）`lang_asm`/`preproc` 模块拆分已收口

- **已完成**：P8 指令表基础设施、P9/P10 目标文件（elf64 / win64 / macho64 / elf32 / win32 / macho32）、P12 反汇编器（传统 / VEX / EVEX 三批）、P13 语言对齐决策批、P15 交互式前端 `tatum-dbg`、P18 执行与调试命令、P19 指令覆盖审计、P20 指令覆盖（含 AMX、Key Locker、SHA512/SM3/SM4、RAO-INT、未来 ISA）、P21 APX 前十七批（TC-230…TC-237、TC-239…TC-251、TC-253）、NASM 方言 `vcmpeq_oq*` 的 k 目标形式（TC-254）、标量 `vgetexpss/sd` 的三操作数 NDS（TC-255）、标量 `vreduce*`/`vrndscale*` 的三操作数 NDS 与标量 `vgetmant*`/`vgetexpsh` 的 `NOOPT`（TC-256）、VPCLMULQDQ 的 EVEX 128/256 位（TC-257）、反汇编对 EVEX 128/256 强制形式输出 `{evex}`（TC-258）、APX 条件族 `ccmp`/`ctest` 的 map4 SCC 编码（TC-259）、`lang_asm.c` 等模块的按职责拆分与内存原语收口（TC-260～TC-272，拆分清单见下表）、AMD FMA4 无数字名（TC-280）、宽数据伪指令与保留伪指令（TC-279）、`dt/do` 的 80/128 位浮点初值（TC-281）、AVX-512 通用族（TC-275）、FP16/AMX/`jmpabs`（TC-276）、系统/虚拟化范围决策（TC-277）、普查残余 VEX blend/3DNow/x87/AVX512BMM（TC-282）、形式级审计与承接补齐（TC-283…TC-288）。
- **未开工**：无；`bt` 族的 EVEX/NF 形状经确认不存在（ADR-0189）。

| 日期 | 卡片 | 内容 |
| --- | --- | --- |
| 2026-12-10 | TC-302 / ADR-0214 | `push imm` 显式尺寸：补 `0x66`；`push dword`（64 位）/`push qword`（16/32 位）改报错；矩阵 2269 |
| 2026-12-10 | TC-301 / ADR-0213 | NASM `-O0`/`-O1` 三档编码；`-O2`+ 零变化；矩阵 2244 |
| 2026-12-10 | TC-297–300 / ADR-0209–0212 | NASM `[absolute]`/`[list]`/`[warning]`/`[map]`；矩阵 2200 条 |
| 2026-12-05 | TC-292 / BUG-052 | Linux（Ubuntu 26.04 / GCC 15.2）首次全量构建 + CTest 各 287/287；修复 7 处被 MSVC 宽容遮蔽的跨平台缺陷，Windows 侧零变化；`build-release/` 加入 `.gitignore`；产物字节与 Golden/矩阵一致 |
| 2026-12-03 | TC-291 / ADR-0206 | 补 24 条显式写出隐式操作数的形式：blendv 族 `xmm,xmm/m128,xmm0` 8 行 + mwait 族 `eax,ecx`/`r32,edx,eax` 8 行（均标 `ASMONLY`）；新增 `K_FIXVEC` 与 `xmm0`/`ecx`/`edx` 固定类型词，FIXED 放行多操作数，末尾固定寄存器跳过 ModRM 改 while；诊断 517→517 码 / 908→911 调用点；生成表 4232→4240，矩阵 2150→2162、Python 452→453，审计 same 10760→10784、reject 110→86（24 非目标清零）；Debug/Release CTest 各 287/287 |
| 2026-12-03 | TC-290 / ADR-0204/0205 | 形式审计残留 7 条收口：APX ND 别名 4 行（`ASMONLY`）+ VEX MAP7 MSR imm32 3 行（`ILEAD`）；生成表 4225→4232，矩阵 2143→2150，审计 reject 117→110（86 宽松 + 24 非目标）；Debug/Release CTest 各 287/287 |
| 2026-12-03 | TC-288 | 剩余 reject 收口：XOP 长形式 15 行省略源、`vdpps ymm`、`vmovntdqa ymm/zmm`、`vinsert*/vextract* ymm` 4 行、标量 `vmovss/sd/sh` 与 `vcmpsh/vrcpsh/vrsqrtsh` 的 NDD/NOOPT 8 行、`pextrw m16`、SSE 形式 `N64` 与 4 个 32 位系统形式；生成表 4190→4225，矩阵 2125→2143、Python 450→451，审计 reject 187→117、same 10683→10753；Release/Debug CTest 各 287/287 |
| 2026-12-03 | TC-285～TC-287 | x87 显式 `st`/`st0,st` 与 XOP 省略源 18 行（`fcmov*`、`fcom/fcomp/fucom/fucomp`、`fxch`、`vfrcz*`）；AVX2 `vpsllvq/vpsrlvq` VEX 2 行与 6 个 `vpmovsx*/zx*` 源内存宽修正；AVX-512 变量移位 3 行、SM4 zmm 2 行、`vcmpph` 省略源 2 行、`vldmxcsr/vstmxcsr` 改 `m32`；生成表 4163→4190，矩阵 2095→2125、Python 447→450，形式审计 same 10575→10683、reject 265→187；Release/Debug CTest 各 287/287 |
| 2026-12-03 | TC-284 | SSSE3/SSE2 指令补 MMX 形式：18 助记符 / 18 行（`pabs*`、`paddq`、`palignr`、`phadd*`、`phsub*`、`pmaddubsw`、`pmulhrsw`、`pshufb`、`psign*`、`psubq`），能力按引入扩展挂 `sse2`/`ssse3`；生成表形式 4145→4163，矩阵 2086→2095、Python 446→447，Release/Debug CTest 各 287/287；形式级审计 reject 337→265 |
| 2026-12-03 | TC-283 | 形式级缺口审计（只读）：4063 个 NASM 签名生成 11374 个变体，same 10503 / reject 337 / diff 50 / 未定 167；候选缺口按 MMX、x87、隐式 `xmm0`、VEX/AVX2、AVX-512 分类，建议 TC-284…TC-287 |
| 2026-12-03 | TC-282 | 普查残补齐：`vpblendd`、`vblendvps/pd`、`vpblendvb`、`vpblendw`（VEX `/is4` 与立即数）、`pfrcpv`/`pfrsqrtv`、`ffreep`、`salc`、`vbmacor16x16x16`/`vbmacxor16x16x16` 共 11 助记符 / 16 行；生成表 1859→1870 助记符 / 4129→4145 形式，矩阵 2071→2086、Python 445→446，Release/Debug CTest 各 287/287 |
| 2026-12-03 | TC-275 / ADR-0200 | AVX-512 通用族：`vpcmp*` imm8 12 行、测试/置换/混合/最值/广播等 73 行、VEX 化 SSE4.2 4 行，共 55 助记符 / 89 行；64 个 `vpcmp<谓词><类型>` 别名走表查之后的解析器；生成表 1815 助记符 / 4081 形式，矩阵 2010、Python 439，Release/Debug CTest 各 287/287 |
| 2026-12-03 | TC-276 / ADR-0201 | FP16/4FMAPS/4VNNIW/AMX 转置与 `jmpabs`：26 行 / 23 助记符；新增 `kind=13`（`D5 00 A1 imm64`）与桶分类 5→6；`avx5124fmaps`/`avx5124vnniw` 两键（104→106）；生成表 1838/4107，矩阵 2040、Python 443，CTest 287/287 |
| 2026-12-03 | TC-277 / ADR-0202 | 系统/虚拟化范围决策：支持 21 助记符 / 22 行（`serialize`、`invpcid`、`wbnoinvd`、AMD SVM 九条、SGX 三条、SEV 两条、`clzero/rdpru/mwaitx/monitorx`）；MPX/RTM/Cyrix/PadLock/287/LWP/Intel 新扩展定为非目标；新增 9 键（106→115）；生成表 1859/4129，矩阵 2071、Python 445，CTest 287/287 |
| 2026-12-03 | TC-281 / ADR-0199 | `dt/do` 的 80/128 位浮点初值：新增 `src/lang_wide_float.c`（uint32 limb 任意精度、round-half-even + sticky），十进制/十六进制字面量精确转 80 位（显式整数位）与 128 位（隐式整数位）；溢出写 Inf、下溢写 0/次正规、`-0.0` 保留符号；`dy/dz` 仍报 `AS276`；诊断 517 码、908 调用点不变；矩阵新增 15 条至 1944 条、`test_lang_asm` 14395 checks、Release/Debug CTest 各 287/287 |
| 2026-12-03 | TC-279 / ADR-0198 | 宽数据伪指令与保留伪指令：`rest/reso/resy/resz` 复用 `asm_res`，宽度 10/16/32/64；`dt/do/dy/dz` 空写法仍 0 字节，字符串按元素宽度补零，整数按 NASM 报 `AS275`；`dt/do` 的浮点缺口由 TC-281 补上，`dy/dz` 浮点报 `AS276`；`%ifdirective` 8 个名字转 1；`dt` 节对齐取 2；诊断 515→517 码、902→908 调用点；Release/Debug CTest 各 287/287 |
| 2026-12-03 | TC-280 / ADR-0197 | AMD FMA4 无数字名：VEX `/is4` 从 XOP 放开到 VEX，允许 NDS/NDD 与三/四操作数；20 助记符 × 4 形式 = 80 行，W 只选内存位置；新增 `fma4` 能力键（仅 Bulldozer 家族）；反汇编固定四操作数；生成表 1740→1760 助记符 / 3912→3992 形式，矩阵 1910 条、Python 434 条、Release/Debug CTest 各 287/287 |


## 现状要点（计划依据）

- **指令数据**：`tools/insns.dat` 4940 行 / 4240 形式 / 1870 助记符；`cpus.dat` 的 `[isa]` 115 个键，能力掩码 128 位（两字，上限 128 键，只能在末尾追加）。仍无数据行 `feat` 的只有 `x87` 与 `avx512vl`。**统计缺口必须同时查数据表与手写分派表**：`insn_db_lookup()` 的表查发生在手写分派之前，两处登记会让手写实现被遮蔽（ADR-0026 §6）。
- **仍由手写编码器处理**：`in`/`out`、描述符指令（sgdt/sidt/lgdt/lidt/invlpg、sldt/str/lldt/ltr/verr/verw、smsw/lmsw）、字符串指令（movs/stos/lods/cmps/scas 的 b/w/d/q）、80286 族剩余 13 条。E 批评估结论：三类都暂不迁移（`design-insn-tables.md` §5）。
- **模式与门控**：`bits 16`/`bits 32`/`bits 64` 均已可用，8086 / 286 / 386 能力门控按助记符级收口；16/32 位边角无实质缺口，重定位在当前输出格式下不存在。移位计数 1 用 `D0`/`D1` 不是缺口。两条**等价编码**刻意不做（`xchg` 寄存器定向、`rep` 与 `0x66` 位次），见 `syntax-v0.1.md` §9.7。
- **编码覆盖**：AVX-512 F/BW/DQ/CD/ER/PF 与 VL 门控、掩码/广播/舍入装饰符权限均已按 SDM 校验；VEX/EVEX/REX2/XOP 等 13 类编码规格。反汇编器与传统映射、VEX、EVEX 已收口，残余 **4** 条文本表达力边界全是 rip-rel（`design-disassembler.md` §8）。
- **语言前端**：`lang` 前端（词法 / 语法 / 执行 / 汇编 / 反汇编）与 preproc（NASM 方言）双前端；诊断 **521 个码、923/923 调用点 100% 带码**，是硬门禁。
- **产物**：`tatum`（批处理）与 `tatum-dbg`（交互式前端：`A/D/O/B/W/Q/?`、`R/T/G/E/P/F/C/M/U`）。

## 下一步（建议顺序）

1. **形式级审计已正式收口（Accepted，2026-12-03）**：TC-283 起的形式级审计经 TC-284…TC-288、TC-290、TC-291 分批补齐后，337 条候选中的真实缺口全部清零；终测 same **10784** / reject **86** / diff 20 / nasm_fail 156。剩余 86 条**全部**为 NASM 宽松别名（含 AMX 32 位 21 条 / BUG-054、`pop cs`、r64/r8/r16 源宽度放宽），已逐族三方取证，结论冻结在 `docs/comparison/insn-form-gap-audit-2026-12.md` §1/§11（status: Accepted）与 ADR-0123/0204/0206。**无待办项，不要再对这 86 条重复复审或补码**；AMX 32 位若要补码须先立 ADR 改判 §4.2。
2. **REX2 扩面**：`add`、七条 `arith`、`mov`、`jmp`/`call`、`push`/`pop`（含 fs/gs 段寄存器）、`test`/`imul`/`mul`/`div`/`idiv`、`mov cr/dr`、一元/移位八族、`push imm`，以及 `lea` 与 `shld`/`shrd`/`bt` 族的行已标 `R2OK`；EGPR 内存基址/变址已放开（ADR-0184、ADR-0185、ADR-0186），32 位 EGPR 地址已放开（ADR-0187），8/16 位 EGPR 名字已放开（ADR-0188），`{rex2}` 与 `{vex}`/`{evex}`/`{nf}` 的冲突已统一为 `AS268`（ADR-0190）。REX2 接受面已收口。
2. **`bt` 族没有 EVEX/NF 形状**：APX 规范 Rev 7.0 §3.1.5 的提升清单不含该族；ADR-0189 已关闭留白，`bt` 族仅 REX2（ADR-0185）。
3. **P20 剩余候选 10 条已定性**：TC-252 逐条判为有意偏离或超范围，登记在 ADR-0074 §4.2 并由矩阵 `tc252-*` 的 `gap:` 标签锁定；今后若要补码须另开 ADR/TC 并定逐字节判据。
4. **维护性**：指令集侧无已知等长缺口；反汇编残余 4 条表达力边界（全为 rip-rel）不再作为待做项。`lang_asm.c`、`preproc.c`、`lang_obj.c`、`lang_disasm.c`、`lang_exec.c` 与 `cli.c` 已按职责拆分（TC-260～TC-265），`config`/`theme` 的重复扫描器已合并（TC-266）；分配器、UTF-8 编码器与两处大文件的本轮拆出已收口（TC-267～TC-270）。

## 未完成事项与遗留问题（仅未收口项）

| 事项 | 现状 | 去向 |
| --- | --- | --- |
| 清单（`-l`）可选增强 | 完整展开链、`%rep` 轮次与 `nobits` 的 `res*`/`align` 长度显示均已按 ADR-0063/0064/0106 落地 | `syntax-v0.1.md` §9.7 |
| E2/E3 迁移（若重启） | 需放弃「诊断不变」前提并同步 6 处断言 | `design-insn-tables.md` §5 |
| `vmovq` 的 EVEX 侧合并 GPR 与内存 | 长度无差（EVEX 前缀固定 4 字节），只差 W 位 | ADR-0042 D4 明确不做 |
| 内存安全 | ASan / UBSan（陷阱 + 行定位）/ 覆盖率引导 fuzz（ADR-0105 / TC-145）/ 结构化变异（TC-148 的 `LLVMFuzzerCustomMutator`，TC-149 验证接管）/ 压力基线均已落地。**真实缺口**：fuzz 输入与 ASan 不能同树生效（本机 LLVM 只有动态 ASan，混链在 libFuzzer 内部假崩；语料需回 ASan 树回放，命令见 `09-operations.md`）；无泄漏检测（Windows ASan 无 LSan）；输入规模无上限（T-02） | `08-security-privacy.md` §2；ADR-0055 §6、ADR-0105 §7.2 |
| 文件大小 / 行长无硬上限 | 压力基线只给数字不给上限；设上限会改配置项与 CLI 契约（红区） | `08-security-privacy.md` §2.1 |
| `tatum-dbg` 终端覆盖 | Windows Terminal、老 conhost 主路径、Linux 真终端清单 1–13 与老 conhost 第二终端同序列均已回执（2026-12-05 用户回执「AB 都工作正常」：着色、行编辑、中文删除、粘贴排队、历史、退出恢复 6 项 + 清单 4/9/10/11–13 正常；终端名/版本未提供）；`auto` 降级 / `DB010` / `CL024` 真终端分支无测试环境（用户回执「C 没有测试环境」，确定性探针字节证据仍在） | `09-operations.md` §3；ADR-0108/0109 |
| NASM 方言未支持项 | 均按 ADR-0074 §4.2 逐条登记：窄字段 `wrt`（`AS256`）、64 位 `[es:…]`（`AS056`）与 10 条审计候选、方括号伪指令 11 个全部支持（TC-294/297/298/299/300）；`-O0`/`-O1` 已按 ADR-0213 支持（TC-301）；`push imm` 的显式 `word`/`dword`/`qword` 尺寸已按 ADR-0214 支持（TC-302，反汇编仍不渲染该尺寸）；`%pragma`、`wrt` 一族、ELF bind/visibility、Mach-O `private_extern`、`struc`、`vcmpeq_oq*` 的 k 目标形式已完成（TC-109/126/128/129/130/254） | ADR-0074 §4.2 |
| 反汇编 4 条表达力边界 | 全部是 `rip-rel`；EVEX 128/256 的强制形式与 cpu 门控二义已由 `{evex}` 输出消除（ADR-0195） | `design-disassembler.md` §8/§8.1 |
| 反汇编吞吐（判据已立） | NFR-08 已由 ADR-0066 立起，TC-098 已落地；四档现为 11.3 / 21.4 / 8.5 / 123.1 MB/s（改前 4.4 / 6.6 / 3.1 / 12.4）。判据只给口径、不设数值门槛；再往上须先说清「输出量本身就是成本」并立新需求 | `03-requirements.md` NFR-08；ADR-0066；`design-disassembler.md` §8.8；`plan/roadmap.md` |
| 测试环境依赖 | **Linux（Ubuntu 26.04.1 / GCC 15.2.0，2026-12-05 实测）**：Debug/Release 全量构建零错误，CTest 各 **287/287**；9 项 NASM/iced 对拍曾因缺依赖 SKIP，补上 NASM 路径/源码与 iced-x86 后已全部 Passed；`lexer_dfa_diff` 因用户 PATH 无 Node 按 SKIP 77（带 Node 时 Passed），`unit_python` / `insn_tables_gen` 全 Passed。**Windows**：Node 已装 v22.23.4，`lexer_dfa_diff` / `nasm_diff_8086` / `iced_check_8086` 三项最近全 **Passed**（SKIP 77 仅是无 Node 时的兜底，本机未触发）；`lexer_diff/corpus.json` 不含 `\r` 是 `diff_lexer_dfa.py` 的有意口径（LF 由 `.gitattributes` 强制、比较前归一化 CRLF），非缺口。唯一真人工项：**网站演示器**（`docs/web/` 有 cases/expected/fail_cases，但无自动 runner、不在 CTest） | 网站演示器：人工；其余已自动 |
| 文件卫生 | 2026-12-03 已补 12 个文本跟踪文件的末尾换行（`script.js` 尾部 4 空格一并剥掉）；3 个有意保留：`tests/fuzz/corpus/disasm-evex.bin`（二进制语料按字节契约）、`docs/adr/0159-amx.md` 与 `.ai/sessions/archive/2026-11/SESSION-20261121-02.md`（冻结历史，补换行会触发无意义升版）。其它克隆若仍是 CRLF，重新签出一次即可 | 已收口 |

## 关键数字（2026-12-03，数值均由命令实测）

| 指标 | 数值 |
| --- | --- |
| `insns.dat` | 4946 行；4240 形式；1870 助记符；115 能力键 |
| 操作数类型词 / 编码规格 | 101 / 13 类（VEX、EVEX、SSE、FIXED、X87、GPR、BR、FAR、MOFFS、ENTER、3DNOW、XOP、REX2） |
| CTest | **287**（Debug/Release 均 287/287）；`fuzz_short` 只在 `-DTATUM_FUZZ=ON` 的 clang-cl 树注册，不计入 |
| 可执行产物 | 2 个：`tatum`、`tatum-dbg` |
| 单元测试 | 21 个：`test_lang_asm` **14615**、`test_lang_disasm` **11115**、`test_lang_obj` 713、`test_lang_pool` 2029、`test_lang_lexer` 264、`test_lang_parser` 251、`test_lang_exec` 146、`test_lineedit` 256、`test_theme` 162、`test_diag` 133、`test_config` 329、`test_console` 3、`test_exec` 164 等（逐项口径见 `testing.md`） |
| Python 黑盒 | `tatum` 455 条、`tatum-dbg` 70 条 |
| 诊断错误码 | **522** 个；覆盖率 **925/925（100%）**，硬门禁；`error` 不可抑制 |
| 受控文档 / ID 引用 / ADR | 286 份 / 5767 处 / 214 条（另有 1 份模板） |
| 需求 / 风险 | 103 FR + 8 NFR（全部在 `07-traceability.md` 有行）；9 条 RISK（7 活跃、2 已缓解） |
| 词法差分语料 | 100 条（`tests/lexer_diff/corpus.json`） |
| 内存安全 | ASan 3000 轮零发现（`assemble=1970 disasm=1030`）；UBSan 陷阱与行定位两模式零触发；libFuzzer 2 万轮全绿；无泄漏检测（Windows ASan 无 LSan） |
| 内存压力 | 地板 9.7 MB；源文本 ×19；`%rep` 上限内 9.9 MB；反汇编 ×2 |
| 反汇编吞吐 | `roundtrip` 4.7 MB/s、`known-repeat` 7.2、`random` 3.4、`prefix-dense` 13.1（Release 5 次中位；只给基线不给目标） |
| `AGENTS.md` 规模 | 174 行 / 12.9 KB（契约形态见 ADR-0008；`tools/check_context_budget.py` 上限 16 KB） |

## 构建与测试命令

Windows：`cmake`/`ctest` 不在 PATH 中，使用 Visual Studio 18 自带版本：

```sh
CMAKE="/c/Program Files/Microsoft Visual Studio/18/Enterprise/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
CTEST="/c/Program Files/Microsoft Visual Studio/18/Enterprise/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/ctest.exe"
"$CMAKE" --build build --config Debug
"$CTEST" --test-dir build -C Debug --output-on-failure
"$CMAKE" --build build --config Release
"$CTEST" --test-dir build -C Release --output-on-failure
python tests/check_insn_tables.py
```

Linux / macOS（单配置生成器，Release 需独立树 `build-release/`）：

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Debug
ctest --test-dir build -C Debug -j 8 --output-on-failure < /dev/null
cmake --build build-release --config Release
ctest --test-dir build-release -C Release -j 8 --output-on-failure < /dev/null
```

摘要模式（推荐；完整日志写入 `temp/`，成功只看尾部，失败只看对应日志末尾）：

```sh
mkdir -p temp
"$CMAKE" --build build --config Debug > temp/build-debug.log 2>&1; echo "build-debug rc=$?"
# 若 build rc 非 0，先 tail -40 temp/build-debug.log，不要继续 ctest
"$CTEST" --test-dir build -C Debug --output-on-failure > temp/ctest-debug.log 2>&1; echo "ctest-debug rc=$?"
tail -5 temp/ctest-debug.log
```

构建目录统一是仓库根的 `build/`；构建前 `unset https_proxy http_proxy`，跑 Python 测试前 `unset PYTHONPATH`（`09-operations.md` §3）。AI 工具/非交互 shell 与登录终端的环境差异（PATH、Python 解释器、注入 shim）处理见 `09-operations.md` §1.4/§1.5；Linux 单配置生成器下 Release 用独立的 `build-release/` 树。

## 文档地图与维护规则

- **文档地图**只在 [`00-index.md`](./00-index.md) §1 维护；**按需定位**用 [`context-map.md`](./context-map.md)（章节 → 行号区间 → 体量）。
- 本文件每批完成后**整体重写**，只放当前有效事实；完整编年追加到 `development-log.md`；单轮细节写 `.ai/sessions/`；运行数字必须由命令实测后填写（`AGENTS.md` §6）。
- 体积上限由 `tools/check_context_budget.py` 门禁：本文件 ≤ 20 KB、单份交接 ≤ 8 KB、单张任务卡 ≤ 24 KB。
