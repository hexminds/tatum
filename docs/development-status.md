---
title: 当前开发状态
doc_id: STATUS
version: 2.187
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-03
source_of_truth: true
---

# 当前开发状态

> **快照日期：2026-12-03**。本文件是**当前状态快照**，只保留仍然有效的事实；每完成一个批次后整体重写。
> 完整历史见 [`development-log.md`](./development-log.md)（append-only，**禁止整读**，用 `grep -n '^## '` 定位）；文档定位见 [`context-map.md`](./context-map.md)；文档地图仅由 [`00-index.md`](./00-index.md) 维护。
>
> **会话启动阅读（P0）**：**先跑** `python tools/check_context_budget.py --boot`（估算加载 token；>20,000 时退出码 1，超限先把数字报给用户）→ 本文件全文 → `.ai/sessions/` 最新一份（先看 [`INDEX.md`](../.ai/sessions/INDEX.md)）→ 用 `context-map.md` 定位任务相关章节 → 只读 1–3 段。禁止整读 `development-log.md`、`test-cases.md`、`tools/insns.dat`、`src/lang_*tables.h` 与任何生成物；单次 `Read` 不超过 150 行。

## 当前阶段：P22（可维护性）`lang_asm`/`preproc` 模块拆分已收口

- **已完成**：P8 指令表基础设施、P9/P10 目标文件（elf64 / win64 / macho64 / elf32 / win32 / macho32）、P12 反汇编器（传统 / VEX / EVEX 三批）、P13 语言对齐决策批、P15 交互式前端 `tatum-dbg`、P18 执行与调试命令、P19 指令覆盖审计、P20 指令覆盖（含 AMX、Key Locker、SHA512/SM3/SM4、RAO-INT、未来 ISA）、P21 APX 前十七批（TC-230…TC-237、TC-239…TC-251、TC-253）、NASM 方言 `vcmpeq_oq*` 的 k 目标形式（TC-254）、标量 `vgetexpss/sd` 的三操作数 NDS（TC-255）、标量 `vreduce*`/`vrndscale*` 的三操作数 NDS 与标量 `vgetmant*`/`vgetexpsh` 的 `NOOPT`（TC-256）、VPCLMULQDQ 的 EVEX 128/256 位（TC-257）、反汇编对 EVEX 128/256 强制形式输出 `{evex}`（TC-258）、APX 条件族 `ccmp`/`ctest` 的 map4 SCC 编码（TC-259）、`lang_asm.c` 等模块的按职责拆分与内存原语收口（TC-260～TC-272，拆分清单见下表）、AMD FMA4 无数字名（TC-280）、宽数据伪指令与保留伪指令（TC-279）、`dt/do` 的 80/128 位浮点初值（TC-281）、AVX-512 通用族（TC-275）、FP16/AMX/`jmpabs`（TC-276）、系统/虚拟化范围决策（TC-277）、普查残余 VEX blend/3DNow/x87/AVX512BMM（TC-282）、形式级审计与承接补齐（TC-283…TC-288）。
- **未开工**：无；`bt` 族的 EVEX/NF 形状经确认不存在（ADR-0189）。

