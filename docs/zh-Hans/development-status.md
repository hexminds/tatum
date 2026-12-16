---
title: 当前开发状态
doc_id: STATUS
version: 2.266
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-17
category: overview
source_of_truth: true
---

# 当前开发状态

> **快照日期：2026-12-17**。本文件是**当前状态快照**，
> 只保留仍然有效的事实；每完成一个批次后整体重写。
> 完整历史见 [`development-log.md`](./development-log.md)（append-only，
> **禁止整读**，用 `grep -n '^## '` 定位）；
> 文档定位见 [`context-map.md`](./context-map.md)；
> 文档地图仅由 [`index.md`](./index.md) 维护。
>
> **会话启动阅读（P0）**：**先跑** `python tools/check_context_budget.py --boot`（估算加载
> token；>20,000 时退出码 1，超限先把数字报给用户）
> → 本文件全文 → `.ai/sessions/` 最新一份（先看
> [`INDEX.md`](../.ai/sessions/INDEX.md)）
> → 用 `context-map.md` 定位任务相关章节 → 只读 1–3 段。
> 禁止整读 `development-log.md`、`adr/README.md`、`test-cases.md`、
> `tools/insns.dat`、`src/lang_*tables.h` 与任何生成物（`adr/README.md` 只读 §3 主表定位，
> 摘要进 `adr/digests/` 分卷）；单次 `Read` 不超过 150 行。

## 当前阶段：P26-M1 已完成（`TC-382`）——裸机 ELF 内核链接（P25 已完成；P24 Windows 已完成，M7 暂缓）

- **已完成**：P8 指令表基础设施、P9/P10 目标文件（elf64 / win64 / macho64 /
  elf32 / win32 / macho32）、P12 反汇编器（传统 / VEX / EVEX 三批）、
  P13 语言对齐决策批、P15 交互式前端 `tatum-dbg`、P18 执行与调试命令、P19 指令覆盖审计、
  P20 指令覆盖（含 AMX、Key Locker、SHA512/SM3/SM4、RAO-INT、未来 ISA）、
  链接器 `tatum-link` 首批 PE32+（TC-308 / ADR-0219）、
  ELF64 静态/glibc 动态（TC-309 / ADR-0220）与 Mach-O 64 静态/libSystem
  动态（TC-310 / ADR-0221）、32 位三格式 PE32/ELF32/Mach-O 32（TC-311 / ADR-0222）、
  16 位 DOS OMF → MZ EXE/`.COM`（TC-312 / ADR-0223）
  与 Microsoft Library 按需拉取（TC-318）、32 位 OMF writer（TC-319 / ADR-0224）、
  P21 APX 前十七批（TC-230…TC-237、TC-239…TC-251、TC-253）、
  NASM 方言 `vcmpeq_oq*` 的 k 目标形式（TC-254）、标量 `vgetexpss/sd` 的三操作数 NDS（TC-255）、
  标量 `vreduce*`/`vrndscale*` 的三操作数 NDS 与标量 `vgetmant*`/`vgetexpsh`
  的 `NOOPT`（TC-256）、VPCLMULQDQ 的 EVEX 128/256 位（TC-257）、
  反汇编对 EVEX 128/256 强制形式输出 `{evex}`（TC-258）、APX 条件族 `ccmp`/`ctest`
  的 map4 SCC 编码（TC-259）、`lang_asm.c` 等模块的按职责拆分与内存原语收口（TC-260～TC-272，
  拆分清单见下表）、AMD FMA4 无数字名（TC-280）、宽数据伪指令与保留伪指令（TC-279）、
  `dt/do` 的 80/128 位浮点初值（TC-281）、AVX-512 通用族（TC-275）、
  FP16/AMX/`jmpabs`（TC-276）、系统/虚拟化范围决策（TC-277）、普查残余 VEX
  blend/3DNow/x87/AVX512BMM（TC-282）、形式级审计与承接补齐（TC-283…TC-288）、
  OMF 归档工具 `tatum-ar`（TC-321 / ADR-0226）与增量操作（TC-322 / ADR-0227）、
  宪章能力表现状校准（TC-323 / ADR-0228）、OMF 远指针 `LOC=11`/`LOC=3`（TC-324 / ADR-0229）、
  32 位段基址 `LOC=13`（TC-325 / ADR-0230）、MASM 完整化 B1/B2（TC-326/TC-327 / ADR-0231）
  与 B3（TC-328）、B4 的嵌套 `DUP`（TC-329）、宽数据伪指令/浮点字面量（TC-330）、结构/类型（TC-331）、B5 过程模型（TC-364）、B6 段模型/目标文件输出（TC-365 / ADR-0236）、第四阶段 HLL/OPTION/SEH（TC-366 / ADR-0237）、
  MASM CLI 与类型名数据伪指令（TC-367）、COFF64 `REL32_1..5` 与 `lea` RIP 相对寻址（TC-368），
  以及 P23 `matum` 全链路自举护航（M1–M4：TC-369、TC-371、TC-372、TC-373）、
  P25-M2 MASM x64 系统/内核审计（点名的指令与伪指令均已覆盖）及其发现的 `(type PTR [reg]).field` 缺口（TC-379 / ADR-0239），
  P25-M3 链接器压测覆盖（TC-380：多函数 SEH `.pdata`、COFF 长符号名、静态库+导入库双库），
  以及 P25-M1 下游回归与文档站同步（TC-381：`matum` 326/326、L1 固定点、无 SDK 链接、站点已部署）、
  P26-M1 裸机/高半核 ELF 内核链接（TC-382 / ADR-0240：地址宽度溢出护栏与 `--lma-base` VMA/LMA 分离）。