| 日期 | 卡片 | 内容 |
| --- | --- | --- |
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
| 2026-12-02 | TC-272 | `lang_asm_encode.c` 的内存寻址编码与 `0x67` 地址前缀（`mode_addr_bits`～`resolve_rip_fixes`、`emit_addr_prefix`，510 行）搬进 `lang_asm_mem_encode.c`；仅 4 个函数去 `static` 并在内部头声明，编码字节、匹配顺序与诊断不变，Debug/Release 全量 CTest 全绿 |
| 2026-12-02 | TC-269 | `lang_asm_parse.c` 的内存寻址解析（`slice_single_reg`～`parse_mem_flat`，1087 行）原样搬进 `lang_asm_mem.c`；只把 `parse_mem`、`apply_seg_override`（供 `parse_operand` 调用）与 `expr_has_wrt` 去 `static` 并在内部头声明，其余 helper 随段留在新文件；解析判据、诊断顺序与行/列不变，Debug/Release 全量 CTest 全绿 |
| 2026-12-02 | TC-268 | `quote.c` 的 UTF-8 编码器去 `static` 改名 `quote_utf8_encode` 并在 `quote.h` 导出，`lineedit.c` 删除本地副本改用同一实现；码点编码字节、返回长度与显示宽度不变，Debug/Release 全量 CTest 全绿 |
| 2026-12-02 | TC-267 | 新增 `src/alloc.c/.h`：`lang_asm.c` 的 `xmalloc`/`xrealloc`、`lang_exec_value.c` 的 `exec_xmalloc`/`exec_xrealloc`、`lang_obj.c` 的 `obj_xmalloc`/`obj_xrealloc` 统一为 `tatum_xmalloc`/`tatum_xrealloc` 的单行转发；空尺寸按 1 字节与失败终止语义不变，公共头、诊断与输出不变，Debug/Release 全量 CTest 全绿 |
| 2026-12-02 | TC-266 | 抽出 `src/jsonc.c/.h`：`config.c` 与 `theme.c` 里重复的「跳过空白/行注释/块注释、维护行号」「`true`/`false` 关键字边界」「字母数字判据」合并为一份实现；两者的字符串解析因可接受语法不同（配置支持转义且超长截断、主题拒绝转义且超长报错）保持各自实现；`Cursor`/`TCursor` 仍持有原字段，仅 `skip_ws`/`tskip` 改调共享层；配置/主题的成功与失败输出、行号与消息不变，Debug/Release 全量 CTest 全绿 |
| 2026-12-02 | TC-265 | `cli.c` 的 1061 行 `cli_main` 按阶段拆为参数解析、配置合并、运行分派三个编译单元加 `cli_internal.h`：`cli_args.c` 管选项表/用法/解析与首次校验，`cli_config.c` 管主题与「命令行 > 文件 > 默认」合并及 `--show-config`，`cli_run.c` 管反汇编执行/前端归一化/输出名派生/运行；`cli.c` 只留编排；阶段间只经 `CliArgs` 传状态（`-1` = 继续）；CLI 选项、stdout/stderr 分流、诊断与退出码不变，Debug/Release 全量 CTest 全绿 |
| 2026-12-02 | TC-264 | `lang_exec.c` 按值/表达式/宏/语句拆为 4 个编译单元加内部头；冲突的 `xmalloc`/`xrealloc`/`decl_find`/`split_args` 改名 `exec_*`；`gen_diag_codes.py` 按符号可见性统计，诊断覆盖率维持 902/902，IR 与诊断不变，Debug/Release 全量 CTest 全绿 |
| 2026-12-02 | TC-263 | `lang_disasm.c`（3216 行、67 函数）按解码/渲染拆为 3 个编译单元加 `lang_disasm_internal.h`：入口与输出缓冲留在 `lang_disasm.c`，候选索引/前缀/ModRM/SIB/宽度与立即数进 `lang_disasm_decode.c`，寄存器名与各 kind 渲染进 `lang_disasm_render.c`；`{evex}` 判定（`evex_vex_shadow`）因 `INSN_FORMS` 每个编译单元各有一份 `static` 副本而必须随入口留在 `lang_disasm.c`；文本、`{evex}` 判定与 `db` 退化不变，Debug/Release 全量 CTest 全绿 |
| 2026-12-02 | TC-255 / ADR-0192 | 标量 `vgetexpss/sd` 由两操作数（vvvv 保留）改为 SDM/NASM 的三操作数 NDS，数据行标 `NOOPT` 关闭 NASM 省略中位展开；两操作数写法改为拒收；xref 改 `- - r`；反汇编随唯一源跟随，旧字节按 `xmm0` 源重解并可往返 |
| 2026-12-02 | TC-254 / ADR-0191 | `vcmpeq_oq*` 的 k 目标形式入谓词别名表：`eq_oq` 带 `CMP_TOK_KONLY`，目的必须是掩码寄存器（否则沿用 `AS121`）；VEX 形式继续拒收；编码复用基础 `vcmpps` 的 EVEX 形式，不改数据表、生成表与编码字节 |
| 2026-12-02 | TC-253 / ADR-0190 | `{rex2}` 与 `{vex}`/`{evex}`/`{nf}` 的任意组合统一报 `AS268`（冲突前移到操作数解析后、分派前，覆盖全部指令路径），不再落 `AS259`/`AS267`；文案补 `{vex}`；不改数据表、生成表与编码字节 |


## 现状要点（计划依据）