- **未开工**：P26-M2（轻量链接脚本/自定义节序，触发条件见 ADR-0240 §5）；`bt` 族的 EVEX/NF 形状经确认不存在（ADR-0189）。

| 日期 | 卡片 | 内容 |
| --- | --- | --- |
| 2026-12-17 | TC-382 / ADR-0240 | P26-M1 裸机 ELF 内核链接：`--image-base`/`--lma-base` 位宽溢出护栏（`LK008`）、静态 ELF `--lma-base` VMA/LMA 分离（`PT_LOAD p_paddr = lma_base + 偏移`）、高半核基址回归锁定；`test_link_elf` 117/117、`elf64_e2e` 全宿主结构 PASS；诊断调用点 1501→1506；Debug/Release ctest 308/308 |
| 2026-12-17 | TC-381 | P25-M1 下游回归 + 文档站同步（L0）：重建含 TC-379 的 Release；`matum` HEAD 临时副本 L1/L2 固定点（`14553AE1…`）、无 SDK 链接 `rc=0`、32 分类 326/326；站点重建并部署 |
| --- | --- | --- |
| 2026-12-16 | TC-378 | `tools/insns.dat` 新增 `iretw`/`iretd`/`iretq`，重生成 `lang_insn_tables.h`（1873 助记符、4243 形式）、`nasm_unimplemented.dat` 与 `lang_asm_reserved.h`（459 missing）；补 16/32/64 位单测与 `TestMasmSyntax.test_masm_win64_iretq`；`check_insn_tables.py`、NASM/iced 与 Debug/Release ctest 308/308 通过 |
| --- | --- | --- |
| 2026-12-17 | TC-379 / ADR-0239 | P25-M2 MASM x64 系统/内核审计（点名指令与伪指令均已支持）及类型化指针成员访问缺口：在 `parse_operand`（`src/lang_asm_parse.c`）新增 `(type PTR [mem]).field` 记号改写，复用既有内存路径产出 `[mem+offset]`；16 位 `8B 47 02`、win64 `66 8B 43 02`（与 ML64 逐字节相同）。重生成 `docs/diagnostics.md`（调用点 1497→1501）；新增 C 与 Python 测试；Debug/Release `ctest -E "^web_demo_smoke$"` 308/308 通过 |
| --- | --- | --- |
| 2026-12-17 | TC-380 | P25-M3 链接器压测覆盖（L0，纯补测试）：多函数 SEH `.pdata`/`.xdata`、COFF 长符号名（`/offset` 与零前缀两种形式）、独立的静态库+导入库双库解析；仅改测试与生成文档；Debug/Release `ctest -E "^web_demo_smoke$"` 308/308 通过 |
| --- | --- | --- |
| 2026-12-15 | TC-377 | P24-M8 `rom8086` 与 P24 Windows 收口：实测 `matum/tests/rom8086` 全 14 例在 `tatum --syntax=nasm -f bin` + Bochs 下 `14/14 PASS`；在 `tests/unit_tests.py` 新增 `test_rom8086_64k_bios`，向 `matum/.ai/inbox/TATUM-20261215-rom8086.md` 发送跨仓交接单，并在 `docs/zh-Hans/plan/roadmap.md`（`v0.174`）将 P24 Windows 范围标为已完成（M7 暂缓） |
| --- | --- | --- |
| 2026-12-15 | TC-376 | P24-M6 COFF64 COMDAT 与大栈帧 SEH：实现 COMDAT `Selection` 去重（`src/link/link_coff.c`，`NODUPLICATES` 报 `LK004`），将 PE 96 节上限检查后移至实际输出节数 `n`（`src/link/link_pe.c`），补齐 `UWOP_ALLOC_LARGE`、`.SAVEREG` 与 `.SETFRAME` 展开码（`src/lang_asm_internal.h`、`src/lang_asm_masm_proc.c`）；重生成 `docs/diagnostics.md`（`1497/1497`）；新增 `test_comdat()` 与大栈帧 `PROC FRAME` 端到端用例（`pe64_e2e.py`）；Debug/Release `ctest -E "^web_demo_smoke$"` 308/308 通过 |
| --- | --- | --- |
| 2026-12-15 | TC-375 / BUG-057 | 修复 Windows `CreateProcessA`/最小环境下 `tmpfile()` 触发 `IO007`：新增 `tatum_tmpfile()` 与 `tatum_tmpfile_near()`（`src/outfile.h`、`src/outfile.c`：按 `GetTempPathA` → `dirname(hint)` → `.` 依次尝试并带 `FILE_FLAG_DELETE_ON_CLOSE`），替换 `src/preproc.c` 与 `src/preproc_stdmac.c` 全部 3 处 `tmpfile()`；新增 `test_tmpfile_minimal_env`（`tests/unit_tests.py`），Debug/Release `ctest -E "^web_demo_smoke$"` 308/308 通过 |
| --- | --- | --- |
| 2026-12-15 | TC-374 / ADR-0238 | P24-M5 COFF `.lib` 静态归档与导入库支持：新增 COFF `.obj` 符号扫描（`src/ar/ar_coff.c`，OMF/COFF 混放报 `AR008`），提取 `link_add_import()`（`src/link/link_import.c`），实现 `link_lib_resolve_coff()`（`src/link/link_lib.c`：COFF `.obj` 按需拉取 + `short import` 导入桩）与 PE `-l` `.lib` 解析（`src/link/link_main.c`）；新增 `test_coff_lib`、`test_coff_scan` 与 `ar_e2e.py` COFF64 端到端用例；Debug/Release `ctest -E "^web_demo_smoke$"` 308/308 通过 |
| --- | --- | --- |
| 2026-12-15 | TC-373 | P23-M4 收尾：在 `tests/unit/test_link_pe.c` 新增 `test_pdata_seh()`，更新 `tests/test-cases.cmake` 中 `link_pe64_e2e` 描述并重生成 `docs/test-cases.md`（310 用例），在 `roadmap.md`（`v0.172`）将 P23 标为已完成；Debug/Release `test_link_pe`、`link_pe64_e2e`、`test_docs_sync` 与全部文档/预算门禁通过 |
| --- | --- | --- |
| 2026-12-15 | TC-372 | P23-M3 PE32+ SEH 与 `SECTION` 重定位：新增 `LANG_R_COFF_ADDR32NB`（`src/lang_obj.h`、`src/lang_obj_coff.c`），为 `PROC FRAME` 在 `.xdata` 写入 `SizeOfProlog` 并在 `.pdata` 发射 3 条 `ADDR32NB` 重定位（`src/lang_asm_masm_proc.c`），`link_coff.c`/`link_pe.c` 保留 `.pdata`/`.xdata` 独立只读节（`0x40000040`）、写入 PE32+ `DataDirectory[3]` 并按输出节序号映射 `LINK_R_SECTION`；验证 `RtlLookupFunctionEntry` 端到端（`tests/link/pe64_e2e.py`）与 Debug/Release `ctest -E "^web_demo_smoke$"`（308/308） |
| --- | --- | --- |
| 2026-12-15 | TC-371 | P23-M2 去 SDK 直接 DLL 链接审计与修复：在 `src/link/link_main.c` `resolve_dll()` 中统一处理裸 `-l <name>.dll`（同时覆盖 OMF 与 COFF/PE），补齐 COFF/PE DLL 加载失败释放；在 `tests/link/pe64_e2e.py` 新增 `-l kernel32.dll` 用例；验证无 SDK `matum` `stage2.exe` 不动点（`rc=0`，`stage2.asm == stage1.asm`）与 Debug/Release `ctest -E "^web_demo_smoke$"`（308/308） |


## 现状要点（计划依据）

- **指令数据**：`tools/insns.dat` 4949 行 / 4243 形式 / 1873 助记符；
  `cpus.dat` 的 `[isa]` 115 个键，能力掩码 128 位（两字，
  上限 128 键，只能在末尾追加）。
  仍无数据行 `feat` 的只有 `x87` 与 `avx512vl`。
  **统计缺口必须同时查数据表与手写分派表**：`insn_db_lookup()` 的表查发生在手写分派之前，
  两处登记会让手写实现被遮蔽（ADR-0026 §6）。
- **仍由手写编码器处理**：`in`/`out`、
  描述符指令（sgdt/sidt/lgdt/lidt/invlpg、
  sldt/str/lldt/ltr/verr/verw、smsw/lmsw）、
  字符串指令（movs/stos/lods/cmps/scas 的 b/w/d/q）、80286 族剩余 13 条。
  E 批评估结论：三类都暂不迁移（`design-insn-tables.md` §5）。
- **模式与门控**：`bits 16`/`bits 32`/`bits 64` 均已可用，
  8086 / 286 / 386 能力门控按助记符级收口；16/32 位边角无实质缺口，
  重定位在当前输出格式下不存在。移位计数 1 用 `D0`/`D1` 不是缺口。
  两条**等价编码**刻意不做（`xchg` 寄存器定向、
  `rep` 与 `0x66` 位次），见 `syntax-v0.1.md` §9.7。