- **指令数据**：`tools/insns.dat` 4912 行 / 4225 形式 / 1870 助记符；`cpus.dat` 的 `[isa]` 115 个键，能力掩码 128 位（两字，上限 128 键，只能在末尾追加）。仍无数据行 `feat` 的只有 `x87` 与 `avx512vl`。**统计缺口必须同时查数据表与手写分派表**：`insn_db_lookup()` 的表查发生在手写分派之前，两处登记会让手写实现被遮蔽（ADR-0026 §6）。
- **仍由手写编码器处理**：`in`/`out`、描述符指令（sgdt/sidt/lgdt/lidt/invlpg、sldt/str/lldt/ltr/verr/verw、smsw/lmsw）、字符串指令（movs/stos/lods/cmps/scas 的 b/w/d/q）、80286 族剩余 13 条。E 批评估结论：三类都暂不迁移（`design-insn-tables.md` §5）。
- **模式与门控**：`bits 16`/`bits 32`/`bits 64` 均已可用，8086 / 286 / 386 能力门控按助记符级收口；16/32 位边角无实质缺口，重定位在当前输出格式下不存在。移位计数 1 用 `D0`/`D1` 不是缺口。两条**等价编码**刻意不做（`xchg` 寄存器定向、`rep` 与 `0x66` 位次），见 `syntax-v0.1.md` §9.7。
- **编码覆盖**：AVX-512 F/BW/DQ/CD/ER/PF 与 VL 门控、掩码/广播/舍入装饰符权限均已按 SDM 校验；VEX/EVEX/REX2/XOP 等 13 类编码规格。反汇编器与传统映射、VEX、EVEX 已收口，残余 **4** 条文本表达力边界全是 rip-rel（`design-disassembler.md` §8）。
- **语言前端**：`lang` 前端（词法 / 语法 / 执行 / 汇编 / 反汇编）与 preproc（NASM 方言）双前端；诊断 **517 个码、908/908 调用点 100% 带码**，是硬门禁。
- **产物**：`tatum`（批处理）与 `tatum-dbg`（交互式前端：`A/D/O/B/W/Q/?`、`R/T/G/E/P/F/C/M/U`）。

## 下一步（建议顺序）

1. **普查 2026-12 已收口**（TC-273…TC-279、TC-281、TC-275～277、TC-282），形式级审计完成（TC-283）、MMX 形式与 TC-285…TC-288 的形式缺口已补；TC-290 补掉最后 7 条真实缺口后，剩余 reject 110 条全部为 NASM 宽松 86 条（含 AMX 32 位 21 条与 `pop cs`）与固定寄存器/隐式 `xmm0` 非目标 24 条（审计 §11、ADR-0204）。AMX 32 位若要补码须先立 ADR 改判 §4.2。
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
| 内存安全 | ASan / UBSan / fuzz / 压力基线均已落地；缺结构化变异与覆盖率引导的进一步工作 | ADR-0055 §6；`08-security-privacy.md` §2 |
| 文件大小 / 行长无硬上限 | 压力基线只给数字不给上限；设上限会改配置项与 CLI 契约（红区） | `08-security-privacy.md` §2.1 |
| `tatum-dbg` 终端覆盖 | Windows Terminal 与老 conhost 主路径已回执；Linux xterm 未跑，老 conhost 第二终端同序列未回执 | `09-operations.md` §3；ADR-0108/0109 |
| NASM 方言未支持项 | 均按 ADR-0074 §4.2 逐条登记：`-O0`/`-O1`（`CL022`）、窄字段 `wrt`（`AS256`）、64 位 `[es:…]`（`AS056`）与 10 条审计候选；`%pragma`、`wrt` 一族、ELF bind/visibility、Mach-O `private_extern`、`struc`、`vcmpeq_oq*` 的 k 目标形式已完成（TC-109/126/128/129/130/254） | ADR-0074 §4.2 |
| 反汇编 4 条表达力边界 | 全部是 `rip-rel`；EVEX 128/256 的强制形式与 cpu 门控二义已由 `{evex}` 输出消除（ADR-0195） | `design-disassembler.md` §8/§8.1 |
| 反汇编吞吐无 NFR | 只有基线（4.7 / 3.4 MB/s），没有目标；再往上先立需求 | `design-disassembler.md` §8.3 |
| 测试环境依赖 | 差分测试依赖 Node（缺失 SKIP 77）；`corpus` 不含 `\r`；网站演示器需人工确认 | 保留 / 人工 |
| 文件卫生 | 8 个跟踪文件无末尾换行；其它克隆可能仍是 CRLF，重新签出一次即可 | 一次性 |