- **编码覆盖**：AVX-512 F/BW/DQ/CD/ER/PF 与 VL 门控、
  掩码/广播/舍入装饰符权限均已按 SDM 校验；VEX/EVEX/REX2/XOP 等 13 类编码规格。
  反汇编器与传统映射、VEX、EVEX 已收口，
  残余 **4** 条文本表达力边界全是 rip-rel（`design-disassembler.md` §8）。
- **语言前端**：`lang` 前端（词法 / 语法 / 执行 / 汇编 / 反汇编）
  与 preproc（NASM 与 MASM 方言）双前端；
  诊断 **568 个码、1506/1506 调用点 100% 带码**，是硬门禁。
- **产物**：`tatum`（批处理）、`tatum-dbg`（交互式前端：
  `A/D/O/B/W/Q/?`、`R/T/G/E/P/F/C/M/U`）、`tatum-link`（链接）
  与 `tatum-ar`（归档，`r` 创建/合并、`d` 删除、`t`/`x`）。

## 下一步（建议顺序）

1. **形式级审计已正式收口（Accepted，2026-12-03）**：TC-283 起的形式级审计经 TC-284…
   TC-288、TC-290、TC-291 分批补齐后，337 条候选中的真实缺口全部清零；
   终测 same **10784** / reject **86** / diff 20 / nasm_fail 156。
   剩余 86 条**全部**为 NASM 宽松别名（含 AMX 32 位 21 条 / BUG-054、
   `pop cs`、r64/r8/r16 源宽度放宽），已逐族三方取证，
   结论冻结在 `docs/comparison/insn-form-gap-audit-2026-12.md`
   §1/§11（status: Accepted）与 ADR-0123/0204/0206。**无待办项，
   不要再对这 86 条重复复审或补码**；AMX 32 位若要补码须先立 ADR 改判 §4.2。
2. **REX2 扩面**：`add`、七条 `arith`、`mov`、`jmp`/`call`、
   `push`/`pop`（含 fs/gs 段寄存器）、`test`/`imul`/`mul`/`div`/`idiv`、
   `mov cr/dr`、一元/移位八族、`push imm`，以及 `lea` 与 `shld`/`shrd`/`bt` 族的行已标 `R2OK`；
   EGPR 内存基址/变址已放开（ADR-0184、ADR-0185、ADR-0186），
   32 位 EGPR 地址已放开（ADR-0187），8/16 位 EGPR 名字已放开（ADR-0188），
   `{rex2}` 与 `{vex}`/`{evex}`/`{nf}` 的冲突已统一为 `AS268`（ADR-0190）。REX2 接受面已收口。
2. **`bt` 族没有 EVEX/NF 形状**：APX 规范 Rev 7.0 §3.1.5 的提升清单不含该族；
   ADR-0189 已关闭留白，`bt` 族仅 REX2（ADR-0185）。
3. **P20 剩余候选 10 条已定性**：TC-252 逐条判为有意偏离或超范围，
   登记在 ADR-0074 §4.2 并由矩阵 `tc252-*` 的 `gap:` 标签锁定；
   今后若要补码须另开 ADR/TC 并定逐字节判据。
4. **维护性**：指令集侧无已知等长缺口；反汇编残余 4 条表达力边界（全为 rip-rel）
   不再作为待做项。`lang_asm.c`、`preproc.c`、
   `lang_obj.c`、`lang_disasm.c`、
   `lang_exec.c` 与 `cli.c` 已按职责拆分（TC-260～TC-265），
   `config`/`theme` 的重复扫描器已合并（TC-266）；分配器、
   UTF-8 编码器与两处大文件的本轮拆出已收口（TC-267～TC-270）。
5. **16 位 DOS 链接（ADR-0219 D5 第 5 阶段）**：
   `-f omf` 与 MZ EXE/`.COM` 链接批次 1–8 已收口（ADR-0223 D7–D14：
   段基址与 MZ 重定位、`group`/`GRPDEF`、组重排、`COMDEF`、唯一组公共并入、`LIDATA`、
   Microsoft Library 按需拉取）；32 位 OMF writer（ADR-0224）
   与链接器读入 → PE32（ADR-0225）均已落地；归档由独立工具 `tatum-ar` 产出（ADR-0226）。
6. **源码格式已进门禁**：`.clang-format` 与 `.clang-tidy` 已入库，
   `tools/format.py` 是唯一入口（`--check`、`--check --staged`、`--tidy`），
   提交钩子只查暂存的 C/H 文件，`ci.yml` 用钉版 clang-format 23.1.4 跑全量。
   五个文件按设计排除：四个生成头（`diag_codes_table.h`、`lang_cpu_tables.h`、
   `lang_insn_tables.h`、`lang_asm_reserved.h`）
   与逐字内嵌 NASM `macros/*.mac` 的 `nasm_use_pkgs.h`。规则见 `c-coding-style.md` §5、§9。

## 未完成事项与遗留问题（仅未收口项）