## 关键数字（2026-12-03，数值均由命令实测）

| 指标 | 数值 |
| --- | --- |
| `insns.dat` | 4927 行；4232 形式；1870 助记符；115 能力键 |
| 操作数类型词 / 编码规格 | 95 / 13 类（VEX、EVEX、SSE、FIXED、X87、GPR、BR、FAR、MOFFS、ENTER、3DNOW、XOP、REX2） |
| CTest | **287**（Debug/Release 均 287/287）；`fuzz_short` 只在 `-DTATUM_FUZZ=ON` 的 clang-cl 树注册，不计入 |
| 可执行产物 | 2 个：`tatum`、`tatum-dbg` |
| 单元测试 | 21 个：`test_lang_asm` **14397**、`test_lang_disasm` **11115**、`test_lang_obj` 713、`test_lang_pool` 2029、`test_lang_lexer` 264、`test_lang_parser` 251、`test_lang_exec` 146、`test_lineedit` 256、`test_theme` 162、`test_diag` 133、`test_config` 329、`test_console` 3、`test_exec` 164 等（逐项口径见 `testing.md`） |
| Python 黑盒 | `tatum` 652 条、`tatum-dbg` 70 条 |
| 诊断错误码 | **511** 个；覆盖率 **894/894（100%）**，硬门禁；`error` 不可抑制 |
| 受控文档 / ID 引用 / ADR | 277 份 / 5509 处 / 205 条（另有 1 份模板） |
| 需求 / 风险 | 103 FR + 8 NFR（全部在 `07-traceability.md` 有行）；9 条 RISK（7 活跃、2 已缓解） |
| 词法差分语料 | 100 条（`tests/lexer_diff/corpus.json`） |
| 内存安全 | ASan 3000 轮零发现（`assemble=1970 disasm=1030`）；UBSan 陷阱与行定位两模式零触发；libFuzzer 2 万轮全绿；无泄漏检测（Windows ASan 无 LSan） |
| 内存压力 | 地板 9.7 MB；源文本 ×19；`%rep` 上限内 9.9 MB；反汇编 ×2 |
| 反汇编吞吐 | `roundtrip` 4.7 MB/s、`known-repeat` 7.2、`random` 3.4、`prefix-dense` 13.1（Release 5 次中位；只给基线不给目标） |
| `AGENTS.md` 规模 | 174 行 / 12.9 KB（契约形态见 ADR-0008；`tools/check_context_budget.py` 上限 16 KB） |

## 构建与测试命令

`cmake`/`ctest` 不在 PATH 中，使用 Visual Studio 18 自带版本：

```sh
CMAKE="/c/Program Files/Microsoft Visual Studio/18/Enterprise/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
CTEST="/c/Program Files/Microsoft Visual Studio/18/Enterprise/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/ctest.exe"
"$CMAKE" --build build --config Debug
"$CTEST" --test-dir build -C Debug --output-on-failure
"$CMAKE" --build build --config Release
"$CTEST" --test-dir build -C Release --output-on-failure
python tests/check_insn_tables.py
```

摘要模式（推荐；完整日志写入 `temp/`，成功只看尾部，失败只看对应日志末尾）：

```sh
mkdir -p temp
"$CMAKE" --build build --config Debug > temp/build-debug.log 2>&1; echo "build-debug rc=$?"
# 若 build rc 非 0，先 tail -40 temp/build-debug.log，不要继续 ctest
"$CTEST" --test-dir build -C Debug --output-on-failure > temp/ctest-debug.log 2>&1; echo "ctest-debug rc=$?"
tail -5 temp/ctest-debug.log
```

构建目录统一是仓库根的 `build/`；构建前 `unset https_proxy http_proxy`，跑 Python 测试前 `unset PYTHONPATH`（`09-operations.md` §3）。

## 文档地图与维护规则

- **文档地图**只在 [`00-index.md`](./00-index.md) §1 维护；**按需定位**用 [`context-map.md`](./context-map.md)（章节 → 行号区间 → 体量）。
- 本文件每批完成后**整体重写**，只放当前有效事实；完整编年追加到 `development-log.md`；单轮细节写 `.ai/sessions/`；运行数字必须由命令实测后填写（`AGENTS.md` §6）。
- 体积上限由 `tools/check_context_budget.py` 门禁：本文件 ≤ 20 KB、单份交接 ≤ 8 KB、单张任务卡 ≤ 24 KB。