| 事项 | 现状 | 去向 |
| --- | --- | --- |
| 16 位 OMF 扩展 | `-f omf` 与 MZ/COM、`SEG`/组/`COMDEF`/`LIDATA`/库按需拉取已落地（ADR-0223）；32 位 OMF writer（ADR-0224）、链接器读入 → PE32（ADR-0225）、归档工具 `tatum-ar`（ADR-0226/0227）、远指针 `LOC=3/11`（ADR-0229）与 32 位段基址 `LOC=13`（ADR-0230）已落地；仍不做 4 GByte 段、组基址的 `LOC=13`、`LOC=5/6` 加载器解析、LE/LX/PharLap、`u`/`q`/`s` 与 COFF/ELF/Mach-O 成员 | ADR-0224/0225/0226/0227/0229/0230 复审触发 |
| 清单（`-l`）可选增强 | 完整展开链、`%rep` 轮次与 `nobits` 的 `res*`/`align` 长度显示均已按 ADR-0063/0064/0106 落地 | `syntax-v0.1.md` §9.7 |
| E2/E3 迁移（若重启） | 需放弃「诊断不变」前提并同步 6 处断言 | `design-insn-tables.md` §5 |
| `vmovq` 的 EVEX 侧合并 GPR 与内存 | 长度无差（EVEX 前缀固定 4 字节），只差 W 位 | ADR-0042 D4 明确不做 |
| 内存安全 | ASan / UBSan（陷阱 + 行定位）/ 覆盖率引导 fuzz（ADR-0105 / TC-145）/ 结构化变异（TC-148 的 `LLVMFuzzerCustomMutator`，TC-149 验证接管）/ 压力基线均已落地。**真实缺口**：fuzz 输入与 ASan 不能同树生效（本机 LLVM 只有动态 ASan，混链在 libFuzzer 内部假崩；语料需回 ASan 树回放，命令见 `operations.md`）；无泄漏检测（Windows ASan 无 LSan）；输入规模无上限（T-02） | `security-privacy.md` §2；ADR-0055 §6、ADR-0105 §7.2 |
| 文件大小 / 行长无硬上限 | 压力基线只给数字不给上限；设上限会改配置项与 CLI 契约（红区） | `security-privacy.md` §2.1 |
| `tatum-dbg` 终端覆盖 | Windows Terminal、老 conhost 主路径、Linux 真终端清单 1–13 与老 conhost 第二终端同序列均已回执（2026-12-05 用户回执「AB 都工作正常」：着色、行编辑、中文删除、粘贴排队、历史、退出恢复 6 项 + 清单 4/9/10/11–13 正常；终端名/版本未提供）；`auto` 降级 / `DB010` / `CL024` 真终端分支无测试环境（用户回执「C 没有测试环境」，确定性探针字节证据仍在） | `operations.md` §3；ADR-0108/0109 |
| NASM 方言未支持项 | 均按 ADR-0074 §4.2 逐条登记：窄字段 `wrt`（`AS256`）、64 位 `[es:…]`（`AS056`）与 10 条审计候选、方括号伪指令 11 个全部支持（TC-294/297/298/299/300）；`-O0`/`-O1` 已按 ADR-0213 支持（TC-301）；`push imm` 的显式 `word`/`dword`/`qword` 尺寸已按 ADR-0214 支持（TC-302）；默认方言的表达、反汇编渲染与往返已由 ADR-0215 支持（TC-303）；`%pragma`、`wrt` 一族、ELF bind/visibility、Mach-O `private_extern`、`struc`、`vcmpeq_oq*` 的 k 目标形式已完成（TC-109/126/128/129/130/254） | ADR-0074 §4.2 |
| 反汇编 4 条表达力边界 | 全部是 `rip-rel`；EVEX 128/256 的强制形式与 cpu 门控二义已由 `{evex}` 输出消除（ADR-0195） | `design-disassembler.md` §8/§8.1 |
| 反汇编吞吐（判据已立） | NFR-08 已由 ADR-0066 立起，TC-098 已落地；四档现为 11.3 / 21.4 / 8.5 / 123.1 MB/s（改前 4.4 / 6.6 / 3.1 / 12.4）。判据只给口径、不设数值门槛；再往上须先说清「输出量本身就是成本」并立新需求 | `requirements.md` NFR-08；ADR-0066；`design-disassembler.md` §8.8；`plan/roadmap.md` |
| 测试环境依赖 | **Linux（Ubuntu 26.04.1 / GCC 15.2.0，2026-12-05 实测）**：Debug/Release 全量构建零错误，CTest 各 **288/288**；补上 NASM/源码与 iced-x86 后 9 项 SKIP 转 Passed，`lexer_dfa_diff` 缺 Node 时 SKIP 77（带 Node 时 Passed）。**Windows**：Node v22.23.4 下 `lexer_dfa_diff` / `nasm_diff_8086` / `iced_check_8086` 全 **Passed**；`lexer_diff/corpus.json` 无 `\r` 是 `diff_lexer_dfa.py` 有意口径（LF 由 `.gitattributes` 强制），非缺口。网站演示器 10 个交互示例由 CTest `web_demo_smoke` 回归（缺 Node/浏览器时 SKIP 77） | 全部自动化（依赖缺失 SKIP 77） |
| 文件卫生 | 2026-12-03 已补 12 个文本跟踪文件的末尾换行（`script.js` 尾部 4 空格一并剥掉）；3 个有意保留：`tests/fuzz/corpus/disasm-evex.bin`（二进制语料按字节契约）、`docs/adr/0159-amx.md` 与 `.ai/sessions/archive/2026-11/SESSION-20261121-02.md`（冻结历史，补换行会触发无意义升版）。其它克隆若仍是 CRLF，重新签出一次即可 | 已收口 |

## 关键数字（2026-12-11，数值均由命令实测）

| 指标 | 数值 |
| --- | --- |
| `insns.dat` | 4949 行；4243 形式；1873 助记符；115 能力键 |
| 操作数类型词 / 编码规格 | 101 / 13 类（VEX、EVEX、SSE、FIXED、X87、GPR、BR、FAR、MOFFS、ENTER、3DNOW、XOP、REX2） |
| CTest | **309** 个注册；Debug/Release `ctest -E "^web_demo_smoke$"` 308/308；`elf32_e2e` 与 `macho64_e2e` 在 Windows 按 77 SKIP（`elf64_e2e` 在所有宿主运行结构与 CLI 检查）；`masm_pp_e2e` 为 TC-328 新增；`fuzz_short` 只在 `-DTATUM_FUZZ=ON` 的 clang-cl 树注册，不计入 |
| 可执行产物 | 4 个：`tatum`、`tatum-dbg`、`tatum-link`、`tatum-ar` |
| 单元测试 | 31 个：`test_lang_asm` **14890**、`test_lang_disasm` **11175**、`test_lang_obj` 713、`test_lang_omf` 201、`test_lang_pool` 2029、`test_lang_lexer` 311、`test_lang_parser` 251、`test_directives` 1564、`test_lang_exec` 146、`test_lineedit` 256、`test_theme` 162、`test_diag` 133、`test_config` 329、`test_console` 3、`test_exec` 164、`test_link_coff` 43、`test_link_merge` 19、`test_link_pe` 155、`test_link_elf` 117、`test_link_elf_dyn` 94、`test_link_macho` 107、`test_link_macho_dyn` 39、`test_link_omf` 601、`test_ar_lib` 111 等（逐项口径见 `testing.md`） |
| Python 黑盒 | `tatum` 455 条、`tatum-dbg` 70 条 |
| 诊断错误码 | **568** 个；覆盖率 **1506/1506（100%）**，硬门禁；`error` 不可抑制 |
| 受控文档 / ID 引用 / ADR | 319 份 / 6516 处 / 240 条（另有 1 份模板、5 份摘要分卷） |
| 需求 / 风险 | 103 FR + 8 NFR（全部在 `traceability.md` 有行）；9 条 RISK（7 活跃、2 已缓解） |
| 词法差分语料 | 100 条（`tests/lexer_diff/corpus.json`） |
| 内存安全 | ASan 3000 轮零发现（`assemble=1970 disasm=1030`）；UBSan 陷阱与行定位两模式零触发；libFuzzer 2 万轮全绿；无泄漏检测（Windows ASan 无 LSan） |
| 内存压力 | 地板 9.7 MB；源文本 ×19；`%rep` 上限内 9.9 MB；反汇编 ×2 |
| 反汇编吞吐 | `roundtrip` 4.7 MB/s、`known-repeat` 7.2、`random` 3.4、`prefix-dense` 13.1（Release 5 次中位；只给基线不给目标） |
| `AGENTS.md` 规模 | 174 行 / 12.9 KB（契约形态见 ADR-0008；`tools/check_context_budget.py` 上限 16 KB） |
| 源码格式 | `.clang-format`（LLVM + 4 空格、`ColumnLimit: 100`、`Attach`）与 `.clang-tidy` 已入库；`tools/format.py` 受管 **132** 个文件，排除 5 个生成/逐字头；首次全量重排（2026-12-13）改写 122 个文件（7,281+/9,827−，净减 2,546 行），CTest 仍为 309/309；clang-format 钉在 **23.1.4** |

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

摘要模式（推荐；完整日志写入 `temp/`，
成功只看尾部，失败只看对应日志末尾）：

```sh
mkdir -p temp
"$CMAKE" --build build --config Debug > temp/build-debug.log 2>&1; echo "build-debug rc=$?"
# 若 build rc 非 0，先 tail -40 temp/build-debug.log，不要继续 ctest
"$CTEST" --test-dir build -C Debug --output-on-failure > temp/ctest-debug.log 2>&1; echo "ctest-debug rc=$?"
tail -5 temp/ctest-debug.log
```

构建目录统一是仓库根的 `build/`；构建前 `unset https_proxy http_proxy`，
跑 Python 测试前 `unset PYTHONPATH`（`operations.md` §3）。
AI 工具/非交互 shell 与登录终端的环境差异（PATH、Python 解释器、
注入 shim）处理见 `operations.md` §1.4/§1.5；
Linux 单配置生成器下 Release 用独立的 `build-release/` 树。

## 文档地图与维护规则

- **文档地图**只在 [`index.md`](./index.md) §1 维护；
  **按需定位**用 [`context-map.md`](./context-map.md)（章节 → 行号区间 → 体量）。
- 本文件每批完成后**整体重写**，只放当前有效事实；
  完整编年追加到 `development-log.md`；单轮细节写 `.ai/sessions/`；
  运行数字必须由命令实测后填写（`AGENTS.md` §6）。
- 体积上限由 `tools/check_context_budget.py` 门禁：
  本文件 ≤ 20 KB、单份交接 ≤ 8 KB、单张任务卡 ≤ 24 KB。
