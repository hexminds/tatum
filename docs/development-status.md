---
title: 当前开发状态
doc_id: STATUS
version: 2.104
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: true
---

# 当前开发状态

> **快照日期：2026-12-01**。本文件是当前状态快照，每完成一个批次后
> **整体重写**；完整历史见 `docs/development-log.md`，阶段计划与范围
> 边界见 `docs/plan/roadmap.md`，文档地图见 `docs/00-index.md`。
>
> **读者**：AI Agent 按下方“会话启动阅读提示”执行；开发者/测试人员
> 可直接查阅“当前阶段”“下一步”“未完成事项”“关键数字”。
>
> **会话启动阅读提示**：只读本文件全文 + `.ai/sessions/` 最新一份交接 +
> 计划中的当前任务组 + 技术文档的相关章节；不要整读
> `development-log.md`、`test-cases.md`、`tests/test-cases.cmake` 或任何
> 生成物。基线测试输出重定向后只看摘要/失败尾部。

## 当前阶段：P8 指令集覆盖扩展与指令表基础设施收尾（已收口）

目标：在已就位的 EVEX/VEX 编码能力上扩大指令覆盖（AVX-512 F 全集、
BW/DQ/CD/VL、VEX 时代缺口），完成掩码寄存器指令与 gather/scatter 两项
新编码能力，并收尾指令表文档欠账。

状态：A–G3、G5、G6 与 H1 全部完成（E 为评估，结论「三类均暂不迁移」；
G1 为 16 位模式地基与 8086 基础指令；G2 为段超越前缀与远指针；G3 为
8086 短编码形式与别名；G5 为 8086 编码正确性；G6 为 `0F` 映射门控与
长条件分支展开；H1 为清单输出；F 为性能改进）。P8 收口。
此后**计划外**的指令覆盖补口（T7）由 TC-045–TC-049 收口：探针实测的
118 个缺失助记符补齐到只剩 2 条刻意例外（不登记的 `sysretq`、拒收三操作数
写法的 `vgetexpss`）；两项遗留债随后收口——TC-050 把 `prefetchw`/
`prefetchwt1` 拆出独立特征位（ADR-0044），TC-051 补登 GFNI 三条。
**P8 与计划外批次至此全部结束**。随后启动了 `plan/roadmap.md` §12 的
**P9 一支**，三项全部落地：TC-053 新增 `-f win64`（COFF AMD64 目标文件，
ADR-0045），产物可被 `link.exe` / `lld-link` 直接消费；TC-054 补上符号
`type` 指令（ADR-0046），ELF 的 `STT_FUNC`/`STT_OBJECT` 与 COFF 的 `Type`
都能写出来；TC-055 新增 `-f macho64`（Mach-O x86-64 目标文件，ADR-0047），
`ld64` 可直接消费。**P9 收口**。随后 P10（32 位目标文件输出）由 TC-056 一次做完三个格式：
`-f elf32` / `-f win32` / `-f macho32`（ADR-0048），位宽与格式强制绑定、
`[sym]` 在 bits 32 改回绝对寻址。**P10 收口**。紧随其后的 P13（语言侧对齐项）
以**决策批**收口（TC-057 / ADR-0049）：`%rotate`/`%00`/`%?` 与字符串宏指令
四项均不纳入 lang 语法，理由与复审触发条件写进 ADR。**`roadmap` §12 至此只剩
P12 反汇编器一项展望**，启动前须先补设计文档再立 ADR。此后再由 TC-058 / ADR-0050
尝试修掉计划外的正确性缺口（`%assign` 的纯字符常量改为保留原文）；同日复核发现
「保留原文」让宏语义随操作数形态漂移、`db ch` 静默写出与 NASM 不同的字节，
由 TC-060 / ADR-0051 撤回：`%assign` 恢复纯数值，折叠处改为在定义点告警。
随后是**计划外**的一项：TC-061 / ADR-0052 落地交互式汇编前端 `tatum-dbg`
（DOS DEBUG 式 `A` 模式）——独立可执行目标、逐行整段重汇编、错误行回滚、
命令集 `A/D/O/B/W/Q/?`，逐语句字节由汇编器新增的 `LangAsmSpans` 导出。
`tatum` 侧行为零变化。再之后是 **P12 反汇编器的第一批**（TC-063 / ADR-0053）：
新增 `src/lang_disasm.c`，与汇编器共用 `tools/insns.dat` 而不另立解码表，
传统映射（GPR/FIXED/分支/SSE/x87/MOFFS/远指针/ENTER/3DNow!）加三个手写
分派族的镜像（字符串、`in`/`out`、`0F 00`/`0F 01` 描述符组）全部可解；
判据是「反汇编文本能被 Tatum 重新汇编出相同字节」。两个出口落地：
`tatum --disasm <file.bin>`（`--disasm-bits`/`--base`）与 `tatum-dbg` 的
`U [addr [n]]`，共用同一个渲染函数。VEX/EVEX（kind 0/6）按 ADR-0053 D7
留给第二批。**第二批之一 VEX 已由 TC-064 落地**：`C5`/`C4` 前缀、`role`
四种（NDS/NDD/NDS3/无 `vvvv`）、`/s`、`L0`/`L1`/`L_AUTO`、`ib`、以及 `W`
位与形式的严格比对；16/32 位模式下 `C5`/`C4` 仍是 `LDS`/`LES`，走传统映射。
单测从 522 增至 737，`test_lang_asm` 3116 条源码的全量往返成功数 959 →
**1494**，残余失败全是 `62` 起头的 EVEX。**第二批之二 EVEX 已由 TC-065
落地**（2026-11-20）：`62` 的四字节前缀、32 个向量寄存器（第五位来自
`R̄'`/`X̄`/`V'`）、`disp8 × N` 元组压缩（`T4`…`T64` 与 `.TFV`）、VSIB 变址、
五类装饰符与「寄存器形式 / 内存形式同编码」的按字节裁决；两处判据比原设计
更细（`LL = 11` 是舍入码 `rz`、`{1toN}` 的 `N` 取数据行的 `BC<N>`）。单测
**1019** 项；同一支扫描脚本的全量往返成功数 1494 → **2574**，`62` 开头只剩
1 条不可往返（`vfmadd132ss` 的 cpu 门控二义）。**P12 三批收口**；随后
**TC-066 的首批清口**（2026-11-20）把 133 条不一致里的 **131 条真缺陷**
（传统映射十二组，含 `REX.W` 形式匹配、`F2`/`F3` 双重身份、模式限定标志、
固定源宽度词、`cr`/`dr`/`sreg` 渲染分支、`n1` 立即数、x87 WAIT 变体等）
逐组修完，剩 **12 条**文本表达力边界；同批纠正了扫描口径（旧脚本按单空格
切字节，长指令被截断），新口径 4622 条语句里成功 2692、失败 12；单测
1019 → **1455** 项。
8086 目标已「可产出 8KB ROM」：IBM 5150 BIOS 全量
移植的 Tatum 产物 8123 字节，一次装进 8KB；`cpu 8086` 的编码边界随
G6 收口——8086 侧对拍矩阵的 `len` 与 `nasm_err` 两类缺口已归零。
80386 侧按 ADR-0020 §1.1 分五段推进，**五段全部落地**：S1（32 位操作数
尺寸）、S2（386 新增指令）、S3（控制/调试/测试寄存器）、S4（32 位地址）
与 S5a（`bits 32` 模式地基）分别由 TC-020 / TC-021 / TC-022 / TC-023 /
TC-024 完成，S5b（`bits 32` 的三处宽度随模式：`moffs`/远指针/远间接）
由 TC-025 收口（ADR-0020–ADR-0024，2026-11-18）。**G4 至此清零**。
随后 TC-026 / ADR-0025 把「短形式与立即数宽度择优」一并做完
（`bits 32`/`bits 64` 的 12 类写法与 NASM 等长，含 ADR-0020 §7 回滚过
的 `push imm32`），**指令集侧不再有已知的等长缺口**；TC-027 / ADR-0026
补上 80286 系统指令族最后三条（`lar`/`lsl`/`arpl`）并修掉 `invlpg` 的
80386 门控（BUG-022），**286 族 16 条至此全部可编**。TC-028 / ADR-0027
再补上远指针的符号求值（偏移侧收符号、求值为绝对地址；段侧仍须常量），
**最后一条登记的实质缺口就此清零**——「重定位」这一半在当前输出格式下
不存在：`elf64` 恒为 `bits 64`，长模式没有 `ptr16:16`/`ptr16:32` 形式，
也就没有可重定位的字段。TC-029 / ADR-0028 给 `-l` 的清单补上符号表与
交叉引用两节（引用在符号求值的唯一入口收集），清单不必再回源码查符号。
TC-030 / ADR-0029 收口 F 组（先建基线，再按数据把 `reg_lookup`
改为生成期排序索引 + 二分），**P8 计划内各项至此全部完成**。

## 现状要点（计划依据）

- `tools/cpus.dat` 的 `[isa]` 现 **76 个键**（`vaes` 与 `avx10-1` 各带两个
  父级：`avx,aes` 与 `avx512f,avx512vl`；`avx10-2` 以 `avx10-1` 为父；
  `avxneconvert` 以 `avx` 为父，只挂 `sapphirerapids`；
  `avx10vnniint8`/`avx10vnniint16` 以 `avx10-2` 为父，不挂型号预设）。
  能力掩码已由 TC-173 / ADR-0125 扩容为 **128 位**（两个
  64 位字，上限 128 键），可继续在末尾追加；`rdpid`/`cldemote`/`movdir`/
  `ptwrite`/`uintr`/`waitpkg`/`lkgs` 由 TC-172 的 13 条系统行占用，
  `enqcmd`（`CPUID.(EAX=7,ECX=0):ECX[29]`）由 TC-174 新增并占用 6 条
  `enqcmd`/`enqcmds` 行；`waitpkg`/`movdir` 在 TC-174 又各增
  `umonitor` 与 `movdir64b` 的行。仍**无任何数据行 `feat`** 的只剩两个：
  `x87`（`X87.*` 编码行
  一律写 `-`，该键只参与型号闭包）与 `avx512vl`（B3 在代码里要求，数据行
  按既有约定写 `avx512dq`）。其余键都被数据行使用——`amd3dnow` 由 TC-049
  的 3DNow! 段占用（24 条 `3DNOW.*/r` 加 `femms`/`prefetch`，共 26 个
  助记符），`fma`/`f16c`/`aes`+`vaes`/`bmi2`/`sse4a`/`mmx` 分别由 D1–D6 使用，
  `gfni` 由 TC-051 的 9 条 GFNI 行占用。
- `lang_asm.c` 中仍由手写编码器处理的指令：`in`/`out`、描述符指令
  （sgdt/sidt/lgdt/lidt/invlpg、sldt/str/lldt/ltr/verr/verw、
  smsw/lmsw）、字符串指令（movs/stos/lods/cmps/scas 的 b/w/d/q）。
  80286 族里 `lar`/`lsl`/`arpl` 已由 TC-027 迁入数据表，其余 13 条
  留在手写路径。**统计指令缺口时必须同时查数据表与这张手写分派表**
  ——`insn_db_lookup()` 的表查发生在手写分派之前，两处都登记会让
  手写实现被遮蔽（TC-027 实测踩过，ADR-0026 §6）。
  E 批（2026-11-18）评估结论为**三类都暂不迁移**：E1 有生成器级硬阻断，
  E2/E3 字节可不变但诊断文案必然退化；详见 `design-insn-tables.md` §5。
- `design-insn-tables.md` 改进计划（A1–A4、B5、B6、C7、C8、D9）已
  全部实施；B1.1–B1.7 与 C1/C2 已完成；B2.1–B2.4（BW/DQ 数据）、
  B3（VL 门控）、B2.5 全族、C3 gather/scatter（C3a+C3b）、B4
  ER/PF 均已落地——**P8 计划内任务已全部完成**；之后的 B5（VEX-only
  助记符的 EVEX 形式）七片全部完成：传送/广播、打包整数、洗牌/解包、
  `vpmovsx/zx`、标量比较、标量转换、k 目的比较（见 roadmap B5）；
  D 系列首片 D1（FMA3，60 个助记符 / 156 个形式）也已落地，同批修掉
  混合 VEX/EVEX 助记符的扩展门控缺陷（FR-57）；D2（F16C）与 D3
  （AES-NI + VAES）随后各自落地，D3 顺带让 `feat` 支持组合位、
  `cpus.dat` 的 `parent` 支持多父（FR-60/FR-61）；D4（BMI2）落地时
  新增编码角色 `NDS3`（vvvv 取第三操作数、rm 前移，FR-62）；D5
  （SSE4a）落地时新增 `+ib2` 双立即数后缀（`InsnForm.ib` 由布尔改为
  计数 0/1/2，FR-63）；D6（MMX）落地时新增 `mm` 寄存器类与
  `mm`/`mm/m64` 类型词（`RegDef.mmx` 把 mm 与掩码寄存器区分开，
  FR-64）。**D 组（D1–D6）收口**；当时未列入计划的 3DNow! 已由
  TC-049 / ADR-0043 补齐（新增第十一种编码种类）。
- **16 位模式已可用**：`bits 16` 产出 8086 系 16 位代码（默认操作数
  16 位、16 位寻址、rel16 分支、段寄存器、8086 基础指令）；64 位模式
  的字节零变化。移位/循环移位的计数为常量 1
  时已改用 8086 唯一合法编码 `D0`/`D1`（TC-004）；段超越前缀
  （`es:[bx]` 等四种）与远指针（`jmp`/`call <seg>:<off>`、
  `jmp`/`call far [mem]`、`les`/`lds`）与近间接分支（`jmp ax` =
  `FF E0`、`jmp [bx]` = `FF 27`）已可用（TC-002 / TC-006）；`push`/`pop`
  的裸内存（`push [bx]` = `FF 37`、`pop [bx]` = `8F 07`）按模式默认宽度
  编码，写 `word` 等价（TC-007，BUG-013 已修）；8086 原生短编码与
  `retn`/`loopz`/`loopnz` 别名也已落地（TC-009 / ADR-0012：`inc ax` =
  `40`、`xchg ax, bx` = `93`、`mov ax, [0x1234]` = `A1 34 12`、`add al,
  0x12` = `04 12`）。**32 位操作数**已由 TC-020 / ADR-0020 支持
  （`mov eax, ebx` = `66 89 D8`、`mov eax, [0x1234]` = `66 A1 34 12`，
  `cpu 8086`/`286` 报 `requires 80386 or later`）。**386 新增指令**也已由 TC-021 / ADR-0021 支持
  （`shld`/`shrd`、`pushad`/`popad`/`pushfd`/`popfd`、
  `lfs`/`lgs`/`lss`、`insd`/`outsd`）。**控制/调试/测试寄存器**也已由 TC-022 / ADR-0022 支持
  （`mov eax, cr0` = `0F 20 C0`、`mov rax, cr8` = `44 0F 20 C0`、
  `mov eax, dr0` / `mov eax, tr3`；三族寄存器进词法层，标签名拒绝集
  随之扩大）。**32 位地址**也已由 TC-023 / ADR-0023 支持（`bits 16` 的
  `mov eax, [eax]` = `67 66 8B 00`、`mov ax, [eax]` = `67 8B 00`、
  `mov eax, [eax+ecx*4]` = `67 66 8B 04 88`、`mov eax, es:[eax]` =
  `26 67 66 8B 00`；`bits 64` 的 `mov rax, [eax]` = `67 48 8B 00`）——
  地址尺寸改由**操作数里的地址寄存器**决定，`0x67` 在语句级发射一次，
  16 位与 64 位地址的字节不变。**`bits 32` 模式**也已由 TC-024 /
  ADR-0024 落地（默认操作数 32 与默认地址 32、无 REX、`push imm` 的
  `68 id`、`pusha`/`popa` 的模式默认宽度、jcxz 一族的地址尺寸；
  `mov eax, ebx` = `89 D8`、`mov ax, [bx]` = `67 66 8B 07`、
  `les eax, [eax]` = `C4 00`）。这一层的三项边角已全部落地：`bits 32` 的
  `moffs` 32 位偏移、远指针 `seg:off32` 与远间接 m16:32 由 TC-025 收口，
  远指针的符号求值由 TC-028 / ADR-0027 收口（重定位在当前输出格式下
  不存在，见 `syntax-v0.1.md` §9.7）；
  `enter` 已由 TC-019 / ADR-0019 补上（`C8 iw ib` 双立即数），
  `fs`/`gs` 段寄存器与 `moffs` 的符号偏移已由 TC-017 / TC-016 补上。
  `cpu 8086` 已按 186 边界门控（TC-003）：`pusha`/`popa`、
  `ins*`/`outs*`、`enter`/`leave`、`push imm8`、`C0`/`C1` 立即数移位与 `imul`
  三操作数报能力缺口；`0F` 整段映射与 286 以上助记符已在 2026-11-18
  门控到助记符级（TC-010 / ADR-0012 D2：`cpu 8086` 报「`0F` 指令不
  存在于 8086」；`cpu 286` 放行 `0F` 但挡下 386 及以上族；`cpu 386`
  起按各行的 feature 逐档放行），模式侧已无整段缺口（`bits 32` 的
  模式地基由 TC-024 落地）。
- AVX-512 的 F/BW/DQ/CD/ER/PF 族已覆盖；xmm/ymm EVEX 形式已按
  `avx512vl` 门控，LL 被忽略的标量形式豁免；装饰符（掩码、广播、
  舍入/SAE）的权限与位置均已按 SDM 校验。


1. **2026-11-20 `%assign` 恢复纯数值语义并在折叠处告警（TC-060 / ADR-0051）**：
   同日用户复核 ADR-0050 的效果后判定「`%assign` 不该存字符串」——实测
   「保留原文」只影响 `db/dw/dd/dq` 四个数据指令，`%if`/`%rep` 一引用照样按
   25185 求值；而 `db ch` 因此写出 2 字节（NASM 只写 1 字节），`'abcdefgh'`
   这类 8 字节常量还能绕过 `db` 的宽度校验。改法：删掉 `MK_NUM` 的字符常量
   例外，一律求值存 `int64`；折叠时在**定义点**发一条 warning（含原文、数值
   与 `%define` 指路）；`db ch` 维持 ADR-0031 D2 的报错，不引入截断。
   ADR-0050 置 Superseded。验证：golden `assign` 四行恢复 `25185`、
   `test_assign_charconst_*` 六例、`test_directives` 改用 `run_warn`；
   Debug 全量 **242/242**（`unset PYTHONPATH` 后跑），五道门禁全绿。
2. **2026-11-20 测试报告生成脚本改为 Python（TC-059）**：原
   `tests/report/generate.cmake`（1500 余行 CMake 脚本，内嵌 HTML/CSS/JS）
   换成 `tests/gen_test_report.py`，版式抽成
   `tests/report/template.html` 与 `case.template.html` 两个模板文件，
   脚本只做取数、拼装与写盘。用例说明复用 `gen_test_docs.parse_entries`
   解析 `tests/test-cases.cmake`（与 `docs/test-cases.md` 同一数据源，
   不再两处维护正则）；`test-report` 目标改为调用 Python，也可脱离 CMake
   直接跑（`--build-dir`/`-C`/`--no-run`/`--strict`）。报告的信息结构、
   样式、输出路径与「失败也出报告」的退出码语义不变。本次实测产出
   **242 个用例、4 类分布**（1 例失败：`unit_python` 在受限执行环境里
   撞上批量删除保护，清理临时文件被拒而判错，非代码回归；241/242）。

3. **2026-11-20 `%assign` 保留纯字符常量（TC-058 / ADR-0050，已被 TC-060 撤回）**：用户探针
   `%assign ch 'ab'` + `db ch` 暴露出 preproc 把字符常量折成 `db 25185`，
   下游必然越界（NASM 在同一路径告警后截断成 1 字节）。修法是在 `MK_NUM`
   分支加一个「纯字符常量」例外：先走一次表达式求值做长度与引号校验
   （超 8 字节、双引号照旧报错），结果恰好是单个 `TK_STRING` 记号时按
   `MK_LAZY` 形态保留宏体、不求值。判据只看单个记号，`%assign n 'ab' + 1`
   仍存数值 25186。四种宽度因此与 `%define` 同构：`db ch` → `61 62`、
   `dw ch` → `61 62`、`dd ch` → `61 62 00 00`、`dq ch` → `61 62` + 6×`00`；
   刻意偏离 NASM 的截断行为（ADR-0050 D3）。验证：golden `assign` 四行
   期望改为原文，`test_assign_charconst_*` 五例，`test_directives` 的一条
   断言翻新；**CTest 仍 242**，Debug 242/242、五道门禁全绿。

4. **2026-11-20 P13 语言侧对齐项定案（TC-057 / ADR-0049）**：`%rotate`、`%00`、
   `%?` 与连带的「字符串宏指令」四项在 lang 前端**不纳入**，`syntax-v0.1.md`
   §10 自此没有 TBD。三条归因：
   ① `%rotate` 的主用法（`%rep` + `%rotate` 遍历实参）已由
   `#for (x in 变参)` 覆盖——`tokens` 参数按顶层逗号切分逐项绑定
   （`src/lang_exec.c:1762`）；剩下的增量「固定槽位按步长平移」要把形参从
   调用点写定的只读绑定改成**可变槽位**，这与 §4.4 的类别契约（错误位置会从
   调用点漂进宏体）和 §4.5 的「每次展开 × 每个声明点一个新名」都无从定义交叉
   语义；② `%00`/`%?` 只在 `%+` 记号拼接与 `%imacro` 大小写不敏感匹配下才有
   内容，而 lang 两者都没有：替换是记号**并置**（`a b` 仍是两个记号）、宏名
   大小写敏感使 `%?` 恒等于 `%??`，`#local` 已自动给出 `..@<n>.` 前缀且带
   「不得外泄」检查；③ 字符串宏指令缺的同样是「字符串形态的编译期值」
   （§8.3 只有 int64）。**代码零变更、CTest 仍 242**；preproc 前端的同名
   关键字（`macro-system.md`、`keywords.md`、`src/macro.c`）一律不动。

5. **2026-11-19 32 位目标文件输出（TC-056 / ADR-0048）**：新增
   `-f elf32` / `-f win32` / `-f macho32` 与 `lang_obj_write_elf32`，
   并把 COFF / Mach-O writer 收成 `coff_write(obj, out, is64)` /
   `macho_write(obj, out, is64)` 一份实现（32 位只多几个常量与一张重定位
   映射表——两份同形代码必然漂移）。五条落地要点：
   ① **位宽与格式强制绑定**，三个格式只接受 `bits 32` 且**缺省就是 32**
   （`asm_init` 的默认值随格式）；② **`[sym]` 在 bits 32 是绝对 disp32**
   （i386 没有 RIP-relative，`rip_rel` 判定加 `a->bits == 64`），
   `mov eax,[g]` 因此命中 `A1`（moffs）——`emit_moffs_form` 顺带补上
   符号偏移的重定位（以前只吃常量）；③ **`dq sym` 在 32 位格式下发射期
   拒收**（NASM 只发一条 32 位重定位并警告零扩展，照抄会静默丢高位）；
   ④ **win32 拒 8/16 位重定位**（NASM 同），elf32/macho32 支持，macho32
   还**允许 32 位绝对地址**（与 macho64 相反）；⑤ ELF32 用 `REL`
   （8 字节、`sym<<8|type`），加数由 writer 回填进字段。验证：
   `tests/compare_nasm/obj32_struct.py` 4 用例 × 3 格式全一致（屏蔽重定位
   字段后比节字节 + 重定位归约为「节名/字段偏移/语义类型/目标」），
   `test_lang_obj` 552 → **700** 项，CTest 241 → **242**。

6. **2026-11-19 Mach-O（macho64）目标文件输出（TC-055 / ADR-0047）**：
   新增 `-f macho64` 与 `lang_obj_write_macho64`，第三个 writer 仍只消费
   同一份 `LangObj` IR（IR 不动，节名映射在 writer 内做——`section <name>`
   的一级节名是语言层概念）。五个决策点：格式名取 `macho64`（`macho`/
   `macho32` 留给将来的 32 位输出）；**节 `addr`/`offset` 按节 `align`
   上抬并在文件里填零**（NASM 的 `align` 恒 0、节间不留缝隙，这是刻意的
   差异：三个 writer 的对齐口径要一致，且产物不必让链接器重排）；
   **32 位绝对寻址整个拒收**（`dd sym`/`mov eax,sym`/`[abs sym]` 都在
   发射期带行列号报错，与 COFF 的 8/16 位诊断共用 `reloc_add()` 这一个
   关口）；**未知节名自动映射**（`__<原名>`，可执行节归 `__TEXT`，否则
   `__DATA`；超 15 字符报错而不截断——照抄 NASM 的「单名报错」会让自定义
   节在 macho64 下不可用）；**节内重定位按 `addr` 升序**（稳定插入排序，
   NASM 是创建顺序/降序）。`type` 指令在该格式下接受但不产生字节
   （`nlist_64` 没有类型位）。验证仍不能整文件逐字节（对齐策略与重定位
   顺序两处刻意不同，`addr`/`offset`/`vmsize`/`filesize` 全部错位），改
   `tests/compare_nasm/macho_struct.py` 比五组事实：头字段、无名段的
   `vmaddr`/`maxprot`/`initprot`、节的 `(sectname, segname, size, flags,
   字节)`、重定位集合、符号集合（`n_value` 换算成节内偏移）。3 个用例
   全一致；`test_lang_obj` 427 → **552** 项；CTest 240 → **241**，
   Debug/Release 各 **241/241**。

7. **2026-11-19 符号 `type` 指令（TC-054 / ADR-0046）**：新增独立指令
   `type <name> <kind>`（`function` / `object`），把类型写进符号表——
   ELF64 的 `st_info` 类型半字节（`STT_FUNC`(2) / `STT_OBJECT`(1)）、
   COFF 的 `Type`（`0x0020` / `0`）。四条决策：**独立指令而非
   `global foo:function` 后缀**（现有名单语法是逗号分隔的纯标识符，
   加后缀要重写每项拆分与 `.name` 归属，且 `global a, b:function` 的
   修饰范围无直觉答案）；**作用于任意符号**（本地标签也进 `.symtab`，
   `STT_FUNC` 对 LOCAL 合法且调试器要它，NASM 拒收只是语法没地方写）；
   **COFF 的 `object` 写 0 而不拒收**（`IMAGE_SYM_TYPE_*` 是调试符号的
   基本类型码，链接器不读，MSVC 对数据也写 0；NASM 的 win64 后端拒收是
   它没实现，接受它才能让同一份源跨格式）；**不动 `st_size`**（仍为 0，
   算函数体大小牵涉跨节/对齐/多入口，另案）。实测基线：
   `nasm -f elf64` 接受 `function`/`object`/`data` 三个词（后两个同写
   OBJECT），`-f win64` 只接受 `function`。验证：`test_lang_obj`
   391 → **427** 项（断言 `st_info` 字节与 COFF `Type`）；
   `coff_struct.py` 的全局符号比较加入 `Type` 并新增第 4 个用例
   （两侧源不同：Tatum 写 `type f function`，NASM 只能写
   `global f:function`）；ELF 侧走人工脚本
   `tests/manual/check_elf64_cross.py --nasm-src`，符号类型列零差异
   （只剩 `.data` 对齐、`.file` 符号、`PLT32` vs `PC32` 三项既有差异）。
   CTest 仍 **240**（未新增用例），Debug/Release 各 240/240。

8. **2026-11-19 COFF（win64）目标文件输出（TC-053 / ADR-0045）**：
   新增 `-f win64` 与 `lang_obj_write_win64`，与 ELF64 共用同一份
   `LangObj` IR。三个决策点：格式名取 `win64`（NASM 的 `coff` 是 32 位
   i386）、**加数不重写**（现有发射点落进字段的值就是加数，COFF 的
   `REL32` 公式 `S+A-(P+4)` 与 ELF 的 `S+A-P` 在 `A=field-4` 时等价，
   只换类型丢掉 −4）、**8/16 位重定位在发射阶段报错**（COFF AMD64 无
   对应类型，不留到写文件期以保住行列号）。`lang_asm.c` 里 20 处
   `format == LANG_FMT_ELF64` 收敛成 `lang_fmt_is_obj()`，`org` /
   `global` / `extern` / 节属性对两种对象格式一视同仁。验证**不做整文件
   逐字节**（NASM 写 `TimeDateStamp` 与 `.file` 绝对路径），改
   `tests/compare_nasm/coff_struct.py` 比三张表：节字节、重定位四元组、
   全局符号集合（3 个用例全一致）。`test_lang_obj` 391 项、
   CTest 239 → **240**。

9. **2026-11-19 GFNI 三条补登（TC-051）**：`gf2p8mulb`、`gf2p8affineqb`、
   `gf2p8affineinvqb`，加 `v` 前缀的 VEX 128/256 与 EVEX 三宽度，共 6 个
   助记符 / 9 个形式。纯数据行，编码器一行未改。三条实测结论：
   ① 两条 `affine*` 的 **VEX.W 恒为 1**、`mulb` 恒为 0——这里的 W 是操作码
   的一部分而不是 REX.W，传统 SSE 形式没有该字段（`bits 32` 下照常可用）；
   ② EVEX 形式**接受 `{k}{z}`**（与 VAES 的 `NM` 相反）、没有广播、内存源按
   **TFV** 压缩 disp8（`[rax+64]` 走 disp8、`[rax+65]` 退 disp32）；
   ③ 128/256 位的 EVEX 由 B3 规则自动要求 `avx512vl`，数据行只写
   `avx512f`。新键 `gfni`（`CPUID.(EAX=7,ECX=0):ECX[8]`，父级 `avx`）追加在
   `[isa]` 段末，型号补键 6 行（`icelake`/`tigerlake`/`sapphirerapids`/
   `alderlake`/`raptorlake`/`zen4`）。助记符 1198 → **1204**、形式 2449 →
   **2458**、`test_lang_asm` 8449 → **8495**。

10. **2026-11-19 3DNow! 后缀编码种类与 26 个助记符（TC-049 / ADR-0043）**：
   本仓库第一种「ModRM 之后跟一个固定字节」的编码形状。`0F 0F /r` 的
   这两个字节本身不是指令，ModRM 的 reg/rm 是常规的「`mm` 目的 / `mm` 或
   `m64` 源」，真正决定做加法还是乘法的是 ModRM（含 SIB/disp）**之后**的
   imm8——AMD 叫它 opcode suffix：`pfadd mm1, mm2` = `0F 0F CA 9E`、
   `pfmul … B4`、`pfadd mm1, qword [rax+8]` = `0F 0F 48 08 9E`（后缀在
   disp **之后**，这正是不走 `+ib` 的原因：`+ib` 是用户写的操作数）。
   既有十种编码种类都表达不了：`FIXED` 没有 ModRM、`SSE` 的 `+ib` 是
   操作数、`X87` 与 `GPR` 的指令身份分别在转义字节与组号。于是新增
   `kind=10` 与规格 `3DNOW.<ss>/r`：后缀进新增的 `InsnForm.suffix` 字段
   （C99 designated initializer 加入，既有 2423 行只多一个 `.suffix = 0`），
   发射复用 `emit_legacy_modrm(map=1, opc=0x0F)` 再 `put8(suffix)`——只 6 行，
   因为 `0F 0F` 就是「`0F` 转义 + 操作码 `0F`」。`femms` 不属这一族
   （`0F 0E`，无 ModRM 无后缀，走 `FIXED`），`prefetch` 也不属（AMD 的
   `0F 0D /0`，与 `prefetchw` 同组，走 `SSE`），两条都用 `amd3dnow` 门控。
   `pmulhrw` 是唯一没有 NASM 对拍的一条——NASM 3.02 已删掉这个助记符，
   字节由 iced-x86 回读确认；助记符集合以 AMD APM 为准（3DNow! 不在 SDM
   里），NASM 只是逐字节对拍的基线。助记符 1172 → **1198**、形式 2423 →
   **2449**、`test_lang_asm` 8361 → **8435**。覆盖探针 `tatum_err`
   51 → **2**（只剩刻意不登记的 `sysretq` 与刻意拒收的 `vgetexpss`
   三操作数写法），TC-044 建立的缺口清点就此结案。

11. **2026-11-19 AVX-512 补口 24 条（TC-048）**：广播 `vpbroadcastb/w`、
   压缩/扩展 `vpcompressd/q`/`vpexpandd/q`、`vp2intersectd/q`、
   `vpmadd52luq/huq`、`vpmultishiftqb`、`vdbpsadbw`，以及标量/打包的
   `vscalef*`/`vgetexp*`/`vreduce*`/`vrndscale*`。三条实测结论：
   ① **广播族先 VEX 后 EVEX**（表序即优先级）——xmm/ymm 目的在 AVX2 就有
   5 字节 VEX，写 EVEX 会多 1 字节；`vpbroadcastd/q` 原本只有 EVEX 行，
   顺带补了 VEX 行（这条差 1 字节的成套性缺陷先前没被发现）；
   ② **`vpcompress*` 的目的在 ModRM.rm**（`8B C8` = `vpcompressd zmm0,
   zmm1`），与 `vpexpand*` 的 `/r` 相反，照直觉写会编出方向相反的字节；
   ③ 标量组只有 `vscalefss/sd` 是 NDS，`vgetexp*`/`vreduce*`/`vrndscale*`
   是**两操作数**、vvvv 保留——NASM 3.02 的 `vgetexpss` 只认三操作数写法
   并把 vvvv 编成 op1（与 SDM 的「保留 1111」冲突），故这两条按 SDM 实现、
   不与 NASM 对拍（记入 `comparison/nasm-gap-analysis` §7）。`vreduce*`/
   `vrndscale*` 在 **0F3A**（带 imm8）不是 0F38，这条我第一版推错了。
   **同时修掉更早的静默错码**：EVEX 形式此前在 16/32 位模式照发不误
   （`bits 32` 下 `vaesenc zmm1, zmm2, zmm3` 编出 `62 …`；0x62 在 32 位
   模式是 BOUND 的操作码，实机必然 #UD），现在匹配阶段按模式排除。
   新增 `[isa]` 键 `avx512ifma`/`avx512vbmi`/`avx512vp2intersect`（父级
   `avx512f`/`avx512bw`，`ortho`），给 `icelake`/`tigerlake`/
   `sapphirerapids`/`zen4` 补键。助记符 1148 → **1172**、形式 2382 →
   **2423**、features 50 → **53**。验证：探针 196 例 `tatum_err` 65 → 51
   （仅剩 3DNow! 25 + `prefetch` + 刻意不登记的 `sysretq`）；整段对拍
   三个文件逐字节一致（主段 221 字节 / 广播族 83 / `bits 32` 的 VEX 21）；
   iced 回读含 `vgetexp*` 两条；`test_lang_asm` 8301 → **8361**。

12. **2026-11-19 x87 环境/状态块、FCMOVcc 与 FXSAVE/MXCSR（TC-047）**：
   20 条（`fcmovb/be/e/u` 与四个 `n` 变体、`fldenv`/`fstenv`/`fnstenv`/
   `frstor`/`fsave`/`fnsave`、`fxsave`/`fxrstor`/`fxsave64`/`fxrstor64`、
   `ldmxcsr`/`stmxcsr`），仍是纯数据行。两处新形状：**X87 的 `/m` 允许
   不限宽的 `m`**——环境块 14/28 字节、状态块 94/108 字节，尺寸随操作数
   尺寸变化，写不进 `m16!` 一族的数值宽度（NASM 也不要宽度前缀）；
   **WAIT 形式用在环境块上**（`fstenv` = `9B D9 /6`，`fsave` = `9B DD /6`，
   与 `fstsw` 同一机制，`fn` 开头的是无等待版）。`fcmov*` 的条件码在
   ModRM 低 3 位（`DA`/`DB` 两组），首操作数恒为 `st(0)`。新增 `[isa]`
   键 `fxsr`（parent `sse`，追加末尾），并给 `pentium2`/`athlon` 显式
   补上——FXSR 与 SSE 是两个 CPUID 位，`k6-2` 必须编不出 `fxsave`。
   **顺带修掉一个静默错码**：传统 SSE 行的 `.W.` 就是 REX.W，而 16/32 位
   模式没有 REX，`build_rex` 会把这一位静默丢掉，`fxsave64 [eax]` 编出
   与 `fxsave [eax]` 一样的字节且不报错（与 `xsave64` 同病，TC-046 遗留）。
   现在这类形式在**匹配阶段**按模式排除，报 `instruction 'fxsave64' is not
   available in 32-bit mode`；改动只加在 kind=1，VEX/EVEX 的 W 位在 32 位
   模式下合法、不受影响。助记符 1128 → **1148**、形式 2362 → **2382**、
   features 49 → **50**。验证：探针 47 例（`same` 43、`both_err` 4、
   `diff`/`tatum_err` 归零）；三个模式整段 `cmp` 一致（64 位 52 字节 /
   32 位 30 / 16 位 23）；iced 回读 42 条全解回同名（`fstenv`/`fsave` 需
   把 `9B` 与随后的 `fn*` 合流——iced 把 `9B` 单独解成 `fwait`）；
   `test_lang_asm` 8249 → **8301**。

13. **2026-11-19 前端文本驻留与所有权收敛（TC-038 / ADR-0037）**：
   同一段源码文字此前被复制 3–4 次（词法 `push_tok`、解析 `str_dup`、汇编
   `merge_local_refs` 每条语句整段复制操作数、执行 `tb_push_clone`），4 字节
   的 `mov` 在堆上占 32B，四份 128B。现在新增 `LangPool`（FNV-1a 开放寻址
   内容去重 + 8 KiB 分块 arena），记号与 AST/IR 的文本字段全部改
   `const char *` **借用**，五条释放路径的文本 `free` 全删；`merge_local_refs`
   降级为指针复制（无 `.` 局部引用时零分配）。20 万行实测：完整汇编
   **159 → 130.9 MB**、`--emit-asm` **156 → 128.1 MB**、`--dump-tokens`
   **87 → 69.4 MB**。剩余地板与文本无关（三份 `LangTok` 各 ≈28 MB 加倍增
   容量），要再降得动记号数组本身——ADR-0037 D4 明确不做。**产物零变化**：
   golden 与既有断言一条未改。新增 `test_lang_pool`（2029 项）；
   `test_lang_asm` 8112 → **8120**（局部引用合并四条，字节由 NASM 逐例取得）；
   Debug/Release ctest 各 **233/233**。

14. **2026-11-19 记号数组改为切片别名（TC-039 / ADR-0038）**：
   TC-038 之后仍有 131 MB，先做**分阶段采样**定位：读数显示 131 MB 里约
   100 MB 是同一批记号存了三份（词法向量、AST 的 `raw.v`、IR 的 `raw.v`）。
   改法是把后两份改成**切片别名**——`lang_parse` 把词法向量移交
   `LangModule.toks`，普通语句只记 `(起点, 长度)`；`subst_tokens` 多一个
   `changed` 出参，零改写时 IR 直接别名 AST 切片。数组归属用 `owned` 布尔
   表达，释放顺序固定为 IR → 模块 → 池。实测解析期 102 → **60 MB**、执行期
   123 → **67 MB**、峰值 130.9 → **74.3 MB**（累计自 TC-038 之前 159 → 74.3，
   **−53%**）；耗时 0.262 → **0.221s**。**产物零变化**：golden 与既有断言
   一条未改，双配置 ctest 各 **233/233**。另有两条负结果值得记：宏的语句实参
   的切片指向临时缓冲（快路径必须排除它），以及「词法向量精确容量收缩」实测
   零收益（WSS 只统计触碰过的页）——两者都写进了 ADR-0038。

15. **2026-11-19 指令覆盖补口第二批：系统/特权 + 虚拟化 + CET（TC-046）**：
   50 条，首次用到三类此前没有的数据行组合——**多字节 FIXED**
   （`FIXED.F30F1EFA` = `F3 0F 1E FA`，`endbr64`/`endbr32`/`saveprevssp`/
   `setssbsy`/`clac`/`stac`/VMX 的 `0F 01` 一族）、**`/N` 单操作数**
   （`rdfsbase r64 SSE.W.F3.0F:AE/0`）、**REX.W 变体**（`xsave64` 与 `xsave`
   只差 `48`）。两个坑：`xsaveopt` 是 `0F AE /6` **无 66**（我按 `clwb`
   的 `66 0F AE /6` 推错，字节差一个前缀）；`sysretq` 不登记
   ——判据是**助记符名以 SDM 为准**（SYSRET 只有 `sysret`，`sysretq` 是
   GAS 侧自造名），NASM 只是对拍基线，不构成命名标准。`icebp`/`int1` 同编码 `F1`
   两条都收、都要求 `i386`（NASM 在 `cpu 8086` 下拒绝）。`vmread` 的目的
   在 **rm**（`/s`）、`vmwrite` 在 **reg**（`/r`）——写反了字节仍合法。新增
   `[isa]` 键 `fsgsbase`/`vmx`/`cet`（parent 均 `x86-64`），
   `clflushopt`/`clwb`/`prefetchw`/`prefetchwt1` 复用 `sse2`/`sse` 的门控粒度
   （与 `clflush` 同族，差异在 CPUID 位而非可编码形式）。助记符 1075 →
   **1128**、形式 2300 → **2362**、features 46 → **49**。验证：四个基准文件
   整段对拍 210 字节逐字节一致（s64 119 / s32 29 / cet64 41 / cet32 21）；
   iced 回读 60 条全部解回同名（`icebp` 被解成 `int1`，同编码两名字）；
   覆盖探针 196 例 `diff` 归零、`same` 114。`test_lang_asm` 8209 → **8249**。
   连带修掉两条过时断言：`lang_asm_insn` golden 与 `unit_tests.py` 原先拿
   `invept` 当「不支持的指令」样本，改用 `xtest`。

16. **2026-11-19 指令覆盖补口第一批：PCLMULQDQ / SHA / ADX / BMI1（TC-045）**：
   NASM 缺口分析 T7 的「纯数据改动，可一张卡」落到第一批。先量化缺口：对
   196 条候选写法在 `bits 16/32/64` 下逐条对拍 NASM 3.02，得 **118 个助记符
   缺失**（142 条写法），分八族；本批收最规整的四族 16 条。PCLMULQDQ 是
   legacy `66 0F3A 44`+ib 与 VEX NDS 128/256；SHA 七条全是 **NP 前缀**
   （`0F38 C8..CD`、`0F3A CC`+ib），没有 VEX/EVEX；ADX 的 `adcx`（66）与
   `adox`（F3）同操作码 F6 且**只有 32/64 位**；BMI1 五条是 VEX LZ NP，
   三种 vvvv 角色各出现一次——`andn` 走 NDS、`bextr` 走 **NDS3**（与 `bzhi`
   同族）、`blsi`/`blsmsk`/`blsr` 走 **NDD** 且 ModRM.reg 是固定 `/3` `/2`
   `/1`。新增 `[isa]` 键 `pclmul`（parent `aes`）、`sha`（`aes`）、`adx`
   （`bmi1`），**追加在末尾**以保持既有位序。助记符 1064 → **1075**、形式
   2285 → **2300**、features 43 → **46**。验证：探针 16 条全 `same`；整段
   对拍 26 条 134 字节 + BMI1 13 条 65 字节逐字节一致（含内存源与
   `r8d`–`r10d`）；iced 回读 39 条全部解回同名助记符。`test_lang_asm`
   8165 → **8209**。

17. **2026-11-19 `vmovq` 内存形式改用 WIG 编码（TC-044 / ADR-0042）**：
   `vmovq` 的 VEX 部分原来只写两行，把「GPR 或内存」合成一处
   （`xmm,r64/m64` 与 `r64/m64,xmm`）——这是照 `vmovd` 的形状抄的，
   而 `vmovd` 不需要 W 位、合成免费；`vmovq` 必须加 `VEX.W` 才能表示
   64 位，于是**内存操作数也吃了 VEX3 前缀，每条白长 1 字节**
   （`vmovq [rax], xmm0` 是 `C4 E1 F9 7E 00`，NASM 是 `C5 F9 D6 00`）。
   按 SDM 把两行拆成五行：`xmm,xmm` / `xmm,m64`（同编码两行，照 `movq`
   的既有形状）/ `xmm,r64` / `r64,xmm` / `m64,xmm`（`VEX.66.0F:D6/s`）。
   **不引入「多匹配取最短」**：`r64` 与 `m64` 是互斥类型词，按行序匹配即可。
   GPR 形式与 `xmm,xmm` 的字节零变化；EVEX 三行不动（前缀固定 4 字节，
   W 位不改长度，另登遗留）。形式数 2285 → **2287**，助记符 1064 不变。
   验证：`temp/tc044/probe.py` 17 例全 `same`（改前 9 例不一致）、
   iced 回读 7/7 操作数完整、libjpeg-turbo 语料逐条对拍 **`bytes_diff`
   30 → 0**（`same` 8113，文件层 71/71）。`test_lang_asm` 8149 → **8165**。

18. **2026-11-19 16/32 位寄存器可用性校验收到唯一入口（TC-043 / ADR-0041）**：
   `bits 32` 下把 `r8`–`r15`、`xmm8`–`xmm15` 写在 **ModRM.reg 字段**（第一操作数）
   时不校验，`pmovmskb r12d, xmm0` 静默编出 `66 0F D7 E0`（R12D 当 ESP）、
   `movdqa xmm8, xmm0` 静默当 `xmm0`——**产物是有效机器码，只是操作数换了人**，
   比报错难发现得多。根因是校验写在 `build_rex()` 里，而它只有 GPR 编码路径调用、
   且调用点传的操作数个数是 1 或 0（SSE/MMX/x87/FIXED 完全没校验）。
   改为在 `emit_insn_form()` 入口统一遍历（全文件唯一的形式发射入口），
   `build_rex` 删掉那段不完整的循环。判据沿用 `code >= 8 || force_rex`，
   报错位置改用操作数自身的行列。`test_lang_asm` 8125 → **8149**；
   Debug/Release ctest 各 **239/239**。

19. **2026-11-19 多错误恢复与 `--max-errors`（TC-040 / ADR-0039）**：`lang` 前端
   原先四层（词法 / 语法 / 执行 / 汇编）各自在**第一条**错误处返回，10 处笔误要
   编 10 次；同一份语料 NASM 报 5 条。现在**层内继续、层间不级联**：词法四处恢复
   （非法字面量产出 0 值记号、未结束字符串截到行尾并产出空串记号、块注释吞到 EOF、
   未知字符跳过 1 个），语法失败后同步到下一条语句边界并丢弃该语句，执行跳过失败
   语句，汇编第一趟收全后跳出松弛轮、**仍跑第二趟**收「未定义符号」类错误再失败
   返回。一条失败语句只报一条，恢复不产生次生诊断。新增 `--max-errors <n>`
   （默认 20，`0` = 不限），超限后只计数并补一条
   `too many errors (limit N), stopping`。**合法输入零变化**：golden 与既有断言
   一条未改。修掉两处实现期翻车：清单记录 `sec` 的初值必须是 `-1` 而不是
   `memset` 的 0（第一趟连段都没建出来时按段号 0 取段名会解引用空段表 → 段错误），
   以及未结束字符串尾部反斜杠未消耗导致的次生 `unexpected character`。新增
   `EXPECT_ERRORS`（`run_fail.cmake`）+ 四层各一条集成用例 + 两条上限用例；
   `test_lang_lexer` 264、`test_lang_parser` 251、`test_lang_exec` 146、
   `test_lang_asm` 8125 项；Debug ctest **239/239**。`diff_lexer_dfa.py` 改为
   出错见证只比「出错位置之前」的记号前缀（δ 解释器是纯 DFA、没有恢复层），顺带
   修掉诊断正则缺 `re.MULTILINE` 时**总拿到最后一条错误**的问题。

20. **2026-11-19 SSE xmm 形式补全（TC-042）**：`pinsrw`/`pextrw`/`pmovmskb`
   原先只有 MMX 形式，libjpeg-turbo 语料里的 xmm 用法被拒。补 3 行数据
   （`66 0F C4`/`66 0F C5`/`66 0F D7`，feat 依次 SSE/SSE/SSE2），xmm 行排在同签名
   mm 行**之前**（先匹配者胜）；MMX 形式字节不变。语料侧指令混合对拍里修复前的
   168 条 `tatum_reject` 全部转正，零字节差。

21. **2026-11-19 真实语料对齐与 `.nolist`（TC-041 / ADR-0040）**：libjpeg-turbo 的
   91 个 NASM 源（36,881 行，i386 22,989 / x86_64 13,892）入库
   `tests/corpus/libjpeg-turbo-simd/`（98 文件 / 1.4 MB，zlib License，
   `UPSTREAM.md` 记上游提交 `ab2cb1a9` 与内容树 sha256）。语料原样经 preproc 前端
   汇编并与 NASM 逐字节对拍：修复前 **0/71**（全停在 `%imacro … 1.nolist`），
   修复后 **71/71**、0 告警、348,544 字节全同。改动是 `strip_nolist_qualifier`
   （接受并忽略 `.nolist`）与两类噪声静默（单行宏重定义、`%undef` 未定义；
   **多行宏重定义仍告警**——NASM 也告警）。报告见
   [`comparison/libjpeg-turbo-corpus-2026-11.md`](./comparison/libjpeg-turbo-corpus-2026-11.md)。

## 最近完成（倒序）

176. **2026-12-01 AGENTS.md 内链与站点改写（L1 工具链 + 文档）**：
     `AGENTS.md` 的 43 处文档引用改为仓库相对链接（围栏内优先级清单
     不动），frontmatter 0.7→0.8；`prepare-docs.mjs` 新增
     `docsRoute`/`rewriteAgentsSource`，把 AGENTS 的 docs 内链接映射
     到站内路由、docs 外目标映射到 GitHub，镜像生成改为改写后写入。
     `prepare-docs` 生成 215 篇、站外改写 54 处；`npm run docs:build`
     通过（VitePress 死链检查通过）；`check_docs`（213 docs /
     887 links）、`doc_version --check`、`gen_test_docs --check`、
     `check_doc_links` 全绿。
175. **2026-12-01 修正三处既有错误相对路径（L0 文档）**：
     `guide-add-instruction.md` 的 `../00-index.md`、`../testing.md`
     改为同目录相对路径并转链接；`process/task-card.md` 的
     `../AGENTS.md` 改为 `../../AGENTS.md` 并转链接。onboarding 的
     `temp/onboarding-journal.md` 是明确不入库的本地记录，保持原样、
     不转链接。`check_docs`（213 docs / 844 links / 4173 id refs）、
     `doc_version --check`（4 份）、`gen_test_docs --check`、
     `check_doc_links` 全绿。
174. **2026-12-01 文档中心引用修正与读者向文档补链（L0 文档）**：
     用户指出 `00-index.md` 把「单一事实源」出处指向
     `01-charter.md` §6（实际是「成功指标」）。核对提交历史后确认是
     `7875b57`（AGENTS 契约化）改稿遗留，改为
     `AGENTS.md` §6「单一事实源速查」。同时给 23 份读者向文档补
     344 处相对链接，ADR 索引表 146 行的 `ADR-NNNN` 改为对应文件
     链接；未动 `AGENTS.md` 正文（站点脚本假定无 Markdown 链接）、
     ADR 正文、历史计划与生成物。4 处既有错误路径与 `temp/` 示例
     保持原文。`check_docs`（213 docs / 841 links / 4172 id refs）、
     `doc_version --check`（24 份已升级）、`gen_test_docs --check`、
     `check_doc_links` 全绿。
173. **2026-12-01 P20 第二十五批：AVX-512 FP16 遗留非转换第二批（TC-203 / ADR-0146）**：
     用户确认「按方案开工」。补 11 个助记符 / 20 个形式，全部挂
     既有 `avx512fp16`：`vgetexpph`（`SAE.66.M6:42` 两行）、
     `vgetexpsh`（`NDS.LIG.SAE.66.M6:43`，按 SDM 三操作数）、
     `vscalefph`（`NDS.ER.66.M6:2C` 两行）、`vscalefsh`（`2D`）、
     `vrcpph`/`vrsqrtph`（`66.M6:4C/4E` 各两行）、`vrcpsh`/
     `vrsqrtsh`（`4D/4F`）、`vfpclassph`（`NP.0F3A:66` 四行，
     含 `BC8/16/32` 广播）、`vfpclasssh`（`NP.0F3A:67`）与
     `vmovsh`（`NDS.LIG.F3.M5:10` / load / `11/s`）。这一族在
     **MAP6**（`P0=F6`）而非同族算术的 M5；`vrcp*`/`vrsqrt*`
     按 SDM 不收 NASM 标量多给的 `{sae}`；`vgetexpsh` 按 SDM
     三操作数 NDS，旧 `vgetexpss/sd` 的两操作数口径登记为既有
     已注册偏离、另案评估。xref 新增 10 条。红阶段
     `test_lang_asm` 31/11553、`test_lang_disasm` 21/5530 失败、
     矩阵 `tc203-*` 22 条不符；绿阶段 **11584** / **5670**，
     矩阵 900→**921**（897 条 `same`、不符 0）。形式
     3138→**3158**、助记符 1513→**1524**、键仍 81；审计
     1142/136/599 均不变，`--check` 逐字节一致。
172. **2026-12-01 P20 第二十四批：零扩展部分向量拷贝（TC-202 / ADR-0145）**：
     用户确认「按方案开工」。按 NASM 手册 F.1.114 补四行
     （`vmovd xmm,xmm`、`vmovw xmm,xmm`、`vmovw xmm,r16/m16`、
     `vmovw r16/m16,xmm`），全部挂现有 `avx10-2`；xref 新增
     `vmovw w r`，不改能力键/型号/源码。红阶段 `test_lang_asm`
     12/11490、`test_lang_disasm` 5/5458 失败、矩阵 `tc202-*`
     10 条不符；绿阶段 **11502** / **5489**，矩阵
     887→**900**（876 条 `same`、2 条既有登记 `diff`、4 条
     `gap`、不符 0）。形式 3134→**3138**、助记符
     1512→**1513**；审计两侧成功 1140→**1142**、候选
     138→**136**、未定仍 599，`--check` 逐字节一致。
171. **2026-12-01 P20 第二十三批：AVX-VNNI VEX 族（TC-201 / ADR-0144）**：
     用户确认「按方案开工」。补 16 个助记符的 VEX 形式
     （`vx,vx,vx/mvx`，`VEX.NDS.66/F2/F3/NP.0F38:50/51/52/53/D2/D3`），
     手册 32 个 xmm/ymm 形态由 `vx` + VEX.L 覆盖；VEX 行置于
     既有 EVEX 行后，默认字节不变、`{vex}` 取 VEX。新增
     `avxvnni`/`avxvnniint8`/`avxvnniint16` 三键并给四个型号
     预设加 `avxvnni`；xref 已有 `- - r` 不改。红阶段
     67/11393 与 17/5404 失败、矩阵 `tc201-*` 32 条不符；
     绿阶段 `test_lang_asm` **11460**、`test_lang_disasm`
     **5449**，矩阵 851→**887**（863 条 `same`）。审计模板集
     无三向量操作数，候选仍 138、未定仍 599。
170. **2026-12-01 P20 前置：NASM `{vex}` 语句前缀（TC-200 / ADR-0143）**：
     用户确认「按方案开工」。NASM 方言语句头 `{`/`vex`/`}`（大小写
     不敏感、重复幂等）强制选生成器 `.kind == 0` 的 VEX 形式，
     `force_vex` 经 `encode_insn()`/`dispatch_insn()` 局部传递，
     不改指令表、能力键、类型词与既有字节；无 VEX 形式或位置非法
     报新增 `AS259`，默认方言仍报 `AS165`。重复 `{vex}` 幂等接受
     而不仿 NASM warning（已登记偏离）。`nasm_syntax_matrix`
     847→**851**（827 条 `same`、不符 0）；`test_lang_asm`
     11284→**11308**；诊断码 499→**500**、调用点 853→**856**。
     红阶段 6/11304 与矩阵 `tc200-*` 4 条全不符；审计候选仍 138。
169. **2026-11-30 P20 第二十二批：XSAVE64 遗留与 MOVRS/PREFETCH 小族（TC-199 / ADR-0142）**：
     用户确认「按方案开工」。补 8 个助记符 / 11 个形式：
     `xsaveopt64`/`xsavec64`/`xsaves64`/`xrstors64`（`SSE.W.NP.0F`，
     挂既有 `xsave`，xref `w`）、`prefetchit0`/`prefetchit1`
     （`0F18 /7`、`/6`，xref `a`）、`prefetchrst2`（`0F18 /4`）
     与 `movrs` 四宽度（8 位用独立 opcode `0F38:8A`，16/32/64 位
     用 `8B` 配 `66`/无/`REX.W`，xref `- r`）。新增 `prefetchi`、
     `movrs` 两个能力键，依据 NASM 手册附录 F 特性标记；生成器
     要求 `/r` 首操作数为纯寄存器类型，故写 `r8,m8` 而非 `r8/m8`，
     反汇编显式渲染宽度词。指令表 1504→**1512** 助记符 /
     3107→**3118** 形式、键 76→**78**；`nasm_syntax_matrix`
     835→**847**（827 条 NASM 通过、823 条 `same`、不符 0）；
     `test_lang_asm` 11242→**11284**、`test_lang_disasm`
     5262→**5371**；审计两侧成功 1132→**1140**、候选
     146→**138**、未定 599 不变（`--check` 逐字节复现）。红阶段
     15/11269 与 13/5287 失败；逐字节判据取 NASM 3.02 + 手册。
168. **2026-11-30 P20 第二十一批：HINT_NOP 保留多字节 NOP 族（TC-198 / ADR-0141）**：
     用户确认「按方案开工」。补 `hint_nop21`～`hint_nop43` 共 23 个
     助记符 / 69 个形式，每个三行 `r16/m16`（`SSE.66.0F`）、
     `r32/m32`（`SSE.NP.0F`）、`r64/m64`（`SSE.W.NP.0F`），
     固定 `/reg` 按编号映射（`0F1A /5`～`/7`、`0F1B`/`0F1C`
     `/0`～`/7`、`0F1D /0`～`/3`），全部挂空能力键、xref `a`
     （NOP 不发起内存操作）。NASM 默认内存操作数 16 位，32/64 位
     须显式 `dword`/`qword`。生成器为容纳名称里的 `_` 放宽助记符
     校验（ADR-0141 D4），编码器与反汇编器零改动。指令表
     1481→**1504** 助记符 / 3038→**3107** 形式；`nasm_syntax_matrix`
     822→**835**（815 条 NASM 通过、811 条 `same`、不符 0）；
     `test_lang_asm` 11162→**11242**、`test_lang_disasm`
     5147→**5262**；审计两侧成功 1109→**1132**、候选 169→
     **146**、未定 599 不变（`--check` 逐字节复现）。红阶段
     33/11209 与 14/5174 失败；助记符名取 NASM 3.02，编码族与
     语义取 SDM 的 NOP 条目，iced-x86 不作判据。
167. **2026-11-30 P20 第二十批：AVX-512 FP16 遗留非转换（TC-197 / ADR-0140）**：
     用户确认「按方案开工」。补 10 个助记符 / 14 个形式，全部复用
     `avx512fp16`：`vcomish`/`vucomish`（`LIG.NM.SAE.NP.M5:2F/2E`，
     `xmm,xmm/m16`，`T2`，无掩码、`{sae}` 可选）、
     `vreduceph`/`vrndscaleph`（`NP.0F3A:56/08` 各 2 行 `TFV` +
     `m16bcst` `T2`）与 `vreducesh`/`vrndscalesh`（`57/0A`，
     `xmm,xmm/m16,imm8`，`T2`）收 `{k}{z}` 但不收 SAE；
     `vfcmulcsh`/`vfmulcsh`（`F2/F3.MAP6:D7`，`m32` `T4`）与
     `vfcmulcph`/`vfmulcph`（`D6`，`m32bcst` `T4`）收 `{k}{z}`。
     两操作数简写走 ADR-0074 D3 既有路径，不另加数据行；SDM 允许
     但 NASM 3.02 无法核验的 `{sae}`/`{er}` 不登记。指令表
     1471→**1481** 助记符 / 3024→**3038** 形式；`nasm_syntax_matrix`
     803→**822**（802 条 NASM 通过、798 条 `same`、不符 0）；
     `test_lang_asm` 11106→**11162**、`test_lang_disasm`
     5026→**5147**；审计两侧成功 1104→**1109**、候选 174→**169**、
     未定 599 不变（`--check` 逐字节复现）。红阶段 21/11141 与
     15/5055 失败；字节以 NASM 3.02、字段以 SDM 为准，iced-x86
     1.22 不可解，沿用 ADR-0134/0138 先例。
166. **2026-11-30 P20 第十九批：AVX10.2 整数 VNNI 与媒体（TC-196 / ADR-0139）**：
     用户确认「按方案开工」。补 14 个助记符 / 29 个形式：VNNI-INT8
     六条（`vpdpbssd/ssds/sud/suds/uud/uuds`，`NDS.F2/F3/NP.0F38:50/51`）、
     VNNI-INT16 六条（`vpdpwsud/wsuds/wusd/wusds/wuud/wuuds`，
     `NDS.F3/66/NP.0F38:D2/D3`）、`vdpphps`（`NDS.NP.0F38:52`）与
     `vmpsadbw` 的 VEX 128/256 + EVEX 三行。VPDPB* 与 VDPPHPS 各
     `vzx,vzx,vzx/mvzx`（`TFV`）与 `vzx,vzx,m32bcst`（`T4`）两行，
     收 `{k}{z}`、不收 ER/SAE；`vmpsadbw` 的 VEX 行在前、EVEX 行在后，
     xmm/ymm 无掩码时命中 VEX（与 NASM 默认一致），EVEX 收掩码但不收
     广播。新增能力键 `avx10vnniint8`（`CPUID.(EAX=7,ECX=1):EDX[4]`）与
     `avx10vnniint16`（`EDX[10]`），`[isa]` 74→**76**。指令表
     1457→**1471** 助记符 / 2995→**3024** 形式；`nasm_syntax_matrix`
     774→**803**（783 条 NASM 通过、779 条 `same`、不符 0）；
     `test_lang_asm` 11006→**11106**、`test_lang_disasm` 4854→**5026**；
     审计两侧成功 1104、候选 174、未定 599 均不变（固定模板覆盖不到
     三操作数广播与四操作数 + `imm8` 形态）。VEX `vmpsadbw` 用
     NASM + iced-x86 双判据，AVX10.2 EVEX 按先例用 NASM + SDM 规则。
165. **2026-11-30 P20 第十八批：AVX10.2 浮点非转换（TC-195 / ADR-0138）**：
     用户确认「按方案开工」。补 42 个助记符 / 76 个形式：BF16 算术与
     比较 30 条（`vadd/sub/mul/div/max/minbf16`、`vminmaxbf16`、
     `vsqrtbf16`、`vscalefbf16`、`vgetexp/getmant/rcp/rsqrt/reduce/
     rndscalebf16`、`vfpclassbf16`、`vcmpbf16`、`vcomisbf16` 与
     12 条 BF16 FMA）、`vminmaxps/pd/ph/ss/sd/sh`（6 条 / 9 形式）、
     `vcomxss/sd/sh` 与 `vucomxss/sd/sh`（6 条）。全部复用
     `avx10-2`，不新增能力键、型号预设、类型词或诊断码。BF16 收
     `{k}{z}` 与 `m16bcst` 广播（`T2`）但不收 ER/SAE；VMINMAX 只收
     裸 `{sae}`（打包仅 512 位）；VCOMX 为 `NM.SAE` 两操作数
     （`ss=F3`、`sd=F2+W1`、`sh=F3+M5`）。指令表 1415→**1457**
     助记符 / 2919→**2995** 形式；`nasm_syntax_matrix` 724→**774**
     （754 条 NASM 通过、750 条 `same`、不符 0）；`test_lang_asm`
     10780→**11006**、`test_lang_disasm` 4535→**4854**；审计两侧
     成功 1090→**1104**、候选 188→**174**、未定 599。iced-x86 1.22
     对本批全部 `(bad)`，判据为 NASM 3.02 + SDM 元组规则；NASM 的
     16 位 disp8 刻度缺陷另记 BUG-042。
164. **2026-11-30 P20 第十七批：AVX512-BF16 转换与 AVX-NE-CONVERT（TC-194 / ADR-0137）**：
     用户经选项卡片确认「BF16 转换 + AVX-NE-CONVERT」。补 8 个助记符 /
     18 个形式：`vcvtne2ps2bf16`（双源）与 `vcvtneps2bf16`（收窄一半）
     走 EVEX，掩码 + `m32bcst` 广播（`BC4/BC8/BC16`，元组 `T4`），
     无 ER/SAE；`vcvtne{e,o}bf162ps`、`vcvtne{e,o}ph2ps`、
     `vbcstnebf162ps`、`vbcstnesh2ps` 是 VEX 128/256、源仅内存、
     无 disp8 压缩。新增能力键 `avxneconvert`（父 `avx`，
     `CPUID.(EAX=7,ECX=1):EDX[5]`），`[isa]` 73→**74**，只挂
     `sapphirerapids`。even/odd BF16 的 `F3`/`F2` 前缀按 NASM 实测
     修正（初稿写反）；NASM 专有拼写 `vbcstnebf16ps` 不登记。
     指令表 1407→**1415** 助记符 / 2901→**2919** 形式，类型词 87 不变；
     `nasm_syntax_matrix` 708→**724**（704 条 NASM 通过、700 条
     `same`、不符 0）；`test_lang_asm` 10688→**10780**、
     `test_lang_disasm` 4429→**4535**；审计两侧成功 1082→**1090**、
     候选 196→**188**、未定 599。本批字节 iced-x86 1.22 可解码，
     12 条代表与 NASM 逐字节一致。
163. **2026-11-30 P20 第十六批：AVX10.1/10.2 FP16/FP8 转换（TC-193 / ADR-0136）**：
     用户确认「按全量开工」。补 26 个助记符 / 78 个形式：
     `vcvt2ps2phx`（AVX10.1 双源 PS→PH）；AVX10.2 的 13 个 FP8 转换
     （`vcvthf82ph`、`vcvtph2hf8(s)`、`vcvtph2bf8(s)`、`vcvt2ph2hf8(s)`、
     `vcvt2ph2bf8(s)`、`vcvtbiasph2hf8(s)`、`vcvtbiasph2bf8(s)`）与
     12 个饱和整数转换（`vcvt[tt]ph2ibs/iubs`、`vcvt[tt]ps2ibs/iubs`、
     `vcvt[tt]bf162ibs/iubs`）。新增版本化能力键 `avx10-1`（父
     `avx512f,avx512vl`）与 `avx10-2`（父 `avx10-1`），`[isa]`
     71→**73**；FP8 只收掩码，饱和转换仅 L2 寄存器行带 `ER`/`SAE`
     （BF16 无）；`vcvthf82ph` 元组取 T8/T16/T32，其余 T16/T32/T64。
     指令表 1381→**1407** 助记符 / 2823→**2901** 形式，类型词 87 不变；
     `nasm_syntax_matrix` 672→**708**（688 条 NASM 通过、684 条
     `same`、不符 0）；`test_lang_asm` 10370→**10688**、
     `test_lang_disasm` 4191→**4429**；审计两侧成功 1065→**1082**、
     候选 213→**196**、未定 599。iced-x86 1.22 无法解码本批字节，
     逐字节判据为 NASM 3.02 + SDM 字段表。
162. **2026-11-30 P20 第十五批：AVX512-FP16 标量转换（TC-192 / ADR-0135）**：
     用户经选项卡片确认「全部 10 个」范围。补 10 个助记符 / 20 个形式：
     四个浮点互转 `vcvtsh2ss`/`vcvtss2sh`/`vcvtsh2sd`/`vcvtsd2sh` 为
     `NDS` 三操作数（map 6 NP、map 5 NP/F3/F2，W1 仅 `vcvtsd2sh`，
     元组 T2/T4/T2/T8；精确/截断收裸 `{sae}`，舍入收 `{rn-sae}`）；
     六个整数互转 `vcvtsh2si/usi`、`vcvttsh2si/usi` 目的为 GPR 写
     `NM`，`vcvtsi2sh`/`vcvtusi2sh` 再按 `m32!`/`m64!` 与 `r32`/`r64`
     拆行（内存行 T4/T8，寄存器行不带元组，ER 只在寄存器行）。
     全部 `EVEX.LIG`，W 位选 32/64 位；类型词 87、能力键 71 不变。
     指令表 1371→**1381** 助记符 / 2803→**2823** 形式；
     `nasm_syntax_matrix` 652→**672**（20 条 `same`，不符 0）；
     `test_lang_asm` 10284→**10370**、`test_lang_disasm` 4013→**4191**；
     审计两侧成功 1065、候选 213、未定 599 不变（模板未覆盖这些形态）。
161. **2026-11-30 P20 第十四批：AVX512-FP16 向量转换与 FMA（TC-190/TC-191 / ADR-0134）**：
     用户经选项卡片确认「两张卡」方案，标量转换本轮不做。
     TC-190 补 22 个向量转换 / 132 个形式：`vcvtph2psx`、`vcvtph2pd`、
     `vcvtph2dq/udq/qq/uqq/w/uw`、`vcvttph2dq/udq/qq/uqq/w/uw`、
     `vcvtps2phx`、`vcvtpd2ph`、`vcvtdq2ph/udq2ph/qq2ph/uqq2ph`、
     `vcvtw2ph/uw2ph`；按 A–E 五种宽度形状各展开 3 条非广播 + 3 条
     广播行，元组按内存一侧取，广播用 `BC2/4/8/16/32` 区分（生成器
     新增 `BC32`），ER/SAE 只在 512 位寄存器源。
     TC-191 补 30 个 FMA / 48 个形式：`vfmadd/vfmsub/vfnmadd/vfnmsub`
     的 `132/213/231` × `ph/sh` 与 `vfmaddsub/vfmsubadd` 的
     `132/213/231` × `ph`，map 6 + 66 + W0，`ph` 带 `m16bcst`/`T2`
     广播与 `ER`，`sh` 为 `LIG`/`m16`，6 个 `$group` 压成 48 行。
     同批记 BUG-041：NASM 3.02 拒绝 5 条 128 位 `m16bcst` 广播、
     `vcvtuqq2ph` 全部广播与两条无符号 512 位 `{rn-sae}`，tatum 按
     SDM/iced 编码，矩阵排除这 10 条、由单测按 iced 字节断言。
     指令表 1319→**1371** 助记符 / 2623→**2803** 形式，类型词 87、
     能力键 71 不变；`nasm_syntax_matrix` 471→**652**（85 条转换 +
     96 条 FMA 全部 `same`，10 条 NASM 缺口不入矩阵）；`test_lang_asm`
     9746→**10284**、`test_lang_disasm` 2769→**4013**；审计两侧成功
     1028→**1065**、候选 250→**213**、未定 599（`--check` 复现）。
160. **2026-11-30 P20 第十三批：EVEX map 5/6 与 AVX10 FP16/BF16（TC-189 / ADR-0133）**：
     用户经选项卡片选定本族并确认方案。先补编码地基：规格/生成器新增
     EVEX `M5`/`M6` 映射（P0 低三位），反汇编 `parse_evex()` 由「低两位
     + 拒绝 P0 bit2」改为读 3 位、只拒 `0/4/7` 与 bit3，`BUCKET_MAPS`
     4→7；新增 2 字节广播类型词 `m16bcst`（`T2`，`[rax+2]`→`01`、
     `[rax+4]`→`02`）与两个 CPUID 键 `avx512fp16`/`avx512bf16`
     （`[isa]` 69→71，`sapphirerapids` 双键、`zen4` 仅 BF16）。
     补 15 个助记符 / 23 行：FP16 的 `vadd/sub/mul/div/max/min/sqrt`
     的 `ph`/`sh`（packed `M5`+NP、标量 `M5`+F3，`ER` 与裸 `SAE`
     分开，`vsqrtsh` 三操作数）与 `vdpbf16ps`（`0F38`+F3，含
     `m32bcst`）。同批记 BUG-040：NASM 3.02 把 FP16 标量与 16 位广播
     按 4 字节元组算 disp8（`+2` 退 disp32、`+4` 编成 `01`），tatum 按
     SDM 的 T2 编出 `01`/`02`，矩阵登记 2 条 `diff:` 并写明判责。
     指令表 1304→**1319** 助记符 / 2600→**2623** 形式、类型词
     86→**87**；`nasm_syntax_matrix` 439→**471**（30 条 `same`、2 条
     `diff`、不符 0）；`test_lang_asm` 9652→**9746**、
     `test_lang_disasm` 2513→**2769**；审计两侧成功 1023→**1028**、
     候选 255→**250**、未定 599（`--check` 复现）。
159. **2026-11-30 文档中心 AGENTS 内链与文档一致性修正（BUG-039）**：
     文档中心的 `AGENTS.md` 链接原为 GitHub 外链，与 `00-index.md` 表中
     其它文档的站内链接不一致。`prepare-docs.mjs` 现把仓库根
     `AGENTS.md` 复制为镜像根页，指向它的链接改写为站内 `/AGENTS`，
     侧栏「概览与章程」加入该页；其余根级文件仍按 BUG-035 的边界外链。
     `editLink` 改为按页面区分：`/AGENTS` 指仓库根 `AGENTS.md`，其余仍指
     `docs/`。同轮修正过期数字：`00-index.md` 66/6→**103/8**、
     `03-requirements.md` 74/6→**103/8** 与 971/1984→量级表述；
     `check_docs.py` 的 FR/NFR 正则 `\d{2}`→`\d{2,}`，补上
     FR-100～FR-103 的覆盖（`requirements traced` 107→**111**）。
     验证：站点构建通过（201 篇、无死链、`AGENTS.html` 可访问）；
     `check_docs` OK（199 docs、3872 id refs、111 traced、132 ADRs）；
     `doc_version`/`gen_test_docs` 通过。
158. **2026-11-30 P20 第十二批：VEX 修约与 EVEX 无符号转换（TC-188 / ADR-0132）**：
     用户经选项卡片选定本族并确认方案（含延后 AVX10.2 map 5）。补 8 个
     助记符 / 12 行：`vroundss/sd`（`VEX.NDS.66.0F3A:0A/0B` 四操作数 +
     `imm8`）、`vroundps/pd`（`VEX.66.0F3A:08/09`，`vx` 覆盖 128/256，
     无 EVEX 形态）、`vcvt{s,d}2usi`（`EVEX.LIG.NM.ER.F{3,2}.0F:79`）与
     `vcvtt{s,d}2usi`（同前缀 `78` + `SAE`），W0/W1 只区分目的
     `r32`/`r64`，元组 `T4`/`T8`。同批记 BUG-038：NASM 3.02 对这两族的
     `{er}`/`{sae}` 报 `not an expected decorator`，而 iced-x86 对同一
     字节解码出装饰符，矩阵只收无装饰符写法、装饰符由单测钉住。
     指令表 1296→**1304** 助记符 / 2588→**2600** 形式、类型词仍 86；
     诊断码不变；`nasm_syntax_matrix` 414→**439**（25 条全 `same`、
     不符 0）；`test_lang_asm` 9567→**9652**、`test_lang_disasm`
     2404→**2513**；审计两侧成功 1019→**1023**、候选 259→**255**、
     未定 599（`vround*` 模板未被覆盖，`--check` 复现）；双配置 CTest
     各 284/284。
157. **2026-11-30 P20 第十一批：AVX-512 标量浮点补口（TC-187 / ADR-0131）**：
     用户经选项卡片选定本族并确认方案（含 BUG-037）。补 6 个助记符 /
     6 行：`vfixupimmss/sd`、`vfpclassss/sd`、`vgetmantss/sd`。标量
     `vgetmant` 的操作码是 `0F3A:27`（不是打包的 `26`）；`ss` 为 W0 +
     `T4`、`sd` 为 W1 + `T8`；`vfpclass` 无 `NDS`，目的为 `k`；全部
     `LIG`。同批修 BUG-037：`vrcp28sd`/`vrsqrt28sd` 的元组 `T4`→`T8`，
     此前 `[rax+8]`/`[rax+64]` 编出 `02`/`10`，NASM 为 `01`/`08`。
     指令表 1290→**1296** 助记符 / 2582→**2588** 形式、类型词仍 86；
     诊断码不变；`nasm_syntax_matrix` 391→**414**（新增 23 条全 `same`、
     不符 0）；`test_lang_asm` 9497→**9567**、`test_lang_disasm`
     2319→**2404**；审计计数不变（1019/259/599，模板未覆盖 `k` 目的与
     标量 imm8 形态，`--check` 复现）；双配置 CTest 各 284/284。
156. **2026-11-30 P20 第十批：AVX-512 浮点补口（TC-186 / ADR-0130）**：
     用户经选项卡片选定本族并确认方案。补 20 个助记符 / 24 行：插入与
     抽取通道 `vinsert{f32x4,f32x8,f64x4,i32x4,i32x8,i64x2,i64x4}` 与
     对应 `vextract*`（`i64x2` 含 L1/L2 两档，其余为 512 位独有）、
     修约 `vfixupimmps/pd`（各含 `m32bcst`/`m64bcst` 广播）、标量
     `vrcp14ss/sd` 与 `vrsqrt14ss/sd`。128 位通道源用 `T16`、256 位用
     `T32`；标量按元素字节 `T4/T8`（与 `vaddss/sd` 同口径，不用
     `T1`）；W0=ps/f32/i32、W1=pd/f64/i64。复用既有 `EVEX.L1/L2`、
     `NDS`、`/s`、`+ib` 与全部类型词，生成器、编码器、反汇编器零改动。
     指令表 1270→**1290** 助记符 / 2558→**2582** 形式、类型词仍 86；
     诊断码不变；`nasm_syntax_matrix` 360→**391**（31 条全部 `same`、
     不符 0）；`test_lang_asm` 9416→**9497**、`test_lang_disasm`
     2150→**2319**；审计两侧成功 1006→**1019**、候选 272→**259**
     （7 个抽取助记符不在模板覆盖内，`--check` 逐字节复现）；双配置
     CTest 各 284/284。
155. **2026-11-30 P20 第九批：AVX-512 整数补口（TC-185 / ADR-0129）**：
     用户经选项卡片选定本族并确认方案。补 29 个助记符 / 37 行：DQ 位逻辑
     `vpandq`/`vpandnq`/`vporq`/`vpxorq`（W1，含 `m64bcst`）、`vpermw`
     （`0F38 8D`，W1 才是 vpermw，W0 是 vpermb）、VBMI2 的
     `vpcompressb/w`/`vpexpandb/w` 与双寄存器移位
     `vpshld*`/`vpshrd*`、BITALG/VPOPCNTDQ `vpopcntb/w/d/q`、VNNI
     `vpdpbusd/ds/vpdpwssd/ds`（含 `m32bcst`）。EVEX 元组新增 `T1`
     （字节族 `disp8×1`）；`mem_analyze()` 的「不压缩」哨兵由 1 改为 0
     （既有行语义等价）；新增 4 个扩展键并挂到
     `icelake`/`sapphirerapids`/`zen4`。`vpexpand*` 无存储形式（SDM、
     NASM 与 iced 三方一致），不跟随。指令表 1241→**1270** 助记符 /
     2521→**2558** 形式、`[isa]` 65→**69**、类型词仍 86；诊断码不变；
     `nasm_syntax_matrix` 325→**360**（35 条全部 `same`、不符 0）；
     `test_lang_asm` 9327→**9416**、`test_lang_disasm` 1969→**2150**；
     审计两侧成功 977→**1006**、候选 301→**272**（`--check` 逐字节
     复现）；双配置 CTest 各 284/284。
154. **2026-11-30 文档站：响应式放宽正文宽度（TC-184）**：
     布局占满视口；正文按视口分档：低于 1600px 为 1100px、≥1600
     为 1200px、≥1920 为 1400px、≥2560 为 1800px、≥3200 为 2400px，
     并用 `#app` 覆盖 VitePress 带侧边目录页面的 scoped 688px 规则。
     宽屏表格与矩阵获得更多横向空间；窄屏与移动端不变。不改文档内容
     与产品代码。
153. **2026-11-30 社区：Issue 模板与安全报告渠道（TC-183）**：
     新增 `.github/ISSUE_TEMPLATE/` 的 Bug 报告、文档问题与 config；
     空白 Issue 关闭，使用问题、功能想法与安全报告分别导流。核查确认
     Private vulnerability reporting 只对公开仓库开放，本仓库为私有库，
     经用户确认改走「仓库所有者 GitHub 资料页私密联系」；相关文档同步。
     不改代码、测试、生成物与验证矩阵。
152. **2026-11-30 文档：社区说明文档（TC-182）**：
     新增 `docs/community.md`（唯一规则正文：仅 GitHub、讨论分类、参与
     规则、决策路径、暂不接收外部代码）与根目录 `COMMUNITY.md`、
     `CODE_OF_CONDUCT.md`、`SECURITY.md`、`SUPPORT.md`；`CONTRIBUTING.md`
     收紧为「欢迎反馈、暂不接收代码 PR」；README、`00-index` 与站点
     导航/侧栏接入。欢迎帖已发布并置顶到 Announcements
     （[Discussion #2](https://github.com/hexminds/tatum/discussions/2)）。
     不改 `LICENSE`、代码、测试、生成物与验证矩阵。
151. **2026-11-30 运维：文档中心统一发布到 hexminds.com（TC-181）**：
     `09-operations.md` 新增 §5.1 发布/回滚手册；`docs-deploy` 改为仅
     手动触发；README 与 workflow 注释明确 GitHub Actions 不是发布
     依赖，账单/限额不影响发布。
150. **2026-11-30 文档：新人入门手册与 30 天 tutorial（TC-180）**：
     新增 `docs/onboarding/` 五篇（索引、环境、流程、代码地图、30 天
     计划），把 `guide-onboarding.md` 改为入口页；新增根目录
     `CONTRIBUTING.md`，写清专有许可与外部贡献边界；README、站点导航
     与侧栏接入。
149. **2026-11-30 测试：tests 目录地图与孤立文件核实（TC-179）**：
     补齐 `tests/AGENTS.md` 的目录地图、入口命令与新增测试落点；核实
     根目录 `Logo` 为已入库品牌字标、`tests/Logo` 为单元测试终端字标，
     两者均保留；修正 `development-status.md` 的过期残留记录。
148. **2026-11-30 工具：tools 目录物理整理（TC-178）**：
     基准脚本归入 `tools/bench/`，真实语料改名为 `tools/e2e/`，审计、
     检视与文档工具分别归入 `tools/probes/`、`tools/diag/`、`tools/docs/`；
     新增 `tools/README.md` 目录约定与旧→新映射，同步测试注册、现行
     文档与脚本用法。历史 ADR/编年路径保留原样；CTest
     `nasm_corpus_syntax` 注册路径已更新。
147. **2026-11-30 文档：重排文档地图 1.3–1.8（TC-177）**：
     将原「决策、计划与流程」拆为决策、计划与流程、对比取证、测试、
     工具、运行时六节，新增文件归属速查；测试与工具按真实目录登记，
     长报告清单改由 `comparison/README.md` 维护；不改 00–09 编号、
     文档 URL 与链接目标。
146. **2026-11-30 文档：移除现行文档的外部模板对照（TC-176）**：
     按用户指令清理 `00-index`、`03`、`07`、`roadmap`、`risks`、
     `document-versioning` 与 `development-status` 中的模板对照表述，
     改为按本项目自身结构描述；历史记录与 Accepted ADR 保留原样。
     不改文档编号、链接、语言行为、API/CLI、生成物与验证矩阵。
145. **2026-11-30 文档：角色模型、流程术语与新人上手（TC-175 / ADR-0128）**：
     用户要求按审计建议全面落实。新增 `roles.md`（`OWNER`/`A`/`ARCH`/`D`/`T`/
     `REV`/`SEC`/`DOC`/`REL`/`CONTRIB`，含职责、阅读路径与决策权）与
     `guide-onboarding.md`（开发/测试/架构评审三线、L0/L1 练习、禁区）；
     `02-glossary.md` §5 收 17 个流程术语；`00-index.md` §2 补齐新贡献者、
     架构、文档、发布路径；文档中心导航与 README 增加入口。不改语言行为、
     API/CLI、生成物与验证矩阵；文档门禁与站点构建见交接记录。
144. **2026-11-30 P20 第八批：操作数即地址的三条指令（TC-174 / ADR-0126）**：
     用户经选项卡片选定本族。补 `umonitor`（r16/r32/r64）、
     `movdir64b`/`enqcmd`/`enqcmds`（各 r16/r32/r64 + `m512`）共 12 行；
     传统 SSE 编码规格新增 `A16/A32/A64` 地址尺寸限定符（复用
     `InsnForm.ia`，合法 kind 扩到 1/5），类型词表新增 `m512`
     （`F_MEM_ONLY|F_NOSHARE`）；汇编器校验目的寄存器与内存地址寄存器
     同宽（新 `AS258`），纯寄存器形式（`umonitor`）按 `ia` 补 `0x67`；
     反汇编 `render_kind1()` 要求 `ia == adsz` 选行。新增第 65 个扩展键
     `enqcmd`；`umonitor` 用 `waitpkg`、`movdir64b` 用 `movdir`。不跟随
     NASM 的 16 位 `[bx]`→`[edi]` 与 32 位 ENQCMD 拒绝两处缺陷。
     指令表 1237→**1241** 助记符 / 2509→**2521** 形式、类型词 85→**86**、
     `[isa]` 64→**65**、诊断码 498→**499**；`nasm_syntax_matrix`
     306→**325**（19 条全部 `same`、不符 0）；`test_lang_asm` 9258→**9327**、
     `test_lang_disasm` 1789→**1969**；审计两侧成功 973→**977**、候选
     305→**301**（`--check` 逐字节复现）；双配置 CTest 各 284/284。
143. **2026-11-30 基础设施：CpuFeat 掩码扩容到 128 位（TC-173 / ADR-0125）**：
     用户当次指令「先做 CpuFeat 掩码扩容」。`CpuFeat` 由 `uint64_t` 改为
     两个 64 位字的结构体（`w[0]` 位 0–63、`w[1]` 位 64–127），生成头
     新增 `cpu_feat_bit`/`cpu_feat_zero`/`cpu_feat_is_zero`/`cpu_feat_eq`/
     `cpu_feat_contains`，`CPU_FEAT_*` 宏改为 `cpu_feat_bit(N)`；两张生成表
     的 `feat` 字段改由 Python 输出显式 `{{lo, hi}}` 字面量，生成器上限
     64→**128**。本批不新增键与指令，现有位序、指令字节与诊断文案零变化；
     容量用例覆盖第 65~67 键可生成、第 129 键干净拒绝；
     `test_lang_asm` 9244→**9258**，双配置 CTest 各 284/284。
142. **2026-11-30 P20 第七批：系统新指令小族（TC-172 / ADR-0124）**：
     用户经选项卡片选定本族（2026-11-30T15:20:00+08:00）。补 `rdpid`
     （r32/r64）、`cldemote m`、`movdiri`（m32/r32、m64/r64）、`ptwrite`
     （r32/r64）、`senduipi r64`、`umwait`/`tpause`（r32）、`lkgs`
     （r32/r16/m16）共 13 行数据，全部传统前缀（kind 1），复用 `/s`、
     `W`、`F2`/`F3`/`66` 与既有类型词，生成器与编码器零改动。新增 7 个
     CPUID 粒度扩展键（`rdpid`/`cldemote`/`movdir`/`ptwrite`/`uintr`/
     `waitpkg`/`lkgs`），`[isa]` 达 **64/64**。`umonitor`/`movdir64b`/
     `enqcmd(s)` 需要「操作数即地址」的 `0x67` 发射与寄存器宽度↔地址
     尺寸配对，留待下一批。指令表 1229→**1237** 助记符 / 2496→**2509**
     形式；矩阵 288→**306**（18 条全部 same、不符 0）；`test_lang_asm`
     9183→**9244**、`test_lang_disasm` 1734→**1789**；审计报告两侧成功
     965→**973**、候选 313→**305**（8 个助记符消失，`--check` 逐字节
     复现）；双配置 CTest 各 284/284。
141. **2026-11-30 P20 第六批：VEX 遗留移动与 MXCSR 状态族（TC-171 /
     ADR-0123）**：用户经选项卡片选定本族（2026-11-30T10:44:50+08:00）。
     补 `vmovhlps`/`vmovlhps`（三操作数 NDS）、`vmovhpd`/`vmovhps`/
     `vmovlpd`/`vmovlps`（三操作数载入 + 两操作数存储）、`vmovntdqa`、
     `vmaskmovdqu`、`vldmxcsr`/`vstmxcsr` 共 14 行数据，全部 VEX.128、
     门控 `avx`；复用 `xmm`/`m64`/`m128`/`m` 类型词与 `NDS`/`/s` 机制，
     生成器与编码器零改动，反汇编随唯一源自动获得解码。两操作数缩写
     （`vmovhlps xmm0, xmm1`）在 `--syntax nasm` 下按 ADR-0074 D3 展开为
     「目的兼作中位源」，tatum 方言仍要求三操作数。指令表 1219→**1229**
     助记符 / 2482→**2496** 形式；矩阵 270→**288**（全部 same、不符 0）；
     `test_lang_asm` 9112→**9183**、`test_lang_disasm` 1688→**1734**；
     审计报告两侧成功 955→**965**、候选 323→**313**（10 个助记符消失，
     `--check` 逐字节复现）。
140. **2026-11-30 P20 第五批：x87 控制字与 BCD/整数比较族（TC-170 /
     ADR-0122）**：用户经选项卡片批准完整方案（2026-11-30T10:12:00+08:00）。
     探针查出两件「加数据行盖不住」的事：① 类型词表里 `m80` 只有
     `m80!`（强制写宽度），而 tatum 在宽度唯一时本来就接受无尺寸内存
     （`fnstcw [eax]`、`fldcw [eax]`、`movss xmm0, [eax]` 都与 NASM 同），
     于是 `fbld [eax]` 被无谓拒绝；② `fstsw word [eax]` 编出
     `67 9B DD 38`，NASM 编 `9B 67 DD 38`——WAIT 的 `0x9B` 是独立
     FWAIT 指令，必须排在 `0x67` 之前（BUG-032）。
     实现：`tools/insns.dat` 补 7 行（`fstcw m16`、`ficom`/`ficomp` 各
     `m16!`+`m32!`、`fbld`/`fbstp` 用新 `m80`）；生成器加类型词 `m80`
     （`m16` 同构，宽度可省略）并把 `m80` 加进 x87 白名单，类型词
     84→**85**；`src/lang_asm.c` 在语句拼装处剥离指令体首字节 `0x9B`
     先发，`body_shift` 相应减 1（第 8 处 `diff` 风险就此消掉）；
     `xref_access.dat` 加 5 条访存分类。指令表 **1219** 助记符 /
     **2482** 形式；矩阵 262→**270**（`same` 240→248、不符 0）；
     `test_lang_asm` 9083→**9112**、`test_lang_disasm` 1660→**1688**；
     审计报告刷新为两侧成功 **955** / 候选 **326→323** / 未定 599
     （`fbld`/`fbstp`/`fstcw` 三条候选消失；`ficom [eax]` 按 D6 保留——
     多宽度并存时 tatum 仍要求显式尺寸，不跟随 NASM 的 32 位缺省）。
     反汇编侧 `9B D9 38` 仍拆成 `fwait` + `fnstcw word [rax]`，
     `fbld`/`fbstp` 渲染 `tword`。
139. **2026-11-30 P20 第四批：PCLMULQDQ 别名族（TC-169 / ADR-0121）**：
     用户经选项卡片批准方案（2026-11-30T09:55:09+08:00），ADR-0121 转
     Accepted、TC-169 转 Confirmed。探针先确认基础形式两侧字节已全同
     （`pclmulqdq xmm0, xmm1, 0`=`66 0F 3A 44 C1 00`、
     `pclmulqdq xmm0, [ebx], 0x11`=`67 66 0F 3A 44 03 11`、
     `vpclmulqdq zmm0, zmm1, zmm2, 0x11`=`62 F3 75 48 44 C2 11`），
     缺的只是名字：SDM 把 `pclmul{lq,hq}{lq,hq}dq` 定义为 `pclmulqdq` 加
     固定 imm8（首段 `lq`/`hq` 选 bit0、次段选 bit4，即 `00h`/`01h`/`10h`/
     `11h`），VEX/EVEX 版同理。实现是纯源码层：`CmpAlias` 机械改名为
     `InsnAlias`，新增 8 项静态表与 `pclmul_alias_parse()`，
     `dispatch_insn()` 与 `lang_is_mnemonic()` 各加一处并联判定；
     `insns.dat`/`xref_access.dat`/生成器/反汇编**零改动**，门控随基础
     指令（`pclmul`/`avx`）。显式写第三操作数 imm8 一律拒绝（与 NASM
     相同）；VEX 两操作数只在 `--syntax nasm` 下成立（ADR-0074 D3）。
     矩阵 253→**262** 条（`same` 231→**240**、不符 0）；`test_lang_asm`
     9058→**9083** 检查项；审计报告重生成后两侧成功 **952** / 候选
     **326** / 未定 599，8 条 `pclmul*` 候选消失。
138. **2026-11-30 P20 诊断修正：内存缺显式尺寸的优先级（TC-168 / ADR-0120，
     BUG-031）**：`cvtsi2sd xmm0, [eax]` 与 `cvtsi2ss xmm0, [eax]` 原报
     `AS105 must be a 32-bit general register`，而同族 VEX 形态
     `vcvtsi2sd xmm0, xmm1, [eax]` 报 `AS119 operand size required`。
     根因是 `enc_insn_db()` 失败候选的 `pos > best_pos` 严格大于：`r32`
     行与 `m32!` 行同在 pos 1 失配时，行序在前的只收寄存器形式抢走了
     诊断。改为平局时「内存 + `MATCH_NEED_SIZE` 胜过 `MATCH_KIND`」，
     不动行序（INV-04）、不特判助记符（INV-03）、不改诊断码集。
     `test_lang_asm` 9050→**9058**（三条新断言先红后绿）；审计报告两条
     候选的诊断文本刷新，分类计数 944/334/599 不变。双配置 CTest
     各 284/284、构建零 warning。
137. **2026-11-30 P20 第三批补码：pcmpgtq 全族（TC-167 / ADR-0119）**：
     用户经选项卡片批准方案（2026-11-30T07:39:00+08:00），
     ADR-0119 转 Accepted、TC-167 转 Confirmed。只读探针确认
     `pcmpgtq xmm0, xmm1`（`66 0F 38 37 C1`）与 `vpcmpgtq xmm0, xmm1, xmm2`
     （`C4 E2 71 37 C2`）是**真缺口**：同族 `pcmpgtb/w/d` 的 SSE 与 MMX
     形式早已在表内、AVX-512 的 `W1` k 目标形式（`vpcmpgtq k,…`）也已落地，
     只缺 `W0` 的 SSE4.2 两操作数与 VEX 三操作数形态。只加
     `tools/insns.dat` 2 行数据与 `tools/xref_access.dat` 1 条访存分类
     （`pcmpgtq - r`），重生成指令表（**1214** 助记符 / **2475** 形式），
     编码器源码零改动。生成器的「同助记符形式必须相邻」检查把 VEX 行
     挡在 VEX 段外，落点改为紧邻既有 k 形式（已记 ADR-0119 §2 D2 偏离）。
     矩阵 249→**253** 条（`same` 227→**231**、不符 0）；`test_lang_asm`
     9026→**9050**、`test_lang_disasm` 1622→**1660** 检查项；审计报告
     再刷新为两侧成功 **944** / 候选 **334**、未定 599 不变；`pcmpgtq`
     与 `vpcmpgtq` 两条候选消失。双配置 CTest 各 284/284、构建零 warning。
136. **2026-11-30 P20 第二批：vcmp 谓词别名全族（TC-166 / ADR-0118）**：
     用户经选项卡片批准完整方案（2026-11-30T02:13:29+08:00），ADR-0118 转
     Accepted、TC-166 转 Confirmed。只读探针跑 332 组「别名 vs 基础指令 +
     imm8」：302 组逐字节相同，30 组 NASM 3.02 自拒（24 个传统后缀名——
     传统 `cmpps` 立即数只有 0–7；6 组 VEX 的 `vcmpeq_oq*`）。实现把
     TC-164 的 20 条静态表换成「前缀解析 + 谓词表」：46 项 token 映射到
     SDM 谓词编号 0–31，传统族只认 8 个短名、VEX 族认 45 项，注入 imm8 后
     复用基础指令编码；k 目标形式随 EVEX 基础形式自动可用且与 NASM 一致
     （`vcmpeqps k1, xmm0, xmm1`=`62 F1 7C 08 C2 C9 00`）。`eq_oq` 整族
     排除，其 k 目标形式登记为已知缺口（ADR-0074 §4.2）。矩阵 145→249 条
     （`same` 123→227、不符 0；本条原记 204/182，是 VEX 45 token 扩测前的
     中间数字，2026-11-30 订正为终态）；`test_lang_asm` 8991→9024 检查项；
     `insns.dat`/生成器/反汇编零改动；审计报告再刷新为两侧成功 942 / 候选
     336，并修掉 `--check` 与 `doc_version --bump` 的冲突（只对拍 frontmatter
     之后的正文，版本号由门禁维护）；双配置 CTest 各 284/284、零 warning。

135. **2026-11-30 P20 首批补码：SSE/VEX 近似倒数族（TC-165 / ADR-0117）**：
     用户经选项卡片批准完整方案（2026-11-30T01:24:41+08:00），ADR-0117 转
     Accepted、TC-165 转 Confirmed。只读探针确认 `rcpps`/`rcpss`/
     `rsqrtps`/`rsqrtss` 与 VEX 版 4 条是**真缺口**（`AS121` 拒绝），
     而同族 AVX-512 ER 的 `vrcp14*`/`vrcp28*` 早已在表内，属遗漏。只加
     `tools/insns.dat` 8 行数据与 `tools/xref_access.dat` 8 条访存分类，
     重生成指令表（1213 助记符 / 2473 形式），编码器源码零改动；反汇编
     随唯一源自动获得 `0F 52/53` 解码。矩阵 137→145 条（`same` 115→123、
     不符 0）；`test_lang_asm` 8952→8991 检查项；双配置 CTest 各 284/284、
     构建零 warning。

134. **2026-11-30 P19 首批补码：SSE 谓词比较别名（TC-164 / ADR-0116）**：
     用户经选项卡片批准完整方案（2026-11-30T00:33:01+08:00），ADR-0116 转
     Accepted、TC-164 转 Confirmed。从 TC-163 审计的 520 个候选中挑出
     20 个 `cmp<cc>{ps,pd,ss,sd}` 谓词别名（另 350 个 VEX/EVEX 与
     `movsx`/`movzx` 短形式择优均另案）；预探针三模式 60/60 逐字节一致。
     红阶段 20 条矩阵用例 + 4 组单测先红，绿阶段在 `src/lang_asm.c`
     新增 `CmpPredDef` 静态表、于 `dispatch_insn()` 注入 imm8 后复用
     `enc_insn_db()`，指令表/生成器/反汇编零改动。矩阵 137 条不符 0、
     `same` 95→115；诊断码 498 不变 / 调用点 848→849；双配置 CTest 各
     284/284、构建零 warning。

133. **2026-11-30 P19 指令覆盖审计（TC-163 / ADR-0115）**：
     用户经选项卡片批准完整方案（2026-11-30T00:18:58+08:00），以 NASM
     3.02 手册 Appendix F 为手册层级全集，固定模板黑盒双汇编产出候选
     分类；4404 条 addressing mode / 1877 唯一助记符，两侧成功 758、
     候选 520、未定 599，`--check` 逐字节复现。只读产出，不补指令、
     不改三判据。订正两处过时结论：清单 `res*` 长度已由 ADR-0106 D4
     落地、`esc` 在 NASM 3.02 本身不支持。提交 `e0b1b38`。

132. **2026-11-29 P18 第四批：条件断点与只写观察点（TC-162 / ADR-0114）**：
     用户经选项卡片批准完整方案（2026-11-29T21:57:31+08:00），ADR-0114 转
     Accepted、TC-162 转 Confirmed。承接 ADR-0113 §5 的复审触发项：新增
     `C <addr> <expr>`（单比较条件断点，命中时求值、为真才停）与
     `M [addr | -addr | *]`（只写观察点，`exec_step()` 前后字节快照检测
     净变化）。全部在 `src/dbg.c` 层实现，`src/exec.{h,c}` 零改动，诊断
     复用 `DB004`；读观察点、复合表达式与命中计数另案。红阶段 8 条新
     黑盒用例全红，绿阶段 `unit_tests_dbg.py` 62→70、双配置 CTest 各
     284/284；诊断码 498 不变 / 调用点 839→848。真终端回执仍欠。

131. **2026-11-29 P18 第三批：`tatum-dbg` 调试命令集扩展（TC-161 / ADR-0113）**：
     用户经选项卡片批准完整方案（2026-11-29T21:09:59+08:00），ADR-0113 转
     Accepted、TC-161 转 Confirmed。`D` 数据源由汇编镜像改为执行内存
     `d->mem`（显式地址放宽到整个 64 KiB，执行后栈写入可见）；新增 `E`
     （写执行内存、失败零副作用）、`P`（持久断点、重装配后保留）、
     `F`（9 个标志位符号列出/置位）；`G` 无显式 bp 时并入持久断点、
     合并去重不写回。`src/exec.{h,c}` 增四个薄访问函数（不改执行语义）；
     `W` 仍写汇编镜像、指令白名单与 `tatum` 批处理零变化。诊断复用
     `DB004`/`DB005`。红阶段 8 个新黑盒用例全红；绿阶段 `test_exec`
     153→**164** checks、`unit_tests_dbg.py` 54→**62**、Debug/Release
     CTest 各 284/284；诊断码 498 不变 / 调用点 827→**839**。
     真终端 R/T/G 回执仍为未完成事项（本卡不覆盖）。

130. **2026-11-29 P18 第二批：32/64 位整数执行与 `G` 连续执行（TC-160）**：
     在 TC-159 的 16 位执行器上扩展 `src/exec.{h,c}`——`gpr[16]` 含 R8–R15、
     `66`/REX 前缀、32 位 SIB 与 disp32、RIP 相对、imm32 符号扩展、按宽度栈
     （64 位 `push`/`pop`/`call`/`ret` 恒 8 字节）、`0F 80..8F`。`tatum-dbg`
     新增 `G [addr [bp ...]]`，跑到 HLT / 最多 8 个断点 / 1,000,000 步上限
     （新码 `DB013`）。失败路径零副作用不变；访存仍用地址低 16 位（有意边界）。
     红阶段 32/64 位 44 项断言与 4 条 `G` 用例全红；绿阶段 `test_exec`
     **153** checks、`unit_tests_dbg.py` 50→**54**、CTest 仍 284/284；
     诊断码 497→**498** / 调用点 823→**827**。设计文档 0.4 先于实现登记
     REX/SIB 与栈初值；`tatum` 批处理零变化。

129. **2026-11-29 启动 P18：16 位离线执行引擎与 `tatum-dbg` 的 `R`/`T`
     （TC-159 / ADR-0112）**：用户经选项卡片批准撤销宪章 Non-goal 第 4 条；
     ADR-0112 转 Accepted，ADR-0052 D4 的执行部分标注被取代，roadmap P17
     边界改写并新增 P18，`design-execution-engine.md` 定 16/32/64 寄存器
     模型与 16 位整数白名单。新增独立模块 `src/exec.{h,c}`（状态全在
     `ExecCpu`、无文件级全局），`tatum-dbg` 增 `R [reg[=value]]` 与
     `T [n]`；白名单含 `MOV`/`ADD`/`SUB`/`CMP`/`INC`/`DEC`/`JMP`/`Jcc`/
     `CALL`/`RET`/`PUSH`/`POP`/`NOP`/`HLT` 与 16 位 ModRM 寻址。失败路径
     （白名单外、截断、非 16 位、停机后）报新码 `DB012` 且 CPU 快照逐字段
     不变。红阶段 dbg 4/4 用例报 `DB008`；绿阶段 `test_exec` **103**
     checks、`unit_tests_dbg.py` 46→**50**、Debug/Release CTest 各
     **284/284**；诊断码 **496→497** / 调用点 **819→823**；两配置构建
     零 warning。执行只支持 16 位，`G` 与 32/64 位留 TC-160。

128. **2026-11-29 粘贴队列饱和改为整行丢弃并显式告知（TC-156 / ADR-0111，
     修 BUG-030）**：粘贴超过队列上限（256 行）时，旧行为把第 257 行之后的
     换行「落空格」并成一行，又在 `PASTE_END` 里跳过队首回填，结果是**尾段
     抢在已排队的 256 行之前提交**、内容变形、全程无声。现在：队满即**整行
     丢弃**（`pend_overflow` 换成 `pend_dropped` 计数，不再落空格）、
     `PASTE_END` 一律回填队首（先入队先提交，提示从 `1/256` 起）、
     `tatum-dbg` 在 `le_read_line` 返回后取一次计数并发 `warning[DB011]`
     （新增码；`Ctrl-C` / EOF 出口清零，不报）。红阶段旧断言两处必红
     （`""` / `"x"` vs `want "y "`），绿阶段 `test_lineedit` **256**
     （242 → 256）。Debug/Release 全量 CTest 各 **283/283**；`unit_tests.py`
     417、`unit_tests_dbg.py` 46/46；诊断码 **496** / 调用点 **819**。

127. **2026-11-29 清理两条陈旧编译警告（TC-155）**：`src/preproc.c` 的
     `macro_resolve()` 形参 const 化（`PP *` → `const PP *`，前置声明与定义
     两处），修 `macro_defined()` 把 `const PP *pp` 传进去的 **C4090**；
     `tests/unit/test_diag.c` 内层 `FILE *d` 改名 `FILE *wd`，修遮蔽外层
     `Diag d` 的 **C4456**（外层变量 40 余处引用，不动）。Debug/Release 两配置
     构建日志此后**零警告**——此前三轮「无新增警告」验收都靠「这两条是既有的」
     豁免，现在这条验收才是干净信号。产品行为零变化，CTest 各 283/283、
     `unit_tests.py` 417、`unit_tests_dbg.py` 46/46。

126. **2026-11-29 P17 阶段归位（文档收口）**：TC-153/TC-154 两张卡的
     `related_task` 与「上游」都引用 `plan/roadmap.md` 的 **P17（交互式
     调试器体验）**，但路线图里从来没有这一节——悬空引用。`roadmap.md` §12
     由「后续阶段展望」改为「后续阶段展望与在办阶段」，首条新增 P17：范围限定
     在 `tatum-dbg` 的**输入与显示**，登记已落地的 TC-150 / TC-152 / TC-153 /
     TC-154 与 BUG-027 / BUG-028 / BUG-029，未完成的三个边界（粘贴含空行、
     `Ctrl-C` 丢弃剩余行、xterm 第 15 项）与两条硬验收（管道输入零 `ESC`、
     重定向流逐字节不变）一并写明；§2 开头「当前无在办阶段」同步改正。
     路线图 `0.96 → 0.97`。产品代码零改动。

125. **2026-11-28 粘贴排队行显示行首位置提示（TC-154 / ADR-0110）**：粘贴
     切出两行以上时，`le_render` 在提示符之后、内容之前输出灰色 `n/total`
     （`1/3` `2/3` `3/3`），提交一行递增、最后一行提交后消失。提示宽度并入
     `layout()` 与 `seg_end()` 共用的起点列（形参改名 `prefix_cols`，算法
     未变），折行、光标与擦除协议不动；单行粘贴、手工输入、`↑` 回填不显示；
     窄终端上前缀会挤光内容区时不显示（否则 `seg_end` 返回不前进偏移会让
     主循环空转）。新增主题角色 `hint`（默认 `90`），追加在枚举末尾，
     既有角色数值与旧主题文件不受影响。红阶段空渲染 `7 of 242 checks
     failed`；绿阶段 `test_lineedit` **242**（220 → 242）、`test_theme`
     **162**。Debug/Release 全量 CTest 各 **283/283**；三道门禁全绿。
     首轮实测后补 **D7**：提交 / `Ctrl-C` / EOF 时先把这一行重绘成无提示的
     样子再换行，已提交的行里不留序号（用户回执「回车以后，清掉前面的
     `1/3`」）；D7 落地后真终端回执「工作正常」
     （2026-11-29T00:20 用户确认：Windows Terminal 与老 conhost 上 3 行
     粘贴的灰色 `1/3`→`2/3`→`3/3` 逐行递增、提交后不残留、末行后消失）。

124. **2026-11-28 多行粘贴按行排队（TC-153 / ADR-0109）**：粘贴内的换行
     从「落成空格」改为**行边界**，`\r\n`/`\n\r` 合并、`\r\r` 计两个边界；
     第一行留在缓冲，其余进会话内 FIFO（上限 256 行），每次 `Enter` 提交
     一行并在下次读行时自动预填，`Ctrl-C`/EOF 清空队列。缓冲区仍不含
     `\n`，单行渲染协议与 170 项渲染断言逐字节不变；粘贴仍不触发提交。
     红阶段空实现 `34 of 220 checks failed`；绿阶段 `test_lineedit`
     **220 checks passed**（170 → 220）。Debug/Release 全量 CTest 各
     **283/283**；三道门禁全绿。真终端 Windows Terminal 已回执
     （2026-11-28T23:17 用户报「工作正常」：三行粘贴第一行进缓冲、三次
     `Enter` 逐行原样汇编），老 conhost 也回执按行排队（2026-11-28T23:22，
     说明它同样接受 `ENABLE_VIRTUAL_TERMINAL_INPUT`）；xterm 与「粘贴含
     空行」「`Ctrl-C` 丢弃剩余行」两个边界待补，卡保持 `Confirmed`。

123. **2026-11-28 Windows raw 输入改走 VT 字节流（TC-152 / ADR-0108）**：
     `le_term_init()` 在输入句柄上再试 `ENABLE_VIRTUAL_TERMINAL_INPUT`，
     成功则读 `ReadFile(CONIN$)` 的 VT 字节流，与 POSIX 共用一份字节级
     解析器（`le_read_key_stream()`）；设置失败退回 native
     `ReadConsoleInputW`，BUG-028 的逐行提交在该路径**如实保留**。
     红阶段空桩 `45 of 160 checks failed`；绿阶段 `test_lineedit`
     **170 checks passed**（160 → 170）。附带修掉 BUG-029：UTF-8 组装
     多移一个位宽，`中` 原解成 0x4000E2D，POSIX 上非 ASCII 输入一直落成
     4 字节非法 UTF-8（ADR-0108 §9.2 记为对 §3.2 的偏离）。Debug/Release
     全量 CTest 各 **283/283**；三道门禁全绿；真终端回执仍为空，卡保持
     `Confirmed`。

122. **2026-11-28 词法 DFA 四条 deferred minors 清理（TC-151）**：
     `lang_dump_tokens` golden 用例补上真实的 `//` 行注释（期望转储
     增加一行 `NEWLINE`、EOF 顺延），演示器成功收尾不再重复追加
     `EOF`、同一状态对的多条转移标签按静态 SVG 的多 `<tspan>` 口径
     分行，`syntax-v0.1.md` §2.5 术语订正为 Mealy 式。红阶段
     `golden_lang_dump_tokens` 1 项失败；绿阶段相关 2 项 Debug/Release
     均通过，`node --check` 与纯函数探针通过。浏览器视觉确认仍为人工项。

121. **2026-11-28 TC-143 清单 3 中文宽字符 Del 回执通过**：用户在
     `A` 模式输入 `// 中文注释测试 abc`，把光标移到汉字之间按 `Del`，
     确认删除整个汉字且光标不漂；沿用 Windows pwsh，版本未提供。
     至此 TC-143 清单 1–14 全部有回执，只剩 Linux xterm 15 需环境。

120. **2026-11-28 TC-143 批处理组回执（11–13）**：用户在 Windows
     pwsh 回执三项全部通过：`--disasm` 的地址/字节/助记符/寄存器/
     立即数按角色着色；`--color=never | cat -v` 无 `^[`；
     `error[AS024]` 的 `error` 与码着色、消息正文不出格。说明：清单
     11 原写 `| more` 在 auto 下会关色，实际用直连或 `--color=always`
     验证。终端版本未提供；不改代码。

119. **2026-11-28 TC-143 行编辑组回执（2/5/7/8）**：用户在 Windows
     pwsh 逐项操作后回执四项全部通过——光标移动与删除落点正确、
     `Ctrl-L` 后当前行保留；3 条语句的 ↑/↓ 历史与命令态独立；
     `Ctrl-C` 只丢当前行、空行 `Ctrl-Z` 正常结束；`q` 退出后 shell
     回显正常。终端版本未提供；不改代码。

118. **2026-11-28 VT 启用失败分支确定性覆盖（TC-143）**：用只读
     `CONOUT$` 句柄替换 stdout——`GetConsoleMode()` 成功而
     `SetConsoleMode(...ENABLE_VIRTUAL_TERMINAL_PROCESSING)` 返回
     `ERROR_ACCESS_DENIED`——`tatum --color=always` 得
     `warning[CL024]` 后纯文本 `error[AS024]`（rc=1），
     `tatum-dbg --color=always` 得 `warning[DB010]`（rc=0）。
     清单 14 的 VT 失败分支不再依赖旧系统；探针源码只在 `temp/` 留档，
     不入库、不改产品代码。

117. **2026-11-28 老 conhost 清单 14 回执（TC-143）**：用户在老
     conhost 跑 `tatum.exe --color always bad.asm`，得到
     `error[AS024]: empty operand`，无 `CL024`，且 `error` 红、
     `AS024` 灰——说明该 conhost 的 VT 已启用成功。清单 14 原判据
     只写了「VT 失败 → warning + 纯文本」一种分支，已改为按 VT 能力
     分列；VT 失败分支与 Linux xterm 仍未覆盖，终端版本未提供。

116. **2026-11-28 BUG-027 真终端回执通过（TC-150 / TC-143）**：用户
     按同一序列（`a` → 拉窄窗口 → 超长行不回车 → `Ctrl-U` → 短行）
     复测，回执「通过，无残影」；终端沿用当天的 Windows pwsh 环境，
     具体版本未提供。TC-150 与 TC-143 的第 4 项人工验收已勾为通过，
     BUG-027 验证字段同步；不改代码。

115. **2026-11-28 澄清 TC-143 清单第 9 项（纯文档）**：用户确认当时
     确实以 `--color=never` 启动，且 `↑`/`↓` 仍能翻出历史。代码路径
     `color_out=false → raw=false → fgets` 无误；Windows 的 cooked 输入
     由 conhost（Windows Terminal 下为 OpenConsole）提供行编辑与 DOSKEY
     历史，方向键行为来自控制台而非本程序。清单原期望按 POSIX 口径写错，
     已在 `docs/reference/tatum-dbg.md` §9 与 TC-143 回执里改正；不改代码。

114. **2026-11-28 折行重绘残影修复（TC-150 / BUG-027）**：raw 行编辑
     重绘此前只擦新内容覆盖到的行，旧画面比新内容高时留下残影；
     `le_render()` 改为回到旧画面首行后按上次 `st->rows` 逐行 `ESC[K`
     清完再画新内容（单行画面字节流不变），`le_read_line()` 每轮重绘前
     重取终端列宽，窗口变窄后按新宽度排版。红阶段新用例 1 项失败，
     绿阶段 `test_lineedit` 115 项全绿、Debug/Release 各 283/283。
     真终端同一序列待用户回填；BUG-028 按平台限制维持不修。

113. **2026-11-28 恢复 clang-cl fuzz 树（TC-149 / ADR-0107）**：MSVC
     14.51→14.52 之后 `-DTATUM_FUZZ=ON` 树链接失败（恢复 HEAD 原版 harness
     同样失败，证明不是 TC-148 引入）。Windows 分支新增
     `tests/fuzz/win_sanitizer_shims.c`（C 源文件 + GNU 汇编别名导出上游
     C++ 修饰名），补 `__coe_win::*` / `QueryVirtualMemoryInformation` 缺失
     符号，链 `dbghelp` / `ntdll`，并用 `/FORCE:MULTIPLE` 让桩覆盖混链时
     误报释放失败的两个 sanitizer 函数。探针确认失败地址是合法
     `MEM_COMMIT` 区域、`VirtualFree` 被误判；只覆盖 `UnmapOrDie` 无效，
     必须同时覆盖 `ReportMunmapFailureAndDie`。实测 `fuzz_short` 2 万轮
     40.11 s 全绿；同 `-seed=42` 两次 `cov 699` / `ft 1266` 一致；增长
     语料下 `cov 3674` / `ft 14191`（原基线 3452 / 13280，只记录不设
     阈值）；默认 Debug/Release 各 283/283 零变化。`duplicate symbol`
     警告属预期；Linux / macOS 未验证。

112. **2026-11-28 UBSan 源码行定位（TC-148 / ADR-0107）**：安全侧
     留空里的两项之一落地。`TATUM_SANITIZE` 加正交取值 `undefined-report`：
     编译保留 `-fsanitize=undefined`、不加 trap，链接期排除本机链不上的
     `clang_rt.ubsan_standalone`，由新增 `tests/ubsan/ubsan_report.c` 的 **19 个**
     自定义 `__ubsan_handle_*` 打印 `runtime error: <类型> at <文件>:<行>:<列>`
     后 `abort()`。`runtime error` 前缀让 ADR-0055 的 `fuzz_smoke.py` 判据零改动
     复用。探针 `tests/ubsan/probe.c` 实测输出 `probe.c:12:11`、退出码
     `0xC0000409`；`temp/build148-report` 全量 283 项中 **282 项功能/golden
     全绿且零 UB 触发**（唯一失败是当时的 `check_docs`，新卡未入索引）。
     **两块中的结构化变异未收口**：`LLVMFuzzerCustomMutator` 源码已写、编译
     通过，但 `-DTATUM_FUZZ=ON` 树在本机已不可链接——判定性实验（恢复 HEAD
     原版 harness 重建）同样失败，证明是工具链现状（MSVC 14.51→14.52）而非
     本卡引入；四条修复尝试全部回退，移入 **TC-149**。ADR-0107 §8 如实记录，
     当时 TC-148 保持 `Confirmed` 不标完成；TC-149 收口后两块均已完成。文档：`08-security-privacy` §2/§8/§9、
     `09-operations`、`testing.md` 同步两种 UBSan 模式与 fuzz 树阻塞。

111. **2026-11-28 控制台代码页对齐 UTF-8（TC-147，修 BUG-026）**：真终端里
     中文全成乱码——用户回执「`; 中文注释 abc` 显示乱码」「手输中文也是乱码」。
     根因不在输入：raw 模式读 `ReadConsoleInputW` 拿的是 UTF-16 码元，编辑器
     缓冲区里是正确 UTF-8；中文 Windows 的控制台代码页默认 **936（GBK）**，
     回显时按 GBK 解释 UTF-8 字节才成 `涓` 一类。新增 `src/console.{c,h}`，
     两个 `main` 首行调一次 `tatum_console_utf8()`：`stdout`/`stderr`/`stdin`
     任一为控制台就把输出代码页切到 65001（`stdin` 是控制台时连输入代码页
     一起切，`fgets` 回退路径要按 UTF-8 收字节），判据 `GetConsoleMode()`
     成功——重定向流一个字节不碰；改动过则 `atexit` 恢复（代码页是**控制台**
     的状态，跨进程共享）。POSIX 空实现。**输出字节零变化**是强验收项：
     `unit_tests.py` 417 条、全部 Golden、三判据在管道路径逐字节不变。
     `test_console` 3 项性质断言（新用例），CTest **282 → 283**、
     单测 **19 → 20** 个。文档：`09-operations` §3 增一条「乱码 → 代码页」
     排查行、`05-high-level-design` §7.3/§7.5 补控制台侧与平台模块清单、
     `reference/tatum-dbg` 新增 §9.1「中文与代码页」。

110. **2026-11-27 清单展开链增强（TC-146 / ADR-0106）**：三条纯展示增强。
     `%line` 尾随字段新增 `"#at" "<文件>" "<行>"`（每层宏的**调用点**，按
     宏帧顺序与链里的宏名一一对应，多轮帧不占位），清单渲染成
     `%m (a.asm:12) <- %outer (main.asm:3)`；`%rep` 的轮次字段写成
     `"@<轮次>/<总数>"`，旧形态 `@<轮次>` 仍被接受并原样显示；`nobits` 段
     「有大小没字节」的行（`res*`、段内 `align`）在源码后标 `; 占 N 字节`。
     **开工前复核推翻了两条前提**（写进 ADR-0106 0.2 §7）：① tatum 根本没有
     `%while`/`%for`（`pp_directive_depth()` 对它们报 `PP070`），0.1 版
     「给这两类循环加序号」整条作废，`@<i>/?` 的问号形态随之删除；② `#at`
     出现在链字段之后，`lang_srcmark_parse()` 从「边解析边拼串」改成**两趟**
     （先收集链字段/`ats`/`defs`，再统一拼显示串），显示串仍由 `lang_ir.c`
     一处生成。顺带修掉 `lang_srcmap_push` 的两处既有泄漏（parse 出来的
     `defs`/`ats` 数组 memcpy 进表后没释放）。`test_lang_asm` 8900 → **8933**
     项、`unit_tests.py` 414 → **417**（新类 `TestListingChain` 三例）、四个
     带 `%line` 的 golden 期望更新（差异只有 `@i/n` 与 `#at` 两类文本，
     `asm_pipeline_bin` 仍逐字节相同）；CTest 仍 **282**（新用例并进既有目标）。

109. **2026-11-27 覆盖率引导 fuzz 落地（TC-145 / ADR-0105）**：新增进程内
     harness `tests/fuzz/fuzz_tatum.c`，按输入首字节 `% 3` 分派到 `asm` 全前端、
     `lang` 前端、`lang_disasm_one()` 三条路径（2/3 + 1/3，沿用 ADR-0055 D8）；
     汇编侧只走公共 `tatum_run_stream()`（`run_pipeline` 是 `preproc.c` 里的
     static），输出写系统临时目录、诊断走只计数 sink，并校验「返回 0 就不允许
     出现 ERROR 诊断」。新选项 `TATUM_FUZZ`（默认 `OFF`，只接 clang-cl）：
     `fuzz_short` 只在 `TATUM_FUZZ=ON` 的树里注册，**默认树与 CI 一行不受影响**
     （实测默认 Debug 树重建后仍 282/282）。实测 2 万轮 43 s、465 exec/s、
     `cov 3452` / `ft 13280`、语料 11 → 1512 单元、零崩溃。
     **四处偏离已写进 ADR-0105 §7**：①不叠 ASan（本机 LLVM 23 只有动态 ASan，
     与自带静态 CRT 的 libFuzzer 运行时混链会在 libFuzzer 内部假崩，实测空输入
     即报 `_asan_wrap_strlen` 越界）——所以 fuzz 输入与 ASan 仍不能同时生效，
     `08-security-privacy.md` §2 改写时保留了这条「仍缺」；②链接改由 clang-cl
     驱动（CMake 默认 `vs_link_exe` → `lld-link`，`-fsanitize` 到不了驱动）；
     ③fuzz 树只产 harness（其余目标链不到 sancov 运行时）；④语料复制到构建
     目录（fuzz 会往第一个语料目录生长）。`test-cases` 282 → **283**（`fuzz_short`
     的说明），`unit_tests.py` / `unit_tests_dbg.py` / 三判据 / 诊断码 495 均不变。

108. **2026-11-27 制表位与助记符配色修订（TC-144 / ADR-0103 §7）**：真终端
     试用回执两条问题。其一 Tab 只前进一格——改为「推进到下一个制表位」，
     宽度由主题文件新增的数值键 `"tab": N`（1..16，默认 4）决定，按**显示列**
     计算（宽字符 2 列），落进缓冲区的是空格。其二 `mov eax` 的 `mov` 看着
     没上色——不是分类器的错，`mnemonic` 默认值是 `1`（只加粗），多数终端把
     它渲染成同色加粗；改为 `1;94`（加粗亮蓝），与 `keyword` 的 `1;34`
     同色系不同亮度。主题文件语法因此从「只有字符串值」扩为「字符串 +
     一个整数键」，`theme_print`/`--show-colors` 多一行、往返仍成立；
     越界与类型错误走既有 `DB009`，**不新增诊断码**。`test_theme` 132→158、
     `test_lineedit` 96→108、`unit_tests_dbg.py` 45→46；CTest 仍 282，
     `unit_tests.py` 414 不变，三判据与七道门禁全绿。

107. **2026-11-27 实时高亮落地（TC-143 / ADR-0104）**：新增 `src/lineedit.{c,h}`
     （核心 + 两个平台分支 + 东亚宽度表 + ESC 匹配器，约 1000 行）并把
     `dbg.c` 的 `read_line` 换成「raw 可用则自绘、否则原样 `fgets`」的统一入口。
     `le_render` 只调 `theme_text()` 着色，不新增角色/选项/诊断码。
     三处实施判断已写进 ADR-0104 §7：`le_render` 写 `FILE*`（`theme_text`
     的接口就是 `FILE*`，改 `SBuf` 要么复制 SGR 发射、要么动 `theme.c`）；
     光标用「`\r` + `ESC[<n>C`」回位（满行时终端处于待折行，行尾列不可靠）；
     折行后的续段按纯文本渲染（重新分类会把长注释的尾巴染成代码色）。
     降级是整条的：管道/重定向/`--color=never`/`NO_COLOR`/raw 失败一律
     走 `fgets`，输出逐字节不变。`test_lineedit` 96 项固定编辑语义与重绘协议；
     `unit_tests_dbg.py` 43→45（管道无重绘序列、`0x03` 只是普通字节）；
     Debug/Release CTest 各 **282/282**；`unit_tests.py` 414 不变。
     终端恢复覆盖 `Q`/`Ctrl-D`/读错误三条路径，`atexit` 兜底。

106. **2026-11-27 终端配色落地（TC-142 / ADR-0103）**：新增 `src/theme.{c,h}`
     承载主题文件、SGR 校验、按流决策与显示层分类器；`src/diag.c` 抽出
     `diag_render_default()`（`tatum` / `tatum-dbg` 共用，位置前缀纯色、
     级别与码上色）；`src/cli.c` 加 4 个选项并把诊断 sink 换成带主题版本；
     `src/dbg.c` 给回显、`dump`、反汇编行、命令表、横幅上色；`lang_asm.c`
     新增 `lang_is_register()` / `lang_is_mnemonic()` 供分类器复用同一份
     寄存器表与指令表（**不建第二份名字表**）。**关闭路径逐字节不变**：
     所有原语先早退、`theme_text()` 退化成一次 `fputs`、`--disasm` 仍走
     `print_row` 快路径（主题变体 `lang_disasm_print_row_themed()` 只在开色
     时进入，与 `print_row` 由 `check_row_consistency()` 五例守住一致）。
     两处实现期偏离已写进 ADR-0103 §6：原计划的
     `lang_disasm_format_row()`（返回串）换成流式打印（零分配），
     `--show-colors` 两个二进制都用 `theme_print()`。
     分类器修了一个语义 bug：标签定义曾把「语句已开始」清掉，导致
     `start: mov ax, 1` 的 `mov` 被当标签上色。新增码 `CL024`/`DB009`/`DB010`；
     `test_theme` 132 项、`test_lang_disasm` 1602→1622、`unit_tests.py`
     397→414、`unit_tests_dbg.py` 30→43，Debug/Release CTest 各 **281/281**。
     三判据照旧全绿（语法矩阵 117、宏矩阵 186、语料 71/71）。
105. **2026-11-27 终端配色设计立项（ADR-0103 / TC-142，已实施）**：
     用户确认四项范围——主题文件独立于 `tatum.jsonc`、默认 `auto`、
     17 个角色、`tatum` 批处理同步上色。新增共享 `tatum-theme.jsonc` 与
     `src/theme.{c,h}`；`tatum` 只给诊断与 `--disasm` 上色，数据类输出保持
     纯文本；`--disasm` 颜色关闭仍走 `print_row` 快路径；Windows 走 VT
     启用并支持降级。ADR-0103 转 `Accepted`、TC-142 转 `Confirmed`，
     尚未写实现代码。
104. **2026-11-27 消费者兼容性修复落地（TC-140/141 / ADR-0102）**：
     ELF 的 `.debug_aranges` 由 `high_pc` 写常量起手，实施中发现 32 位
     表头同样要补到 16 字节才满足「项大小整数倍」，一并修掉（旧产物
     ELF32 报 `length that is not a multiple of the tuple size`）。win 侧
     删掉 COFF 全零首符号、`-g` 首条写 `.file` + aux、重定位类型改
     `SECREL`/`SECTION` 并把这两类字段的 addend 回填；CodeView 补子节
     4 字节对齐、f2 改 C13 line block、`S_LABEL32` 段号 2 字节、
     `.debug$T` 的 `LF_PROCEDURE` 12 字节 + arglist 索引 `0x1000`、
     `S_COMPILE2` 按 NASM 布局。**消费者实测全部通过**：`llvm-symbolizer`
     对 ELF32/ELF64 与 win32/win64 链接产物都给出源码行，
     `link.exe /DEBUG` 两个机器均 rc=0（不再有 `LNK1235`/`LNK4209`）。
     红阶段用 `git archive HEAD` 构建的旧二进制跑新断言：12 failed /
     3 errors。Debug/Release CTest 各 280/280，`unit_tests.py` 384→397，
     `test_lang_obj` 720→702（删空首符号断言），诊断调用点 803→805。
103. **2026-11-27 消费者兼容性修复立卡（ADR-0102 / TC-140/141，待批准）**：
     依据 ADR-0101 §4.1 的真实消费者证据，新开 ADR-0102（Proposed）
     与两张任务卡（TC-140 ELF aranges、TC-141 win COFF/CodeView，均 Draft）。
     ADR 把验收分成门禁级字段断言与证据级消费者验证：ELF 的 `high_pc`
     写常量；win 去 COFF 全零首符号、`-g` 补 `.file`，CodeView 按 C13
     修子节对齐、f2 行块、`S_LABEL32` 段宽、重定位类型与 addend 写回。
     临时原型已让 MSVC `link.exe /DEBUG` rc=0，但 `llvm-symbolizer` 仍未
     读出源码行，故 TC-141 把「能读源码行」列为硬验收。本轮只立卡，
     未改源码、未实现修复；`check_docs` 实测 157 份 / 3075 ID 引用，
     ADR 102 条，门禁全过。
102. **2026-11-27 调试信息消费者端验证（取证完成，未改码）**：本机找到
     MSVC 14.52 的 `llvm-symbolizer.exe` / `link.exe` / `dumpbin.exe`
     后补做真实消费者验证。**Mach-O 通过**：`llvm-symbolizer` 解析
     `-g` 对象得到 `t.asm:5:0` / `t.asm:6:0`。**ELF 未通过**：报
     `premature terminator entry at offset 0x10`；对照 NASM 定位到
     `.debug_aranges` 的 `high_pc` 被写成占位 0 + 重定位加数 6，
     未链接对象里成为 `(0,0)` 终止项；NASM 直接写常量 6。
     **win 未通过**：`link.exe /DEBUG` 报 `LNK1235` + `LNK4209`
     （NASM rc=0），无 `-g` 对象同样 `LNK1235`；COFF 首条全零符号
     是更基础的问题，另有 CodeView 子节未 4 字节对齐与
     `LF_PROCEDURE` 数据短 4 字节。结论已写入
     `docs/adr/0101-debug-info-other-formats.md` §4.1；修复需另立
     ADR/TC 获批，本轮不改源码、不跑构建。文档门禁复测全过：
     `check_docs` 156 份 / 3061 ID 引用、`doc_version --check`、
     `gen_diag_codes --check`（492 / 803）、`gen_test_docs --check`
     （280）与 `check_doc_cpu_names`。
101. **2026-11-27 文档中心 0.26 同步**：`docs/00-index.md` 0.25→0.26
     （站点页脚显示的文档版本同步刷新），`docs/guide-user-manual.md`
     0.26→0.27：选项表补齐 `-g/--debug-info`、`-O<n>` 与 `-W/-w` 族；
     第 8 章新增调试信息一节，覆盖 ELF DWARF 3 / Mach-O DWARF 2 /
     win CodeView 8；第 9 章补 warning→error 提升、`CL023` 与三条新
     诊断表项；订正手册中过时的前端默认值、指令表规模与「COFF/Mach-O
     无目标文件格式」说法。属纯文档改动，无源码与测试变更。验证：
     `check_docs`（156 份 / 3059 ID 引用）、`doc_version --check`、
     `gen_diag_codes --check`（492 码 / 803 调用点）、
     `gen_test_docs --check`（280 用例）、`check_doc_cpu_names` 全过；
     VitePress 重建 157 篇，ADR-0101 自动进侧栏与搜索索引，站点页脚
     显示文档版本 0.26。
100. **2026-11-27 `-g` 调试信息扩到 Mach-O 与 win（TC-138/139 / ADR-0101）**：
     分两卡把 `-g` 从 ELF 扩到全部六种对象格式。**Mach-O**（TC-138）：DWARF 2，
     `__DWARF` 段的 `__debug_abbrev/info/line/str` 四节，字符串用 `DW_FORM_strp`、
     地址写 `.text` 节内偏移**不挂重定位**（NASM 实测 4 节 nreloc 全 0），节
     flags `0x02000000`，无 `__debug_aranges`；复用 `dwarf.c` 编码原语、加 flavor
     参数，ELF 路径字节零变化。**win**（TC-139）：新模块 `src/codeview.c` 生成
     CodeView 8 的 `.debug$S`（sig=4 + 子节 f3 STRTAB/f4 FILECHKSMS/f2 LINES/
     f1 SYMBOLS，符号记录 `S_OBJNAME`/`S_COMPILE2`/`S_LABEL32`）与 `.debug$T`
     （sig=4 + `LF_ARGLIST`/`LF_PROCEDURE`），节 flags `0x42100040`。CLI 放开
     六种对象格式、`-f bin` 仍报 `CL006`，不新增诊断码；坐标仍来自 span+srcmap，
     判据是语义对拍而非逐字节。逐字节取证推翻了初稿的 `S_GPROC32`/`S_COMPILE3`
     推测，已记回 ADR-0101 §1.1。红阶段 Mach-O 5 例 + win 6 例全红；绿阶段
     36 例（含继承 ELF）全绿；`unit_tests.py` 356→384，Debug/Release CTest
     各 280/280，三判据与七道门禁全绿；诊断码 492 不变、调用点 802→803
     （`codeview.c` 的 `diag_oom()`）。
99. **2026-11-26 警告分级 `-W/-w`（TC-137 / ADR-0100）**：按 NASM 3.02
    `-h -w` 与 8 组逐例实测补 `-Werror`/`-w+error`（全部 warning 提升为
    error）、`-Werror=<码或前缀>`/`-w+error=<码或前缀>`（按规格提升）、
    `-Wno-error[=<码或前缀>]`（取消提升）与 `-Wno-<码或前缀>`/`-w-<码或前缀>`
    （`--suppress` 别名）。抑制先于提升、`note` 不提升；级别在 `report()`
    的计数前改写，码与文案不变，提升后计入退出码 1、受 `--max-errors`
    约束。规格沿用 Tatum 的 11 个两位前缀/五位码，不照搬 NASM 的
    `user`/`pp-*` 语义类；纯 enable（`-WPP072`）与不指向 warning 的规格
    报新码 `CL023`。只做 CLI + 公共 `TatumOptions` 字段，不加配置键、
    不接 `--disasm`。红阶段 10 例全红，绿阶段 10/10；`unit_tests.py`
    346→356，Debug/Release CTest 各 280/280，三判据与七道门禁全绿；
    诊断码 491→492、调用点 798→802。
98. **2026-11-26 ELF32/ELF64 的 `-g` DWARF 调试信息（TC-136 / ADR-0099）**：
    新增 `-g`/`--debug-info` 与配置键 `debug-info`（布尔，命令行覆盖配置），
    只覆盖 ELF32/ELF64；产物追加 `.debug_info`/`.debug_abbrev`/
    `.debug_line`/`.debug_aranges` 四个节与对应重定位节（`R_X86_64_64` /
    `R_386_32` 指向 `.text` 节符号）。坐标来自 `LangAsmSpans` + `LangSrcMap`，
    不新立 `%line` 判据。`pyelftools` 语义对拍与 NASM 3.02 同源码一致：
    CU version=3、行表 `(地址→源行)` 完全相同；无 `-g` 时对象字节零变化。
    win CodeView 与 Mach-O 另卡，`-w`/`-Werror` 仍未做。红阶段 8 例全失败，
    绿阶段 8/8；`unit_tests.py` 338→346，Debug/Release CTest 各 280/280，
    三判据与七道门禁全绿。
97. **2026-11-26 `vpclmulqdq` 的 EVEX 512 位形式（TC-135）**：补
    `insns.dat` 一行 `zmm,zmm,zmm/m512,imm8` 形式
    （`EVEX.NDS.NM.66.0F3A:44/r+ib.TFV`，NASM 实测
    `62 f3 6d 48 44 cb 11`），`cpus.dat` 追加正交键 `vpclmulqdq`
    （父 `avx,pclmul`）并给 icelake / tigerlake / sapphirerapids /
    zen4 补键；skylake-avx512/cascadelake 无该键，报 `AS083` 能力缺口。
    EVEX 行标 `NM`：掩码/广播拒收与 NASM 3.02 一致（NASM 对
    `{k}`/`{z}` 报 `mask not permitted`）。VEX/legacy 两档字节零变化。
    生成物 2462→**2465** 形式、56→**57** 特性；`unit_tests.py`
    **331 → 338**（7 例），Debug/Release CTest 各 **280/280**、
    三判据与七道门禁全绿。`syntax-v0.1.md` §9.3/§9.x 同步。

96. **2026-11-25 宏体诊断补定义处附注（TC-134 / ADR-0098）**：补齐
    ADR-0095 D5 的最后一条诊断 gap。`Macro` 记定义时已生效的
    `def_file`/`def_off`，执行时逐行刷新宏体行坐标；pp 阶段沿回溯帧
    由外向内发新码 `PP105 note`「from macro 'm' defined here」，
    lang 阶段把同一批坐标写进 `%line` 的 `#def` 后缀，由
    `lang_srcmark_parse()` 唯一解析、trace 钩子发同一条附注。
    `PP073`/`PP074`、主诊断、对象产物与清单链外观零变化；
    `--suppress PP105` 只去附注。`unit_tests.py` **320 → 331**
    （新增 11 例），C 单测 `test_directives` 期望同步到 1389 项；
    Debug/Release CTest 各 **280/280**，三判据（117/186/71）与
    七道门禁全绿。诊断码 **490 → 491**、调用点 **794 → 796**。

95. **2026-11-25 词法诊断报源坐标（TC-133 / ADR-0097）**：补上
    ADR-0095 留下的 `LX…` gap。`LangLexOptions` 增内部 `quiet`，
    `lang_run` 在正式 lex 前对含 `%line` 的输入静默试扫一次，用既有
    `lang_srcmap_build()` 建早表并把诊断重映射钩子临时指向它；lex
    返回后立即清钩子，成功路径换回正式表，`AS…`/`PA…`/`EX…`
    零变化。7 处 lang 侧 `LX…` 出口统一受 `quiet` 控制，无标记输入
    零额外开销。`unit_tests.py` **312 → 320**（新增 8 例，旧实现
    7 红 1 绿）；Debug/Release CTest 各 **280/280**、`unit_tests.py`
    **320/320**、三判据（117/186/71）与七道门禁全绿。双扫开销见
    ADR-0097 §7：`--dump-tokens` 上界 +12.7%…+83.1%，完整 lang 装配
    +1.9%…+58.9%，超长输入触及复审线，另开卡改增量建表。

94. **2026-11-25 预处理器可切换流式读入（TC-132 / ADR-0096）**：新增
    `--read-buffer <N>` 与配置键 `read-buffer`；`N=0`（默认）保持原
    `fgets` 按行路径，`N>0` 走环形缓冲（`head`/`tail` 双段填充不
    `memmove`，满且未遇换行时容量翻倍并线性化）。状态挂在 `Src` 实例，
    `%include` 递归各自独立；读入函数收窄为 `read_logical_line(Src*, int*)`。
    红阶段 9 个新用例在旧二进制上全红，恢复实现后全绿；双模式对照覆盖
    长行、跨环续行、块注释、CRLF/无尾换行、`%line` 标记、`%include`、
    非法值与配置覆盖。`unit_tests.py` **303 → 312**，`test_config.c`
    增 7 项；CTest Debug/Release 各 **280/280**，三判据不漂移，
    七道门禁全绿（151 份文档 / 2916 处引用 / 96 ADR；490 码 /
    **794** 调用点）。基准 `tools/bench/preproc_read.py`（不入 CTest，
    Release 7 轮中位）在真实语料 71 文件上与 `N=0` 相差 −1.2%…+1.1%，
    合成场景 ±7% 内——没有普遍提速证据，默认仍为按行路径。报告见
    [`comparison/preproc-read-buffer-2026-11.md`](./comparison/preproc-read-buffer-2026-11.md)。
    NUL 字节不承诺兼容（ADR-0096 D5），两条读入路径长期并存是持续成本。

93. **2026-11-25 诊断位置的源映射（TC-131 / ADR-0095，修 BUG-025）**：
    默认前端 `asm` 的中间流每行语句前插一行 `%line`，lang 侧只把标记收进
    `LangSrcMap` 给清单/符号表/xref 用，诊断出口直接印中间流行号——于是
    行号约 2× 源行，`%include` 里的错误还报成主文件（实测：3 行源报
    `:6:1`、`%include` 内报 `t.asm:2:1`）。`AS…` 257 码 / `PA…` 23 码 /
    `EX…` 全部受影响。修法是 diag 的 `report()` 加一个线程局部位置重映射
    钩子（照抄 `diag_set_trace()`，**400+ 调用点零改动**），并把位置表
    **从 exec 前移到 parse 之前**（按行扫记号建表），否则 `PA…` 修不到。
    标记解析收进 `lang_srcmark_parse()` 一处（`AS240` 八条文案逐字不变），
    `in_macro` 为真时列号置 0（主位置落在调用行，与 NASM 主位置一致）。
    `lang_exec()` 保留兜底建表（表为空才建），保住「产出的 IR 总带位置表」
    这条契约。诊断调用点 **801 → 793**（8 条 `exec_fail` 折成 1 条）、
    ADR **94 → 95**、受控文档 **148 → 149**、ID 引用 **2871 → 2899**、
    `unit_tests.py` **293 → 303**（新增 10 例，其中 6 例在旧实现上全红）。
    CTest 仍 **280**；语法矩阵 117（95 same / 2 gap / 0 diff）、宏矩阵 186
    （183 same）、语料 71/71。两条 gap 登记：`LX…` 与「宏定义处附注」。

92. **2026-11-25 Mach-O `%pragma macho subsections_via_symbols`（TC-130 / ADR-0094）**：
    ADR-0074 §4.2 的最后一条实质缺口。实测发现这个 pragma 有**两个**效果：
    头 flags 置 `MH_SUBSECTIONS_VIA_SYMBOLS`（`0x2000`），以及关闭 NASM 的
    jmp-match（`jmp`/`jcc` 前向后向全走近形 `E9`/`0F 8x`，显式 `short`/`near`、
    `call`、`loop`/`jcxz` 与立即数择优不动），所以只补头标志会留下整片静默
    字节差。命名空间须与格式匹配（`macho` 通吃 macho32/macho64）、大小写不敏感、
    非 macho 格式静默无效；多余实参报新码 `PP104`；`no_dead_strip`（3.02 恒报错）
    与空 `%pragma macho`（3.02 崩溃）登记为 gap。跨段状态用新头 `src/pragma.h`
    的 `TatumPragmas` 显式穿过 `run_pipeline → lang_run → lang_asm → LangObj`。
    Diagnostics 码 **489 → 490**、调用点 **800 → 801**、ADR **93 → 94**、
    受控文档 **147 → 148**、ID 引用 **2841 → 2871**、`unit_tests.py`
    **289 → 293**。CTest 仍 **280**；语法矩阵 117（95 same / 2 gap / 0 diff）、
    宏矩阵 186（183 same）、语料 71/71。**P16 至此收口**，剩余项均为登记的有意偏离。

91. **2026-11-24 对象格式符号 bind/visibility 与 Mach-O `private_extern`（TC-129 / ADR-0093）**：
    在 `--syntax=nasm` + 对象格式下补齐 NASM 的符号特殊词。ELF32/ELF64
    接受 `weak`→`STB_WEAK`、`hidden`/`protected`/`internal`/`default`→
    `st_other` 可见性 2/3/1/0、`gnu_ifunc`→`STT_GNU_IFUNC`（`st_info=0x1A`），
    `extern bar:weak` 落弱未定义符号；Mach-O 接受 `private_extern`，只给
    **已定义**符号置 `N_PEXT`（`n_type=0x1F`），未定义的 extern 仍是
    `0x01`（复刻 NASM 实测）。一个符号只允许一个特殊词：同值幂等，
    异词（含类型词与 bind/visibility 交叉）报新码 `AS257`，类型词之间
    沿用 `AS160`。COFF 与跨格式词仍 `AS255`；默认方言仍 `AS156`、bin
    带类型仍 `AS253`，两处零变化。Diagnostics 码 **488 → 489**、调用点
    **799 → 800**、ADR **92 → 93**、受控文档 **146 → 147**、ID 引用
    **2817 → 2841**、`unit_tests.py` **282 → 289**。CTest 仍 **280**；
    语法矩阵保持 117 条（95 same / 2 gap / 0 diff）、宏矩阵 186 条
    （183 same）、语料 71/71。
90. **2026-11-24 NASM ELF `wrt ..gotoff`/`..got`/`..plt`/`..sym`（TC-128 / ADR-0092）**：
    在 `--syntax=nasm` + `elf32`/`elf64` 下补齐其余四个 PIC 修饰，类型、
    符号与字段/加数按 NASM 3.02 实测对齐。`..gotoff` 只收非 PC 字段
    （ELF32 32 位 `R_386_GOTOFF`、ELF64 8 字节 `R_X86_64_GOTOFF64`），
    本地符号按既有规则落节符号；`..got` 只收裸 extern/`global` 符号
    （ELF32 32 位 `GOT32`；ELF64 32 位 `GOT32`、64 位 `GOT64`、PC 相对
    `GOTPCREL`）；`..plt` 只收 PC 相对 32 位（加数 −4）；`..sym` 只收
    非 PC 1/2/4/8 字节并强制符号级重定位。不合法格式/宽度/上下文/符号
    报 `AS256`。有意偏离：ELF32 `dd sym+4 wrt ..sym` 保留常量 4（NASM
    丢常量），ELF32 `..plt` 的普通局部与 `sym+4`、ELF32 `dq` 配本族修饰
    登记 gap。Diagnostics 码仍 **488**、调用点 **787 → 799**、ADR
    **91 → 92**、受控文档 **145 → 146**、ID 引用 **2793 → 2817**、
    `unit_tests.py` **279 → 282**。CTest 仍 **280**；语法矩阵保持 117 条
    （95 same / 2 gap / 0 diff）、宏矩阵 186 条（183 same）、语料 71/71。
89. **2026-11-24 NASM `-O` 优化级别开关（TC-127 / ADR-0091）**：
    新增 CLI `-O<level>`（纯短选项，无长选项别名，避免 `--o` 的唯一
    前缀歧义）。Tatum 只有一档择优，字节上等价 NASM `-O2` 及以上，故
    `level >= 2`（含 `-O2`/`-O3`/`-O10`/`-Ox`、前导零、`+` 号与溢出的
    十进制值）接受且**不改变产物**；`-O0`/`-O1` 与非数字取值（含大写
    `X`）报新码 `CL022`、退出码 2——NASM 在 `-O0`/`-O1` 下编码不同，
    静默接受会变成字节 `diff`。重复参数最后生效（与 NASM 一致）。
    `--show-config` 与其它产物路径零变化。诊断码 **487 → 488**、覆盖
    **785 → 787**、ADR **90 → 91**、受控文档 **144 → 145**、ID 引用
    **2776 → 2793**、`unit_tests.py` **275 → 279**。CTest 仍 **280**；
    语法矩阵保持 117 条（95 same / 2 gap / 0 diff）、宏矩阵 186 条
    （183 same）、语料 71/71。
88. **2026-11-24 NASM ELF `wrt ..gotpc`（TC-126 / ADR-0090）**：
    在 `--syntax=nasm` + `elf32`/`elf64` 下接受后缀修饰 `expr wrt ..gotpc`。
    非 PC 相对 32 位字段（`dd`、`mov imm`、`[abs]`、moffs）发 `R_386_GOTPC`
    （ELF32，加数写字段）/ `R_X86_64_GOTPC32`（ELF64，加数进 RELA），
    加数 = 表达式值 + 字段节内偏移；ELF64 的 `call`/`jmp` 与 `rel` 内存发
    `R_X86_64_GOTPCREL`（加数 = 表达式值 − 4），左侧必须是裸外部符号。
    带修饰的裸 `[sym]` 按 NASM 的隐式 `abs` 编码，`default rel` 仍走
    GOTPCREL。非 ELF 格式、其他 `wrt` 特殊符号、ELF32 PC 相对与窄字段
    （`db`/`dw`/`mov r64`）报 `AS256`；默认方言仍 `PA006`。ELF32 结构对拍
    与 ELF64 单测（节字节 + 重定位四元组）全部与 NASM 一致。诊断码
    **486 → 487**、覆盖 **773 → 785**、ADR **89 → 90**、受控文档
    **143 → 144**、`unit_tests.py` **271 → 275**。CTest 仍 **280**；
    语法矩阵保持 117 条（95 same / 2 gap / 0 diff）、宏矩阵 186 条
    （183 same）、语料 71/71。
87. **2026-11-24 对象格式 `global sym:type`（TC-125 / ADR-0089）**：
    在 `--syntax=nasm` + 对象格式下接受 `global`/`extern` 的 `:type`
    后缀；ELF 收 function/data/object/notype，COFF 只收 function，
    Mach-O 全拒，未支持词（含 bind/visibility 与 `private_extern`）报
    `AS255`。复用 ADR-0046 的 `TypeDecl` 单一路径，不改 writer 与默认
    方言；ELF64 的 `st_info`、COFF 的 `Type`/`StorageClass` 与 NASM
    结构对拍一致。诊断码 **485 → 486**、覆盖 **771 → 773**、ADR
    **88 → 89**、受控文档 **142 → 143**、`unit_tests.py` **268 → 271**。
    CTest 仍 **280**；语法矩阵保持 117 条、diff 归零。
86. **2026-11-24 `db`/`dw` 浮点舍入改 round-half-even（TC-124 / ADR-0088）**：
    兑现 ADR-0087 §8 的复审，取代 D3 的 ties-down：`nasm_small_float_bits()`
    规格化与非规格化两处改 ties-to-even（保留位奇才进位）；上界中点
    （如 `dw 65520.0`）不进位 clamp 到 maxfinite，严格超过才写 Inf。
    矩阵 `dw-float-tie1`/`tie2` 由 `diff:` 转 `same`，新增 `dw-float-boundary`
    钉上界；语法矩阵 **116 条 92 same / 2 diff / 2 gap** → **117 条
    95 same / 0 diff / 2 gap**，diff 归零。`test_lang_asm` **8909 → 8918**；
    ADR **87 → 88**；受控文档 **141 → 142**。默认方言与 `dd`/`dq` 路径不变，
    不新增诊断码。

85. **2026-11-24 NASM `db`/`dw` 浮点落地（TC-123 / ADR-0087）**：只在
    `--syntax=nasm` 下把 `db 1.5` 写成 exp4/mant3（bias 7）的 `3c`、
    `dw 1.5` 写成 exp5/mant10（bias 15）的 `003e`；默认方言仍报
    `AS011`。用 `strtod()` + 4/11 位有效位的 tie-down 舍入处理规格化、
    非规格化与 Inf 饱和；NASM 的 `float_const()` 两段舍入在两个 dw
    中点值上差 1 LSB（`1.00341796875`、`0.500732421875`），矩阵以
    `diff:` 显式登记。新增 `AS254`。语法矩阵 **108 条 86 same /
    0 diff / 2 gap** → **116 条 92 same / 2 diff / 2 gap**；诊断码
    **484 → 485**、覆盖 **769 → 771**、ADR **86 → 87**、
    受控文档 **140 → 141**、`test_lang_asm` **8877 → 8909**。

84. **2026-11-24 `-f bin` 无类型 `global`/`extern`（TC-122 / ADR-0086）**：
    只在 `--syntax=nasm -f bin` 放宽，默认方言仍报 `AS155`、对象格式
    路径不变；裸符号名声明无操作、不产字节，多符号、未定义、空参数与
    `extern` 均与 NASM 逐字节相同。带类型与 `..name` 报新码 `AS253`
    （在声明处即拒，比 NASM 的符号定义处更早——「声明了类型却不定义符号」
    的源登记为 gap）。语法矩阵 **101 条 80 same / 0 diff / 3 gap** →
    **108 条 86 same / 0 diff / 2 gap**（`rel-address` 转 `same`）；
    诊断码 **483 → 484**、覆盖 **767 → 769**、ADR **85 → 86**、
    受控文档 **139 → 140**、`test_lang_asm` **8862 → 8877**。

83. **2026-11-24 NASM `incbin` 落地（TC-121 / ADR-0085）**：只在
    `--syntax=nasm` 下接受 `incbin "file"[, skip[, count]]`，默认方言仍报
    `AS121`。文件名是字符串常量，路径先按字面找、再回退 `-I` 目录；
    skip/count 在布局期求值、必须非负，skip ≥ 文件长度写 0 字节，count
    夹到剩余长度。`times` 复用既有重复分派，`struc` 内按 `AS247` 拒收；
    `%ifdirective incbin` 由 0 转 1。汇编层直接读文件，不走 `%pathsearch`/
    `%depend`，故 `-M` 不含被嵌文件（登记偏离）。新增 `AS250`–`AS252`。
    语法矩阵 **89 条 72 same / 0 diff / 4 gap** → **101 条 80 same /
    0 diff / 3 gap**（新增 12 条 skip/count/表达式/`times` 正例与负例）；
    诊断码 **480 → 483**、覆盖 **757 → 767**、ADR **84 → 85**、
    受控文档 **138 → 139**、`test_lang_asm` **8835 → 8862**。

82. **2026-11-24 NASM 方括号内段超越落地（TC-120 / ADR-0084）**：只在
    `--syntax=nasm` 下接受 `[es:di]`，默认方言仍报 `AS029`（ADR-0009 §3
    的刻意偏离不变）。实现只认方括号内**首位**的段寄存器 + 冒号，剥掉
    前缀后递归既有地址解析；方括号内外的路径共用 `apply_seg_override()`
    （cpu 层级、64 位只认 `fs:`/`gs:` 的 `AS056`、最多一个的 `AS228`）。
    `[bx+es:di]` 仍由 `AS029` 拒收，`[es:ds:di]` 与 `ds:[es:bx]` 报
    `AS228`；64 位 `[es:rbx]` 维持拒绝并登记为 `gap`。语法矩阵
    **79 条 65 same / 0 diff / 4 gap** → **89 条 72 same / 0 diff /
    4 gap**（新增 disp、32 位、远间接、`les`、64 位 `fs` 正例与错位、
    冲突反例）。诊断码仍 480、覆盖 757、ADR **83 → 84**、
    受控文档 **137 → 138**、`test_lang_asm` **8813 → 8835**。

81. **2026-11-23 NASM `default rel|abs` 落地，`gap` 5 → 4（TC-119 /
    ADR-0083）**：只在 `--syntax=nasm` 下认 `default`，参数按记号流读取、
    逗号分隔、最后生效；`Asm.default_mode` 控制裸 `[符号_expr]` 的默认
    寻址，显式 `[rel]`/`[abs]` 优先，`default abs` 可关掉对象格式原有
    默认 RIP 相对，16/32 位接受但不产生相对寻址。`%ifdirective default`
    从 0 变 1，非法参数报新码 `AS249`。语法矩阵 **73 条 59 same /
    0 diff / 5 gap** → **79 条 65 same / 0 diff / 4 gap**（新增回切、
    多参数、显式覆盖、32 位与非法参数用例）。诊断码 **479 → 480**、
    覆盖 **754 → 756**、ADR **82 → 83**、受控文档 **136 → 137**。

80. **2026-11-23 `-f bin` 多节按 NASM 对齐拼接，`diff` 归零（TC-118 / ADR-0082）**：
    取证 NASM 3.02 的 `output/outbin.c` 与 18 组逐字节样本：默认节对齐 4、
    零填充、空节与 nobits 不写文件，`org` 是对齐基准而非文件前缀；预建空
    `.text` 决定 `.data` 先写时的输出顺序。实现只在 `--syntax=nasm -f bin`
    下启用：节默认对齐 4、显式 `align=` 生效、`.bss` 为 nobits；`LangObj`
    带布局标志与 `org_base`，bin writer 按节对齐写零填充，Tatum 方言仍紧排。
    语法矩阵 **67 条 52 same / 1 diff / 5 gap** → **73 条 59 same / 0 diff /
    5 gap**（新增显式对齐、节序、`org`、空节、`.bss` 正例），宏矩阵与语料
    不退化。ADR **81 → 82**，诊断码仍 479 / 754。

79. **2026-11-23 标准宏包落地，宏矩阵 `gap` 8 → 0（TC-117 / ADR-0081）**：
    `%use` 走内嵌包表（`altreg`/`smartalign`/`fp`/`ifunc`/`masm`/`vtern`，
    大小写不敏感，`-I` 不参与搜索），包源码执行时丢输出与清单、保留宏定义
    副作用。能力谓词按包表与加载标志判定，新增 `if/ifn/elif/elifn` ×
    `usable/using` 与 `%is*()` 四形态；没有 `%use` 时不谎报能力。`floatize`
    出整数位模式，`ilog2` 四种非 2 幂口径按包源码复现；MASM `ptr`/`flat`
    只在包加载后改写。落地中补了三处前置缺口：相邻 `%[...]` 先粘贴再展开、
    `$`/`$$` 按 `TK_IDENT` 文本替换（`$$` = 0）、`..@N.name` 在 Tatum 方言也
    整体扫描；`%defalias` 跟随目标，`%ifdef` 不再把目标缺失的别名算作已定义。
    矩阵 **176 条 166 same / 0 diff / 8 gap / 2 nasm_err** → **186 条
    183 same / 0 diff / 0 gap / 3 nasm_err**（7.x 14/14；新增 10 条用例，
    删 8 条 `EXPECT` 登记）。诊断码 **473 → 479**（`PP098`–`PP103`）、
    覆盖 **754/754**、ADR **80 → 81**。

78. **2026-11-23 标准宏补齐，宏矩阵 `diff` 13 → 0（TC-116 / ADR-0080）**：
    `__?…?__` 族 27 个名字按无参内置宏实现（大小写敏感、`%ifdef`/`%undef`
    自动成立）；`__?LINE?__` 取记号所在行（宏体内是定义处）而与 `__LINE__`
    分开；`__?PASS?__` 由流水线传参（`-E` 3 / 汇编终趟 2）、
    `__?OUTPUT_FORMAT?__` 复用核心库的 `tatum_format_name()`；版本族报方言
    兼容级别 3.02，`__?NASM_LIMITS?__` 与 `%limit` 同源；`__?SECT?__` 只跟裸
    `section NAME`。汇编侧 `struc NAME, base`（第二参数可选但必须带逗号）、
    `alignb N`（填 0、struc 内只推进绝对偏移）、`sectalign N`（单调抬节对齐，
    `on/off` 只切标志）落地，非法对齐报 `AS248`。矩阵 **172 条
    146 same / 13 diff / 11 gap / 2 nasm_err** → **176 条 166 same / 0 diff /
    8 gap / 2 nasm_err**（6.x 21/21、新增 4 条钉值用例、删 16 条登记项），
    剩余 `gap` 全依赖 `%use`（TC-117）。诊断码 **472 → 473**、ADR **79 → 80**。

77. **2026-11-23 上下文局部名与栈帧补齐，宏矩阵 `gap` 17 → 11（TC-115 / ADR-0079）**：
    `%$name`/`%$$name` 按**连续的 `$` 个数**上溯层数，命中本层局部宏就展开、
    否则降级成标识符 `..@<上下文序号>.<名字>`（序号是创建序号、弹出不回收，
    与 `%%label` 的宏调用序号分开计数）。局部宏名**大小写敏感**，而
    `%pop NAME` 的上下文名比较**不敏感**、不匹配时**不弹栈**（`PP092`）；
    `%push`/`%repl` 允许匿名（`PP044`/`PP047` 语义收窄）。`%stacksize` 是
    **全局**状态且与 `bits` 无关（flat 4/ebp/8、flat64 8/rbp/16、large 2/bp/4、
    small 2/bp/6，照抄 NASM 的 `case PP_STACKSIZE`）；`%arg`/`%local NAME:SIZE`
    按 `ALIGN(size, StackSize)` 累加并定义 `(寄存器±偏移)` 形态的**全局**单行
    宏，`%local` 结束时把 `%$localsize` 累加赋值；`%local` 带冒号才是 TASM
    局部变量、无冒号保持既有宏局部标签（NASM 3.02 对后者报语法错，有意偏离）。
    矩阵 **161 条 129 same / 13 diff / 17 gap / 2 nasm_err** → **172 条
    146 same / 13 diff / 11 gap / 2 nasm_err**（5.10 12/12、5.11 7/7；新增
    11 条钉口径的用例、删 6 条登记项）。诊断码 **464 → 472**（`PP090`–`PP097`）、
    ADR **78 → 79**、受控文档 **132 → 133** 份。

76. **2026-11-23 条件与杂项指令补齐，宏矩阵 `gap` 24 → 17（TC-114 / ADR-0078）**：
    `%ifdirective`/`%ifndirective` 与 `%iffile`/`%ifnfile` 各成一个条件种类
    （`CA_DIR`/`CA_FILE`，带 `%elif` 变体），`%isdirective`/`%isndirective`/
    `%isfile`/`%isnfile` 四个函数复用同一求值器。**`%ifdirective` 回答的是
    Tatum 自己的能力**：两张名字表分别与 `pp_directive_depth()`、`asm_body()`
    的分派链同步，只看第一个记号、引号串先解码；与 NASM 的差异（`align`/
    `struc` 族 Tatum 1 nasm 0，`dt`/`incbin`/`%use` Tatum 0 nasm 1）逐条列出。
    `%note` 只进预处理清单；`%pragma` 的未知命名空间/未知键**一律静默**
    （手册明确「不是错误」），实现 `ignore`、`preproc sane_empty_expansion`、
    `limit`（0 = 不限制）；`%line` 只改报告、作用域按文件、`%include` 还原；
    `%!` 后接引号串落地（**没有** `%!{...}` 形态——手册与 3.02 实测都没有）。
    顺带修正 `%limit`：`reset`/`default` 回编译期默认、`maximum` 改
    `4294967295`。**`%ifusable`/`%ifusing` 移交 TC-117**：没有 `%use` 时答 1
    是谎报能力、答 0 是静默 `diff`。
    矩阵 **155 条 117 same / 13 diff / 24 gap / 1 nasm_err** → **161 条
    129 same / 13 diff / 17 gap / 2 nasm_err**（新增 6 条钉口径的用例、删 7 条
    登记项）；5.7 9/11、5.12 1/1、5.13 5/6、5.14 3/3。诊断码 **460 → 464**
    （`PP086`–`PP089`）、ADR **77 → 78**、受控文档 **131 → 132** 份。

75. **2026-11-23 预处理器函数整块补齐，宏矩阵 `same` 77 → 117（TC-113 / ADR-0077）**：
    手册 5.5 的 26 个函数（`%abs`/`%eval`/`%hex`/`%count`/`%find`/`%ord`/
    `%strlen`/`%limit`/`%substr`/`%strcat`/`%b2hs`/`%hs2b`/`%chr`/`%num`/`%tok`/
    `%sel`/`%cond`/`%selbits`/`%null`/`%map`/`%env`/`%realpath`/`%pathsearch`/
    `%depend`/`%str`）与 `%is*()` 谓词族 26 个一次落地。实现形态是「内建
    单行宏」：分派挂在 `pp_expand()` 的 `%name` 分支上，实参切分复用
    `parse_args()`（`{}` 剥离/顶层逗号/括号配平），谓词族直接复用 `%if` 的
    求值器，不新起一套。
    三处**静默**偏差顺带修掉（矩阵原先没覆盖，见报告 §6.5）：`%define f(&x)`
    的 `&` 是「实参展开后**转引号字符串**」而不是「要求展开」（按后者实现会
    静默把 `'1'` 写成 `1`）；`%ifnum -12` 原先判假（`-12` 是两个记号）；
    不实现 `%!NAME` 会让 `%strlen(%!X)` 把名字当文本数长度。`%define G(a+)`
    的贪婪形参同批落地，5.3 节最后一条 `gap` 转 `same`。
    矩阵 **142 条 77 same / 13 diff / 51 gap** → **155 条 117 same / 13 diff /
    24 gap**（新增 13 条钉口径与边界、删 27 条登记项），5.5 节 **39 条 39 same**、
    5.3 节 **31 条 31 same**。诊断码 **453 → 460**（`PP079`–`PP085`）、
    ADR **76 → 77**、受控文档 **131** 份 / **2490** 处 ID 引用；CTest
    **280/280**（Debug + Release）、`unit_tests.py` **268**、语料
    `nasm_corpus_syntax` **71/71**。

74. **2026-11-23 多行宏参数规格对齐 NASM，宏矩阵 `same` 63 → 77（TC-112 / ADR-0076）**：
    5.6 节剩下 8 条 `gap` 一次清零，并在写卡时对拍出**第 9 处**偏差（矩阵
    没覆盖）：带默认值时 `%0` 的口径。落地内容——`MIN+` 贪婪（最后一个
    形参吸收剩余实参、`argc = min`）、`MIN-*` 无上界（`max_params = INT_MAX`
    复用重载匹配与 overlap 检查）、`%{A:B}`/`%{A}` 范围（正/反向、负索引
    按补齐后个数、越界报 `PP077`）、`%+N`/`%-N` 条件码校验与反转（15 对
    反向表，`pe↔po` / `nae→ae` / `na→a` 三处不能按「加/去 n」推，非条件码
    报 `PP078`）、`%unimacro`（与 `%unmacro` 同语义）。
    **破坏性一处**：默认值补齐改为「补到 `min + 默认值个数`」（截断到
    `max`），`%0` 取补齐后个数——`%macro r 1-3 7` 调 `r 5` 时 `%0` 是 **2**
    （原先 1、且补到 `max_params`）。三处既有断言（`test_nasm_macros` 两组、
    `test_directives` 两组、`macro_range`/`macro_default_expr` 两条 golden）
    按 nasm 3.02 实测改写。
    矩阵 **136 条 63 same / 13 diff / 59 gap** → **142 条 77 same / 13 diff /
    51 gap**（新增 6 条钉住新口径、删 8 条登记项），5.6 节 **25 条 25 same**。
    CTest **280**（不变）、`unit_tests.py` **268**（不变）、诊断码 **451 → 453**
    （覆盖 **696 → 704**）、ADR **75 → 76**、受控文档 **130** 份。
    一处回归与一处坑记在 ADR-0076 §6：`%N` 在「补齐不补到 `max`」之后会
    索引到实参数组之外（语料 `jchuff-sse2.asm` 直接段错误），守卫要按
    `mf->args.n` 而不是 `actual_nargs`（默认值解析期间后者还是旧值）。

73. **2026-11-23 单行宏机制补齐，宏矩阵 `same` 38 → 63（TC-111 / ADR-0075）**：
    TC-110 把 130 条宏/预处理器证据钉成门禁后，本轮清掉其中**静默错字节**与
    单行宏家族：`%[...]`（括号内**完整展开**取文本当宏名，判据是
    `%[foo_%[name]]` 在 name→bar、bar→7 时出 `foo_7` 而非 `foo_bar`）、
    `%?`/`%??`/`%*?`/`%*??`（调用拼写 / 声明拼写，`*` 形态同义）、`%,`
    条件逗号、`%clear`（只清单行宏）与 `%clear defalias`、`%defalias` 家族
    （**不复制宏体**，按 target 当前定义展开，`%aliases off` 按未定义）、
    `%idefstr`/`%ideftok`、`=`/`<>` 进两条表达式路径的相等层级、`f()` 对有
    形参的单行宏是**一个空实参**、`%strcat` 逗号可选。
    **破坏性两处**：`%substr` 改 NASM 口径（缺省长度 1、start ≤ 0 当 1、
    越界空串、负长度到 `len+n`、长度必须跟在逗号后）；`PP063`–`PP065`
    由 error 降为 **warning**（NASM 对这三种退化输入静默，Tatum 保留告警，
    属严格侧偏离），新增 `PP076`（`%[...]` 未闭合）。
    矩阵 **130 条 38 same / 18 diff / 73 gap** → **136 条 63 same / 13 diff /
    59 gap / 1 nasm_err**（新增 6 条用例钉住新口径，`EXPECT` 删掉 19 条）；
    5.3 单行宏 **29/31**（唯一 gap 是 `%define G(a+) %count(a)`，卡在
    `%count` 属 TC-113）、5.4 字符串指令 **7/7**、5.7 条件汇编 5/9；剩余
    13 条 `diff` 全在 6.x 标准宏（`__?FILE?__` 族，TC-116）。
    CTest **283 → 280**（3 条 `fail_substr_*` 断言的正是被去掉的 error，
    连用例带说明一起删）、`unit_tests.py` **271 → 268**、诊断码
    **450 → 451**（覆盖率 **689 → 696**）、ADR 到 **75**、受控文档 129 份。
    三条坑记在 ADR-0075 §6：`%[...]` 的「原地改 + 回扫」会多展一层、
    `exec_source` 的字节级快路径会掩盖改动（忘了置 `line_changed` 时现象是
    「看起来没命中」）、`PP` 新字段漏在 `pp_init()` 里初始化会读到 `0xCC`
    （`%aliases-off` 用例此前「通过」是假的）。

72. **2026-11-23 NASM 宏差距转正为门禁，CTest 282 → 283（TC-110）**：
    上一轮把宏/预处理器差距盘成 130 条探针（`same` 38 / 静默 `bytes_diff` 18 /
    `gap` 73 / `nasm_reject` 1），本轮把这批证据升格成常设判据——
    `tests/compare_nasm/nasm_macro_matrix.py`（`CASES` + `EXPECT`，`gap:`/`diff:`
    两档与 `nasm_syntax_matrix.py` 同构）注册为 CTest `nasm_macro_matrix`，
    Debug 用时 4.3 s。**零行为改动**：`src/` 一行未改，91 条缺口逐条登记后
    全绿，后续 TC-111～117 每卡把对应行转 `same`，忘改标签就红。
    用例表只有一份：探针 `tools/probes/nasm_macro_compat.py` 改为 import 矩阵的
    `CASES`，只报实际类别、不判定、恒退出 0（先看「变成什么」再决定改标签）。
    顺带修正 `tests/test-cases.cmake` 里 `nasm_syntax_matrix`（56/47/5 →
    67/58/52）与 `nasm_corpus_syntax`（69+2 缺口 → 71/71）两处过时数字。

71. **2026-11-23 补上 `struc` 一族，语料推到 71/71（TC-109 / ADR-0074 D8）**：
    TC-108 留下的最后两个文件（`simd/{i386,x86_64}/jchuff-sse2.asm`）只差
    `struc`。`nasm -e` 展开证明它**不是内置指令而是标准宏**，据此拿到三条
    硬约束：`struc` 只收一个参数（`%1` 贪婪，`struc p 4` 是标签 `p 4:`）、
    `endstruc` 恢复的是「进入时具名的节」（在 `.data` 里定义 struc 后数据仍
    落 `.data`）、嵌套不可用（内层 `endstruc` 把空间拽回具名节，外层
    `NAME_size` 变成「节偏移 − 0」）。实现不引绝对段，用 `equ` 常量表承载
    成员与 `NAME_size`（代价是这些名字不进符号表，登记为偏离），嵌套直接
    拒收（`AS246`）。顺带校准四条内存表达式口径：括号只是分组但减号后的
    括号组必须递归分配、括号内 `dword` 强制 disp32、SUMMED 之后 base 取
    **名字字典序小**的那个（120 组实测，`regs.dat` 的字母序让「按编码号」
    在 64 位下看起来也对）、零系数项不算引用。另修一处与 `struc` 无关的
    老账：`eval_write` 的重定位判据改成「本文件定义 → 打节符号」，与 NASM
    的 `elf_add_reloc` 一致（`global tbl` 的引用曾差 4 字节）。矩阵新增
    `diff:` 档（两侧都过但字节不同，此前只能混进 `same` 假装通过），首条
    登记 `-f bin` 多节对齐差。结果：语料 **69/71 → 71/71**（`KNOWN_GAP`
    清空、机制保留）、矩阵 **67 条 / 58 有效 / 52 逐字节相同**、`unit_tests`
    **259 → 271**、诊断码 **446 → 450**。ADR-0074 升 0.3（补 D8、§4.3、§4.4，
    重写 §4.2 并补回被前次编辑吞掉的 §5）。

70. **2026-11-23 引入 `--syntax=nasm`，未修改的 NASM 源直接汇编（TC-108 / ADR-0074）**：
    预处理器那一层早已与 NASM 等价（71/71 的 pp 产物交给 NASM 逐字节相同），
    但同一批源码走汇编前端是 **0/71**。本批以显式方言（`--syntax=nasm`，与
    `--frontend` 正交、默认仍是 `tatum`）落地词法 + 基础伪指令，判据是产物与
    `nasm -f bin|elf32|elf64` **逐字节相同**：语料 **0/71 → 69/71**（余 2 个只差
    `struc`）、语法矩阵 **22/46 → 47/52**、`bytes_diff` 归零。一路上按 NASM
    源码与实测校准了十条语义（立即数宽度声明不是 strict、括号只是分组、
    被乘比例的寄存器不作基址、`short`/`near` 是编码强制、本地近分支不产生
    重定位、无基址绝对地址不走 SIB、局部符号的重定位加数打节符号、
    无冒号标签要看首个词、孤立局部标签合法、整型数据伪指令接受浮点字面量），
    全部记进 ADR-0074 §4.3。两条对拍脚本入库并注册成 CTest
    （`nasm_syntax_matrix` 56 条、`nasm_corpus_syntax` 71 个 eligible 文件），
    各带「已知缺口」表，缺口补上而表没改时用例失败。默认方言零回归：
    CTest **282/282**、`unit_tests.py` **259**（新增 `TestNasmSyntax` 21 条，
    一半是方言隔离断言）。顺带发现 `--frontend=asm` 的诊断行号是中间流行号
    而非源行号，登记 **BUG-025**。

69. **2026-11-22 测试报告显示的是「没跑过的命令」（测试基础设施修复）**：
    用户照 `tests/report/cases/golden_define_basic.html` 复现时发现「实际执行的
    命令」没有 `-E`——而 ADR-0072 起默认前端是 `asm`，照这条跑是「汇编出产物」
    而不是这套 golden 比较的「展开文本」，即报告显示了一条从未执行过的命令。
    根因：真实链路 `ctest → cmake -P run_case.cmake → tatum` 里，harness 会在
    `ARGS` 未点名前端时**自己补** `--frontend=preproc`，而
    `gen_test_report.py` 的 `run_command()` 只翻译 `-D` 参数、没有复现这条补全；
    同类漏译还有 `run_pipeline`（两段命令）、`run_default`（`cd OUT_DIR` 后
    不给参数）、`run_disasm`（先现身汇编再反汇编）三类，原来都退化成整条
    `cmake -P` 调用。改法：四个 harness 的默认补参统一改为短形式 **`-E`**
    （与 `--frontend=preproc` 逐字节等价，但是 ADR-0072 定义的唯一入口，且与
    手工输入一致）；`run_command()` 抽出 `with_default_frontend()`，判据与
    harness 的正则逐字对齐，并补齐上述四个分支与 `NO_CASE` 的空输入参数问题。
    钉住它的是新增 `TestReportCommand`（4 条，直接 import 报告模块断言字符串）；
    判据另一半是「照命令能跑通」——手工执行报告里的 `define_basic` 与
    `times_mbr` 一律得到与 expected 逐字节相同的产物。`unit_tests.py` 234 →
    **238**；ctest 仍 **280/280**（Debug 39.31 s / Release 39.95 s）；五道门禁
    全绿（126 docs / 2387 refs）；`testing.md` §4.1/§4.2 与 ADR-0072 D7 已同步。

68. **2026-11-22 引入 `times` 与 `$$`，布局按当前位置反算（TC-107 / ADR-0073）**：
    起点是「能不能做 BIOS 引导扇区那种 512 字节 + 末两字节 `55 AA`」。实测
    发现缺口在**四处不同层**：没有 `times` 伪指令、没有 `$$`、`resb` 的计数
    只认纯常量（`AS129`）、`align` 只认 2 的幂（`AS135`）——而 `$` 本身一直
    求值正确（`dw $` → `01 00`），所以不是「不支持当前偏移」。手算常量的写法
    能出 512 字节产物，但把一条 2 字节指令换成 3 字节就变 **513**、签名落到
    511–512 且**编译器不报错**，这份映像不再可引导。ADR-0073 因此定 D1–D9：
    `times <count> <statement>` 前缀式且是**上下文关键字**（`times:` 仍是标签、
    `db times` 仍是符号）；`$$` 不引入新算法（`org` 基址 + 节拼接偏移，对象
    格式为 0，`$-$$` 恒为节内偏移，复用清单既有口径）；计数是 **critical
    expression**，只在布局期求值，前向引用与未定义统一报新码 `AS242` 并
    **点名符号**（不让它落到 `AS012` 的「不是常量」而丢掉「布局期」这层约束）；
    `0` 合法、负数报 `AS243`、上限**复用 `--max-rep`** 且先判后编码；body
    限定一条可重复语句，拒收带标签、位置类伪指令与嵌套；`resb` 的 `AS129`
    **不放宽**（预留与写入是两种语义，放宽留作独立提案）。实现上
    `asm_stmt_inner()` 拆成「剥标签 + `asm_body()`」，表达式解析器新增
    `lang_parse_expr_prefix()`。验证：两份 MBR 源（25 / 26 字节代码）产物均
    **512 字节**、与 `nasm -f bin` **逐字节相同**，26 字节那份是核心收益的
    证据（手算常量会变 513）。ctest 277 → **280**（Debug 280/280 42.55 s /
    Release 280/280 42.08 s）、`unit_tests.py` 217 → **234**（`TestTimes` 17 条）、
    诊断码 444 → **446**（覆盖率 **665/665**）、五道门禁全绿（126 docs /
    2379 refs / 73 ADRs）、需求新增 FR-102（置 `已实现`）。

67. **2026-11-22 默认前端改为汇编流水线，`tatum a.tasm` 直接出产物（TC-106 / ADR-0072）**：
    用户实测反馈「`tatum a.tasm` 现在直接输出宏替换结果了，和以前行为不一样」。
    先核对是否回归：拿 TC-103 之前的二进制（`build-clang`，02:15）与 HEAD
    对同三份输入逐字节比，**完全相同**——`TATUM_FRONTEND_PREPROC` 作为默认值
    从引入 `--frontend` 的那次提交起就没动过，工具更早只有预处理一段。所以
    分歧不在实现而在**默认值本身**：ADR-0071 D2 把「不换语义」当成硬约束，
    用户要的恰恰是无选项即出产物。ADR-0072 取代 D2：默认 `asm`（一条命令
    宏替换 + 汇编），无 `-o` 时按输入名派生（`bin`→`.bin`、`elf`/`macho`→`.o`、
    `win`→`.obj`，落 cwd），标准输入无法派生报新码 `CL021`，`-o -` 仍显式
    写 stdout；`-E` 成为取展开文本的**唯一**入口；`-M` 未点名前端时回落
    `preproc`（依赖生成不被堵死）；`-l` 随默认变成汇编清单。三类例外不派生
    （`-E`、`--emit-asm`/`--dump-tokens`、`--disasm`/`--show-config`）。代价
    写在 ADR 的迁移表里：旧「无 `-o` 拿文本」的命令要加 `-E`。测试口径同步
    收紧——golden 两套 harness 与 `run_tatum()` 在未点名前端时显式补
    `--frontend=preproc`/`-E`，新增 `TestDefaultFrontend` 8 条钉住派生名、
    字节一致、`-M`、`CL021` 与「默认 `-l` 是汇编清单」。ctest **274/274**（Debug 37.75 s / Release 36.14 s）、
    `unit_tests.py` 209 → **217**、诊断码 443 → **444**（覆盖率 657/657）。

66. **2026-11-22 一条命令走完「宏替换 + 汇编」，`-E` 单出展开结果（TC-105 / ADR-0071）**：
    诉求是两句：「宏替换输出宏替换以后的结果」「列表功能输出汇编后的代码」。
    查下来**两个功能各自都能做，但不能一起做，而且默认那条路给不出第二件**：
    `tatum a.tasm -o a.pp` 出展开文本，`tatum --frontend=lang a.pp -l a.lst
    -o a.bin` 出汇编清单，但把 `.tasm` 直接喂给 `lang` 会在 `%define` 上炸
    （`AS165`）。缺的不是任何一个功能，**缺的是把两段接起来的那一步**（外加
    一个隐坑：清单里要有源行号与宏链，第一步必须手动加 `--line-markers`，
    这前置条件写在哪都不显眼）。据此新增 ADR-0071：`--frontend` 增加第三个
    取值 `asm`（等价 `-a/--assemble`），一条命令先预处理再汇编；`-E/--preprocess`
    把「只做宏替换」从默认行为提升为**可命名的功能**。**默认前端不动**
    （改成汇编器会让所有既有命令行集体换语义，271 条用例里大批要改期望）。
    实现上两段之间走 `tmpfile()` 内存流、不落中间 `.pp`——中间产物一旦可见
    就是契约；流水线内部**强制开行标记**，于是清单行号回指源文件、宏链自带，
    而用户可见产物里没有 `%line`；预处理失败立即返回、不级联。清单表头在
    「源文件 == 输入名」时省略 `(source ...)`（`lang` 两步式输入名是 `.pp`，
    表头一字不变）。判据是「一条命令的产物 ≡ 两条命令的产物」：`.bin` 与
    `-f elf64` 对象**逐字节相同**、清单除表头一行外逐行相同。ctest 271 →
    **273**、`unit_tests.py` 202 → **209**，Debug 38.0 s / Release 39.0 s 全绿；
    五道门禁全绿（124 docs / 71 ADR / 2314 refs），诊断码 443 / 覆盖率
    **655/655**。

65. **2026-11-22 传统前端支持 `-l`，输出预处理清单（TC-104 / ADR-0070）**：
    起点是一句报障：「传统前端不支持 `-l` 输出列表文件」。查下来这**不是
    bug 而是写进文档的有意契约**——`cli.c` 硬性要求 `list_file &&
    frontend == LANG`，`keywords.md` §7 也写明「`-l` 只在 lang 前端且真正
    汇编时有效」。症结在于把「清单」等同于「汇编清单」：传统前端是预处理器，
    **没有段布局与编码，给不出地址与字节**。但它**不缺行号**——
    `--line-markers` 早就在给「展开后文本 + 逻辑行号 + 展开链」。据此新增
    ADR-0070：`-l` 两个前端都接受，内容按前端分两类（lang = 汇编清单，
    现状零改动；preproc = 预处理清单：行号 + 展开后语句 + 宏展开链 +
    `; file` 文件切换标记，无地址无字节）。**取向是「诚实优先于对称」**：
    给不出来就不假装给，也不新增 `--list-expanded` 让用户先想「我这个前端
    该用哪个开关」；被否的两个方案（`-l` 隐式切 lang、两前端同格式留空地址列）
    写在 ADR §4。实现上最关键的一步是**把来源状态与 `--line-markers`
    解耦**：`mark_output_line()` 原先第一件事就是 `if (!line_markers)
    return`，清单要来源就不能搭在这条路径上，于是拆成「`set_output_src()`
    每条语句无条件更新、不去重」+「读来源再决定要不要发 `%line`」。去重键
    与语义**一个字没动**（ADR-0064 D3 仍成立），但两者分工反而清楚了：
    `%rep` 同一行的两轮在 marker 上带 `@1`/`@2` 各发一次、在清单里是**两行**
    ——这正是清单比 marker 多给的东西。清单先攒 `SBuf`、成功后一次写出，
    与 lang 侧同构，失败不留半个清单。顺带补上一个设计缺口：`%include`
    之后行号从 1 重新开始，光有行号列分不清是哪份文件，于是加 `; file`
    标记（与 lang 清单打 `; section` 同一道理）。`-l` 与 `-M` 新增 `CL006`
    互斥（`-M` 丢弃预处理结果，没有可列的语句），`--list requires
    --frontend=lang` 那条 `CL007` 删除。ctest 269 → **271**（删
    `golden_lang_list_preproc`、加 `golden_pp_list` / `golden_pp_list_macro`
    / `golden_pp_list_deps`）；`unit_tests.py` 199 → **202**（新增
    `TestListing` 三条：清单能出、`-l -` 与 stdout 冲突报 `CL010`、失败不留
    清单）。lang 清单**字节零差异**是硬判据，已实测。

64. **2026-11-22 引号转义语义对齐 NASM（TC-103 / ADR-0069）**：
    起因是一句纠正：NASM 的单引号与双引号都**不处理转义**，只有反引号处理。
    核查下来这不只是「转义表写错」，而是把转义**绑在了引号上而不是反引号上**，
    并且顺着它发现 preproc → lang 的流水线在字符串上天然断裂：preproc 的
    `string_encode()` 输出反引号串（`%defstr` / `%str` / `%deftok` 回写的都是
    这种形态），而 lang 词法器只认 `'` 与 `"`，一个反引号字符串直接报三条
    `LX004`；`tests/golden/expected/` 里四个反引号形态的用例只被 `run_case`
    （比中间文本）覆盖过，从未进过 `run_pipeline` 的字节级校验，所以断裂一直
    没被发现。实测 NASM 3.02 得到完整真值：单/双引号串不处理转义
    （`db 'a\nb'` 是 4 字节）、三种引号都**没有双写逃逸**（`db 'it''s'` 报
    comma expected）、反引号支持 `\a \b \e \f \n \r \t \v`、八进制
    `\NNN`（取低 8 位，`\400` = 0）、`\xH`/`\xHH`（1–2 位）、
    `\uHHHH`/`\UHHHHHHHH` 编 UTF-8，而未知转义 `\q` **静默取字符**、代理区
    与超范围码点**直出非法 UTF-8**。据此新增 ADR-0069：D1 三种引号的语义分派；
    D2 转义集合取 NASM 全集；D3 字符常量接受单引号与反引号、双引号仍只用于
    数据串；D4 唯一解码实现 `src/quote.c`（`expr.c` / `lang_asm.c` /
    `preproc.c` 三处薄包装）；D5 严格侧偏离三处（未知转义、零位数值转义、
    非法码点报错——NASM 静默通过）；D6 `PP027` 判据不变、文案按是否含反斜杠
    分岔（`%assign X '\n'` 是 2 字节，报 PP027 并指路反引号）；D7 不留兼容
    开关。词法 DFA 同步新增 `STR_BT` 状态与 `backtick` 字符类，`STR` 的
    `backslash → STR_ESC` 边删除（单/双引号里的反斜杠是普通字节）。顺带修
    `string_encode()` 只转义反斜杠与反引号、不转义控制字符的缺陷——真换行会让
    反引号串跨行、把一条语句劈成两行。实测：`db "Hi\n", 0` 从
    `48 69 0A 00` 变 `48 69 5C 6E 00`（与 NASM 逐字节一致）、反引号形态的
    `db Hi\n` 从 `LX004` 变 `48 69 0A`、`%assign X '\n'` 从 10 变 28252 +
    `PP027`、`mov eax, `` `\n` `` ` 从 `LX004` 变 `B8 0A 00 00 00`。
    ctest **267 → 269**（新增 `golden_quote_semantics` 与
    `golden_str_defstr_pipeline`——后者是**第一次**把 preproc 回写的反引号串
    送进 lang 并比字节，正好补上那条断裂的盲区）；`test_lang_asm` 8753 →
    **8773**、`test_directives` 701 → **719**、`test_lang_lexer` 264 → **269**；
    码空间 442 → **443**（新增 `PP075`，字符串实参里的转义非法），覆盖率
    **649/649**。验证时顺带查出 **BUG-024**：`--number-overflow` 的正/负两路
    共用同一份 CASE，中间 `.pp` 路径只由 CASE 文件名决定，`ctest -j` 下两条
    用例互抢——报出来的是 `IO004: cannot write output file`，与它们要断言的
    `AS023`/`AS241` 无关。两个 pipeline 驱动脚本加可选 `STEM` 修掉。

63. **2026-11-22 收窄点两族与 `--number-overflow` 两档（TC-102 / ADR-0068）**：
    起点是一个提问「用了 `trunc` 是不是就能完美避免告警」。实测答案：在它覆盖的
    四个数据伪指令上确实一个告警都不出，但**不是完美**——`mov al, trunc(300)`
    报 `AS013`（`trunc` 是操作数外壳不是表达式函数）、`%assign ch 'ab'` 的
    `PP027` 在 preproc 就报了（与下游怎么用无关）、而且它只保证「取低位」，
    不管丢的是不是有效数据。顺着这条线索把「表达式按 64 位求值、按使用位置
    收窄」的后半句落成机制：**A 族**（字段宽度固定、截断即语义）与 **B 族**
    （值域参与形式选择）分开，新增 `--number-overflow <error|warn>` 与配置键
    `"number-overflow"`，默认仍是 `error`（既有行为零变化）。`warn` 档下 A 族
    报新码 **`AS241`**（warning 级，可被 `--suppress` 静默）、按字段宽度取低位、
    照常出产物；`AS023` 不复用，因为 error 码不可抑制，同码两级别会毁掉抑制表
    的静态可判性。实测 `db 300` → `2C`、`dw 0x12345` → `45 23`、
    `mov al, 300` → `B0 2C`、`mov byte [rax], 300` → `C6 00 2C`；B 族
    （`shl rax, -1` → `AS201`）不受影响。**不与 NASM 逐字节对齐**：
    `push 0x100000000` 我们出 `68 00 00 00 00`（固定 imm32 字段的低位），
    NASM 出 `6A 00`（形式选择被截断污染）。顺带修一条既有缺陷（D9）：两个
    前端对字符常量的转义口径不一致——preproc 不解转义（`%assign X '\n'` 折成
    28252）、lang 解转义（`db '\n'` 出 `0A`），而 `decode_char_const` 的注释
    声称「两个前端不再各说各话」。改为共用同一份解码规则（新码 `EX055`），
    `%assign X '\n'` 从 28252 变 10；`PP027` 收窄到「解码后 ≥2 字节」，单字节
    （`'A'`、`'\n'`）不再报。这一条同时堵住 trunc 最危险的用法：修复前
    `db trunc(X)` 在 `%assign X '\n'` 下静默输出 `5C`（把 28252 的末字节当成
    `'\n'`），修复后是 `0A`。ctest **264 → 267**（Debug/Release 全绿）；
    `test_lang_asm` 8709 → **8753**、`test_config` 300 → **311**、
    `test_directives` 新增 5 个字符常量与转义用例；码空间 440 → **442**、
    覆盖率 **641/641**。

62. **2026-11-22 assign 用例去掉假修复，字符常量字节改由真汇编用例断言（TC-101）**：
    TC-100 用 `db ch & 0xFF` 替掉 `db ch`，产出只有 `61`——把 `'b'` 丢了，
    等于用静默丢数据绕开 `AS023`；`dw`/`dd`/`dq ch` 三行在文本层面又是同一个
    字面量，纯重复。更根本的是 `golden_assign` 只跑 preproc、比的是中间文本，
    「折成 25185 写出来是什么字节」「字符串路径与数值折叠是否同一批字节」这些
    文档里的说法，在该用例里从未被验证过。改为：`assign.tasm` 只留算术 +
    一行合法的 `dw ch`；新增 `golden_assign_charconst_bytes` 与成功方向的两段式
    驱动 `run_pipeline.cmake`（preproc → lang，按十六进制逐字节比较），断言
    `%assign` 折叠值按 `dw`/`dd`/`dq` 写回、`db 'ab'` 字符串字面量、`%define`
    字符串宏三条路线给出同一批字符字节（18 字节），顺带证明 `PP027` 的
    「use %define」提示照着能用。产品代码零改动；ctest **264/264**
    （Debug/Release）；判据自检两条（期望字节写错 → 红；用例换成裸 `db ch`
    → 红在 lang 段并带 `AS023`）已实测。

61. **2026-11-22 修正 assign 用例并补端到端越界负例（TC-100）**：原用例后四行
    把 `db ch`（`ch` 折成 25185）钉成期望产物 `db 25185`，而这个中间产物
    **下游必然拒收**（`AS023`）——期望文件本身不可汇编，且 `dw`/`dd`/`dq`
    三行输出完全相同、没有增量覆盖，用例实际只测到「折叠值是 25185」。
    改为三种合法写法覆盖四宽度（`db ch & 0xFF` 得 97、`dw`/`dd`/`dq ch`
    落在各自值域内），另加一行 `db 'ab'` 走字符串路径（逐字节 `61 62`）。
    新增 `golden_assign_charconst_db`：`run_pipeline_fail.cmake` 先跑 preproc
    产出 `.pp`（要求 rc=0），再以之喂 lang（要求 rc=1、匹配
    `value 25185 out of range for db`、**不留产物**），把「折叠在 preproc、
    值域检查在 lang」这两段串起来——此前只有单测 `db 256` 与 golden `db 300`
    覆盖，没有端到端用例。两处坑：lang 前端**没有注释语义**（`;` 会被当指令、
    非 ASCII 注释报 `LX004`），用例注释必须用丢弃型 `;;`。产品代码零改动；
    ctest **263/263**（Debug/Release）；判据自检两条（下游能收 → 驱动红；
    前段语法错 → 驱动红）已实测。

60. **2026-11-22 引入 clang-cl 验证基线并落地 UBSan 陷阱模式（TC-099 / ADR-0067）**：
    补 T-01 里「无 UBSan」这个空格，但**先把第二基线验证成立再做**——
    ADR-0055 当年否决装 LLVM 的理由就是「换编译器等于引入第二条未验证的基线」，
    所以顺序不能反。实测四条：① VS 只带 `clang-format`/`clang-tidy`，**没有
    编译器本体**，需另装 LLVM（23.1.6，901 284 676 字节，sha256 与官方资产
    `digest` 一致；下载走 TUNA 镜像 11.4 MB/s，GitHub 直连 0.37 MB/s）；
    ② clang-cl 不跑 `vcvars` 也能自己找到 MSVC 与 SDK，但 **Ninja 下会卡在
    `try_compile` 的 RC 步骤**（`rc.exe` 不在 `PATH`），补 SDK 的 `bin/<ver>/x64`
    即通过；③ **clang 树 262/262 全绿、golden 逐字节一致**（只有 11 条 MSVC
    不报的警告，均为既有代码）；④ 官方 `clang_rt.ubsan_standalone` 在 Windows
    上**不可用**——按 `/MD` 构建、依赖 MSVC 私有的 `__coe_win` 且符号不随包
    发布（`/MT` 与 `/MD` 两条路都实测过），MSVC 侧也**没有** ubsan 库。
    于是改用**陷阱模式**（`-fsanitize=undefined -fsanitize-trap=undefined`）：
    零运行时、与 `/MT` 共存、UB 命中即 `ud1` 非法指令（`0xC000001D`）。
    插桩证据：Tatum 二进制 `ud1` **803 个**（常规树 0），UBSan 树
    **262/262 零触发**。`TATUM_SANITIZE` 扩为 `OFF`/`address`/`undefined`
    并按编译器 ID 守卫，顺带**收紧**了原 `if(MSVC)`——clang-cl 也满足它，
    会静默走进 ASan 分支且把运行时目录算错。libFuzzer 的**运行时其实存在**
    （clang 与 MSVC 都带 `clang_rt.fuzzer*`），缺的是进程内 harness，留给下一张卡。

59. **2026-11-22 反汇编整行输出去掉逐字节 `snprintf`（TC-097 / TC-098 / ADR-0066）**：
    先归因、再动手。TC-097 用「不碰代码的四组对照 + 临时 `__rdtsc` 探针」
    把 `random` 档的限速点查清：**每行输出文本占 74–91% 周期，解码只占
    9–27%**（`random` 640/1775、`nop` 520/1512、`00` 298/1734、`endbr64`
    160/1582 周期每行），`db` 路径并不特殊。顺带查明一个操作事实：写**设备**
    （`NUL`/管道）比写**文件**慢 1.4 倍——CRT 对非磁盘句柄走行缓冲，所以
    `bench_disasm.py` 落文件的口径是对的，`/dev/null` 的数字不可比。
    **稳定量是行/秒（122–180 万），不是 MB/s**：四类输入「字节/行」差四倍，
    `dec + out` 却都在 1.7–2.4 千周期/行，`random` 的 2.5 字节/行本身就在
    惩罚「按输入字节计」这个口径。
    据此先立**判据**（ADR-0066 新增 **NFR-08**：只按 `tools/bench/bench_disasm.py`
    四档 + `--shapes` 判定，Release、中位、不设 CI 门槛，且要求反汇编文本
    **逐字节不变**），再改 `lang_disasm_print_row()`：地址列手写小写十六进制、
    字节列两字符查表、整行拼进栈缓冲后**一次 `fwrite`**，逐字节 `snprintf`
    与三处 `fprintf` 全部消失。四档 4.4 → **11.3**、6.6 → **21.4**、
    3.1 → **8.5**、12.4 → **123.1** MB/s（2.57x / 3.24x / 2.74x / 9.93x），
    行/秒 1.22–1.80 M → **3.47–5.59 M**。
    **踩到的坑**：第一版按「x86 单条指令 ≤15 字节」定长缓冲，`prefix-dense`
    那档 16 MiB 只有一行（`db` 退化把整段并成一条）→ `0xC0000409`。
    **golden 全绿也没发现**，是基准的四档先崩的。改成字节列尾巴按块刷出后
    字节序列不变：改前/改后同输入的 SHA-256 一致（50 MB 单行、390 MB 随机
    各一份）。另补 5 条单测撑版本式边界（15 字节 + `rip-rel`、10 字节跨 8 字节
    列、**300 字节跨缓冲边界**、191 字符文本），`test_lang_disasm` 1602 → **1612**。
58. **2026-11-21 清单 xref 的访问分类与 obj 格式引用补齐（TC-096 / ADR-0065）**：
    `; xref` 此前只回答「**哪里**引用了这个符号」，答不出「谁读、谁写」——
    `msg` 在 `mov [msg], bx` 与 `mov bx, [msg]` 里都印成同一个位置。这批
    给每个引用位置加一个访问标记 **`R`/`W`/`RW`/`A`**（`A` = 只取地址不访存），
    `msg 4:13 A, 5:14 R, 6:10 W, 7:15 RW`。`W` 只给「指令不读这个值」的目的；
    算术/逻辑/移位/位测的目的读旧值，是 `RW`；`lea` 的内存操作数、立即数里的
    符号、数据初值、分支与调用目标都是 `A`——把 `lea rax,[msg]` 标成 `R`
    会让人以为它访存了。隐式操作数（字符串指令的 `[rsi]`/`[rdi]`、栈、
    `rdx:rax`、x87 栈顶）不进表：xref 只记源码里出现过的符号。
    **摸底时发现一个既有缺陷**：obj 格式的 `; xref` 是残缺的。同一份源，
    `-f bin` 给出 `msg 4 处引用`、`-f elf64` **只有分支目标**——因为记录点
    只有 `asm_eval()` 的 `LANG_EXPR_IDENT` 分支，而 obj 的符号操作数在第一趟
    被 `eval_maybe_symbol()` 的符号短路跳过、第二趟走 `eval_write()` →
    `asm_eval_refs()`，两条路都不记引用。补法是 `asm_eval_refs()` 也记一次
    （去重键共用，两趟重复命中只留一条），`-f bin` 路径不过那里、既有输出
    零改动。**这一条是前置**：不补，访问分类在六个 obj 格式上全是空白。
    分类数据不在代码里：新增 `tools/xref_access.dat` **937 行**，键是
    `(助记符, 操作数个数)`——`insns.dat` 的操作数序就是源序（目的在前），
    访问类只取决于「这个位置是目的还是源、目的读不读」，与宽度/前缀无关，
    2462 个形式因此收敛到 1244 个组合（其中只有 33 个助记符有多种操作数
    个数，用 `助记符:个数` 写）。覆盖率**由生成器强制**：缺项、字母个数
    不符、可访存的位置写 `-`，一律拒绝生成；`check_insn_tables` 另加两条
    反例（删掉 `mov` 那一行、把它的 `w r` 改成 `- -`）证明这三条会红。
    访问类**作为参数**贯穿 `asm_eval`/`asm_eval_refs`/`eval_write`/
    `eval_maybe_symbol`/`mem_analyze`——用参数而不是全局状态，是为了让
    编译器逐个点名 34 处调用点（`nops` 靠调用点自觉、`def_of_form` 缓存
    失效这两个坑都是「状态静默继承」）。64 位的内存操作数走 RIP 相对回填、
    求值被推迟到指令拼装之后，所以 `RipFix` 要**带着访问类**走到那一刻
    （否则 `movaps [msg], xmm0` 会被记成取地址）。去重键扩成
    `(行, 列, 访问)`：宏体里的一读一写映射到同一个调用点行时两条都留
    （`msg 3 R, 3 W`）。
    否决「从 iced 抄 `OpAccess`」（未安装，且是别人的观点，ADR-0018 栽过）、
    「按编码方向自动推导」（`mov r,[m]` 与 `add r,[m]` 的 `/r` 完全相同，
    一个是 `W` 一个是 `RW`）、「省掉 `A`」、「缺项默认 `W` 不加门禁」。
    验证：`test_lang_asm` 8703 → **8709**（三组断言：13 条整数/分支/lea 矩阵、
    17 条向量与 x87 矩阵、宏体同点两访问）；`golden_lang_listing` 的 xref 行
    由 `msg 6:13` 变 `msg 6:13 A`；Debug/Release ctest 各 **262/262**、
    七道门禁全绿。`syntax` §9.5.1、FR-95、traceability 同步。

57. **2026-11-21 清单的展开链与 `%rep` 迭代序号（TC-095 / ADR-0064）**：
    TC-094 只说到最内层一层宏，`%rep` 的轮次完全不出现——`%rep 2` 两轮
    产生两条**文本相同**的语句，读者分不清是两轮还是重复。这批把 `%line`
    的尾随字段从「一个宏名」扩成**任意多个、由内向外**，`%rep` 帧写成
    `"@<轮次>"`（`@` 不是标识符字符，与宏名不撞），链深上限 **8**、超出写
    `"..."`（递归宏上限 256，不截断会让标记行线性膨胀）。去重键从
    `(文件, 行, 宏名)` 扩成 `(文件, 行, 整条链)`——同一 `%rep` 的两轮在
    前三项上完全相同、只差 `@n`，键不收链就会把第二轮算成第一轮。lang 侧
    把 `LangSrcMark` 的 `macro` 换成 `chain` + **`in_macro`** 两位：顶层
    `%rep` 的链只有 `@n`，它的列号在源里有意义，不能像宏体那样丢掉。
    行尾成 `; <- %m <- @2 <- %outer`；顺手收掉 ADR-0063 的遗留——xref 改按
    **映射后的源位置**排序（`msg 5:8, 9` 而不是 `9, 5:8`，无列按列 0）。
    验证：`test_lang_asm` 8686 → **8703**、两份行标记 golden 重生成
    （`rep_line_markers` 由一条标记变两条）、Debug/Release ctest 各
    **262/262**、七道门禁全绿。
56. **2026-11-21 清单标注宏展开来源（TC-094 / ADR-0063）**：`-l` 在三处
    同时切到**源坐标**——语句行左列、`; symbols` 的 `line`、`; xref` 的
    `refs`。此前它们都是 `.pp` 行号，宏一展开就与源码对不上（实测 `db 1`
    源里第 2 行、调用点第 7 行，清单说第 3 行）。根因不在清单而在**管道**：
    `%line` 里根本没有宏名，而且 lang 前端**不认 `%line``——`--line-markers`
    的产物喂回去直接 `AS165`（每个标记一条），这条自洽性缺口一直没补。
    改法：`%line` 追加可选第三字段 `"<宏名>"`（最内层，取自 `TraceFrame`
    里最近的非 `%rep` 帧；行号仍是最外层调用点），去重键加宏名（同一调用点
    展开的不同宏各得一条标记）；lang 侧把 `%line` 当**位置指令**消费，不产生
    语句、不进 `stmts` 统计，形态不对报新码 **`AS240`**（一类六文案，码表
    439 → **440**、覆盖率 626 → **632/632**）。清单表头补 `(source a.asm)`、
    多源用 `; source` 标切换点、宏体语句行尾 `; <- %two`；xref 落在宏体内的
    引用**只到行、不带列**（列是展开文本里的列），映射后同位置去重
    （`msg 9, 5:8`）。**输入不带标记时输出一字不变**，既有 golden 零改动。
    验证：`test_lang_asm` 8656 → **8686**、`golden_line_markers` 加嵌套宏
    （`%line 17 … "m2"` 与 `"outer"` 两条，正是去重键加宏名的证据）、
    Debug/Release ctest 各 **262/262**、七道门禁全绿。
55. **2026-11-21 清单交叉引用精确到列（TC-093 / ADR-0062）**：`-l` 的
    `; xref` 从 `msg 4, 7, 9` 变成 `msg 4:13, 7:13, 9:13`，清掉 ADR-0028
    §5「不覆盖」里的最后一项。痛点很具体：`db msg - start` 一行两个引用
    都印 `4`，定位不到是哪一个。列号取**标识符记号的起始列**（1 起，与
    诊断坐标同读法）；`LangExpr` 本来就带 `col`（诊断用的就是它），缺的
    只是把它存下来印出去。去重键从 `(名字, 行)` 扩成 `(名字, 行, 列)`——
    这是对 **ADR-0034 D1 的修订**：同行两处是不同位置，`dw C - C` 现在
    记 `7:8, 7:12`（旧行为只记一条 `7`）。排序的两级都扩到列（分组键
    `(名字,行,列)`、聚合排序在最小行相同时再比列），ADR-0034 的「组内
    已升序」「次序确定」两条性质因此**保持成立**，组内去重与逐组 `qsort`
    照旧可以省。**内存零增长**：`XrefSlot`（24 B）与 `XrefOrder`（24 B）
    的 `col` 都填进原有填充位，只有 `XrefRec` 16 → 24 B（10 万引用
    +800 KB，且 `want_list` 为假时根本不收集）。**不加开关**——行号仍是
    前缀，需要旧格式的读者按 `:` 截断即可。验证：golden
    `lang_listing.lst` 重生成、diff **只有一行**（`msg 6` → `msg 6:13`）；
    单测 `8657 → 8656`（少的那条是「`7, 7` 不存在」的反例，新口径下它
    本来就该存在）；Debug/Release ctest 各 **262/262**；七道门禁全绿。
    `syntax` §9.7、手册 md/tex、FR-92、traceability 同步。
54. **2026-11-21 修 `syntax` §4.2 与 §8.2 的 `#expr` 矛盾（L0）**：§4.2 举例
    `db align_up(x, 8) * 2` 说展开结果参与外层表达式，§8.2 却说「普通语句
    不展开 `#expr` 调用，`db twice(5)` 原样输出」，实测 `db align_up(3, 4) * 2`
    报 `AS013`（`function calls are not supported in assembly operands`）——
    三处对不上。**§8.2 是对的**：`#expr` 的求值在宏层，`db`/指令的操作数是
    汇编器表达式，宏层只做名字替换。实测对照：`db align_up(3, 4) * 2` 失败，
    而 `#const padded = align_up(3, 4) * 2` + `db padded` 得 `08`——**语义
    描述没错，是例子写错了层**。改法：§4.2 的例子换成 `#const` 形式并补一句
    「`#expr` 调用只活在宏层表达式里，进数据伪指令要经 `#const`」；§8.2 补
    互链与 `db 3 + 1` 的解释（加法由汇编器算）。`test_lang_asm` 里
    `asm_fail("db foo(1)")` 升级为**断文案**的 `asm_fail_msg`（8657 不变，
    同一位置换断言）。`test_lang_parser` 的 `#const x = align_up(v, 8) * 2`
    与 `test_lang_exec` 的 `#const x = twice(5) + 1` 早已覆盖宏层那一侧，
    不需要新增。
53. **2026-11-21 数据伪指令的 `trunc(...)` 显式截断（TC-092 / ADR-0061）**：
    上一个条目把「越界报 `AS023`、不截断」写进了规范，本步给「我确实只要
    低位」一个**语言级**写法。形式按 funnyddq 的选择定为函数式
    `db trunc(ch)`，否决了前缀词 `db trunc ch`——后者在 `db trunc -1` 处
    无法区分「截断 -1」与「符号减 1」。三条句法：`trunc` 起首、配对的 `)`
    必须是操作数末尾（**必须占满**）、逐操作数独立；要参与运算就写
    `trunc(ch + 1)`，写成 `trunc(ch) + 1` 报 `AS239` 并指向前者。这条
    「必须占满」是整套设计的支点：它让 `trunc` 只是 `asm_data()` 剥的
    一层**操作数外壳**，不进表达式解析器，`db foo(1)` 因此仍报
    `AS013`（回归断言保留）。六条边界：无括号按普通符号（允许同名常量）、
    参数个数、字符串、object 模式需重定位的符号（截断是编译期断言）、
    嵌套合法、`bin` 模式符号照常截断。新码 **`AS239`**（一类三文案），
    码表 438 → **439**、覆盖率 622 → **626/626**。收益的实质不是少打字，
    而是**没有可写错的掩码**——`db ch & 0x7F` 会悄悄改掉最高位并编出
    合法的错数据，`trunc(ch)` 由伪指令宽度决定。`trunc(x)` 与 `x & 0xFF`
    在四种宽度上并列断言同字节。`test_lang_asm` 8629 → **8657**；
    Debug/Release ctest 各 **262/262**；七道门禁全绿。
52. **2026-11-21 数据伪指令的值域口径写进规范（`db` 溢出是错误，不是截断）**：
    起因是外部报告「`%assign ch 'ab'` + `db ch` 的结果和 NASM 不同」。查下来
    **差异只有一处**：`%assign` 把 `'ab'` 折成 `0x6261`（与 NASM 逐位相同），
    之后 `db` 装不下时 Tatum 报 `AS023` 拒收、NASM 给 `byte exceeds bounds`
    警告后截成 `61`。`dw`/`dd`/`dq` 三档与 `0x6261` 逐字节一致；字符串矩阵
    （含 `dw 'abc'` 补零、`dq 'abcdefghi'` 补到 16 字节、`db 1,'ab',3`）
    **22 组全部相同**。这是 Tatum 贯穿全局的口径（FR-72「立即数不做静默
    截断」、`design-insn-tables.md` 两处），不是数据伪指令的孤例，故**行为
    不动**。补的是规范与断言：`syntax` §9.7 新增两条（四种宽度的精确值域
    `-128..255`/`-32768..65535`/`-2147483648..4294967295`/`dq` 不检查、
    越界报 `AS023` 不截断、显式截断写 `& 0xFF`、多字符常量小端打包与
    `PP027` 的去向）；`test_lang_asm` 加 `dd`/`dq` 两端边界、`AS023` 文案
    断言（`value N out of range for <dir>`）与 `db 0x6261 & 0xFF` 正例，
    8588 → **8629**（TC-091 后为 8611，本批 +18）。
51. **2026-11-21 清单统计信息附录（TC-091 / ADR-0060）**：`-l` 的产物在
    符号表与交叉引用之后追加第四节 `; stats (N section(s))`——每段给
    `size`（字节）+ `stmts`/`insns`/`data`（**三列同单位「条」**），末行
    `; total`。口径是这张卡的重点（ADR-0028 当年压掉这项就是因为口径未定）：
    `stmts` 按**展开后**计、与清单行一一对应，`stmts − insns − data` 即布局类
    语句（`section`/`org`/`align`/`global`/`extern`/`type`/`res*`/`bits`/`cpu`
    与纯标签行）；**「指令/数据」在分派点标注**（`LstRec.kind` + `Asm.cur_kind`，
    十二个分支里只有 `encode_insn` 那条是 INSN），不在渲染期比伪指令名；
    `align` 归布局类（写填充字节但不是指令）；`nobits` 段与空段照列，
    无段时仍打全 0 的总计。**否决**「字节恒等式 `bytes=insn+data+pad`」
    （`nobits` 直接破）与「并进 `; section` 头行」（打断逐行对照）。顺带把
    清单哨兵断言从「第 N 行」改成 **按节头定位**（`list_find_section`）——
    这已是清单第三次加节，前两次各废掉一条哨兵。验证：`test_lang_asm`
    8588 → **8611**、`golden_lang_listing` 重生成（diff 只有新增一节）、
    Debug/Release ctest 各 **262/262**。`syntax` §9.7 那句「不含统计信息」
    已改写，手册 md/tex、FR-90、traceability 同步。
50. **2026-11-21 `form→def` 平坦表（TC-090）**：把 TC-089 定位到的
    `def_of_form()` 线性扫描换成派生查表——`InsnIndex` 加 `int32_t *form_def`
    （2462 项，形式 → `INSN_DEFS` 下标），在 `index_build()` 里与边表同一趟
    铺好，`def_of_form()` 退化成一次 load。两处实现取向：**不在
    `def_of_form()` 里调 `index_build()`**（多这一次调用实测让 `known-repeat`
    慢 1–3%）、**保留扫描作为分配失败的回退**。收益全是单形态的：
    `shl rax, 1` **6.10x**、`shl rax, 3` **5.25x**、`nop` **3.72x**、
    `add rax, 1` **3.66x**、`add rax, 0x12345678` 3.09x、`inc rax` 2.26x；
    单 `def` 形态 1.01–1.06x（不动）。四档 **`roundtrip` 2.6→4.7 MB/s
    （+81%）、`random` 1.8→3.4（+89%）**、`prefix-dense` +5%、
    `known-repeat` 0（对照组，本就无扫描）。**组扩展族与单 def 形态的差距
    消失**（改前 4–6 倍，改后同档），说明 §8.4 那条「4 倍」背后只有一个成因。
    语义不变由 `test_lang_disasm` 1602 项（含全量往返）与 Debug/Release 各
    **262/262** 证明。写进 `design-disassembler.md` §8.6。
49. **2026-11-21 拆开候选循环：`def_of_form()` 的线性扫描（TC-089 实验，
    未改代码）**：TC-088 留下「`shl rax, 3` 比 `mov rax, rbx` 慢 4.8 倍，
    钱在 `render_kind4` 的组扩展路径」这条线索，本批先做隔离实验再动代码。
    加临时探针（`TATUM_DISASM_PROBE` + `__rdtsc()` 分段 + `def_of_form`
    扫描步数计数，**提交前已删**）量 9 个单形态：**推翻第三次**——`shl rax, 1`
    （`48 D1 E0`，**没有立即数**、`fmt/条 = 0.00`）与 `shl rax, 3` 一样慢
    （35 万 vs 34 万条/s），渲染只占 127 / 263 周期（3%）。真正的开销是
    **候选循环里每条边一次的全表线性扫描**：`def_of_form()` 用「单条缓存 +
    从 `INSN_DEFS[0]` 顺序扫」，而组扩展族一个桶里 8 条边各属**不同 def**
    （add/or/adc/sbb/and/sub/xor/cmp），缓存条条失效；`INSN_DEFS` 有 1204 条，
    `cmp`/`shl` 靠后就要扫近 1000 步。实测：`mov rax, rbx` 0 步 / 87 周期，
    `inc rax` 1268 步 / 1948 周期，`add rax, 1` 3038 步 / 4508 周期，
    `shl rax, {1,3}` 4986 步 / 7151–7224 周期；**周期/扫描步稳定在
    1.43–1.54**，与形态无关，这就是铁证。走桶步数不是主因（`inc` 走 17 步
    比 `shl` 走 8 步便宜），试渲染次数也不是（`add rax, 1` 与 `mov rax, rbx`
    都是 1 次，循环内非渲染开销差 52 倍）。修法 `D1 查表化`（
    `index_build()` 建 `form→def` 平坦表，约 5 KB）**待立卡**；`加大缓存`
    已否决（桶内 8 个 def 全不同）。写进 `design-disassembler.md` §8.5，
    §8.4 的结论加了修正指向。
48. **2026-11-21 反汇编候选剪枝（TC-088，实验分支）**：TC-087 的四档吞吐
    说不出钱花在哪，本批用**单形态探针**（`bench_disasm.py --shapes`）把它
    拆到「单次渲染」，并**推翻了上一批的归因**：原先写「形式搜索深度是主
    变量」，实测 `add rax, 1` 与 `mov rax, rbx` 的**试渲染次数都是 1**，速度
    却差 4.8 倍 —— 贵的是**「组扩展 + 立即数」的单次渲染**（37.7 万 vs
    179.8 万条/秒），桶长只在 `nop` 那类「一条字节能被 8 个形式争抢」的形态
    上才是主因（每指令 5 次尝试）。据此只落地**一处等价剪枝**：找到 rank=1
    的胜者后跳过后续非 FIXED 候选（`rank < best_rank` 对它们恒假），
    `truncated`/`unrep_len` 只在「无胜者」时被读，两条路径不交叉。收益小
    而真实：四档 **+4%…+20%**（`random` 1.5→1.8 MB/s、`roundtrip` 2.4→2.6），
    最坏形态 1.2–1.4 倍（`nop` 1.38x、`fadd st0,st1` 1.22x、`vaddps` 1.18x）。
    **「形式索引」（按 `ModRM.reg` 拆桶）据此否决**：剪枝后每指令只剩 1 次
    尝试，桶里已无可省的候选，而真正的 4 倍在渲染里。语义不变由
    `test_lang_disasm` 1602 项（含全量往返）与 Debug/Release 各 **262/262**
    双配置全绿证明。改动与文档先在 `exp/disasm-early-exit` 分支做，经确认为
    净收益后**已快进合并进 master**（`51b1446`）。其中「贵的是组扩展 + 立即数」
    这条归因**已被 TC-089 的实验推翻**（见第 49 条）。
47. **2026-11-21 反汇编吞吐量化（TC-087）**：TC-086 顺手量到「64 MB 随机
    字节 45 秒」，但那一档是全随机字节，不能代表典型输入。新增
    `tools/bench/bench_disasm.py`（**不入 CTest**）分四类量：`roundtrip`（自己
    汇编的 80 万行）、`known-repeat`（重复 `endbr64`）、`random`、`prefix-dense`。
    结果（Release，5 次中位）：**2.4 / 6.8 / 1.5 / 12.4 MB/s**。三条判断：
    ①成本是**每条指令**的固定开销——按字节只差 1.6 倍（2.4 vs 1.5），按指令
    只差 1.3 倍（81.5 万 vs 63.3 万条/s），「真实代码」相对「随机垃圾」没有
    数量级优势；②**形式搜索深度**才是主变量——`known-repeat` 178 万条/s，
    是 `roundtrip` 的 2.2 倍，因为 `FIXED` 命中即止、不试候选；③**推翻了
    TC-086 的成因猜测**：随机字节只有 **13.4%** 退化成 `db`，86.6% 都能解成
    合法指令（平均 2.56 字节/条），45 秒是「2600 万条 × 63 万条/s」算出来的，
    不是「逐字节重试」。外推 64 MiB ≈ 41 秒，实测 45 秒，线性无回溯。
    另有一条第 4 类暴露的形态问题：前缀垃圾整段进一个 `db`，16 MB 只出
    **一行**、里面 1600 万个项——快要快，但输出会爆，扫非代码文件要预期到。
    写进 `design-disassembler.md` §8.3；`08-security-privacy.md` §2.1 第 4 条
    的成因已更正。**只给基线不给目标**：无对应 NFR，要优化先立需求。
46. **2026-11-21 压力基线补上了（TC-086 / T-02）**：`08-security-privacy.md`
    §2 的 T-02 从「未做压力基线（峰值内存未测量）」变成有数字。新增
    `tools/bench/bench_memory.py`（**不入 CTest**），峰值取内核维护的
    `PeakWorkingSetSize`——`Popen` 后立刻 `OpenProcess`、`wait()` 再读，
    **不轮询**（轮询会漏掉采样间隔里的峰）。语料直接复用
    `bench_assemble.build_source()`，只为让新数字能与 ADR-0037/0038 的
    159/131/74.3 MB 横向比；实测 20 万行 **74.2 MB**，与 ADR-0038 的 74.3
    对得上，说明尺子没换。四条结论：①峰值随源文本**线性**增长，系数约
    **19 MB per MB 源码**（扣掉 9.7 MB 地板后 200k/800k/1600k 分别是
    19.5/19.3/19.2）；②**超长行不额外放大**（单行 20 MB 文本系数 20.3，
    与普通 20 MB 源码同级）；③**巨量宏展开不是内存风险**——`%rep` 到默认
    上限 100 万次峰值仍只 **9.9 MB**（流式产出），超上限 0.01 秒就以
    `PP068` 退出；④反汇编系数 **2**（64 MB → 137.9 MB）。顺带量到一条
    **与内存无关**的观察：64 MB 全随机字节反汇编要 **45 秒**（约 1.4 MB/s），
    慢在逐字节尝试解码后几乎全是 `UNKNOWN`；反汇编没有性能要求，登记为
    观察项。**边界写死在 §2.1**：这是**已量化**不是**已设上限**——除 §3 三项
    外，文件大小、行数与单行长度都没有上限（与 NASM 一致），面对不可信输入
    的防线仍在外层（ulimit / 容器 / 超时）。
45. **2026-11-21 fuzz 也打反汇编了（TC-085 / ADR-0055 D8）**：上一批 ASan
    复验暴露的缺口——`fuzz_smoke` 只喂汇编源码，`--disasm` 一支从未被 fuzz
    覆盖——不再靠临时脚本糊过去，改成常驻覆盖。做法是**每轮先掷出口**：
    汇编约 2/3（原有三个 combo 不变），反汇编约 1/3（`--disasm-share` 可调，
    门禁用默认值）。反汇编的输入不受「文本要先过词法」的约束，所以直接造
    任意字节，重点是**前缀密度**（`66/67/F2/F3/REX/C4/C5/62`）——越界与截断
    最容易藏在那里，纯随机字节约第一个字节就 `UNKNOWN`；长度含 **0**
    （空文件早退），并周期性把输入指向**不存在的路径**打 `read_all` 失败那条
    早退。**关键取舍是不另注册一个 `fuzz_disasm_smoke`**：判据复制两份迟早
    漂移，而加一个 mode 让两条出口共用同一份 `check_result()`，ASan 长跑也
    自动带上反汇编。顺带把确定性口径收紧为「同一 seed + **同一版脚本**」
    （新增出口会换 PRNG 消费顺序）。代价写进 ADR：120 轮短跑里汇编覆盖从
    120 降到约 78 轮，单方向密度下降，靠 ASan 长跑补回来。
    验证：`--self-test` 8/8；常规树 120 轮 `assemble=78 disasm=42`；
    单出口各 200 轮（`--disasm-share 1.0` / `0`）全过；ASan 树 3000 轮
    **`assemble=1970 disasm=1030`、零发现**（133.5 秒）。CTest 总数仍 **262**。

44. **2026-11-21 ASan 树 + fuzz 复验：诊断体系改动零发现**：TC-082…084 碰的
    全是内存所有权与生命周期（`diag.c` 的 32 个计数槽按值嵌进 `Diag`、
    `dbg.c` 的进程级 `g_diag`、`tatum_run_*` 的 `finish_diag`、
    `disasm_run_file` 的新签名与三处 `show_suppressed` 早退），因此按
    ADR-0055 在 `build-asan/` 上复验：fuzz 短跑之外**手动长跑 3000 轮
    零发现**（134.7 秒），并额外把 **ASan 树的全量 ctest 跑通 262/262**
    （55 秒——实测并非 D6 预设的「慢一个数量级」，C 单测在 ASan 下仍然秒级，
    D6 的「不跑全套」可按实测收窄，但本批不改 ADR）。
    **补上一个覆盖缺口**（已由 TC-085 收口为常驻覆盖，见上条）：`fuzz_smoke` 只喂汇编源码走前端，`--disasm`
    一支**完全没被 fuzz 覆盖**，而这一轮的改动恰恰都在那里；临时脚本
    （不入库）按「随机字节 + 三个位宽 + 抑制组合 + 三种早退（不存在 /
    空文件 / 正常）」打了 1200 轮，同样零发现。教训是
    **「ASan 全绿」只说明被跑到的那部分干净**——判据要先看 fuzz 到底喂了
    哪条路径。已知边界：Windows 版 ASan **不做泄漏检测**（无 LSan），
    所以「零发现」不含内存泄漏。

43. **2026-11-21 抑制的自查通道（TC-084 / ADR-0059）**：复审 ADR-0057 §6 的
    两个触发条件，结论一个「不做」一个「做小」。**按文件抑制维持不做**——
    补上的关键事实是 Tatum 一次只编一个输入文件，`--suppress` 本来就是单文件
    粒度，加路径 glob 只会引入「相对谁/大小写/`-` 怎么算」一类新 bug；
    **`--show-suppressed` 落地为末尾一条统计**：
    `tatum: note[CL020]: suppressed 15 diagnostics: AS014 x3, PP072 x12`。
    四个口径值得记：① 被抑制的诊断**仍然完全丢弃**（不推翻 D4 的「丢弃而非
    降级」），新增的只是计数；② 计数按**实际命中的码**而不是用户写的规格
    ——写 `--suppress PP` 要看到 `PP071 x3, PP072 x12`，报 `PP x15` 等于把
    输入复述一遍；③ 汇总行**绕过抑制表**直接走 sink，否则 `--suppress CL`
    会把自查本身关掉，形成「为什么看不见统计」与「为什么看不见诊断」的死结；
    ④ 只做 CLI 开关，不进配置与环境变量——抑制要持久化才需要三来源，自查是
    临时手段，长期开着只是噪音。实现上计数槽**按值嵌进 `Diag`** 不动态分配
    （它有栈上实例与文件级实例），上限 32 个不同码 + 溢出标记；批处理与
    `--disasm` 两条出口都得在**解绑 `Diag` 之前**出统计。码表 437 → **438**，
    `test_diag` 124 → **124** 检查项，CTest 260 → **262**。

42. **2026-11-21 交互前端也进了诊断体系（TC-083 / ADR-0058 D6/D8）**：
    `tatum-dbg` 的 21 处工具级裸 `fprintf` 收进码表，按语义拆成
    `DB001`–`DB008`，渲染成 `tatum-dbg: error[DB00x]: …`。拆码依据是
    「码绑语义不绑调用点」：`U`/`D` 的地址非法、`O` 的起点非法、`B` 的位宽
    非法都是「你给的参数不对」，合成一个 `DB004`；而「参数合法但地址越界」
    与「写文件失败」处置不同，必须分开成 `DB005`/`DB006`。两个落地要点：
    ① `dbg_sink` 加「没有源位置」分支（`file == NULL && line == 0`）——
    不这么分，`-b 12` 会渲染成 `<dbg>:1:`，看着像「第 1 条语句错了」；
    ② `main()` 顶部就 `diag_init` + `diag_bind`，否则 `parse_args` 阶段的
    5 处错误会落到默认 sink 上渲染成 `tatum: error[DB007]:`，同一进程两种
    前缀。交互会话**不设错误上限**（`diag_init` 默认就是 0）：连打 21 条
    错命令被「too many errors」闸住是批处理的规矩，不该管交互；退出码也
    仍由「会话正常结束 0 / 启动参数错 2」决定，诊断不参与。
    **门禁第 7 条至此接入**（裸 stderr 只允许出现在 `*_sink` 函数体内，
    按花括号配平 + 函数名后缀判定，不用文件白名单）——`dbg.c` 只剩
    `dbg_sink` 的 3 处、`disasm_cmd.c` 只剩 `disasm_sink` 的 3 处。
    码表 429 → **437**、覆盖率 601 → **622/622**（新增 21 个调用点）；
    `unit_dbg` 27 → **30** 项（补工具级码、启动参数码、写文件失败三组）。
    至此 ADR-0056 D2 的「无码输出路径已删除」在**两个前端**上都成立。

41. **2026-11-21 反汇编长出自己的诊断（TC-082 / ADR-0058）**：`DS` 前缀从
    「零码」变成五条。核心是承认**「永不失败」不等于「不说话」**：引擎只在
    `LangDisasmInsn` 上加一个 `reason`（`UNKNOWN`/`TRUNCATED`/`PREFIX_ONLY`/
    `UNENCODABLE`），返回长度与 `known` 语义一字不动，连 `diag.h` 都不
    include；报不报、报几条、怎么渲染全在出口层。推动这件事的是一段实测：
    `90 66 8E C0 D6 66 67` 里 `66 8E` 认不出后只吃掉 2 字节就重新同步，把
    后面的数据解成一条不存在的 `rcl dh, 0x66`，而 stderr 一个字都没有。
    四个取舍：① 坐标是**输入文件 + 字节偏移**（`s.bin:+0x1A:`），由
    `disasm_cmd.c` 自己的 `disasm_sink` 渲染——INV-06 不用开例外，也不必动
    公共的 `TatumDiagSink` 签名；② **默认开、按类只报首条 + 末尾一行汇总**
    （1 KB 随机字节实测 19 条 db，逐条报会把清单挤走）；③ 被 `--suppress`
    掉的类**不进汇总**，判据是 `diag_warning_count()` 的增量而不是调用次数
    ——被抑制的诊断在 `report()` 里就被丢弃，只看计数器会把「以为报了」当成
    报过；④ `--disasm` **开始读配置文件**（用户口径：配置错就报错终止），
    推翻「不读配置」的旧契约，换来三个抑制来源与批处理一致。实现上踩到两处
    值得记：`B8 01 00` 的截断发生在 `render_form()` 内部而不是 `goto trunc`，
    原先被报成「没有形式匹配 0xB8」，于是给 `Ctx` 加 `oob` 在读取失败处留痕；
    `run_case.cmake` 丢弃 stderr 且强制 rc==0，`--disasm` 又不接受 `-o`，因此
    新写 `run_disasm.cmake`——先用 `db` 源汇编出 flat binary 再反汇编（不往
    git 里塞二进制，`.gitattributes` 是 `* text=auto eol=lf`）。顺带发现
    `gen_diag_codes.py` 的 `strip_comments` 丢掉块注释里的换行，导致门禁报的
    行号整体偏小，一并修正。还有一处落地时才暴露的坑：`line == 0` 在 `diag`
    的公共语义里是「无行号」，而偏移 0 是合法坐标（`8C 00` 这种「第一个字节
    就写不出」的输入最常见），按 `line > 0` 判会让它永远丢坐标——改用 `-1`
    表示空位置，汇总行故意传 `-1`（它是整份输入的统计，不是某个字节的坐标）。
    码表 424 → **429**、覆盖率 **601/601**；`test_lang_disasm` 1572 →
    **1602**；新增 7 个 golden（默认 / 整前缀抑制 / 按码抑制 / 干净输入 /
    截断+不可表达 / 配置抑制 / 坏配置退 2），CTest 253 → **260**。
    裸 stderr 的扫描与门禁第 7 条已就位但**暂未接入**（否则本提交上 `dbg.c`
    的 21 处还未打码，仓库是红的），留到 TC-083 一起生效。

40. **2026-11-21 按码抑制诊断（TC-081 / ADR-0057）**：ADR-0056 §6 条件 3
    达成。`warning`/`note` 可按码（`AS014`）或前缀（`PP`）关闭，三来源取
    **并集**：`TATUM_SUPPRESS` 环境变量 → 配置项 `"suppress"` → `--suppress`。
    四个契约点：① `error` **不可抑制**，写了直接 `CL017` 退 2——保住
    「error 即退出码 1」不被绕过；② 抑制是**原地丢弃**（不输出、不计数、
    不触发回溯钩子），`Diag.suppressed` 单独计数；③ 只做并集、不做减法
    （无 `--unsuppress`），要绕开配置用 `--no-config`；④ 生效表在
    `--show-config actual` 回显，默认运行静默。实现上两个坑值得记：
    (a) C 侧要判「码是不是 error」，而 `.def` 是纯数据（C 不 include），
    于是新增生成物 `src/diag_codes_table.h`（码 → 级别），`diag_codes_check`
    加第 6 条校验；(b) 校验函数必须放 `diag_suppress.h` 的 `static inline`
    ——`test_config` 刻意不链核心库（只编 `config.c`），放 `diag.c` 会引出
    LNK2019。新增码 `CL017`/`CL018`/`CL019`，码表 421 → **424**，覆盖率
    **592/592**（新增 6 个调用点）。四个 golden 用例（抑制生效 / 对照组 /
    环境变量 / error 被拒）+ `test_diag` 86 → **100**、`test_config` **300**。
    另清掉 `src/cli.c` 里 TC-077 折行脚本留下的 **42 处 `;;`**。验证：
    Debug/Release 各 **253/253**；`diag_codes --check` `OK 424 / 592`；
    `--self-test` 7/7。

39. **2026-11-21 诊断码收紧 D2：码从「可选」变「必需」（TC-080 / ADR-0056
    0.2）**：TC-079 打到 586/586 后按 §6 条件 1 复审，把「可选契约」改成
    「必需契约」——删除 `diag_error`/`diag_warn`/`diag_note` 与三个 `_at`
    旧接口，`default_sink` 的无码分支一并删掉，渲染从 8 条收敛到 4 条。
    三处判断值得留档：① 唯一残留的无码诊断 `too many errors (limit N),
    stopping` 归 **`CL016`** 而**不新立 `DG` 前缀**——它由 `--max-errors`
    触发，属选项生效导致的截断，为一个终止说明新增第 12 个前缀成本高于收益；
    ② `CL014`（内部错误）兼作**兜底码**，`report()` 入口 `if (!code)` 即赋它，
    静态门禁抓漏网、运行时兜底不静默；③ 覆盖率从「展示指标」升级为**硬门禁**
    （`validate_coverage`，生成模式也判红），`--self-test` 5 → 6 项。
    同步收紧 `run_fail.cmake` 的 `EXPECT_ERRORS` 正则——只认带码形态，于是
    正则本身成了「无码回归」的探测点。码表 420 → **421**，`test_diag` 83 →
    **86**（新增 `code == NULL` 计数断言与 `CL016` 断言）。验证：Debug/Release
    各 **249/249**；`diag_codes --check` `OK 421 个码 / 586/586`；`--self-test`
    6/6。

38. **2026-11-21 诊断码推进第七批：`AS` 清零，覆盖率到 100%（TC-079 /
    ADR-0056）**：`lang_asm.c` 编码发射侧的 **105 处**收口，全仓 **586/586
    （100%）**。76 种文案里 73 个新码 `AS166`–`AS238`，另 3 处与 TC-078 的文案
    一字不差、按 D8 复用（`AS096` 8 位立即数、`AS120` 尺寸不匹配、`AS023` 值
    越界）。两处需要留档：① `enc_desc_rm` 有一处 `diag_error` 的格式串是三元
    表达式（`16-, 32- or 64-bit` 与 `16-bit` 两种文案同一个调用），拆码要改
    代码结构，本批按一个码覆盖两种；② `lang_asm_assemble` 的
    `branch relaxation did not converge` 是唯一无位置参数的调用，走
    `diag_error_c`（无 col）。**顺带修掉一个自己造的格式 bug**：折行脚本把
    缩进写了两遍，导致 21 处调用（含 TC-078 已提交的 12 处）多缩进一倍——只影响
    排版不影响语义，已在同一批修平。验证：Debug/Release 各 **249/249**；
    `diag_codes --check` `OK 420 个码 / 586/586`；`--self-test` 5/5。

37. **2026-11-21 诊断码推进第六批：`AS` 解析侧 192 处（TC-078 / ADR-0056）**：
    `src/lang_asm.c` 的 297 处按函数族一刀两断——本批收掉解析、语句与指示字、
    求值、匹配报错侧的 **192 处**，归 **165 个 `AS` 码**（`AS001`–`AS165`）；
    编码发射侧 105 处留给 TC-079。码表 182 → **347**，覆盖率 289/586（49.3%）
    → **481/586（82.1%）**。三处判据值得留档：① 192 处压在 **170 种文案**上，
    按 D8「宁可先拆细」默认 **1:1**，只在五处合并（COFF win64/win32 与 Mach-O
    的「无 8/16 位重定位」三合一、两组寄存器类报错的 ` or a memory operand`
    尾缀、`unknown section attribute` 的带名/不带名两种写法）；②
    `report_operand_class` 的 25 个分支**不合并**——它们是 D8 点名的「文案相似
    但修复动作不同」；③ 接口名是 `diag_error_c_at`（码在前、位置在后）而不是
    `diag_error_at_c`，第一版填错——`gen_diag_codes` 的分母从 586 掉到 394
    才暴露（它的 `TOTAL_CALL` 只认 `_c_at`），比编译器更早报出来。验证：
    Debug/Release 各 **249/249**；`diag_codes --check`
    `OK 347 个码 / 481/586`；`--self-test` 5/5。

36. **2026-11-21 诊断码推进第五批：`PP` 清零，覆盖率跨过半程（TC-077 /
    ADR-0056）**：预处理器 `src/preproc.c` 的 **109 处**一次收口——其中 94 处
    归 74 个 `PP` 码（条件编译 / 宏定义 / 宏调用 / `%local` / 上下文栈 / 包含 /
    字符串 / `%rep` / 派发 / 用户诊断 / 回溯附注），另 15 处落在驱动层，复用
    `IO002`/`IO003`/`IO004`/`CL002`/`CL007`/`CL010` 并新增 `IO006`（打不开
    输入文件）与 `IO007`（建不了临时文件）。码表 106 → **182**，覆盖率
    180/586（30.7%）→ **289/586（49.3%）**；未打码前缀只剩 `AS`（297）、
    `DS`、`DB`。两处需要留档的判断：① `%error`/`%warning` 是脚本自己发的
    消息，也给码（`PP071`/`PP072`），让 CI 能区分「脚本主动报」与「Tatum
    发现」；② `test_fail_location` 的正则从 `error: ` 改成钉住 `error[PP070]`，
    位置、码、消息三处任一回退都会红——这是本批唯一被改动语义的既有断言。
    验证：Debug/Release 各 **249/249**；`diag_codes --check`
    `OK 182 个码 / 289/586`；`--self-test` 5/5。

35. **2026-11-21 诊断码推进第四批：`SY`/`OB` 清零（TC-076 / ADR-0056）**：
    两个小前缀一次收口——`lang_symbol.c` 2 处（`SY001` 重复符号 / `SY002` 前
    一次定义位置的附注，**级别不同不能并码**）、`lang_obj.c` 5 处（`OB001`
    被 ELF32/COFF/Mach-O 三个 writer 复用、`OB002` 重定位偏移越界、`OB003`
    Mach-O 节名超长），并顺带收掉 `lang_run.c` 剩下的 3 处（`IO005` 读取
    输入失败、`CL006` 复用互斥那一条、`--dependencies` 之于 lang 复用
    `CL007`——它和 CLI 侧那条是同一句话、同一含义，D8 不许另立码）。码表
    100 → **106**，覆盖率 170/586（29.0%）→ **180/586（30.7%）**；未打码
    前缀只剩 `PP`/`AS`/`DS`/`DB`。验证：Debug/Release 各 **249/249**；
    `diag_codes --check` `OK 106 个码 / 180/586`；`--self-test` 5/5。

34. **2026-11-21 诊断码推进第三批：三个格式化辅助出口（TC-075 / ADR-0056）**：
    收掉 TC-074 明确留给下一批的结构性改动——`lang_parser.c` 的 `fail()`、
    `lang_exec.c` 的 `exec_fail()`、`expr.c` 的 `perr()` 三处集中式出口。做法
    是给出口加 `const char *code` 参数（摆在格式串之前）、出口内部转
    `diag_error_c(_at)`，**90 个调用点逐一给码**（31 / 52 / 7），不留
    `code == NULL` 的无码分支。码表 41 → **100** 条（`PA004`–`PA023`、
    `EX016`–`EX054`；`EX012`/`EX013` 改为两侧共用），`PA`/`EX` 两个前缀至此
    **无未打码点**。**本批同时修正了覆盖率口径**：`gen_diag_codes.py` 原先只
    数 `diag_*` 调用，这 90 个握着码字面量却调辅助出口的点压根不在分母里
    （496 只含三个出口内部那 3 处），不改口径会让这批看起来只涨 3；现在按
    「形参含 `const char *code` 且函数体出现 `diag_*_c` 的静态函数」自动识别
    出口并计入，分母 496 → **586**，覆盖率 77/496 → **170/586（29.0%）**。
    红阶段证据是用签名变更让 MSVC 以 C2198 把 90 个调用点全部点名，再按
    「归一化文案 → 码」的一次性脚本填码（不按行号，行号在改签名后已漂移）。
    验证：Debug/Release 各 **249/249**；`gen_diag_codes --check` `OK 100 个码 /
    170/586`，`--self-test` 5/5。

33. **2026-11-21 诊断码推进第二批：`LX`/`PA`/`EX`（TC-074 / ADR-0056）**：
    在既有机制下把三个前缀的直接调用点全部打码——`LX` 9 处 → 4 个码、
    `PA` 4 处 → 3 个码、`EX` 18 处 → 15 个码，码表 19 → **41** 条，覆盖率
    49/496（9.9%）→ **77/496（15.5%）**。行为零变化：除诊断行多出 `[码]`
    外，文案、级别、退出码一字未动。**唯一连带改动是词法差分测试**：
    `tests/lexer_diff/diff_lexer_dfa.py` 的 `C_ERR_RE` 原本要求 `error: `
    后直接跟消息，打码后会把整条诊断判成「格式不符」；改为兼容
    `error[LX003]: ` 并把 `[码]` 剥掉再与 JS 演示器比对，差分口径不变
    （100 条语料仍逐字节一致）。**未打码的边界**：`lang_parser.c` 的
    `fail()`、`lang_exec.c` 的 `exec_fail()`、`expr.c` 的 `perr()` 三个
    格式化辅助出口共承载 93 个调用点，给它们加码需要改全部调用者，留给
    下一批。验证：Debug/Release 各 **249/249**；`lexer_dfa_diff` Passed。

32. **2026-11-21 诊断分级与稳定错误码（TC-073 / ADR-0056）**：把诊断从
    「格式稳定的散文」变成可机器匹配的契约。码空间为 `<两字母阶段前缀><三位
    序号>`（`CL`/`IO`/`LX`/`PA`/`EX`/`PP`/`AS`/`SY`/`OB`/`DS`/`DB`），渲染为
    `error[CL005]: 消息`；码是**可选契约**——未打码的 387 个调用点输出格式
    一字不变，因此可分批推进而不破任何 Golden。分级上升为公共常量
    `TATUM_DIAG_NOTE/WARNING/ERROR`（值仍为 `-1/0/1`），`TatumDiagSink` 增加
    `code` 参数（`NULL` = 未打码）。本批把 `src/cli.c` 的 **43 处裸
    `fprintf(stderr, "tatum: …")`** 与 `outfile.c` 的 6 处、`diag_oom` 全部收进
    诊断系统：用法错误输出 `tatum: error[CL008]: no input file`，配置文件
    错误去掉手工拼的 `tatum: ` 前缀、改为 `config.jsonc:3: error[CL013]: …`
    （与源文件诊断同属「文件里的问题」）；退出码契约零变化（`0/1/2`）。
    码表单一数据源 `src/diag_codes.def`（19 个码：CL001–CL015、IO001–IO004），
    生成 `docs/diagnostics.md`，新门禁 `diag_codes_check` 校验格式/唯一性/
    无空洞/无僵尸码/同码一级/文档同步。`run_fail.cmake` 的 `EXPECT_ERRORS`
    正则放宽为兼容带码与不带码两种形态。验证：Debug/Release 各
    **249/249**（246 → 249，新增 `golden_cli_no_input_code`、
    `golden_cli_config_error_code`、`diag_codes_check`）；`--self-test` 5/5；
    覆盖率 **49/496（9.9%）**，其余 9 个前缀按批推进。

31. **2026-11-21 内存安全验证立项：ASan 构建 + 变异 fuzz 冒烟（TC-072 / ADR-0055）**：
    补掉 `08-security-privacy.md` §2 T-01 这条被写成「立项前不得声称内存安全
    已验证」的硬缺口。三件实测决定了落法：① MSVC `/fsanitize=address` 可用，
    运行时是**动态 DLL**（`clang_rt.asan{,_dbg}_dynamic-x86_64.dll`），缺了它
    进程以 **127 无输出**退出；② **ASan 与本机静态 CRT（`/MT`）可以共存**——
    探针在 `MultiThreaded` 下编译、链接、运行并正确报出 `heap-buffer-overflow`，
    推翻了「MSVC ASan 必须 `/MD`」的常见说法，因此发布构建的 CRT 策略不动；
    ③ 本机无 clang，故 UBSan 与 libFuzzer 明确不纳入。落法：新增 CMake 选项
    `TATUM_SANITIZE=OFF|address`（`/fsanitize=address /Zi /Oy-` +
    `/INCREMENTAL:NO /DEBUG`，后者是 Release 下 LNK4302 的正解），独立构建树
    `build-asan/`（已进 `.gitignore`），ASan 运行时目录由 `tests/CMakeLists.txt`
    注入 CTest 的 `PATH`；新增 CTest `fuzz_smoke`（`tests/fuzz/fuzz_smoke.py`，
    4 个种子 × 确定性变异 × 轮换前端与输出格式，只判「退出码 ∈ {0,1,2} /
    无 sanitizer 报告 / 不超时」）。判据自检 `--self-test` 8/8 通过。
    验证：常规树 2000 轮 28.2s 全过、ASan Debug 树 3000 轮 139.9s 全过
    （零发现）、ASan Release 树 200 轮全过；CTest **245 → 246**。

30. **2026-11-20 通用寄存器类型词的宽度冲突文案订正（TC-071）**：
    `err_width` 早先清一色填 `E_VEC`，宽度冲突落到 default 分支，把
    `imul eax, al`、`movsx eax, eax`、`popcnt ax, eax` 这类纯整数指令报成
    「operand 2 … must be a xmm register」——它们的第二个操作数根本不允许
    向量寄存器。根因两层：**12 个词**的诊断列是 `E_VEC`（`r8`/`r16` 连
    `err_kind` 也是），且 `MATCH_WIDTH` 分支另有一份只认 GPR/GPR_RANGE/KREG
    的 switch，其余类别一律落到 default。只改数据无效（实测：改完重编译文案
    一字未变）。落法是把那段 switch 抽成 `report_operand_class()`，两列诊断
    类别（`err_kind` / `err_width`）共用一份文案，宽度冲突额外传
    `want_vw`/`reg_only`（于是宽度路径不再拖「或是一个内存操作数」，
    `setz ax` 文案与 TC-069 一致）。编码零变化：类型词 84 / 形式
    2462 / 助记符 1204 不变，全量往返 `ok` 2719 / `bad` 5 不变，
    `test_lang_asm` 8564 → **8588**。

29. **2026-11-20 反汇编为长立即数补 `strict`，往返残余 12 → 5（TC-070 / ADR-0054 D8）**：
    §8.1 原先记作「立即数择优 7 条」的一格其实是两类混记——**真·择优 3 条**
    （`add rax, 5` 的 `48 05 05 00 00 00`、`push 0x21` 的 `68 …`、`imul rax, rax, 5`
    的 `48 69 C0 …`：反汇编解成同一段文本后，重编会被汇编器择优改短成
    `83`/`6A`/`6B`）与**符号立即数 4 条**（`add rax, sym`，符号名不在字节里）。
    判据：立即数字节数 > 1、值在 `int8`、同助记符存在操作数兼容的 `ibs`
    形式——第三条由生成器算成 `InsnForm.imm_short`，运行期只判前两条。
    满足时输出 `strict dword`，汇编器留在原宽度上。**`mov eax, 5` 一类不标**
    （`C6 /0 ib` 只收 `gprm8`），否则反汇编文本会被 `strict` 淹没。全量往返
    `ok` 2712 → **2719**、`bad` 12 → **5**（剩 `rip-rel` 4 + cpu 门控 1，均为
    真边界）；`test_lang_disasm` 1524 → **1572**。

28. **2026-11-20 宽度唯一的内存操作数放开显式标注（TC-069 / ADR-0054 D7）**：
    D7 定了「真多解必须报错、宽度唯一不强制标注」，此前只停在口径上。
    黑盒枚举全部 1204 个助记符（`mn [rax]` + 四种宽度前缀），得到 **34 个
    宽度唯一**（30 条 `setcc` 的 m8、`fldcw`/`fnstcw`/`fnstsw`/`fstsw` 的
    m16）与 **29 个真多解**（`inc`/`dec`/`neg`/`not`/`imul`/`mul`/`div`/
    `idiv` 的 b/w/d/q，x87 数值形式的 d/q，`fi*` 的 w/d）。落法是**新增
    类型词 `r8/m8`**（只给 `setcc`）而不是改 `gprm8`——后者被真多解那 8 条
    共用，改它会让 `inc [rax]` 静默取 8 位（BUG-023 同类）；x87 四条把
    `m16!` 改 `m16`（`X87_MEM_TYPES` 白名单同步放行）。`fnstsw [rax]` 原先
    报「must be 'ax'」（`ax` 形式抢走诊断），放开后消失。反汇编零改动，
    仍输出显式宽度。类型词 83 → **84**，形式/助记符不变，`test_lang_asm`
    8546 → **8564**、`test_lang_disasm` 1512 → **1524**。

27. **2026-11-20 `8C` 的内存形式收回 `m16`（TC-068 / BUG-023）**：TC-067 给
    `8C` 补的 `r32/m32`、`r64/m64` 等于声明「内存写 4/8 字节」，接受
    `mov dword/qword [rax], es` 却不生效。硬件探针（`ml64` 发原始字节 + C 侧
    填 `0xFF` 读回）证明三种前缀**都只写 2 字节**，`66`/`REX.W` 只改寄存器
    侧位宽——即 AMD APM 的 `r32/m16`/`r64/m16` 记法，与 `8E` 侧同构。数据行
    改为两行 `m16`，显式 `dword`/`qword` 内存标注报错；寄存器目的三条字节
    零变化。解码侧 `8C 00`/`48 8C 00` 成为「汇编不出」的编码，整条退 `db`
    （判据「`/s` + 内存目的 + 类型词两侧宽度不等」，不特判助记符）。顺带把
    宽度冲突诊断提到末位类型失配之前（`mov dword [rax], es` 原先报「操作数 2
    必须是通用寄存器」）。形式数 / 类型词数不变（2462 / 83），`test_lang_asm`
    8530 → **8546**、`test_lang_disasm` 1494（两条 db 用例跳过往返三连断言），
    全量往返 2704 / 12 零回退。
    同时撤回 ADR-0054 0.3 的「同一 iced 码 = 等价」判据（`8B C3` 与 `89 D8`
    本就是两条不同 iced 码），把取证层级写死为**硬件 > 手册 > 参考实现 > 解码器**。

26. **2026-11-20 段寄存器传送的 32/64 位形式（TC-067 / ADR-0018 D3/D4）**：
    TC-018 当时只修「`8C` 在 `bits 64` 下漏 `66`」这条**静默错码**，
    `mov eax, es` / `mov rax, es` / `mov dword [rax], es` / `mov qword [rax], es`
    与 `8E` 侧的 32/64 位源操作数是**报错**（没有形式可匹配），被推迟。
    本批补齐：数据表加四行（`r32/m32,sreg`、`r64/m64,sreg`、`sreg,r32/m16`、
    `sreg,r64/m16`）+ 生成器加一个类型词 `r64/m16` + C 侧一处宽度推导。
    核心判据是**两个方向不对称**——`8C` 的写出宽度**就是**操作数尺寸
    （`8C C0` / `48 8C C0` / `8C 00` / `48 8C 00`），`8E` 只取源的低 16 位、
    位宽**不改变编码**（`mov es, eax` 与 `mov es, rax` 都是 `8E C0`，后者配
    `D64` 抑制 `REX.W`）。C 侧把 `OPK_SREG` 的共享宽度从「强制 2」改成
    「**回填不覆盖**」，并在 `emit_gpr_form` 里按 rm 侧类型词宽度重定
    `width`（判据是「ModRM.reg 侧是段寄存器」，不做助记符特判）。
    连带修掉解码侧两处（`assemble(disasm(x)) == x` 逮到）：`0x66` 与 64 位
    操作数**互斥**、摘掉 `66` 后不与 `N66` 形式假匹配——`66 8E C0` 现在退
    成 `db 0x66, 0x8E`。类型词 82 → **83**、形式 2458 → **2462**、助记符
    1204 不变，`test_lang_asm` 8525 → **8530**、`test_lang_disasm`
    1455 → **1500**，全量往返 2692 → **2701**（残余仍 12 条表达力边界）。

25. **2026-11-20 反汇编器传统映射的缺陷清口（TC-066 / ADR-0053 D3）**：EVEX
    收口后对 `test_lang_asm` 的 3116 条源码做全量往返，4622 条语句里 **133 条
    不一致**——此前一直记作「残余只剩已知非缺陷」，逐条定性后发现 **131 条是
    真缺陷**，全部落在传统映射（TC-063 首批），分十二组：累加器短形式的固定
    寄存器不参与 `form_width()`（`05 2C 01 00 00` 解成 `add ax`）、`REX.W` 没
    参与形式匹配（`popcnt`/`movbe`/`cmpxchg16b`/`xsave64`/`movq xmm,r64` 全
    解成 32 位）、`F2`/`F3` 的双重身份（`pause` 解成 `rep nop`、`crc32` 解成
    `movbe`）、段寄存器的 push/pop 没渲染操作数、64 位缺省操作数尺寸（`41 50`
    解成 `push r8d`）、固定源宽度词取错（`movzx rax, qword`）、`n1` 立即数整条
    退成 `db`（`48 D1 E0`）、x87 WAIT 变体名字反了、`lfs` 的 `REX.W` 应判非法、
    `pextrb` 写 `dword`、`66 9C`/`66 90`、以及 `cr`/`dr`/`sreg` 操作数根本没有
    渲染分支（`mov rax, cr0` 整族 `db`）。关键口径：**`REX.W` 是形式的一部分**
    （传统 SSE 没有 `WIG`，`f->w` 必须严格比）、**`FIXED` 行不接受未内嵌的前缀**
    （`pause` 的 `F3` 写在模式里）、**强制前缀按出现顺序比**（`F3+66` 与 `66+F2`
    是两条不同指令）、**`OPF_NO_SHARE`（`rm16s`）不参与形式宽度**（`lar` 的宽度
    由目的给）。修完剩 **12 条**，全部属文本表达力边界（立即数择优 7、`rip-rel` 4、
    cpu 门控 1，登记在 `design-disassembler.md` §8.1）。同批纠正扫描口径：旧脚本
    按单空格切字节字段，长于 8 字节的指令会被截断（`vgatherdps` 被误判），新脚本
    合并清单续行、按「≤8 字节一组」切分，并**拒绝用 `db` 分解凑回字节**（那等于
    「没认出来」，32 位模式下会把 EVEX 的失败藏起来）。`test_lang_disasm`
    1019 → **1455** 项断言。

24. **2026-11-20 反汇编器第二批之二：EVEX（TC-065 / ADR-0053 D7）**：`62` 的四
    字节前缀解出 `mm`/`pp`/`W`/`LL`/`vvvv`/`aaa`/`z`/`b`/`V'` 与四个补码位，
    第五位接进 `decode_modrm()`（`reg` 的 bit4 来自 `R̄'`，寄存器直连 rm 的
    bit4 来自 `X̄`，VSIB 变址的 bit4 来自 `V'`）。`render_reg` 加 `zmm`（cls 10），
    扩展寄存器门控放行 8–31 号。`disp8_scale` 在 `decode_modrm()` **之前**设
    （元组 `T4`…`T64` 直接是字节数、`255` 是 `.TFV` = `16 << LL`）。装饰符按
    编码器的接受面渲染：`{kN}`/`{z}` 挂目的、`{1toN}` 挂内存、`{rn-sae}`..`{rz-sae}`
    与 `{sae}` 挂被舍入的操作数。六处踩坑：`LL = 11` 是舍入码 `rz` 而不是非法
    长度（判据只能挪到解出 rm 之后）；保留值要按**取反后**的低 4 位判（编码器
    对 `role 0` 传 `vvvv = 0`，存进去是 `0xF`）；`{1toN}` 的 `N` 得取数据行的
    `BC<N>`（半宽转换 `zmm, m32bcst` 是 `{1to8}`，按宽度比算得 16）；`.TFV`
    按 255 字节放大整个位移就飞了；`vzx`/`mvzx`/`zmm` 的 flags 是 **64**
    不是 1，只判 `& 1` 会掉进 gpr 分支；`/s` 的组号校验要带 `!f->store`。
    另发现**寄存器形式与内存形式同编码**（`vpmovdb xmm,zmm` 与 `m128,zmm`）
    必须按描述符裁决，否则元组取 0、位移少乘 16——顺带修好了 VEX 侧
    `vmovss xmm1, [rax]` 解成三操作数。`test_lang_disasm` 737 → **1019**
    项断言；全量往返成功数 1494 → **2574**，`62` 开头只剩 1 条不可往返
    （cpu 门控导致的编码二义，见 `design-disassembler.md` §8）。**P12 收口**。

23. **2026-11-20 反汇编器第二批之一：VEX（TC-064 / ADR-0053 D7）**：`C5` 两
    字节与 `C4` 三字节前缀在操作码阶段解析（不再落进「未知操作码」），解出
    `map`/`pp`/`W`/`L`/`vvvv` 与 `R̄X̄B̄` 后按 `(class=1, map, opc)` 取候选。
    `vvvv` 是按位取反存的，解码再取反一次；`R̄X̄B̄W` 合成一个「假 REX」塞回
    `Ctx.rex`，让既有的 `rex_w/rex_r/rex_x/rex_b` 在 VEX 上照样成立。操作数
    位置不再固定「第一个是 reg、最后一个是 rm」，而按 `role` 反推：NDS 的
    `vvvv` 是第二源、NDD 的是目的（`reg` 退化成固定组号、不入文本）、NDS3 的
    是第三源且 `rm` 前移一位、`/s` 是目的落在 `rm`。四处踩坑：`/s` 的 `ext`
    也是 0，组号校验必须排在 store 判定之后（否则 `vmovss m32, xmm` 被挡）；
    `vx` 一类类型词的 `reg_w` 是 0，宽度得由 `VEX.L` 给（0/1 → xmm/ymm，
    否则 `vaddps ymm1` 一律渲染成 xmm1）；**`W` 必须与形式严格相等**——
    计划里漏了这条，实测会把 `vpermq`（仅 W1）与 `vpshufb`（仅 W0）两向
    错认，补上后全量扫描的成功数从 1355 抬到 1494；16 位模式 `C5`/`C4` 仍
    是 `LDS`/`LES`、32 位模式要次字节高两位为 `11` 才是 VEX（Intel SDM）。
    `test_lang_disasm` 522 → **737** 项断言（VEX 28 条用例 + 2 段整段往返）；
    `test_lang_asm` 的 3116 条源码全量往返：成功 959 → **1494**，非 EVEX 的
    残余失败只剩两条已知非缺陷。EVEX（`62`）仍按 `db` 退化，留给 TC-065。

22. **2026-11-20 反汇编器第一批（TC-063 / ADR-0053）**：新增 `src/lang_disasm.{h,c}`
    ——反汇编器的**唯一数据源就是 `tools/insns.dat`**（ADR-0053 D1），不另立
    解码表；按 (class, map, opc) 建候选索引、桶内保持表序当优先级，命中后按
    `kind` 分派渲染。判据是**往返**：输出文本必须能被 Tatum 重新汇编出相同
    字节（ADR-0053 D3），源语言表达不了的编码（64 位 RIP 相对、`tatum` 产不
    出的 MOFFS-64）显式标记或退化成 `db`，绝不静默跳过。索引改成「(形式, 桶)
    → 一条边」而不是「形式 → 链指针」——`90/r` 一类的 `/o` 形式低 3 位是寄存器
    号、占 8 个连续操作码，一次性挂 8 个桶会把 `next` 覆盖成另一个桶的链
    （`93` 因此解不出来，同族的 `mov bl, imm8` 也一并漏检）。此外还修了三处
    宽度口径：`compute_widths` 漏看 `REX.W`（`48 83 F8 00` 解成 `cmp eax`）、
    64 位 SIB 无基址与 RIP 相对的位移必须读 4 字节而不是 `adsz/8`、SSE 的
    `F2`/`F3` 已被形式 `pp` 吃掉后不能再按 `rep`/`repne` 前缀写一遍。
    两个出口：`tatum --disasm <file.bin>`（`--disasm-bits` 16/32/64、`--base`
    平移地址，与 `-o`/`--list`/`--emit-asm`/`--dump-tokens` 互斥）与
    `tatum-dbg` 的 `U [addr [n]]`（缺省从上次 `U`/`A` 的位置起 8 条，`A` 结束
    后游标回到该块开头），共用 `lang_disasm_print_row()` 一个渲染函数。
    新增 `tests/unit/test_lang_disasm.c`（一张表同时验解码文本与往返，522 项
    断言，覆盖全部 11 类编码、16 位八种寻址、SIB/无基址、六种前缀、三个手写
    分派族）与 `tests/unit_tests_disasm.py`（CTest `unit_disasm`：CLI 契约
    9 例 + golden 逐语句往返 67 条）；`unit_tests_dbg.py` 由 21 → 27 例。
    Debug ctest **243 → 245**，全绿。

21. **2026-11-20 交互式汇编前端 `tatum-dbg`（TC-061 / ADR-0052）**：新增可执行
   目标 `tatum-dbg`：`A` 模式逐行输入语句、立刻回显「地址 字节 源码」，`D`
   十六进制转储、`O`/`B` 改起点与位宽、`W` 写 flat binary、`Q`/`?` 与 `U`
   （反汇编未实现，指向 P12）。会话 = `bits`/`org` 前导行 + 语句文本，每提交
   一行就把整段会话重新走一遍 lex→parse→exec→assemble（复用两趟布局与分支
   松弛），只回显**新增语句**的地址与字节；出错的行回滚，会话停在上一次成功
   的状态，诊断回折成 `<dbg>:<会话语句序号>:<列>`。逐语句字节由汇编器新增的
   可选 `LangAsmSpans` 导出——数据源就是 `-l` 清单那份 `LstRec`，不解析清单
   文本；字节给的是**副本**（上层当场 `lang_obj_free`，借指针就是悬垂）。
   默认 `bits 16` + `org 0x100`（DOS 风格），`-b`/`-o` 与 `B`/`O` 四个入口都能
   改；提示符只在 stdin/stdout 都是终端时输出，管道输入是纯结果。**`tatum`
   侧零变化**（不请求 spans 时走原路径，Golden 一条未改）。踩坑一处已记进
   `lang_asm.h`：给 `LangAsmOptions` 加字段后，批量路径的逐字段赋值让新字段
   带栈垃圾，`mov al, bl` 直接段错误——补 `memset` 并写明「必须整体零初始化」。
   新增 `tests/unit_tests_dbg.py`（CTest `unit_dbg`，21 个用例）与 21 项
   `test_lang_asm` 断言（8495 → **8516**）；Debug ctest **242 → 243**，全绿。

22. **2026-11-19 末轮松弛结果复用为第一趟（TC-037 / ADR-0036）**：
   趟结构从「松弛轮 × N + 第一趟 + 第二趟」改成「松弛轮 × N（末轮即第一趟）
   + 第二趟」。松弛退出条件是 `changed == false`，即**本轮布局与下一轮会算出
   的完全相同**——手里那份 `Asm` 的符号表、`sec.size`、`branch_near` 恰好就是
   第一趟要算的东西，原先却销毁再从头算一遍。现在收敛时直接留下，`changed`
   为真才销毁重建。20 万行实测：无分支 **0.498s → 0.382s（−23%）**、
   有分支 0.470s → 0.361s（−23%），两者都贴到 `--branch-relax none`
   的理论下限（0.381s / 0.354s）。复用有六条硬前提（清单与 xref 必须在
   松弛轮内就绪、判定后清 `has_cur_override`、第二趟前重置 `cur`/`last_label`/
   `cpu_*` 等），逐条写进新增的
   [`design-assembler-passes.md`](./design-assembler-passes.md) §3。**产物零
   变化**：golden 与既有断言一条未改。`test_lang_asm` 增两组回归（`$` 在第二趟
   按自身位置求值——去掉重置会立刻红 7 项；rel8→rel16 升级后清单字节与符号
   地址一致），8106 → **8112** 项；Debug/Release ctest 各 **232/232**。

23. **2026-11-19 `#const` 作用域查找的规模化（TC-036 / ADR-0035）**：
   `Scope` 由「父指针 + 绑定动态数组、每层线性扫」改成**混合策略**：
   绑定数 > 16 的作用域建开放寻址索引（FNV-1a、32 槽起、装载因子 0.7
   翻倍，槽存「名字指针 + `v[]` 下标」，名字归 `Binding` 不复制），
   ≤ 16 的保持线性——宏/表达式调用帧只有 1–5 项，建表要一次 `malloc`，
   `#macro` 在循环里会调到上千次，把省下的 `strcmp` 全赔回去。
   `scope_lookup`/`scope_find` 仍沿父链逐层走，每层各自决定走哈希还是
   线性，就近遮蔽与 `#local` 新鲜名语义不变。实测（Release，`#const C_i`
   × N 后跟 `dw C_i` × N）：16k 常量 **0.713s → 0.042s（−94%）**，
   8k 0.174s → 0.029s，4k 0.058s → 0.022s；改前规模 ×2 → 时间 3–4×，
   改后恢复线性。**解析结果零变化**（golden 与既有断言一条未改）。
   `test_lang_exec` 增三组回归（40 个常量跨建表与翻倍、大作用域内层
   遮蔽、大作用域重定义仍报错），138 → **144** 项；Debug/Release ctest
   各 **232/232**。

24. **2026-11-19 对比报告转正 + 清单交叉引用规模化（TC-035 / ADR-0034）**：
   ①分析稿从临时目录转正为受控报告
   [`comparison/nasm-gap-analysis-2026-11.md`](./comparison/nasm-gap-analysis-2026-11.md)
   （`source_of_truth: false`），逐项标注已修（TC-032～TC-035）与未修项，
   并在 [`00-index.md`](./00-index.md) §1.3 登记「今后所有对比/对拍类文档一律
   落进 `comparison/`，临时稿形成结论后要么转正、要么删除」的规则。
   ②`--list` 的 xref 去重去掉最后一个二次路径：`(名字, 行)` 去重由线性扫改
   **开放寻址哈希集**（FNV-1a、初始 256 槽、装载因子 0.7 翻倍，槽只存名字
   指针）；渲染期聚合由「每条引用线性扫聚合表 + 每组线性查重行号 + 逐组
   `qsort`」改「下标数组按 `(名字, 行)` 排序 + 一次分组」；聚合排序由插入
   排序改 `qsort`，键含**首次引用序**，保证同一行引用多个符号时的并列次序
   与原先一致。10 万引用的 xref 开销 **10.658s → 0.212s（−98%）**，
   5 万 0.733s → 0.052s，规模恢复线性。**清单产物逐字节不变**：
   `golden_lang_listing` 与既有断言一条未改。`test_lang_asm` 增三组回归
   （同行多符号并列、同行重复引用去重、400 条引用跨哈希扩容）；
   Debug/Release ctest 各 **232/232**。

25. **2026-11-19 按名查表的规模化（TC-034 / ADR-0033）**：第三档
   （架构与性能）的第一片——只动数据结构与算法，**产物零变化**。
   ①**符号表动态扩容**：`LangSymtab` 由 `buckets[1024]` 改成堆数组 +
   `nbuckets`，装载因子到 1 时翻倍 rehash（只重挂链、不复制节点名字）。
   ②**`global` 应用**由「每个声明线性扫符号序」改为「符号序排一次 +
   每个声明二分」，排序只发生在临时下标表上，`sym_order` 的出现序
   （决定对象文件符号顺序）不动。③**重定位符号下标**同法：在建
   `obj->syms` 之后一次排序，循环内二分，`section_sym` 跳过规则保留。
   同一份语料前后对比（Release，三次取最小）：16 万标签 0.862 → **0.473s**
   （−45%）、16k 符号 + 16k `global` 0.640 → **0.408s**（−36%）、
   8k 重定位 0.119 → **0.063s**（−47%）。**不做**（ADR-0033 D4）：
   `--list` 的 xref 去重（key 是 `(名字, 行)` 二元组，另立卡）、
   松弛轮与第一趟合并（收益最高但涉及 listing 与 pass 语义，另立卡）、
   `#const` 作用域（在 `%` 前端）、记号驻留/arena（分析稿 T5）。
   `test_lang_symbol` 增扩容回归；Debug/Release ctest 各 **232/232**。


26. **2026-11-19 编码长度择优（TC-033 / ADR-0032）**：NASM 对拍里
   「同义但更长」的两类一次收口。①**`mov reg64, imm` 的零扩展短
   形式**：`B8+r id` 在长模式写的是 32 位目的寄存器，硬件零扩展进
   r64，所以 0..`0xFFFFFFFF` 的常量只需 5 字节（r8–r15 加 `REX.B` 成
   6 字节）且值正确——`mov rax, 0x1234` 7 → 5、`mov rax, 0xFFFFFFFF`
   10 → 5（值仍是 `0xFFFFFFFF`）、`mov r8, 0x1234` 7 → 6、`mov r8,
   0x80000000` 10 → 5。落地方式是新增立即数码 **`idz`**（字段 4 字节、
   不做符号扩展、**不发 REX.W**），一个码固定三件事，不必给 `GPR.`
   旗标组加成员；行序排在 `C7/0+iz` 之前，负数由它让位、超界落到
   `B8/io`，符号立即数一律 `BLOCKED` 以保 `mov r64, sym` 仍走
   movabs。②**无基址 `[reg*s]`（s ∈ {2,3,5,9}）的地址压缩**：改写成
   `[reg + reg*(s-1)]`（比例降到 1/2/4/8），省掉 disp32 的 4 字节——
   `mov rax, [rax*2]` 8 → 4、`[rax*3]`/`[rax*5]`/`[rax*9]` 从**报错**
   变可编、`[r13*2]` 8 → 5。改动只在解析期的地址项处理，
   `mem_analyze` 一行未动；`rsp`/`esp` 不能作变址的判据在改写前生效
   （`[rsp*2]` 仍报错，与 NASM 一致），有基址时 3/5/9 报错。
   **不做**分析稿 §3.1 的「多匹配取最短」通用层（要把发射改成试编多个
   形式，`strict` 语义与诊断文案都要重新论证，理由见 ADR-0032 D3）。
   形式 2281 → **2282**、助记符与类型词不变；`test_lang_asm` 8062 →
   **8094**；20 例 `mov`/寻址写法与 NASM 3.02 逐字节一致；
   `golden_lang_cli_default_asm` 重生成；Debug/Release ctest 各 232/232。


27. **2026-11-19 与 NASM 对拍的正确性补口（TC-032 / ADR-0031）**：把 NASM 3.02
   当字节级 oracle 扫了 60 组写法，缺口集中在「64 位操作数配立即数」与
   「同一编码的第二个助记符名」。①**`mov rax, imm64`**：`mov gpr64,imm`
   原先只有 `C7/0+iz`，`mov rax, 0x100000000` 直接报越界；补 `B8/o+io`
   （10 字节）并排在 `C7/0+iz` **之后**，装得进 32 位符号扩展的常量仍走
   7 字节。②**32→64 立即数的往返判据**（D2，刻意的 NASM 偏离）：
   `mov rax, 0xFFFFFFFF` 原先编成 `48 C7 C0 FF FF FF FF`，硬件符号扩展出
   `-1`——值错。判据改成 `(int64_t)(int32_t)v == v`，
   `insn_imm_selectable()` 升级为三态（`OK/BLOCKED/RANGE`，`RANGE` 意为
   「形式合法、值放不进」），于是 `C7` 退位、`B8` 接住；同时修掉
   `imm8_ext_fits()` 把有效宽度夹到 `min(width,4)` 的旧错——
   `and rax, 0xFFFFFFFF` 曾静默编出值错的 `48 83 E0 FF`。③**累加器短形式的
   64 位成员**：`$arith rax,imm` 与 `test rax,imm`（位置与 `eax` 行完全相同），
   `add rax, 0x1234` 7 → 6 字节。④**别名**：`movsxd`、`pushfq`/`popfq`、
   `st0`–`st7`（后两者进不了标签名白名单）。⑤**长模式段超越**：`fs:`/`gs:`
   放行，`cs:`/`ds:`/`es:`/`ss:` 报「has no effect in 64-bit mode」（原先
   一律拒绝）。⑥**字符串与字符常量**：`db 'hello'`、`dw 'abc'`（零填充到
   元素宽度）、`mov eax, 'abcd'`（小端打包）全部可编，长度上限 8 字节。
   ⑦**ELF64 节对齐**：按内容自然对齐抬高（`.text` 16、`.data`/`.rodata`/
   `.bss` 8、自定义节 1），`float` 进 `.data` 不再是不对齐的 1。
   ⑧**`%assign` 重定义**不再误告警（`%rep` 里的计数器原先每轮都报）。
   形式 2268 → **2281**、助记符 1061 → **1064**、类型词 82 不变；
   `test_lang_asm` 8008 → **8062**；`golden_lang_elf64_basic` 重生成；
   Debug/Release ctest 各 232/232。
28. **2026-11-19 既有小问题清理（TC-031 / ADR-0030）**：清
   `development-status` 里挂了很久的三条。①**`xchg r64, rN` 的短形式**：
   `90+r` 原先只登记了 16/32 位，64 位回落到 `87 /r`（3 字节），而 NASM
   用 `48 93`（2 字节）；补 `xchg gpr64,rax`/`rax,gpr64` 两行 + 新类型词
   `rax`（`K_FIXREG`，走 `OPK_FIXREG` 通用分支，无新匹配代码），
   `xchg rax, rbx` 3 → 2 字节。②**`les`/`lds` 的显式宽度词**：`mfarld`
   的 `mem_w` 由 2 改 -3，语义是「16 或 32，且必须等于目的寄存器宽度」，
   目的在前故 `*gw` 已就位——`les eax, dword [eax]` = `C4 00` 可编，
   `les ax, dword [eax]` 仍报 `operand size mismatch`；不用
   `OPF_MEM_MODE`（宽度由目的寄存器定，与模式无关）。③**清单
   `seg:off`**：`lst_stmt_src` 只在冒号前是数值字面量时收紧空格，
   `0x1234:0x5678` 不再写成 `0x1234: 0x5678`，标签的 `msg:` 仍留空格。
   **不做**两条等价编码：`xchg` 的寄存器定向（`86 D8` vs NASM `86 C3`，
   同长同义）与 `rep` 与 `0x66`/`0x67` 的位次（要重构前缀发射与
   `body_shift`，零语义收益），理由写进 ADR-0030 D3/D4 与 `syntax` §9.7。
   形式 2266 → **2268**、类型词 81 → **82**、助记符不变；`test_lang_asm`
   7980 → **8008**；Debug/Release ctest 各 232/232。
29. **2026-11-19 性能：基线脚本与寄存器查找二分（TC-030 / ADR-0029）**：
   F 组是 P8 最后一个可选项，路线图规定「未测量不优化」，所以第一步是
   工具：新增 `tools/bench/bench_assemble.py`（合成源、预热 1 次、7 次取
   min/med，两档规模 × 两种负载画像；**不入 CTest**——计时断言在共享
   机器上必然抖动）。临时插桩给出两条硬数据：`reg_lookup` 在 200k 行
   负载上被调 **1,462,503** 次、累计扫过 **1.34 亿**个表项（平均 91.8
   个/次——`REGS[]` 的 204 条按声明序排，`xmm12` 这类名字落在表尾）；
   而形式匹配**每语句只检查 4.67 个 form**（最热的 `mov` 13 个）。据此
   F2 **判定不做**：这条链承载 ADR-0019/0020/0024 的模式判定，风险远
   大于收益。F1 的落法是把排序放到**生成期**：`gen_cpu_tables.py` 多产出
   一张 `REG_NAME_ORDER[]`（按名字升序的下标，`uint16_t`），`reg_lookup`
   在它上面二分，`REGS[]` 保持声明序供读者按 `regs.dat` 对照；比较器换
   成自写的 `reg_name_cmp`（ASCII 折叠）——二分要求严格弱序，而
   `strcasecmp` 的折叠跟随 locale，不能当排序依据。Release 200k 行：
   `int` 画像 0.752s → **0.574s**（−23.7%）、`vec` 画像（线性查找的
   最坏区）0.894s → **0.595s**（−33.4%）；`reg_iters` 1.34 亿 → 975 万。
   产物零字节变化（`nasm_diff_8086` 306 例、`iced_check_8086` 276 例零
   mismatch）；`test_lang_asm` 7980 → **7987**（新增索引的排列/有序性
   不变式 + 寄存器名大小写等价）；NFR 6 → **7**（NFR-07：性能只按基线
   脚本判定、不设 CI 计时门槛、改动须产物零变化）。
30. **2026-11-18 清单的符号表与交叉引用附录（TC-029 / ADR-0028）**：`-l`
   的清单此前只有语句级记录，查符号要回源码、查引用要全文搜索。本次在
   语句之后追加两节。①**符号表** `; symbols (<n>)` 按**定义顺序**列本文件
   符号（与 elf64 符号表同序），局部标签用完整名 `main.loop`；`value` 与
   语句行地址**同一算法同一宽度**（`org` + 段拼接偏移 + 段内偏移），另列
   节名与定义行（定义行从 `LangSymbol` 取，`sym_order` 只记段与偏移）。
   ②**交叉引用** `; xref (<m>)` 只列被引用过的符号，行号升序去重、按首次
   引用行排序，定义行不算引用；与符号表分成两块，因为引用条数不定长会
   破坏固定列宽的对齐。③引用在**符号求值的唯一入口**（`asm_eval` 的
   `LANG_EXPR_IDENT`）记录，立即数/位移/分支/`moffs`/远指针全覆盖，且只在
   `want_list` 时分配——不开 `-l` 时零成本。④空表只打一行计数、不打空表头。
   产物字节零变化（两节只写进清单文件）。`test_lang_asm` 7954 → **7980**
   （含 4 处「清单结束」哨兵的改造）；`golden_lang_listing` 追加两节；
   Debug ctest 232/232；FR 77 → **78**。
31. **2026-11-18 远指针的符号求值（TC-028 / ADR-0027）**：ADR-0009 §2(2)
   原本要求 `jmp`/`call <seg>:<off>` 的两侧都是 16 位常量，缺口表把它记作
   「唯一还缺的实质能力」。复核发现这条其实是两件事：①「重定位」是**空集**
   ——`--format=elf64` 只接受 `bits 64`（`bits 16 requires flat binary
   output`），而长模式没有 `ptr16:16`/`ptr16:32` 的立即远跳，**没有承载
   字段**；②「符号」是真实缺口——`-f bin` 下符号有确定的绝对地址，却被
   语法层一律拒收。ADR-0027 因此只做符号：**偏移侧**接受含符号的常量
   表达式，求值为**绝对地址**（`org` 参与、不做段基折算，与 `moffs`/
   `[disp]` 同口径）——`bits 16` + `org 0x7C00` 的 `jmp 0x1000:target`
   （`target` 在 `0x7C05`）→ `EA 05 7C 00 10`、`target+4` → `EA 09 7C 00 10`、
   `bits 32` 同类 → `EA 07 00 01 00 00 10`，与 NASM 3.02 逐字节一致；
   **段侧**仍必须是常量，文案 `far pointer segment must be a constant
   (0..0xFFFF); a label's value is an address, not a segment selector`
   （NASM 会拿标签的绝对地址当段基编出 `EA 10 00 05 7C`，属刻意偏离）。
   偏移宽度只随模式（2/4 字节）、与值无关，故**两趟定长**、无需松弛；
   值域仍在第二趟按真实值判。`test_lang_asm` 7940 → **7954**；
   `nasm_diff_8086` 306 例与 `iced_check_8086` 276 例零 mismatch；
   Debug/Release ctest 各 **232/232**；FR 76 → **77**。
32. **2026-11-18 80286 系统指令族：LAR/LSL/ARPL（TC-027 / ADR-0026）**：
   按整族复核发现 16 条里 **13 条早已由手写编码器支持**
   （`enc_desc_mem`/`enc_desc_rm`），真正缺的只有 `lar`/`lsl`/`arpl`
   三条——初测清单是照 `insns.dat` 逐条查的，漏了手写分派表，任务卡
   一度误记成「16 条缺 15」，ADR-0026 §6 留了更正记录。①**`lar`/`lsl`**
   （`GPR.0F:02/03/r`）宽度由目的寄存器定：`bits 32` 的 `lar ax, bx` =
   `66 0F 02 C3`、`lar eax, bx` = `0F 02 C3`、`bits 64` 的
   `lar rax, bx` = `48 0F 02 C3`。②源恒 r/m16，为此新增类型词
   **`rm16s`**（`K_VPATH` + `F_NOSHARE`）：寄存器必须 16 位、内存宽度词
   可省且**不参与共享宽度**——改用 `gprmW` 会把 SDM 的正规写法
   `lar eax, word [eax]` 判成宽度冲突，又把错误的 `dword` 源静默放过
   （三种写法的对照表见 ADR-0026 D2）。③**`arpl`**（`GPR.N64.N66.NONE:
   63/s`）恒 16 位、恒不发 `66`，`63` 在长模式是 MOVSXD 故 `N64`。
   ④顺带修掉 **BUG-022**：`invlpg` 属 80386，但手写路径只判了 80286，
   `cpu 286` 下会静默编出 `0F 01 3F`；`enc_desc_mem` 增加 `feat`
   参数，仍先判 `I286`（8086 的「0F 指令不存在」文案不变）。验证：
   三模式 66 例与 NASM 逐字节比对，只剩两处刻意偏离（`lar rax, …` 的
   `REX.W`、源的 `ebx`/`dword` 报错，登记在 ADR-0026 D5）；
   `test_lang_asm` 7886 → **7940**；形式 2263 → **2266**、助记符
   1058 → **1061**、类型词 80 → **81**；`nasm_diff_8086` 306 例与
   `iced_check_8086` 276 例零 mismatch；Debug ctest 232/232。

33. **2026-11-18 短形式与立即数宽度择优（TC-026 / ADR-0025）**：
   三类「语义正确但比 NASM 长 1 字节」的写法一次收口。①**短形式去掉
   `B16`**（13 条数据行）：累加器立即数 `04`/`05`、`test` 的 `A8`/`A9`、
   `inc`/`dec` 的 `40+r`、`xchg` 的 `90+r`、移位的 `D0`/`D1` 在
   `bits 32`/`bits 64` 同样可用——`inc ax` = `66 40`、`add al, 1` =
   `04 01`、`shl eax, 1` = `D1 E0`、`xchg ax, cx` = `66 91`；
   `$incdec gpr16` 改用 `N64` 而不是删旗标（`40` 在长模式是 REX
   前缀，`bits 64` 的 `inc ax` 仍 `66 FF C0`）。②**`ibs` 的值域**从
   `-128..127` 改成「imm8 符号扩展到操作数宽度能还原」（新增
   `imm8_ext_fits`），按补码写的 `0xFFFF`/`0xFF80`/`0xFFFFFFFF` 也能
   走 imm8 短形式（`push 0xFFFF` = `6A FF`、`add ax, 0xFFFF` =
   `83 C0 FF`），但原值必须落在操作数宽度内——`push 0x10000` 在
   `bits 16` 仍报错，不引入 NASM 的静默截断。③**`push imm` 的 `68`**
   由 `B16`/`B32`/`B64` 三行合并为单行 `iz`，`iz` 的 `sgn` 改
   `false`，`bits 64` 的 `push 0x80000000`（`68 00 00 00 80`）由报错
   变合法。验证：三模式 sweep 213 例只剩「刻意的超宽立即数报错」与
   「`xchg al, bl` 的等价编码」两类差异；`test_lang_asm` 7810 →
   **7886**；`nasm_diff_8086` 306 例与 `iced_check_8086` 276 例零
   mismatch（`bits 16` 既有用例无一变化）；golden `lang_8086_short`
   的 `bits 64` 段随之更新（106 → 103 字节）；Debug/Release ctest 各
   232/232。

34. **2026-11-18 80386 阶段五 B：`bits 32` 边角（TC-025 / ADR-0024 §8）**：
   S5b 的三处都是「同一个操作数在不同模式下宽度不同」，而数据行的
   `B16`/`B32` 两行会被生成器的重复行检查判重复（只看「签名 + 立即
   数码」），所以一律改成**单行数据 + 发射端按 `a->bits` 取宽度**：
   ①`MOFFS` 六行去掉 `o32`/`B16`、改 `n64`，偏移宽度取 2/4 字节，
   `0x66` 与其它形式合流到 `want_size_prefix()`（`bits 32` 的
   `mov eax, [0x1234]` = `A1 34 12 00 00`、`mov ax, [0x1234]` =
   `66 A1 34 12 00 00`；长模式回落 ModRM，字节不变）；
   ②远指针类型词 `ptr1616` 改名 `ptrfar`，`EA`/`9A` 后的偏移随模式
   取 4 字节（`jmp 0x1234:0x56789ABC` = `EA BC 9A 78 56 34 12`），
   解析门控由「非 16 位拒绝」改「64 位拒绝」；③`mfar` 的 `mem_w`
   由 2 改 -2 并加新标志 `F_MEM_MODE`，远间接的宽度随模式
   （m16:16 / m16:32 / m16:64）且显式宽度可覆盖——`bits 32` 的
   `jmp far [eax]` = `FF 28`、`bits 64` = `48 FF 28`，连带把
   `bits 16` 的 `jmp far dword [bx]`（`66 FF 2F`）与 `bits 64` 的
   `jmp far [rax]` 从「报错」变成可编（与 NASM 一致，属缺口修复）。
   把「宽度合法性按模式判」放在发射阶段——匹配阶段拿不到 `a->bits`。
   验证：13 例目标表逐例独立目录与 NASM 3.02 逐字节一致；
   `test_lang_asm` 7764 → **7810**；`nasm_diff_8086` 306 例与
   `iced_check_8086` 276 例零 mismatch；Debug/Release ctest 各 232/232。

35. **2026-11-18 80386 阶段五 A：`bits 32` 模式地基（TC-024 / ADR-0024）**：
   这一段不是加指令，而是**换一整套默认值**——默认操作数 32、默认地址 32、
   无 REX、近分支 rel32。前置条件在前四段已铺好（`want_size_prefix` 与
   `mode_addr_bits` 早写成模式感知的形式，S4 又把地址尺寸判据抽成三值），
   所以主体是把剩下那些「把非 16 位当成 64 位」的判据逐个改成显式三态：
   `build_rex` 的首分支、`rel` 门控、`enc_string` 的 `movsq`、两处
   「64 位操作数」拒绝（全改 `a->bits != 64`，文案按 `%d-bit mode` 拼）、
   解析层地址寄存器校验重构成「`bits 64` 一套 / 其它一套」，另加段超越与
   段前缀词放行。数据层新增 `B32` 模式旗标（与 `B16`/`B64` 同构，
   `push imm` 的 `68 id` 用它——`bits 32` 的 `push 0x1234` =
   `68 34 12 00 00`）与 `pusha`/`popa` 去 `o16`（`60` 压的是**模式默认
   宽度**，与 `pushf` 同一口径，`bits 32` 也是 `60`）。**实施中撞出三个
   既有缺陷**：①`jcxz` 的 `E3` 数哪个计数寄存器由**地址尺寸**决定，而
   这三个助记符没有内存操作数可供 `mem_addr_bits` 推导——`bits 32` 编成
   `jecxz`、`bits 64` 编成 `jrcxz`，两处都是静默错码；新增
   `BR.A16|A32|A64` 指令级地址尺寸限定与 `InsnForm.ia` 修掉（异于模式
   默认时发 `0x67`），并补 `jecxz`/`jrcxz` 两个助记符（BUG-020）。
   ②`les`/`lds` 的 `B16` 让它们在 `bits 32` 完全不可用，而 `C4`/`C5`
   在 32 位模式是合法的 LES/LDS（VEX 只在 64 位模式占用这两个字节），
   改成 `gprW,N64` 后 `les eax, [eax]` = `C4 00`。③**唯一形式被模式
   门控排除时静默零字节输出**：兜底走 `expect_nops`，而「操作数个数
   对得上」时它直接返回 `true`——`bits 32` 的 `les ax, [bx]` 只发出一个
   `67`、`bits 64` 什么都不发，两处 rc 都是 0；加 `mode_skip` 后报
   `instruction 'x' is not available in N-bit mode`（BUG-021）。当时未修并
   已登记：`bits 32` 下 `add al, 1`/`test al, 1`/`inc ax`/`shl eax, 1`/
   `xchg ax, cx` 比 NASM 长 1 字节——同一批 `B16` 短形式限定，`bits 64`
   当时相同，属独立的「短形式择优」议题（ADR-0024 §7.4；**已由
   TC-026 / ADR-0025 收口**）。形式
   2262 → **2265**、助记符 1056 → **1058**、类型词 80 不变。验证：22 例
   目标表逐例独立目录与 NASM 3.02 逐字节一致；207 例 `bits 32` sweep 的
   11 处差异全部可解释（5 例短形式、1 例 NASM 的 `smsw` 缺陷、3 例 286
   缺口、1 例 moffs 归 S5b、1 例既有的 `8C`）；`test_lang_asm`
   7664 → **7764**；`nasm_diff_8086` 306 例 / `iced_check_8086` 276 例
   零 mismatch；完整 Debug/Release ctest 232/232。**80386 只剩 S5b 的
   边角**（`moffs` 的 32 位偏移、远指针 `seg:off32`、`jmp far [mem]` 的
   m16:32 与 m16:64）。

36. **2026-11-18 80386 阶段四：32 位地址（TC-023 / ADR-0023）**：
   这一段不新增指令、不动 `insns.dat` 一行，改的是**操作数怎么变成
   ModRM/SIB**——原来的口径是「地址尺寸 = 代码模式」（解析层在
   `bits 16` 只认 `bx/bp/si/di`，`mem_analyze` 用 `a->bits == 16` 二选一，
   全仓没有 `0x67`）。改为「地址尺寸由操作数里的地址寄存器决定，模式
   只给默认值」（`bits 16`/`bits 32`/`bits 64` 的默认是 16/32/64），
   `0x67` 因此只有一句判据：地址尺寸 ≠ 模式默认。`0x67` 与段前缀都
   上提到**语句级**发射（`emit_seg_prefix` 从 `enc_insn_db` 移到
   `encode_insn`），顺序 `rep/lock` → 段前缀 → `0x67` → `0x66` → REX；
   重定位偏移与 RIP 回填的调整量从「有前缀 +1」改成实际的
   `body_shift`。**上提顺带修掉一个静默缺陷**：手写编码路径
   （`sgdt`/`sldt`/`smsw`）原先从不看 `op->seg`，段前缀被静默丢弃
   （`sgdt fs:[bx]` 给 `0F 01 07`，NASM 给 `64 0F 01 07`）。另修两处
   SIB 缺陷：`[rax+rsp]` 原先给 `48 8B 04 20`（index 字段 4 表示
   「无变址」，还原出来是 `[rax]`，静默丢变址），现在把 esp/rsp 换到
   base 位；`rsp/r12 cannot be an index register` 的判据由
   `(code & 7) == 4` 收窄成 `code == 4`（r12 作变址合法，
   `mov rax, [rax+r12*2]` = `4A 8B 04 60`）。ADR 本身写错一处：
   默认地址尺寸在 64 位模式是 64 不是 32，照原文实现会让
   `mov rax, [rbx]` 多发一个 `0x67`；顺带把 `[reg*1]` 按基址编
   （`[rax*1]` 从 8 字节的 SIB+disp32 变成 `48 8B 00`）。门控只加在
   `bits 16` 的 32 位地址上（`cpu 8086`/`286` 报 `32-bit addressing
   requires 80386 or later`；NASM 不按 CPU 门控地址尺寸，此处刻意更严）。
   验证：`test_lang_asm` 7586 → **7664**；21 条正例逐例独立目录与
   NASM 3.02 对拍零差，另有 30 条 × `bits 16`/`bits 64` 的整段
   sweep 与 NASM 逐字节相同（唯一差异是既有的 `8C` 内存目的形式，
   BUG-015）；`nasm_diff_8086` 303 → **306** 例（新增 3 条锁住
   `0x67` 要 386 的门控，`same` 279 / `bytes` 1 / `tatum_err` 10 /
   `both_err` 16 / mismatch 0）、`iced_check_8086` 276 例零 mismatch；
   完整 Debug/Release ctest 232/232。**80386 只剩 S5（`bits 32`）**。

37. **2026-11-18 80386 阶段三：控制/调试/测试寄存器（TC-022 / ADR-0022）**：
   这一段与 S1/S2 不同——缺的不是数据行，而是**词法层的名字**
   （`cr0` 在加行之前报 `undefined symbol`），所以主角是 `regs.dat`。
   三族寄存器按段寄存器的既有形状扩：`c`/`d`/`t` 三个标志字母 →
   `RegDef.creg/dreg/treg` → 三个 `OPK_*` 匹配分支；宽度一律写 0
   （`reg_is_gpr` 与地址寄存器解析都不收），编码号直接给 ModRM.reg，
   `cr8` 的 8 由 `build_rex` 转成 REX.R（`44 0F 20 C0`）。**匹配分支
   不碰共享宽度**——与 `OPK_SREG` 相反，CR/DR/TR 的位宽由指令隐含，
   只能来自 GPR 侧。字节口径有三条与寻常 GPR 形式不同：`bits 16` 的
   `mov eax, cr0` 是 `0F 20 C0`（**没有 `0x66`**，故 `N66`）、`bits 64`
   的 `mov rax, cr0` 也是 `0F 20 C0`（**没有 REX.W**，故 `D64`）、长模式
   的 `mov eax, cr0` 必须拒（实为 `mov rax, cr0`，故 r32 行带 `N64`）。
   实施中被实测推翻两次：①`r32` 类型词**不设置 `gw`**（`match_vpath_desc`
   的非向量分支只比对宽度），10 行全报「operand size required」，改用
   `gpr32`/`gpr64`；②生成器的 `/s` 校验要求第一操作数在 `MEM_TYPES`，
   而 `gpr32` 是 `F_REG_ONLY`——把 `gpr32`/`gpr64` 加进 `MEM_TYPES`
   （那条校验的语义是「能当 rm」，不是「一定是内存」）。名字集按 SDM
   收敛：`cr0`/`cr2`–`cr4`、`dr0`–`dr7`、`tr3`–`tr7`，`cr1`/`cr5`–`cr7`
   与 `tr0`–`tr2` 刻意不收（NASM 会按编号编出来，属已知差异）。
   顺带修掉 TC-020 留下的两个问题：**「有 N64 形式且含 r32 就报模式
   不可用」的判据过宽**（加了 `mov` 的 cr 行后 `mov es, eax` 被误判），
   改成「忽略 n64 重跑一遍匹配也成立」；**`reg_cpu_allows` 硬编码
   「requires 80386」**，`cr8` 的最低层级是 x86-64，改为按
   `cpu_feat_name` 报。寄存器 184 → **204**、形式 2252 → **2262**、
   类型词 77 → **80**、助记符 1056 不变。验证：`test_lang_asm`
   7538 → **7586**；53 条写法 × `bits 16`/`bits 64` 逐例独立目录与
   NASM 3.02 对拍，只有 `mov eax, tr0` 一处是**刻意**不同（Tatum 拒、
   NASM 编 `0F 24 C0`）；`nasm_diff`（303 例）与 `iced_check`（276 例）
   零 mismatch；完整 Debug/Release ctest 232/232。**80386 只剩
   S4（32 位地址）/S5（`bits 32`）两段**。

38. **2026-11-18 80386 阶段二：386 新增指令（TC-021 / ADR-0021）**：
   补完 ADR-0020 §1.1 的 S2。数据行本身平淡（`shld`/`shrd` 四行、
   `lfs`/`lgs`/`lss` 三行、`pushad`/`popad`/`pushfd`/`popfd`/
   `pushfw`/`popfw` 八行、`insd`/`outsd` 两行），真正的收获是两处
   **「表达力」空白**——都是先有契约、后补实现的半成品：
   ①`/s` 形式早就在生成器里按「跳过 `imm`/`cl`」定下 reg 字段契约
   （`gen_insn_tables.py` 的 `while last >= 0 and ops[last] in
   ("imm", "cl")`），但 `emit_gpr_form` 只跳过 `f->imm`，于是
   `shld ax, bx, cl` 会把 `cl` 当成 reg 字段编成 `0F A5 C8`。补一句
   跳过 `INSN_OP_CL` 即可（`shl` 那族用 `/N` 写死 reg，才没暴露）。
   ②`FIXED` 的模式前缀原本只能写一个，而 `pushad` 同时需要「32 位
   操作数」与「64 位模式不可编码」——`ENC_FIXED_RE` 的前缀组改成
   「零个或多个」后可以写 `FIXED.o32.n64.60`，组合语义无需新定义
   （`o16`/`o32` 管 `0x66`、`m64`/`n64` 管模式，判定仍在原有两处）。
   顺手修掉两个既有错码：**`pushf`/`popf` 原本标成 `FIXED.o16`**，
   于是 `bits 64` 发 `66 9C`（压 16 位标志）——NASM 的 `pushf` 压的是
   模式默认宽度（`9C`）；改为 `FIXED.9C`，显式宽度另立 `pushfw`/
   `popfw` 与 `pushfd`/`popfd`。**`pusha`/`popa` 在 `bits 64` 静默发
   `66 60`**，加 `n64` 后按 NASM 拒绝。三条远指针装载**不加 `B16`**
   （`0F B2/B4/B5` 在 64 位模式合法，`lfs rax, [rbx]` = `48 0F B4 03`），
   宽度用 `gprW` 一行覆盖 16/32/64。`smsw`/`lmsw` 的 32 位形式本就
   可用，只补断言钉住。形式 2237 → **2252**、助记符 1043 → **1056**、
   类型词 76 不变。验证：`test_lang_asm` 7430 → **7538**；30 条写法 ×
   `bits 16`/`bits 64` 逐例独立目录与 NASM 3.02 对拍零字节差；
   `nasm_diff`（303 例）与 `iced_check`（276 例）零 mismatch；完整
   Debug/Release ctest 232/232。**80386 还剩 S3（控制寄存器）/
   S4（32 位地址）/S5（`bits 32`）三段**，各需独立 ADR。

39. **2026-11-18 80386 阶段一：32 位操作数尺寸（TC-020 / ADR-0020）**：
   `bits 16` 下 `mov eax, ebx` 此前报 `32-bit operand is not available in
   16-bit mode`，问题不在缺几条数据行——`0x66` 的判据散落在
   `emit_gpr_form`/`enc_in_out`/`enc_sldt_str_smsw`/`emit_moffs_form`
   四处、写法各不相同，且都只认「宽度 2」。本轮把它收口成一句
   `want_size_prefix(a, width)`＝「宽度不等于本模式的默认操作数尺寸」
   （宽度 1 与 8 直接短路）；`bits 32` 尚未实现，但判据写成这个形式后
   S5 落地时这一处不需要再改。32 位操作数的 CPU 门控挂在**宽度**上而
   不是数据行上（`gprW` 一行覆盖三种宽度，逐行标 `feature` 做不到），
   闸门放在 `emit_insn_form`（`cpu 8086` 报 `requires 80386 or later`），
   原来「宽度 4 或 8 一律拦」的闸门只剩宽度 8。新增 `GPR` 的 `N64`
   旗标（大写的**旗标**，与 `FIXED` 小写的**前缀** `n64` 不是同一个词）
   给 `push`/`pop`/`jmp`/`call` 的 r32 形式——`50` 在 64 位模式是
   `push rax`。`N64` 的判定分两段：匹配阶段只对 GPR 排除（否则 `jmp m32`
   会先接走 `bits 64` 的 `jmp [rax]`），`FIXED` 仍留在发射阶段（否则
   `push es` 的文案退化成「操作数必须是 16 位寄存器」）。实测推翻初稿
   三处：`add eax, imm32` 要 `66 05 …` 而非 `66 81 C0 …`、`inc eax` 要
   `66 40` 而非 `66 FF C0`、`xchg eax, ebx` 要 `66 93` 而非 `66 87 D8`
   ——「`90 + r`」不是特例路径而是两条数据行，故补齐 `$arith eax,imm`、
   `$incdec gpr32`、`xchg gpr32,eax`/`eax,gpr32` 与类型词 `eax`。
   连带修掉一个既有静默错码：`far` 只做单向校验，加了 `m32` 行后
   `jmp far dword [bx]` 会静默编成近跳转 `66 FF 27`、`mov far word [bx], ax`
   静默编成 `89 07`；现在在 `emit_insn_form` 入口统一拒，`mfarld` 用新增的
   `OPF_FAR_OK` 豁免（`les`/`lds`/`lfs` 的 `far` 可省）。形式 2214 →
   **2237**、类型词 75 → **76**、助记符 1043 不变。验证：`test_lang_asm`
   7312 → **7430**；`nasm_diff`（303 例）与 `iced_check`（276 例）零
   mismatch——32 位操作数要 `cpu 386`，进不了固定 `cpu 8086` 的矩阵，
   字节由 28 条一次性对拍 + 单测钉住；完整 Debug/Release ctest 232/232。
   推迟：`push imm32`（加 `68 id` 行会让 `push 0xFFFF` 从 `6A FF` 变
   `68 FF FF`，需先解决立即数宽度择优）。**80386 只做到 S1**，
   S2（386 新增指令）/S3（控制寄存器）/S4（32 位地址）/S5（`bits 32`）
   各自需要独立 ADR（S2 已在 TC-021 收口）。

40. **2026-11-18 `enter` 的双立即数形式（TC-019 / ADR-0019）**：
   `enter imm16, imm8`（`C8 iw ib`）此前报 `unsupported instruction`。
   它与已有的立即数形状都不同——`FIXED` 按定义不接受立即数操作数，
   `GPR...+iw` 的立即数是「末尾一个」、由 `InsnForm.imm` 单码描述，且
   `insn_imm_selectable()` 只看末尾操作数。故新增 `kind=9`（`ENTER.<opc>`），
   数据行一行 `enter imm,imm8 ENTER.C8 i80186`：宽度由 kind 隐含（第一
   16 位、第二 8 位），签名不表达宽度——这是 `insns.dat` 里唯一一处。
   编码与模式无关（`bits 16` 与 `bits 64` 字节相同，不受 `66` 影响）；
   帧大小接受符号与 `-0x8000..0xFFFF`，层数 `-0x80..0xFF`，越界报错
   而非 NASM 式截断；CPU 门控与 `leave` 同为 `i80186`。ADR-0012 §4
   「已知不覆盖」据此收窄到只剩 `bits 32`。形式 2213 → 2214、
   助记符 1042 → 1043。验证：`test_lang_asm` 7280 → 7312；
   `nasm_diff`（303 例）与 `iced_check`（276 例）零 mismatch——186+
   指令的正例不进矩阵（NASM 的 CPU 名是 `186`，与 Tatum 的 `80186`
   不同名，同一份源码无法两侧对拍，`leave` 同此处置）；完整
   Debug/Release ctest 232/232。
41. **2026-11-18 `8C`/`8E` 的操作数宽度语义（TC-018 / ADR-0018，BUG-019）**：
   `bits 64` 下 `mov ax, es` 编成 `8C C0`——64 位模式默认操作数尺寸是 32，
   这串字节实际是 `mov eax, es`（iced 判 `MOV_rm32_Sreg`），**静默写 4 字节**。
   根因不是缺形式，而是 `8C`/`8E` 两条数据行共用一个 `N66` 标志、而该标志在
   两条行上正确取值相反：`emit_gpr_form` 的 `0x66` 判据本身已是模式感知的
   （`width == 2 && !no66 && bits != 16`），「`bits 16` 不发 `66`」已由模式
   守卫承担——于是 `N66` 在 `8C`（写 r/m，位宽就是写宽度）行是重复抑制、
   在 `bits 64` 下反而有害，在 `8E`（只取低 16 位，位宽不改变编码）行则必须
   保留。修法就是 `8C` 行删 `N66`，**没有改一行 `lang_asm.c`**，
   `lang_insn_tables.h` 的 diff 只有 1 行（该形式的 `no66` 位 1 → 0）。
   连带：裸内存 `mov [rax], es` 由 `8C 00` 变 `66 8C 00`（裸内存宽度只能取
   类型词的 `m16`，与 `mov [rax], ax` = `66 89 00` 同惯例）。台账订正：
   原记的「`mov eax, es` 编成 `8E C0`」是复用输出文件造成的**测量假象**
   （编译失败时 `t.bin` 残留前例字节），实测是报错；`bits 64` 的
   `mov eax/rax, es` 大宽度形式仍未支持（ADR-0018 D3/D4 推迟）。
   验证：`test_lang_asm` 7280 项（+42）；`nasm_diff_8086`（303 例）与
   `iced_check_8086`（276 例）零 mismatch；完整 Debug/Release ctest 232/232。
42. **2026-11-18 `fs`/`gs` 段寄存器与寄存器级 CPU 层级（TC-017 / ADR-0017）**：
   `regs.dat` 此前只有 `es`/`cs`/`ss`/`ds`（编码 0–3），`push fs`/`mov ax, fs`
   报 `undefined symbol`、`fs:[bx]` 报 `expected expression`、`fs movsb` 报
   `unsupported instruction 'fs'`——而 `bits 64` 里 fs/gs 是**仅存**的两个段
   寄存器（TLS 必用）。难点不在加两行：`mov r16/m16, sreg`（`8C /s`）与
   `mov sreg, r16/m16`（`8E /r`）各一行覆盖全部段寄存器，行级 `feature` 标
   `i386` 会连 `mov ax, es` 一起禁掉。因此 `regs.dat` 新增可选第 5 列 `cpu`
   （isa key），生成器产出 `RegDef.cpu`，在 `dispatch_insn` 入口按**寄存器**
   报 `register 'fs' requires 80386 or later`。两处段前缀字节表必须同时改：
   `prefix_kind` 的 `default → PFX_DS` 与 `emit_seg_prefix` 的
   `0x26 + (code & 3) * 8` 都会把编码 4/5 静默算成 ES/CS，改成穷举与显式表
   `{26,2E,36,3E,64,65}`。连带：`fs:`/`gs:` 作顶层标签名开始报错（ADR-0015
   的拒绝集合自动扩大），局部 `.fs:` 仍可用。
   验证：`test_lang_asm` 7238 项（+60），寄存器/压栈/前缀/门控/标签名五组
   与 NASM 3.02 逐字节一致；`nasm_diff_8086`（303 例）与 `iced_check_8086`
   （276 例）零变化；完整 Debug ctest 232/232。
43. **2026-11-18 `moffs` 接受符号偏移（TC-016 / ADR-0016，修订 ADR-0012 D5）**：
   `A0`–`A3` 的绝对地址形式此前只认常量偏移，`mov al, [msg]` 回退到 ModRM
   （`8A 06 00 01`），比 NASM 的 `A0 00 01` 每处多 1 字节。D5 当初以「要给
   16 位偏移新增重定位类型」为由暂缓，但 `bits 16` 强制 `-f bin`，bin 没有
   重定位段，符号在第二趟就是确定值；`moffs` 的偏移宽度恒为 16 位，两趟长度
   一致。改动只是删掉 `match_moffs_desc` 的 `disp_has_symbol` 排除，模式边界
   交给数据行的 `B16`。失败语义相应变化：符号值超 `0xFFFF` 由静默回退变为报
   `out of range for the 16-bit absolute address form`。
   验证：`test_lang_asm` 7178 项（+24）；`nasm_diff_8086` 303 例（新增 4 条
   含符号定义的 mov，全 `same`），`same` 275 → 279；`iced_check_8086` 0 mismatch。

44. **2026-11-18 标签名不得是寄存器或宽度词（TC-015 / ADR-0015，BUG-018a）**：
   `ax:`/`cs:`/`byte:` 这类名字此前被无条件当作标签定义，但**永远引用不到**
   ——`ax: nop` 之后 `jmp ax` 编的是 `FF E0`（间接跳寄存器），`byte:` 之后
   `jmp byte` 报「尺寸前缀需要内存操作数」，`cs: xlatb` 更是把段超越静默吃掉
   （产物 `D7` 去读 DS）。判据不是「保留字清单」，而是「这个名字在操作数位置
   会不会被优先解释成别的东西」：寄存器表命中、宽度词命中，或字面量 `st`，
   即拒并报 `label name 'ax' is a register` / `is a size specifier`。
   实测推翻了初版「拒绝全部保留字」的口径——`mov:`/`org:`/`bits:`/`far:`/
   `short:`/`rep:` 定义后都能 `jmp` 引用（`90 EB FD`），局部 `.ax:`/`.cs:`
   同理（`90 90 EB FD`），因此全部放行；寄存器判定不分大小写（`AX:` 同拒），
   符号本身区分大小写（`Foo` 与 `foo` 是两个符号）。
   验证：`test_lang_asm` 7154 项（+56，15 条负例 + 13 条正例），既有 Golden、
   `nasm_diff_8086`、`iced_check_8086` 零变化。
45. **2026-11-18 `bits 64` 下段寄存器 `push`/`pop` 改为报错（TC-014 / ADR-0014，BUG-014）**：
   `push es`/`pop es`/`push cs`/`push ss`/`pop ss`/`push ds`/`pop ds` 七条
   在 64 位模式一直编出单字节（`06`/`07`/`0E`/`16`/`17`/`1E`/`1F`），而 64 位
   模式整族已取消（只剩 `fs`/`gs` 的 `0F A0`/`0F A8`）。根因在数据层的表达力：
   `FIXED` 的编码串只认 `o16`/`o32`/`m64`，其中 `m64` 是「**仅** 64 位」，
   而这七条要的恰好是反方向。数据层新增 `FIXED.n64.*` 前缀（`bits != 64`
   时可用），`InsnForm` 增 `n64` 字段，判定放在 `emit_insn_form` 里与
   `only64` 相邻——放进匹配阶段会让诊断退化成「操作数类型不对」。判据用
   `bits == 64` 而不是「列出 16 与 32」，`bits 32`（G4）落地后天然放行。
   验证：`test_lang_asm` 7098 项（+38），`bits 16` 的七个字节零变化，
   `nasm_diff_8086` 299 例零变化；`push fs`/`push gs` 仍报 `undefined symbol`
   ——`fs`/`gs` 当时尚未登记为寄存器（后由 TC-017 补上）。

46. **2026-11-18 G6：`0F` 映射门控与长条件分支展开（TC-010 / ADR-0012 D2/D3）**：
   8086 上不存在 `0F` 整段操作码空间（80286 起才有），此前 `cpu 8086` 下
   `movzx ax, al`、`lgdt [bx]`、`smsw ax` 全部照编。门控做在**映射级**：
   `enc_insn_db` 匹配成功后先判 `map != 0 && br == 0 && !cpu_has(I286)`，
   一条规则覆盖 `0F`/`0F38`/`0F3A` 三张表，不必逐行补 feature；文案是
   `requires 80286 or later (0F-prefixed opcodes do not exist on the 8086)`，
   并**覆盖**该行记录的行级要求（在 8086 上报「这是 0F 指令」比报
   「需要 i486」更根本）。手写路径 `enc_desc_rm`/`enc_desc_mem` 入口各加
   一道，因为它们不经数据库。**分支形式必须排除**（`br != 0`）：`jcc` 的
   rel16（`0F 8x`）与 rel8（`7x`）共用一行 `BR.jcc:8x:7x`，在映射级挡掉
   会把短形式一起弄丢。
   行级 feature 补标 42 行（386 的 `movsx`/`movzx`/`bt` 族/`bsf`/`bsr`/
   `imul` 双操作数/`setcc`/`ud2`，486 的 `xadd`/`cmpxchg`/`bswap`/
   `cpuid`/`invd`/`wbinvd`，586 的 `rdtsc`/`rdmsr`/`wrmsr`，686 的
   `rdpmc`/`sysenter`/`sysexit`/`cmovcc`，64 位的 `syscall`/`swapgs`，
   286 的 `clts`），使 `cpu 286`/`cpu 386` 也精确——13 条 `FIXED` 行没有
   `map` 字段，只能靠这一层。
   长条件分支：`cpu` 无 i386 时，`jcc` 目标超出 rel8 由「发 `0F 8x`」改为
   展开 `75 03 E9 <rel16>`（取反的短跳 `opc2 ^ 1` 跳过紧随的 `jmp rel16`，
   共 5 字节），与 NASM 3.02 同形；`branch_near` 从二态扩为三态（0 短 /
   1 近 / 2 展开），判据取 `cpu_has(I386)` 而非数据行 feature。`jmp` 的
   rel16 是 8086 原生 `E9`，不展开；`--branch-relax none` 且无 i386 时改
   报错，不产错码。
   验证：`test_lang_asm` 7060 项（+64，含 8086/286/386 三段门控矩阵与
   展开矩阵）、新 Golden `lang_8086_branch`（220 字节，与 NASM 逐字节
   一致）、`nasm_diff_8086` 299 例 `same` 240→275、`len` 26→0、
   `nasm_err` 2→0、`mismatch` 0、`iced_check_8086` 276 例回读 0 mismatch
   （新增「取反短跳 + `jmp`」判据）、完整 ctest Debug/Release 均 232/232。

47. **2026-11-18 隐含内存访问指令的段前缀词（TC-012 / ADR-0013）**：
   `xlat`/`lods*`/`movs*`/`cmps*` 的内存操作数由指令**隐含**，源码里没有
   方括号可挂段超越，此前 `XLAT CS:表` 这类写法在 Tatum 无法表达。新增
   **段前缀词**（与 `rep`/`lock` 同层、同语句）：`cs xlatb` → `2E D7`、
   `es xlatb` → `26 D7`、`ss lodsb` → `36 AC`、`cs movsb` → `2E A4`、
   `cs movsd` → `2E 66 A5`（段前缀仍在 `0x66` 之前，与 NASM 一致）。
   口径收紧的三处：`stos*`/`scas*` **报错**（唯一访问是 `ES:[DI]`，
   ES 不可超越，NASM 会静默编 `2E AA`）；无隐含内存访问的指令报
   `no implicit memory access`；有显式操作数时仍写 `cs:[bx]`（保留
   ADR-0009 §2(1) 的结论，但理由改写为「同一件事不给两种写法」）。
   前缀词**不跨行**、不叠加、只在 `bits 16` 生效——跨行这条与 NASM 的
   字节级前缀模型刻意不同（NASM 允许 `cs` 独占一行、甚至把前缀粘到
   `db` 上）。这同时消掉了 BUG-018 里「合法写法无处表达」的一半；
   `cs:` 被当标签定义（标签名不校验）仍是待修项。
   验证：`test_lang_asm` 6996 项、`nasm_diff_8086` 299 例（`mismatch` 0、
   `same` 249）、`iced_check_8086` 278 例回读 0 mismatch、完整 ctest
   Debug/Release 均 231/231（`iced_check` 侧把段前缀加入剥离表，否则
   `cs xlatb` 与解码出的 `xlatb` 会误判为助记符不符）。
   **下游（TC-013）**：移植器 `masm2tatum.py` 改为把 `XLAT CS:表` 直译成
   `cs xlatb`，IBM 5150 的判决指标变为：编码选择不同 **530** 组、语义差异
   仍 **0** 组、结构差异 **6 段**（全是汇编器插的 `nop`）、长度差 **33 字节**
   （`-27 - 6`，两处 `xlat` 归零后产物更短 2 字节）。顺带修了移植器的一个
   真缺陷：`assemble()` 没有传 `-l`，`pcbios.lst` 一直是上一轮的遗留文件，
   拿它判定数据区会把两段数据误认为代码差异——现在两趟汇编都会刷新清单。
48. **2026-11-18 16 位 disp16 的取值域（TC-011 / BUG-016）**：
   `bits 16` 的内存位移原来按**有符号** 16 位校验，`0x8000`–`0xFFFF` 一律
   报 `displacement ... out of range for disp16`；而 disp16 是**按位宽解释
   的无符号字段**（SDM ModRM 表），`[si+0xE876]` 与 `[si-0x178A]` 是同一串
   字节 `76 E8`。新增 `disp_fits()`（`value_fits(...,true) ||
   value_fits(...,false)`，合法域 `[-0x8000, 0xFFFF]`），只用于「整个 16 位
   字段被原样写入」的位置；disp8 与立即数仍按符号扩展语义判宽（`[bx+si+0x80]`
   与 `[bx+si-0x80]` 不是同一串字节）。诱因是 IBM 5150 BIOS 移植：为绕开
   误拒，移植脚本曾把 `cs:[SI+M7]` 写成 `cs:[SI+M7-0xE000]`，**6 处表地址
   静默少 `0xE000`**，字节级对拍看不出、语义级对拍才抓到。修完并删掉绕法后
   BIOS 产物**语义差异 0 组**（3901/3910 条指令，对齐 3857 组，其中编码选择
   不同 535 组、结构差异 8 段 = 6 个 1981 汇编器插的 `nop` + 2 个 `xlat` 等价
   替换），8KB ROM 字节和 mod 256 = 0、复位向量与 ROM 日期与原始逐字节一致。
   验证：`test_lang_asm` 6974 项（+4）、`nasm_diff_8086` 292 例（`mismatch` 0）、
   `iced_check_8086`、完整 ctest Debug/Release 均 231/231。
   **32 位同类问题未修**：`bits 32` 未实现（G4），无样本可验证。
   完整差异分类与逐项归因（535 组编码差异的四桶分解、31 字节长度差的加减
   拆解、13 段数据区、三条缺陷的成因）见
   [`comparison/bios-5150-port-report.md`](./comparison/bios-5150-port-report.md)。
49. **2026-11-18 8086 短编码形式与别名（TC-009 / ADR-0012，G3）**：
   `bits 16` 下补齐 8086 原生短编码——`inc ax` = `40`、`dec si` = `4E`
   （`40+r`/`48+r`，不再是 `FF /N`）、`xchg ax, bx` = `93`、`xchg ax, ax` = `90`
   （`90+r`）、`mov ax, [0x1234]` = `A1 34 12`（`A0`–`A3` moffs，只接受
   常量偏移、可与段超越组合成 `26 A1 34 12`）、`add al, 0x12` = `04 12`
   与 `test ax, 0x1234` = `A9 34 12`（累加器立即数），以及 `retn`/`loopz`/
   `loopnz` 三个别名。新增第 9 类编码规格 `MOFFS`、GPR 的 `/f` 后缀与
   `al`/`moffs8`/`moffs16` 三个类型词（+30 行数据）。`add ax, 0x12` 仍选
   `83 C0 12`（与 NASM 同长时它选 `83`），只有放不进 imm8 才用 `05`。
   **只在 `bits 16` 生效**：`bits 64` 的 `inc ax`/`xchg ax, bx`/`add al, 1`/
   `mov al, [0x1234]` 字节零变化（`B16` 门控）。验证：`test_lang_asm`
   6970 项（+112）、新 Golden `lang_8086_short`（106 字节）、
   `nasm_diff_8086` 289 例（`same` 210→240、`len` 53→26，仅剩长条件
   分支与 `jmp short`，归 TC-010）、`iced_check_8086` 269 例解码回读；
   完整 ctest Debug/Release 均 231/231。（未提交）
50. **2026-11-18 描述符类指令的 16 位操作数前缀（TC-008 / ADR-0011 / BUG-012）**：
   `sldt`/`str`/`smsw` 的**寄存器**目的在「宽度 ≠ 当前模式默认宽度」时发
   `0x66`——`bits 64` 的 `sldt ax` = `66 0F 00 C0`（原本编成 `sldt eax`、
   RAX 高 48 位被清零）、`bits 16` 的 `sldt eax` = `66 0F 00 C0`（原本编成
   `sldt ax`）；**内存**形式一律不发（`sldt word [rax]` = `0F 00 00`，
   宽度由操作码固定为 r/m16）。`bits 16` 下 `sldt rax` 一族从「静默降级成
   16 位形式」改为报 `64-bit operand is not available in 16-bit mode`。
   改动只在 `enc_desc_rm`（`size_pfx` + 一条 64 位守卫，`0x66` 发在 REX 前），
   数据层与生成器零改动。`smsw ax` 发 `66` 属**刻意偏离 NASM 3.02**（NASM
   漏发、iced 证明 `0F 01 E0` 是 `smsw eax`），记入 `syntax-v0.1.md` §9.7。
   验证：`test_lang_asm` 6858 项（+36，红阶段 12 条失败全为字节差/诊断）、
   新 Golden `lang_desc_rm_prefix`（62 字节，bits 16 段 30 + bits 64 段 32）、
   NASM 3.02 逐字节对拍（差异仅 `smsw` 两行，均为有意）、iced-x86 1.22.0
   按对应位宽反汇编把 18 条指令逐条还原、`len` 之和等于两段长度；
   完整 ctest Debug/Release 均 228/228。（提交 `b85f771`）
51. **2026-11-18 `push`/`pop` 裸内存按模式取宽度（TC-007 / BUG-013）**：
   `bits 16` 下 `push [bx]` = `FF 37`、`pop [bx]` = `8F 07`、
   `push [0x1234]` = `FF 36 34 12`、`push es:[bx]` = `26 FF 37`——裸写法
   按模式默认 16 位编码、不发 `0x66`，与写 `word` 同字节。纯数据改 4 行：
   给 `m64` 加 `B64`、给 `m16` 加 `D16`，**行序不变**。bits 16 里 `m64`
   被 `B64` 挡掉、`m16` 用 `D16` 补宽度；bits 64 里裸内存仍由 `m64` 先
   接走，只有显式 `word` 才落到 `m16` 并发 `0x66`（七条基线字节零变化）。
   首版方案想拆成「`B16` 行 + `B64` 行」两条同类型词，被生成器的重复行
   检查直接拒绝——**它只看「操作数签名 + 立即数码」，不看模式标志**，
   这反过来逼出了更短的解。验证：`test_lang_asm` 6822 项（+56）、
   新 Golden `lang_push_pop_16`（30 字节）、NASM 3.02 的 27 例逐字节
   对拍（唯一不同是 `push word 0x1234`，宽度前缀不允许修饰立即数，
   属既有规则）、iced-x86 16 位反汇编核对无残留字节。
   另登记 **BUG-014**：`bits 64` 仍放行 `push es`/`pop es` 等六条
   （`FIXED` 规格无模式门控能力，建议与 G4 一起做）。（提交 `6c3d8ea`）
52. **2026-11-18 G2 收尾：16 位近间接 `jmp`/`call`（TC-006）**：`FF /4`
   （`jmp r16`/`jmp [mem]`）与 `FF /2`（`call …`）落地，`bits 16` 下
   `jmp ax` = `FF E0`、`call ax` = `FF D0`、`jmp [bx]` = `FF 27`、
   `call [bx]` = `FF 17`；裸内存按 16 位默认宽度编码（写 `word` 等价），
   支持 8 种 16 位寻址形态、段超越（`jmp es:[bx]` = `26 FF 27`）与
   disp16 绝对地址（`jmp [0x1234]` = `FF 26 34 12`）。纯数据补 4 行
   （既有类型词 `gpr16`/`m16`），**行序即语义**：`m16` 必须在 `mfar`
   之后（匹配器不校验「写了 `far` 就必须落 far 形式」）、在 `rm64`
   之前（`D64` 会先接走裸内存并在发射阶段硬报 64 位错误、不回退）。
   顺带把 `mfar`/`mfarld` 的 `mem_w` 由 4 改 2——`mem_w` 的语义是
   **操作数宽度**而非远指针的 4 字节总长，改前 `jmp far word [bx]` 会
   静默编成近跳转 `FF 27`。验证：`test_lang_asm` 6766 项（+54）、
   新 Golden `lang_indirect_near`（28 字节）、NASM 3.02 的 28 例逐字节
   一致、iced-x86 16 位反汇编核对无残留字节。（提交 `d773d9a`）

53. **2026-11-18 G2 段超越前缀与远指针（TC-002 / ADR-0009）**：`bits 16`
   下三类 8086 写法落地，字节与 NASM 3.02 逐字节一致——段超越
   `es:[bx]`/`cs:[si]`/`ss:[bp]`/`ds:[di]`（前缀 `26`/`2E`/`36`/`3E`
   发在 `66` 之前）、远指针立即 `jmp`/`call <seg>:<off>`（`EA`/`9A` +
   off16 + seg16）、远间接与装载 `jmp far [mem]`（`FF /5`）、
   `call far [mem]`（`FF /3`）、`les`/`lds`（`C4`/`C5 /r`）。数据表新增
   第 8 类编码规格 `FAR.<opc>`、三个类型词（`ptr1616`/`mfar`/`mfarld`，
   总 70 个）、两个描述符标志（`F_FAR` = 必须写 `far`、`F_NOSHARE` =
   远内存宽度不参与宽度共享）与 GPR 标志 `D16`；段前缀只在发射层插入，
   `mem_analyze` 的 16 位 mod/rm 计算零改动。三条刻意偏离 NASM：段超越
   必须写在方括号外、每条指令至多一个段超越、远间接必须写 `far`。
   `test_lang_asm` 6712 项（本批 +29），两条 Golden 由 NASM 生成并用
   iced-x86 16 位反汇编交叉验证（无残留字节）。（提交 `fe3ba17`）
54. **2026-11-18 G2 方案：ADR-0009 + TC-002（方案阶段）**：按
   `AGENTS.md` §2.1 新契约先出方案。`ADR-0009` 定 16 位
   段超越与远指针的语法与编码边界——段超越 `es:[bx]`（前缀在方括号外，
   只允许 es/cs/ss/ds、必须带内存操作数、仅 `bits 16`）、远指针
   `jmp <seg>:<off>`（两段 16 位常量，不收符号）、`far` 作操作数修饰符
   （`jmp far [mem]` = `FF /5`）、`les`/`lds` 走 GPR 规格；数据表新增
   类型词 `ptr1616`/`mfar` 与第 8 类编码规格 `FAR.<opc>`；六个备选方案
   逐条记否决理由，并附 NASM 3.02 实测 17 行字节对拍表。
   `TC-002`（L2）设计方案五要素齐全，白名单与红/绿验证计划已定。
   （提交 `7875b57`；同日按上条落地，ADR 已转 `Accepted`、卡已 `Done`。）

55. **2026-11-18 G5 收口：8086 编码正确性（TC-003 / TC-004 / TC-005，ADR-0010）**：
   先让 `cpu 8086` 成为可信断言，再补齐清单空洞。`cpus.dat` 的 `[isa]`
   段末追加 `i80186`（`i286.parent` 改指它），17 条 186 专有行登记该
   能力档，`cpu 8086` 对 `pusha`/`popa`/`ins*`/`outs*`/`leave`/
   `push imm8`/`C0`-`C1` 立即数移位/`imul` 三操作数报
   `requires 80186`（`lang_asm.c` 零改动，全走既有 `f->feat` 路径）；
   `n1` 立即数后缀（`IMM_CODES` 只追加、`IMM_RANK` 独立排序契约）配
   `D0`/`D1` 隐式 1 形式，`bits 16` 下 `shl ax, 1` 编 `D1 E0`（8086 唯一
   合法编码），`bits 64` 字节不变；补 `rcl`/`rcr`（`$group rot` 加成员
   `:2`/`:3`）、`sal`（独立 6 行 `/4`，与 `shl` 同步带 `i80186`）、
   `xlatb`（`FIXED.D7`）、`repz`/`repnz`（`prefix_kind` 的 `||` 别名）。
   8086 助记符清单只剩 `esc` 未支持。（提交 `fe3ba17`）
56. **2026-11-18 AGENTS.md 契约化改造 + 任务卡机制启用（TC-001）**：
   `AGENTS.md` 重写为 204 行契约摘要（优先级 / 每次任务前必做 /
   硬约束 / 权限三级 / 变更分级 / 单一事实源 / 术语红线 / 绝对禁止 / 提交 /
   不一致处理），`source_of_truth` 改 `false`；细节按单一事实源下沉到
   `testing.md` §1.1（验证矩阵）、`definition-of-done.md` §7（报告格式）、
   `09-operations.md` §2（构建规则）、`05-high-level-design.md` §7（跨平台
   注意点）、`00-index.md` §1/§1.4（文档分工与生成物清单）。新增 §2.1
   「编码前必须定好设计方案」（改动点与文件 / 取向 / 兼容性与影响面 /
   被否决方案 / 验证方式，五项缺一即视为没方案）与任务卡门禁：黄区及以上
   无 `status: Confirmed` 的卡、卡内无设计方案，不得写实现代码。
   `process/task-card.md` 升 0.3（方案节 + TDD 红/绿证据 + 升版栏）；
   `.ai/task-cards/` 从 0 张变为 1 张（`TC-001`）。决策见 `ADR-0008`
   （Accepted，取代 ADR-0007 的「章节编号不变」约束）。全仓活文档 60 处
   章节号引用一次同步，历史记录保留旧号；顺带修掉 ADR-0002 指向
   「§11 风险 1」的既有坏引用。（提交 `7875b57`）

57. **2026-11-18 文档架构统一（改名 01–09 + 新增 08 与 reference）**：
   基线文档改为 `01`–`09` 编号命名（`charter/glossary/requirements/tech-selection/
   architecture/traceability/operations` → `01`–`09`），`06` 保留"角色编号"
   由六份主题文档共同承担（不合并、不造空目录页）；`08-security-privacy.md`
   从宪章 §7 抽出并扩写为独立文档（信任边界、T-01～T-10 威胁模型、资源上限、
   文件系统边界、诊断注入缺口、安全测试清单、复审触发）；新增
   `reference/sources.md`（S-01～S-08 外部依据、关键结论摘录、六条否决记录）；
   `00-index.md` 重写为统一表格结构（编号 / 文件 / 内容 / 状态 / 单一事实源
   + 增补文档独立成节 + 阅读顺序 + 状态 + frontmatter + 维护规则）。
   全仓 112 处引用同步（含 `tests/check_docs.py` 8 处路径常量与
   `tests/doc_version.py`）；历史记录（`development-log.md` 旧条目、
   `.ai/sessions/` 旧交接）保留旧名，索引 §3 有说明。21 份文档升版。
   注：`06` 的说明与"增补文档"分节是本项目的适配，已在索引
   §1.1/§1.2 写明理由。（提交 `7875b57`）

58. **2026-11-18 H1 补测：清单测试覆盖补齐 + 同文件保护修复**：
   用户问「列表输出是否增加了测试用例」，核实后确有（46 项单元 + 4 条
   golden），但补测时撞出一个真缺陷：`-o a.bin -l a.bin` 在目标文件
   尚不存在时**没有被拦住**（`outfile_same` 依赖 `_stat64` 双方都成功，
   新文件 stat 失败即返回 false），结果清单写覆盖了刚写好的二进制。
   修复：新增 `outfile_same_path`（先按 inode/规范化路径判定，判不出
   再比规范化名字：Windows 用 `_fullpath`，POSIX 去掉前导 `./`），
   CLI 的同名校验改用它。补测：单元新增「空源码只有两行表头」与
   「align 填充字节进字节列 + bin 多段地址按拼接偏移继续」两组共 16 项
   检查（`test_lang_asm` 6550→**6566**）；golden 新增 4 条失败用例
   （同文件、`--dump-tokens` 互斥、`-l` 重复、`--list=` 空值），
   CTest 219→**223**，Debug/Release 均 **223/223**。

59. **2026-11-18 H1 清单（listing）输出（新特性，工具链）**：
   `-l/--list <file>`（`-` 为 stdout）把逐语句清单写出：表头
   （文件名、格式）+ 段切换标记 + `<行号> <地址> <机器码字节> <源码>`
   四列。地址 = org 基址 + 文件拼接偏移 + 段内偏移（elf64 为节内偏移），
   列宽随文件末尾位宽（16 位 4 位、64 位 8 位），同一份清单内一致；
   字节列每行 8 个、超出续行（续行行号与地址列留空）；`nobits` 的
   `res*` 无字节。记录来自第一趟布局（段/偏移/长度/org 基址）与第二趟
   实际写入区间，**不改变任何输出字节**（`listing` 为 NULL 时不分配
   记录数组）。实现踩到两个坑：语句开始时尚未建段时若用「语句结束
   位置」当起点，会把自己写出的字节算进起始偏移（`mov dx, msg` 整条
   丢字节）；源码列按记号单空格连接会把 `section .text` 渲染成
   `section . text`，改为逗号/冒号/点号/`)`/`]` 前与 `(`/`[`/点号后
   不留空格。CLI 契约：仅限 `--frontend=lang`，与 `--emit-asm`/
   `--dump-tokens` 互斥，清单不得与 `-o` 同文件或同为 stdout（四条
   失败用例覆盖）。`test_lang_asm` 6504→**6550**（新增 46 项清单结构
   检查），CTest 215→**219**（1 个正常用例 + 3 个失败用例），
   Debug/Release 均 **219/219**。

60. **2026-11-18 G1 16 位模式与 8086 基础指令（新特性，非纯数据）**：
   `bits 16|64` 伪指令（默认 64、可中途切换、`bits 32` 明确报未实现）、
   16 位寻址（SDM 表 2-2 的 8 种 rm 形态，无 SIB/无比例，`[bp]` 强制
   `mod=01`+`disp8=0`，无基址为绝对 disp16）、默认操作数 16 位
   （16 位操作数不再发 `66`）、近分支/调用 rel16、`loop`/`jcxz` 一族
   只有 rel8（新增 `BR.sjmp`，不参与松弛）、段寄存器 `es`/`cs`/`ss`/`ds`
   （新 `sreg`/固定段寄存器两个类型词，`mov` 走 `8C`/`8E`、`push`/`pop`
   走 `06`/`0E`/`16`/`1E` 与 `07`/`17`/`1F`）、19 个 8086 无操作数指令。
   数据格式三处扩展：`FIXED.o16/o32/m64`（同一条 `cbw` 在两种位宽下
   前缀翻转、`cdqe` 只在 64 位模式成立）、`GPR.B16/B64`（`push imm`
   在 16 位是 `68 iw`、64 位是 `68 id`，一行两模式必错其一）、
   `BR.sjmp`。`cpu` 门控改为按当前位宽判定，`bits 16` 下 `8086`/`8088`/
   `80186`/`80188`/`80286` 可用。**一处实测纠错**：`[bp+si]`/`[bp+di]`
   的 `mod=00` 合法（只有 `[bp]` 单寄存器被 disp16 占用），首轮按
   「bp 参与就要位移」写错，被 NASM 对拍抓到。NASM 3.02 `[BITS 16]`
   逐条对拍 122 例（114 例字节完全相同，7 例为 Tatum 统一采用通用
   形式、1 例为不支持 `short` 关键字），`test_lang_asm` 6410→**6504**，
   Debug/Release ctest 均 **215/215**。
61. **2026-11-18 E 手写编码器迁移评估（P8 计划内最后一项，仅文档）**：结论是**三类都暂不迁移**。E1 `in`/`out` 有生成器级硬阻断——`/n` GPR 形式只接受 `void` 或单个 `imm`（`out` 的端口立即数在第一位，而引擎硬编 `imm_idx = nops-1`），且 `in ax, dx` 需要**强制** `66`，规格只有抑制开关 `N66`。E2 描述符指令可用 `r16/m16` + `GPR.N66` 复现字节（`smsw` 需拆两行、`sgdt` 用 `m` 会放宽显式宽度），E3 字符串可用 20 个 `FIXED` 行（空表行须排在同名 SSE 形式之后），但两者的诊断文案都会从手写定制措辞退化为通用「operand N of 'x' must be …」，与「迁移必须保证诊断不变」的前提冲突；共同成本在诊断质量而非编码。证据用生成器 `parse()` 直接喂候选行验过（`temp/e/probe_e.py`）。**顺带发现 BUG-012**：`sldt ax`/`str ax`/`smsw ax` 不发 `66`，与各自的 32 位写法编出同一串字节（iced 解码为 `sldt eax`），已登记待决策。纯文档，无代码改动，Doc 门禁通过。
62. **2026-11-17 D6 MMX（D 系列收口片）**：`mm0`–`mm7` 寄存器类 +
   70 个助记符、82 个形式（形式 2022→2104、助记符 995→1010）。全部是
   `NP 0F` 编码：**没有强制前缀、没有 VEX/EVEX**。评估结论是「可低成本
   实施」——编码侧零改动（NP 路径早已存在、REX.B 随基址发出、`emms`
   走 `FIXED.0F77`），唯一成本是寄存器类：mm 与掩码寄存器 k 同处
   「宽度 0 / 编码 0..7」的域，故给 `RegDef` 加 `mmx` 字段并在 k 的
   三处判定补 `!mmx`（否则 `kmovb k1, mm0` 会静默编成 k0）。
   `movd`/`movq` 的 GPR 方向是 `/s` 存储形式，64 位 GPR 必须写 `movq`；
   `pextrw`/`pmovmskb` 的 GPR 在 reg、mm 在 rm，`pinsrw` 相反。
   一处数据布局约束：与 xmm 重名的 55 个助记符必须插在各自 xmm 形式
   之后（生成器要求同助记符形式连续），只有 15 个 MMX 独有助记符留在
   文件末尾。NASM 3.02 对拍 188 例 0 差异、iced-x86 1.22.0 解码 25 例
   全一致，`test_lang_asm` 6292→**6410**，Debug/Release ctest 均
   **215/215**。
63. **2026-11-17 D5 SSE4a（D 系列第五片）**：4 个助记符、6 个形式
   （形式 2016→2022、助记符 991→995）。四条都是 AMD 的传统 SSE 编码，
   **没有 VEX/EVEX、没有 16 位与内存源形式**。评估点成立：`extrq`/
   `insertq` 的立即数形式在 ModRM 之后连续两个 imm8，而 `InsnForm.ib`
   此前只是布尔——改为计数（0/1/2）并新增 `+ib2` 后缀，发射走
   `emit_trailing_imm8` 循环，「最后一个非 imm8 操作数」统一写成
   `nops-1-ib`。两条结构事实：`extrq` 的双立即数形式 ModRM.reg 是
   **固定 `/0`**（唯一 xmm 在 rm），`insertq` 的同位置是目的寄存器；
   `movntss`/`movntsd` 是 `F3`/`F2 0F 2B /s`，只有 m32/m64 一种宽度。
   门控上 `sse4a` 与 `sse4.1`/`sse4.2` 同挂 `sse3`，是**兄弟而非父子**。
   **一处生成器坑**：输出模板写 `1 if f.ib else 0`，把计数压回布尔，
   数据侧看着对、字节只发出第一个立即数。NASM 3.02 对拍 74 例 0 差异、
   iced-x86 1.22.0 解码 20 例全一致，`test_lang_asm` 6204→6292，
   Debug/Release ctest 均 215/215。
64. **2026-11-17 D4 BMI2（D 系列第四片）**：8 个助记符、16 行数据
   （形式 2000→2016、助记符 983→991）。评估点成立：`bzhi`/`sarx`/
   `shlx`/`shrx` 的 vvvv 取**第三**操作数、ModRM.rm 退到第二，既有
   NDS/NDD 表达不了，新增编码角色 `NDS3`——连带要把 rm 索引从「最后
   一个非立即数」前移一位，只改 vvvv 会编出「vvvv 保留、rm=第三操作
   数」的错字节且不报错。四条易错事实：两种操作数顺序并存（PDEP/
   PEXT/MULX 是 NDS，BZHI 一族是 NDS3）；NASM 给 MULX 标 `vex.ndd`
   但 `*` 在第二操作数，故 Tatum 侧是 NDS；RORX 无 vvvv 且 imm8 是
   真值（`-1` 编成 0xFF、`256` 报错）；四条 NDS3 的 pp 全不相同
   （NP/F3/66/F2）。八条都没有 16 位形式，vvvv 位置只收寄存器。
   NASM 3.02 对拍 91 例 0 差异、iced-x86 1.22.0 解码 24 例全一致，
   `test_lang_asm` 6042→6204，Debug/Release ctest 均 215/215。
65. **2026-11-17 D3 AES-NI 与 VAES（D 系列第三片）**：16 行 / 12 个
   助记符（形式 1984→2000、助记符 971→983）。传统六条
   （`aesenc`/`aesenclast`/`aesdec`/`aesdeclast`/`aesimc`/
   `aeskeygenassist`）是 66 前缀的 SSE 形式；`vaesenc`/`vaesenclast`/
   `vaesdec`/`vaesdeclast` 是 NDS 三操作数，VEX 128/256 与 EVEX 三
   宽度并存；`vaesimc`/`vaeskeygenassist` **只有 VEX.128**（vvvv
   保留、无 256/EVEX，iced 的 Code 表可证）。三条易错事实：EVEX VAES
   **不接受任何装饰符**（SDM 无 `{k1}{z}`，NASM 报 mask not
   permitted、iced 报不支持 opmask，数据行标 `NM`）；512 位内存源按
   **TFV** 压缩 disp8（64 字节刻度）；EVEX 128/256 只能由 xmm16–31
   触发。**门控不抄 NASM**：NASM 把 VEX.128 VAES 标成只要 AVX，
   Tatum 一律要求 `vaes`。为表达「AVX ∧ AES」，`cpus.dat` 的 `parent`
   支持逗号（`vaes` = `avx,aes`，DAG 闭包）、`insns.dat` 的 `feat`
   支持 `a+b`（位与），`cpu` 语法不变。顺带修两处：形状全中只缺扩展
   时改报能力缺口（原先给误导性的「操作数必须是 xmm/ymm」）；Intel
   型号行自 Westmere 起全缺 `aes`、VAES 型号缺 `vaes`（BUG-011），
   补 17 + 7 个型号。NASM 对拍 75 例 0 差异，`test_lang_asm`
   5888→6042，Debug/Release 215/215。
66. **2026-11-17 D2 F16C（D 系列第二片）**：`vcvtph2ps`/`vcvtps2ph`
   的 VEX 与 EVEX 三档宽度（10 行数据，形式 1974→1984、助记符
   969→971）。五条实测结论：源/目的宽度**恒差一档**（`xmm←m64`、
   `ymm←m128`、`zmm←m256`，同宽写法两侧都拒）；`hvm` 元组按**窄的
   一侧**取（载入看源、存储看目的，T8/T16/T32），`[rax+8]` 与
   `[rax+16]` 因此会在不同宽度下落进同一个 disp8；强制前缀是 **66
   而非 F3**；载入侧**没有广播**、`{sae}` 只属 512 位且要求寄存器源；
   存储的 512 位 `{sae}` 只支持**寄存器目的**（可与掩码并存），内存
   目的配舍入明确拒绝（NASM 字节来自 `disp8.h` 未处理分支、iced 判非法）。
   `vcvtps2ph` 的舍入由 **imm8 低 2 位**承担（bit2 = 改用 MXCSR），
   不是 `{rn-sae}`，越界立即数按 imm8 原样收。**顺带修掉一个潜伏
   缺陷**：`/s` 形式的舍入装饰符落点在目的位、取值却在 `reg` 位，
   导致 `EVEX.b` 被静默丢弃、`{rn-sae}` 被静默接受（`vcvtps2ph
   ymm1, zmm2, {sae}, 3` 原编 `62 f3 7d 48`）。新增 56 个用例（31 正
   + 25 反），NASM 3.02 对拍 76 例 0 差异，10 个历史套件零回归；
   `test_lang_asm` 5776→5888，Debug/Release 215/215。
67. **2026-11-16 D1 FMA3（D 系列首片）**：60 个助记符的 VEX 与 EVEX
   形式（`vfmadd`/`vfmsub`/`vfnmadd`/`vfnmsub`/`vfmaddsub`/`vfmsubadd`
   × 132/213/231 三序 × ps/pd/ss/sd），62 行数据展开 **156 个形式**
   （助记符 909→969，形式 1818→1974）；12 个 `$group` 模板，是本表
   至今压缩率最高的一处。三条编码事实：ps 与 pd 同操作码只差 W 位，
   **ss/sd 是 ps/pd 的操作码 +1**（`vfmadd132ps:98` 对
   `vfmadd132ss:99`，生成脚本首轮按「同形同码」推，30 条对拍 DIFF
   才发现），`addsub`/`subadd` 两族**没有标量**。权限与 `vaddps` 完全
   同构（ER 族：打包仅 512 位、标量 `LIG` 不受限、需寄存器源），打包
   有广播（`T4`/`T8`）而标量没有。**顺带修掉一个跨片门控缺陷**：混合
   VEX/EVEX 的助记符此前按首个形式的 `feat` 做助记符级前置拦截，且
   形式匹配遇能力不足即 `return false`，而 `avx512f` 的能力闭包父级是
   `avx2`、不含 `fma`，于是 `cpu avx512f` 编不出任何 EVEX FMA；改为
   逐形式检查、记缺口继续试（`cpu_has`/`cpu_allows` 复用同一判据，
   兜底诊断插在 `imm_blocked` 之前）。新增 918 项检查，NASM 对拍 461
   例 0 差异，10 个历史套件零回归；`test_lang_asm` 4858→5776，Debug
   215/215。提交 `0ca0dcb`。
68. **2026-11-16 B5 k 目的的比较形态（B5 收尾）**：本片 6 行——`vcmpps`/
   `vcmppd`（各两行：full 向量 + 广播）、`vcmpss`/`vcmpsd`（各一行，
   `LIG`）；形式 1812→1818。六条实测结论：与同助记符的 VEX 形式**只靠
   目的类型区分**（k vs xmm），共存不歧义；`{k2}` 是**合并掩码**，故
   `{z}` 一律拒绝；谓词**仍是 `imm8`**（低 5 位有效，位 5-7 保留但两侧
   都不校验），上一批「谓词换成操作码扩展」的说法已订正（那是 `VPCMP*`
   族）；打包有广播（ps `T4`、pd `T8`）而标量没有；`{sae}` 只在 512 位
   打包与 `LIG` 标量上成立且要求寄存器源（与广播抢 EVEX.b）。
   唯一的 C 侧改动：NASM 把 `{sae}` 写在 **imm8 之前**，故把独立装饰符组
   的位置从「只能最后一段」放宽到「任意操作数之后」，并补了「两个独立组
   并存报重复」的检查。新增 190 项检查，NASM 对拍 101 例 0 差异；
   `test_lang_asm` 4668→4858，Debug 215/215。提交 `dcaf63a`。
69. **2026-11-16 B5 标量转换的 EVEX 形式**：本片 18 行——`vcvtss2sd`、
   `vcvtsd2ss`、`vcvt{t,}ss2si`/`vcvt{t,}sd2si`（r32/r64 各一）、
   `vcvtsi2ss`/`vcvtsi2sd`（寄存器与内存源各二）；形式 1794→1812。
   五条实测结论：舍入权限**逐条不同**（精度保持的 `vcvtss2sd` 与纯截断的
   `vcvtt*2si` 只收裸 `{sae}`，会丢精度的 `vcvtsd2ss`/`vcvt*2si`/
   `vcvtsi2s*` 只收 `{rn,rd,ru,rz}-sae`，判据是「这一步是否可能丢精度」）；
   舍入/SAE 要求寄存器源；掩码只在 ss2sd/sd2ss 目的上成立，其余标 `NM`
   （`NM` 收窄后首次出现「NM + ER 共存」）；标量 `.LIG.` 豁免
   `avx512vl`；内存宽度随**源**元素宽度、元组按源宽取 `T4`/`T8`，与 W 位
   无关（`vcvtss2si r64, dword [rax]` 合法）。顺带把 `NM` 的拒收文案改为
   「does not accept mask or broadcast decorators」，新增 168 项检查，
   NASM 对拍 87 例 0 差异；`test_lang_asm` 4500→4668，Debug 215/215。
   提交 `842fa35`。
70. **2026-11-15 B5 标量比较 `vcomis*`/`vucomis*` 的 EVEX 形式**：本片
   4 行——`vcomiss`/`vucomiss`（`LIG` + `T4`）、`vcomisd`/`vucomisd`
   （`W1` + `LIG` + `T8`）。四条实测结论：结果写 EFLAGS 故**没有掩码**，
   但新增了 `{sae}` 且属 **SAE 族**（`{rn-sae}` 一族拒绝）；`{sae}` 要求
   **寄存器源**（`vcomisd xmm16, [rax+8], {sae}` 被拒）；标量 `.LIG.` 使
   xmm 档次豁免 `avx512vl`；内存宽度随助记符元素宽度（ss 只收 dword、
   sd 只收 qword）。为表达「无掩码但可 `{sae}`」，把 `NM` 旗标从
   「不接受任何装饰符」**收窄为「不接受掩码与广播」**（`lang_asm.c` 的
   `f->nomask` 检查去掉 `rc` 一项；现有 19 行 NM 数据均未标 `ER`/`SAE`，
   行为不变）。新增 82 项检查，NASM 对拍 46 例 0 差异；`test_lang_asm`
   4418→4500，Debug 215/215。提交 `b17f805`。
71. **2026-11-15 B5 `vpmovsx/zx` 半宽源扩展传送**：本片 36 行——
   `vpmov{s,z}xbw/bd/bq/wd/wq/dq` 各三种宽度。形态特点是**源恒为半个
   目的宽度**（bw/wd/dq 系依次接 xmm/xmm/ymm，bd/bq/wq 系依次接
   xmm/xmm/xmm），写全宽源一律拒绝。三条实测结论：这些形式**没有广播**；
   disp8 压缩按**源元素宽度**取元组（bw/wd/dq 为 T8/T16/T32、bd/wq 为
   T4/T8/T16、bq 为 T2/T4/T8），拿目的宽度算会整体偏档；ISA 归属只有
   `VPMOVSXBW`/`VPMOVZXBW` 要 `avx512bw`，看似更宽的
   `VPMOVSXWD`/`VPMOVSXDQ` 反而只要 `avx512f`（判据是目的元素粒度，
   不是源元素粒度）。新增 132 项检查，NASM 对拍 141 例全一致；
   `test_lang_asm` 4286→4418，Debug 215/215。提交 `ec52fcd`。
72. **2026-11-15 B5 洗牌/解包与 dword 变量移位**：本片 46 行——
   `vpshufd/hw/lw`、`vpslldq/rldq`、`vpsrad`、`vpermilps/pd`（imm8 与
   寄存器控制两形态）、`vshufps/pd`、`vunpck*`，并新登记
   `vpsllvd/vpsrlvd/vpsravd`。四条实测结论：`vpslldq/rldq` 的 EVEX
   **没有掩码**（漏写 `NDD` 会让 vvvv 归零、字节错成 `62 f1 7d`）；
   **「broadcast not permitted」有时只是参数个数不对**（`vshufps`
   漏写末位 imm8 会被误判成无广播）；`vpshufhw/lw` 按字操作确无广播，
   而 `vpshufd` 有 `m32bcst`；立即数移位形式（`vpsll/rl/ra`、
   `vprol/r`）本身**允许内存与广播**（Op/En FVI），此前 B1.2 只登记
   了寄存器形式，本次一并补齐 13 组。新增 84 项检查，NASM 对拍 87 例
   全一致；`test_lang_asm` 4202→4286，Debug 215/215。提交 `7a1278f`。
73. **2026-11-15 B5 打包整数片的 EVEX 形式**：B5 第二片连做 24 行——
   `vpabsb/w/d`、`vpmaddwd`、`vpmullw/hw/huw`、`vpsadbw`、`vpsubq`、
   `vpmuldq`、`vpmuludq`、`vpmulld`、`vpmaxsd/ud`、`vpminsd/ud`。
   三条与「同族一致」直觉冲突的结论：`vpsadbw` 的 EVEX **没有掩码**
   （SDM 指令列无 `{k1}{z}`，数据行须标 `NM`，而同族 `vpmullw` 有掩码）；
   BW 类无广播且内存操作数**必须整宽**（写 `dword` 报
   `operand size mismatch`）；qword 广播走 **W1 + T8**（disp8×8）而
   dword 广播走 T4（disp8×4），元组选错会让压缩比例整体偏一档。
   新增 92 项检查，NASM 对拍 71 例全一致；`test_lang_asm` 4110→4202，
   Debug/Release 215/215。洗牌/`vpmovsx`/比较/转换片仍在清单里。
   提交 `b3218a1`。
74. **2026-11-15 B5 数据移动与广播的 EVEX 形式**：`vmovaps` 等只有 VEX
   数据行的助记符用 xmm16-31 时报 `requires an EVEX form`。先用
   `temp/gs/vex_only.py` 把 164 个 VEX-only 助记符逐个问 NASM（512 位
   操作数模板 → 首字节是否 `0x62`），分成「EVEX 存在 / 不存在 / 换了
   助记符」三类，只补第一类。本批 28 行：`vmovaps/apd/ups/upd` 的载入
   与存储、`vmovddup/sldup/shdup`、标量 `vmovss/sd`、`vmovd/q`、
   `vmovntps/pd/dq`、`vbroadcastss/sd`。三条实测结论与「照抄 VEX 行」的
   直觉冲突：传送类 EVEX **没有广播**；`vmovd`/`vmovq`/`vmovnt*`
   **不接受任何装饰符**（标 `NM`）；`vmovq xmm, xmm` 的 EVEX 是 **W1**
   而 VEX 编 W0。新增 64 项检查，NASM 对拍 85 例全一致；`test_lang_asm`
   4046→4110，Debug/Release 215/215。提交 `149696e`。
75. **2026-11-15 B4 嵌入式舍入/SAE、ER/PF、标量 range（P8 收尾）**：把
   `rc` 装饰符从「仅标量 L0」放开到 SDM 的实际权限模型。关键结论是
   **`ER` 与 `SAE` 是两种不同权限**，不能互推——`vaddps`/`vdivps`/
   `vsqrtps`/`vscalefps`/`vcvtps2dq` 只收 `{rn,rd,ru,rz}-sae`，
   `vmaxps`/`vminps`/`vgetexpps`/`vcvttps2dq`/`vcvtps2pd` 只收裸
   `{sae}`，`vrangess/sd` 两者都不接受；逐族用 NASM 探测（
   `temp/gs/probe_er.py`）确定后再标数据行，不按"同类指令应当一样"猜。
   编码侧三条约束进校验：打包舍入只在 512 位可用、源必须是寄存器、
   `.LIG.` 标量不受限。顺带补上 NASM 的尾部独立装饰符写法
   （`vaddss xmm1, xmm2, xmm3, {rn-sae}`，NASM 不接受挂寄存器的写法），
   并修掉"装饰符挂错位置被静默丢弃"的缺陷（BUG-008）。数据侧补
   27 行：`vdivps/pd`/`vsqrtps/pd`/`vminps/pd`/`vmaxps/pd` 及标量
   `vmin/vmax` 的 EVEX 行、`vcvtps2dq`/`vcvttps2dq` 的 EVEX 行、
   AVX512ER 10 行、AVX512PF 16 行、`vrangess/sd` 2 行。新增 80 例，
   NASM 3.02 对拍 **105 例全一致**（C3 73 例、B2.5 76 例回归也全绿）；
   `test_lang_asm` 3966→4046，Debug/Release 215/215。**P8 全部完成**。

76. **2026-11-15 C3 gather/scatter（VSIB）**：P8 里最大的一块改造，
   RISK-04 的最高风险项。先写设计说明（`design-insn-tables.md` §4.1）并
   用 NASM 3.02 实测反推位布局，再动代码——实测纠正了两处旧认知：索引
   寄存器 bit4 落在 `EVEX.V'`（P2 bit3）而不是 P1 bit2，且 disp8×N 的 N
   是**数据元素**字节数（`vgatherdpd` 用 dword 变址但 N=8）。数据侧一次
   做完 gather 与 scatter 共 16 个助记符 / 48 行（`/s` 存储形式早已支持，
   原计划的 C3b 拆分不必要）；模型侧新增 `Operand.vsib`、类型词
   `vsibx/vsiby/vsibz` 与 `InsnOpDesc.idx_w`，`parse_mem` 接受向量变址。
   同时修掉四个被 VSIB 变成可达路径的既有缺陷：`regs.dat` 缺
   `xmm16..31`/`ymm16..31`、`mov rax,[ymm0]` 静默编成 `[xmm0+disp32]`、
   VEX/SSE 不校验 rm 向量寄存器号、高位寄存器没有 EVEX 回退。新增 52 例，
   NASM 对拍 73 例全一致；`test_lang_asm` 3862→3966，Debug/Release
   215/215。**FR-32 转「已实现」**。
77. **2026-11-15 B2.5 下半 DQ 族与 vfpclass 广播**：补 54 行 / 7 个新
   助记符——源半宽加宽 `vcvttps2qq`/`vcvtps2qq`/`vcvttps2uqq`/
   `vcvtps2uqq`（DQ）、收窄 `vcvtqq2ps`/`vcvtuqq2ps`（DQ）、加宽
   `vcvtudq2pd`/`vcvtdq2pd`（F）各三宽度 + 内存 + 三档广播，另给
   `vfpclassps`/`vfpclasspd` 补 `{1toN}` 广播行。同时修正一条校验规则：
   半宽转换的广播数量是「源宽度 ÷ 元素」，与向量宽度不等，原「N × 元素
   == 16<<LL」的派生校验会把合法的 `{1to4}` 判错、越界的 `{1to8}` 放过，
   改为由数据行 `BC<N>` 在匹配期确定、`f->bcst` 非 0 时跳过派生校验。
   新增 32 例，76 条编码经 NASM 核对 0 差异；`test_lang_asm`
   3798→3862，Debug/Release 215/215。**FR-31 转「已实现」**。
78. **2026-11-15 B2.5 半宽收窄转换 + 广播数量参与匹配**：形式模型改造——
   广播数量升级为匹配条件（数据行 `BC2/BC4/BC8/BC16` → `InsnForm.bcst`），
   因为收窄转换与 `vfpclass` 的同一目的宽度跨两个 LL，`xmm,m64bcst` 的
   L0/L1 行操作数签名完全相同、靠行序只能命中一行。数据侧补完收窄族
   `vcvttpd2udq`/`vcvtpd2udq`/`vcvttpd2dq`/`vcvtpd2dq`/`vcvtpd2ps`
   的 EVEX 三宽度 + 内存 + 广播（25 行）；顺带修正 VEX 收窄行把无宽度
   前缀内存默认成 256 位的静默错编码（NASM 为 128 位，属既有缺陷）。
   新增 24 例、字节经 NASM 核对；`test_lang_asm` 3754→3798，
   Debug/Release 215/215。FR-31 转「部分」：DQ 收窄族、宽/窄源转换与
   `vfpclass` 广播仍待做。
79. **2026-11-15 B3 AVX-512VL 门控**：EVEX 形式的有效向量长度小于
   512 位（xmm/ymm）时额外要求 `avx512vl`，关掉 `cpu avx512f` 下
   `vaddps xmm1{k1}, xmm2, xmm3` 被接受的错漏（RISK-01 的一个真实入口，
   FR-30 由「部分」转「已实现」）。数据层新增 `LIG` 标记解决「标量 EVEX
   只属 AVX512F」的例外：vaddss/vaddsd/vsubss/vsubsd/vmulss/vmulsd/
   vdivss/vdivsd/vsqrtss/vsqrtsd 10 行由 `.L0.` 改 `.LIG.`，否则会误拒
   合法输入。新增 15 个用例（VEX 回退、512 位不需 VL、标量豁免、5 条 VL
   负例、4 条正向字节），86 个既有用例的 `cpu` 由 `avx512f/dq/bw/cd`
   改为 `avx512vl`/`skylake-avx512`（原写法描述的是现实中不存在的
   「有 DQ 无 VL」目标）；字节全部经 NASM 3.02 复核；
   `test_lang_asm` 3670→3754 项，Debug/Release 215/215。
80. **2026-11-15 文档框架收尾（plan 拆分 + AGENTS 瘦身）**：
   `development-plan.md` 拆成 `plan/roadmap.md`（阶段、任务组、范围、顺序、
   展望）与 `plan/risks.md`（9 条 RISK + 缓解与复审规则），原文件降为
   `Deprecated` 索引页以保住既有引用；`AGENTS.md` 606→484 行，把操作步骤
   移入 `process/ai-workflow.md` §2、代码风格清单交给 `c-coding-style.md`、
   测试细则交给 `process/tdd-policy.md` §8–§9，**§章节号全部不变**（决策
   见 ADR-0007）。门禁增加 `RISK-NN` 引用校验，自检 9→10 类。
81. **2026-11-15 需求编号与追踪矩阵（03/07）**：新增 `docs/03-requirements.md`
   （46 条 FR + 6 条 NFR，按编码家族分组，不按助记符逐条编）与
   `docs/07-traceability.md`（FR/NFR → 设计 → ADR → 实现 → 测试全链路矩阵 +
   覆盖缺口表）；`check_docs.py` 增加 FR/NFR 引用完整性与追踪覆盖校验，
   自检 7→9 类；`00-index` 的 03/07 由「空缺」改为已建。矩阵本身暴露的
   事实：FR-30 只有正例没有 VL 负例、FR-31～33 未实现、NFR-01 仅 Windows
   实测。
82. **2026-11-15 文档框架移植（P2 机制补齐）**：`docs/process/` 补齐到 10 份
   （新增 DoR / DoD / tdd-policy / document-versioning /
   notification-protocol / branching-strategy）；新增 `docs/01-charter.md`
   （范围、Non-goals、INV-01～08、安全边界）、`02-glossary.md`、
   `04-tech-selection.md`、`09-operations.md`，`00-index` 增加 01–09 编号映射
   （2026-11-18 起改为按编号直接命名，映射表取消，见 #1）；
   `check_docs.py` 增加 ID 引用完整性校验（ADR / INV / BUG / SESSION），
   并修掉「仓库红时自检被短路」的缺陷，自检 4→7 类；新增
   `tests/doc_version.py` 版本提交锁与 `.githooks/pre-commit`（已在本仓
   启用 `core.hooksPath`）；修复 `build/` 缓存指向迁移前旧路径（旧构建树
   留档 `temp/build-legacy-20261115`）。受控文档 24→38 份、48 处 ID 引用
   纳入校验；代码零改动，沿用 Debug/Release 215/215。

83. **2026-11-15 文档框架补齐（P1 骨架）**：补上四件
   机制——`docs/00-index.md`（文档地图）、`docs/adr/`（模板 + 索引 +
   6 条回溯 ADR）、`docs/process/`（ai-workflow / task-card /
   session-handoff / change-control）、`.ai/`（任务卡 / 交接 / Bug 台账）；
   14 份受控文档与 `AGENTS.md` 补 frontmatter，`docs/test-cases.md` 的
   头部改由 `tests/gen_test_docs.py` 输出；新增 `tests/check_docs.py`
   门禁（含 4 类错误注入自检）并注册 CTest，用例 214→215。
   既有文档名、`AGENTS.md` 红线、§6.1 验证矩阵均未改动。
84. **2026-11-11 文档：新增指令开发指南与读者区分**：新增
   `docs/guide-add-instruction.md`（读者与阅读路径、步骤 0–8、编码
   事实速查、测试矩阵、B2 实测陷阱、手动清单）；`AGENTS.md` §9.1
   增加“读者”列与“按角色速查”；status 文档地图同步读者列；
   design/testing/plan/syntax 顶部增加读者说明或指南链接。纯文档，
   `gen_test_docs.py --check`、`check_doc_cpu_names.py` 通过。
85. **2026-11-11 B2.1–B2.4 AVX-512BW/DQ 数据批次**：BW 整数/比较/
   打包 47 行（含复核补测的 6 个广播行）、BW 移位与掩码传送 13 行、
   DQ 位逻辑/分类/抽取插入/范围 28 行、DQ 全宽 W1 转换 12 行；
   形式 1362→1462、助记符 833→853；测试 52+25+33+16 正例与
   12+14+18+10 负例，复核补测另加 28 正例 + 7 负例；NASM 3.02 +
   iced-x86 1.22.0 双重核对；test_lang_asm 3296→3726 项检查；
   Debug/Release 214/214。
86. **2026-11-11 流程：新会话阅读分级与摘要输出**：`AGENTS.md` §12
   增加阅读分级与标题定位命令，§5.1 禁止整读生成物/大型数据文件；
   status 顶部加阅读提示与摘要模式命令；log 顶部加禁止整读说明。
   纯文档，`gen_test_docs.py --check`、`check_doc_cpu_names.py` 通过。
87. **2026-11-11 仓库：文本文件换行统一为 LF**（`6e4573c`）：新增
   `.gitattributes`/`.editorconfig`/`.vscode/settings.json`；14 个
   CRLF/混合文件一次性归一化（内容零变化）；`AGENTS.md` §8 记录策略；
   `.git-blame-ignore-revs` 记录归一化提交（本地用 `git blame -w`
   跳过行尾噪声）。Debug/Release 214/214。
88. **2026-11-11 规范：纯文档改动免于重跑构建与 ctest**：
   §6.1 验证矩阵与各节例外措辞同步；纯文档只要求相关文档检查。
89. **2026-11-11 文档：宏实参分解算法说明**（`ab24573`）：`macro-system.md`
   §3.3 补 `parse_args`/`split_args` 的 depth/brace 规则与示例，
   网站 `docs/web/index.html` 同步；纯文档，无行为变化。
90. **2026-11-11 B1.7 掩码↔向量传送**（`2b342ca`）：`vpmovm2d/q`（k 在
   EVEX ModRM.rm）与 `vpmovd2m/q2m`（k 在 ModRM.reg）4 行；新增
   `NM` 标志拒绝装饰符；形式 1358→1362、助记符 829→833。
91. **2026-11-11 C1 掩码寄存器指令**（`2d162de`）：67 行数据；`k` 放开
   为 ModRM.reg/rm 与 VEX.vvvv 源；新增 `E_KREG` 诊断；形式 1291→1358、
   助记符 778→829。修正计划预设：掩码指令是 VEX 编码而非 EVEX。
92. **2026-11-11 C2 + B1.1 + B1.4**（`ebff9a0`）：`.T2`/`m256`、`/s`
   掩码目的与内存目的 `{z}` 校验、标量 T1S；传送/广播、压缩/扩展、
   18 个窄化存储助记符。
93. **2026-11-11 词法 DFA 文档 / `--dump-tokens` + `empty_ws`**
   （`70a21bc`）：独立计划 6 个任务完成；差分语料 100 条。
94. **2026-11-10 B1.5/B1.6**（`c9bfd26`）：算术扩展与 CD 计数/冲突。

## 下一步（建议顺序）

1. **P20 下一批（2026-12-01 之后）**：FP16 向量/标量转换、FMA、
   AVX10.1/10.2 FP8/饱和转换、AVX512-BF16 转换与 NE-CONVERT、
   AVX10.2 浮点非转换（TC-190～TC-195）、AVX10.2 整数 VNNI/媒体
   （TC-196）、AVX512-FP16 遗留非转换（TC-197）、HINT_NOP
   保留 NOP 族（TC-198）、XSAVE64/MOVRS/PREFETCH 访存小族
   （TC-199）、NASM `{vex}` 前置（TC-200）、AVX-VNNI VEX 族
   （TC-201）、零扩展部分向量拷贝（TC-202）与 AVX-512 FP16
   遗留非转换第二批（TC-203）均已落地。下一步候选是复数 FMA、
   NASM F.1.103 的掩码 VMOVW、TBM/XOP、KeyLocker、AMX、
   `hint_nop1`～`hint_nop20`、`vgetmantph/sh` 与 `vcmpph/vcmpsh`。
   审计剩余候选 **136** 条，「未定」599 条（模板未覆盖的形态）。
2. **指令集侧已无已知的与 NASM 等长的缺口**（ADR-0025 收口）：短形式
   择优与「立即数宽度择优」（含 ADR-0020 §7 回滚的 `push imm32`）由
   TC-026 一并做完——`bits 32`/`bits 64` 的 `add al, 1`（`04 01`）、
   `test al, 1`（`A8 01`）、`inc ax`（`66 40`）、`shl eax, 1`
   （`D1 E0`）、`xchg ax, cx`（`66 91`）现在都与 NASM 逐字节一致，
   `push 0xFFFF` 也从 `68 FF FF` 收成 `6A FF`。三模式 sweep 里剩下的
   差异只有两类**刻意偏离**：超宽立即数报错（NASM 静默截断）与
   `xchg al, bl` 的等价编码（`86 D8` vs `86 C3`，TC-031 复核后仍不做）。80286 系统指令族
   的缺口由 TC-027 收口（`lar`/`lsl`/`arpl` + `invlpg` 门控），
   下一步只剩可选项。
2. **16 位/32 位边角已全部落地，无实质缺口**：远指针的符号求值由
   TC-028 / ADR-0027 收口（偏移侧收符号、段侧仍须常量），重定位在当前
   输出格式下不存在（`elf64` 恒为 `bits 64`）；`enter`（TC-019）、
   `fs`/`gs` 段前缀（TC-017）、`moffs` 符号偏移（TC-016）、远指针的
   `seg:off32` 与远间接 m16:32/m16:64（TC-025）、`push imm32`（TC-026）
   均已落地。`xchg r64` 的短形式、`les`/`lds` 的显式宽度与清单
   `seg:off` 的排版由 TC-031 收口；剩下的两条（`xchg` 的寄存器定向、
   `rep` 与 `0x66`/`0x67` 的位次）是**等价编码**，已在 `syntax` §9.7
   写明不做及其理由。
3. **F 性能已收口（TC-030 / ADR-0029）**：先建基线脚本
   `tools/bench/bench_assemble.py`（不入 CTest），再把 `reg_lookup` 改成生成期
   排序索引 + 二分——Release 200k 行 `int` 画像 −23.7%、`vec` 画像
   −33.4%；F2 按实测数据判定**不做**（形式匹配每语句只扫 4.67 个 form）。
   P8 计划内已无剩余批次，之后的候选见 `plan/roadmap.md` §12 展望项，
   每一项都需先补设计文档再立 ADR。P9/P10 已落地，P13 由 TC-057 / ADR-0049
   以决策批收口（四项不纳入），P15 由 TC-061 / ADR-0052 落地（交互式前端
   `tatum-dbg`），P12 的**第一批**由 TC-063 / ADR-0053 落地（传统映射 +
   手写分派族，两个出口已接通）、**第二批之一**由 TC-064 落地（VEX）、
   **第二批之二**由 TC-065 落地（EVEX），**§12 的展望项至此全部收口**；
   其后 TC-066 做首批缺陷清口（传统映射十二组，残余 12 条表达力边界），
   P12 不再有已知缺陷。**反汇编侧的性能线索已查到根并收口**（TC-089 定位
   `def_of_form()` 线性扫描 → TC-090 换 `form→def` 平坦表，
   `design-disassembler.md` §8.5–§8.6）：`roundtrip` 2.6→4.7 MB/s、
   `random` 1.8→3.4，组扩展族形态 2.3–6.1 倍。**仍无 NFR**，所以这是
   「免费拿到的」而不是「达标」；`random` 3.4 MB/s 之后被什么限住未测，
   再往上先立需求。
4. **H1 已全部收口**：符号表与交叉引用附录（TC-029 / ADR-0028）、统计信息
   （TC-091 / ADR-0060）、交叉引用精确到列（TC-093 / ADR-0062）、宏展开来源
   （TC-094 / ADR-0063）**四项全落地**——`-l` 现在有语句行 + 三节附录，
   `refs` 列是 `行:列`（宏体内只到行），宏体语句标 `; <- %宏名` 且行号切到
   源文件。ADR-0028 §5 的「不覆盖」清单至此清空。
5. **内存安全验证与压力基线（2026-11-21，TC-072 / TC-085 / TC-086 /
   ADR-0055）**：ASan 构建与变异 fuzz 冒烟已在（`build-asan/` + CTest
   `fuzz_smoke`），覆盖面按**出口**算而不是按轮数算（ADR-0055 D8），所以加
   新出口时 `fuzz_smoke` 与 `testing.md` 必须一起改。T-02 的压力基线也补了
   （`tools/bench/bench_memory.py`，数字在 `08-security-privacy.md` §2.1）。
   仍未做的两件：UBSan 与覆盖率引导 fuzz 都要先引入 clang 基线（与「跨平台
   验证」合并做，别单独装 LLVM——ADR-0055 §3 已否决一次）。
   **压力基线只给了数字、没给上限**：文件大小/行长仍无硬上限，要不要设是
   另一个决策（会改 §3 配置项与 CLI 契约，红区）。
6. **诊断码体系收口（2026-11-21，TC-073…084 / ADR-0056 0.2 + ADR-0057 +
   ADR-0058 + ADR-0059）**：**622/622 个调用点全部带码**，438 个码，11 个前缀**全部**
   有实例。覆盖率是 `diag_codes_check` 的硬门禁；`warning`/`note` 可按码或
   前缀抑制、`error` 不可抑制。TC-083 补上了最后一个盲区：那个覆盖率口径
   原先只数 `diag_*` 调用点，`src/` 下 25 处裸 `fprintf(stderr, …)`
   （`dbg.c` 21、`disasm_cmd.c` 4）全在统计之外——TC-082 打掉 4 处、
   TC-083 打掉 21 处，ADR-0058 D8 的第 7 条门禁（裸 stderr 只允许出现在
   `*_sink` 函数体内）**已接入判红**。ADR-0057 §6 的两个复审条件也由
   ADR-0059 结案（按文件抑制维持不做、`--show-suppressed` 落地为 `CL020`
   统计），**诊断体系至此没有已知的待办**；再往下只剩「抑制 error」与
   「按码抑制作用域细分」两个已否决项，需要真实场景才重开。
7. **维护性事项（随时）**：文档框架与契约层均已收口（编号化 01–09 →
   `AGENTS.md` 契约化 → 任务卡机制启用）。此后每个实现任务先建 TC 卡
   （`AGENTS.md` §2.1），按批次同步 `03-requirements.md` 的 FR 状态、
   `07-traceability.md` 的测试列与 `plan/risks.md` 的复审。编号化重排（P3）
   风险最高，不做。

D 组（D1–D6）六批的经验对后续仍直接适用：一是「同族不同权限、同形不同
码」必须逐条用 NASM 核实（FMA 的 ss/sd 是 ps/pd 的操作码 +1；VAES 的
`vaesimc`/`vaeskeygenassist` 只有 128 位；BMI2 的四条 NDS3 pp 全不
相同）；二是「装饰符位置」与「装饰符取值」是两套坐标，`/s` 存储
形式把目的与数据源分在 rm/reg 两侧（BUG-010）；三是**EVEX 前缀不
等于能用装饰符**（VAES 全族无 `{k}{z}`，靠 `NM` 拒绝）；四是 NASM
的**门控标注不可信**，字节可对、能力要求要自己按 SDM 定；五是
**操作数角色不止「谁进 vvvv」**——改了 vvvv 来源还要看 rm 取哪一位
（D4 的 NDS3 只改一半会编出错字节）；六是**改数据格式要连带改输出
模板**（D5 的 `ib` 从布尔改成计数）；七是**「宽度 0」不是掩码寄存器
的专利**（D6 的 mm 与 k 同域，必须靠 `RegDef` 标志区分）；八是
**手写路径的宽度敏感度是逐条不同的**（E 批发现的 BUG-012：`allow_wide`
一个布尔表达不了「有几档操作数大小、要不要 `66`」）。

## 未完成事项与遗留问题

| 事项 | 状态/影响 | 去向 |
| --- | --- | --- |
| 模式侧未覆盖面 | 无实质缺口：远指针的符号求值由 TC-028 / ADR-0027 收口（段侧仍须常量），重定位在当前输出格式下不存在（`elf64` 恒为 `bits 64`）；`bits 32`/`bits 64` 的短形式择优已由 TC-026 / ADR-0025 收口 | 8086 短编码与别名已落地（TC-009 / ADR-0012，2026-11-18：`inc ax`=`40`、`xchg ax, bx`=`93`、`mov ax,[0x1234]`=`A1 34 12`、`add al,0x12`=`04 12`、`retn`/`loopz`/`loopnz`；只在 `bits 16` 生效，`bits 64` 字节零变化，对拍矩阵 `same` 210→240、`len` 53→26）；**段超越前缀、远指针、近间接分支与 `push`/`pop` 裸内存在 2026-11-18 全部落地**（TC-002 / ADR-0009、TC-006、TC-007：`es:[bx]`、`jmp seg:off`、`jmp far [mem]`、`les`/`lds`、`FF /4`/`FF /2`、`FF /6`/`8F /0`，字节与 NASM 3.02 逐例一致）。**移位计数 1 不属缺口**：`D0`/`D1` 是 8086 唯一合法编码（TC-004）；`cpu 8086` 已对 186 专有形式报能力缺口（TC-003，ADR-0010）；`0F` 整段映射与 286 以上助记符已按引入层级门控（TC-010 / ADR-0012 D2/D3：`cpu 8086` 报「`0F` 指令不存在」，长条件分支展开为 `75 03 E9 <rel16>`；对拍矩阵 `same` 240→275、`len` 26→0、`nasm_err` 2→0）。**助记符缺口已收口**：TC-005 补 `rcl`/`rcr`/`sal`/`xlatb`/`repz`/`repnz`，TC-002 补 `les`/`lds` 后，8086 清单只剩 `esc` 未支持。**`fs`/`gs` 段寄存器与前缀（`64`/`65`）已落地**（TC-017 / ADR-0017：`mov ax, fs`=`8C E0`、`push fs`=`0F A0`、`mov ax, fs:[bx]`=`64 8B 07`，带寄存器级 `cpu` 层级——`cpu 8086`/`286` 报 `register 'fs' requires 80386 or later`）；**`moffs` 已接受符号偏移**（TC-016 / ADR-0016：`mov al, [msg]`=`A0 00 01`，与 NASM 逐字节一致）。**64 位侧段寄存器 `push`/`pop` 已按 `FIXED.n64` 收口**（TC-014，BUG-014 已修）；**`enter` 已落地**（TC-019 / ADR-0019：`enter 16, 0`=`C8 10 00 00`、`enter 0x1000, 1`=`C8 00 10 01`，双立即数由新增的 `kind=9` 发射，CPU 门控与 `leave` 同为 `i80186`）；**32 位操作数已落地**（TC-020 / ADR-0020：`mov eax, ebx`=`66 89 D8`、`add eax, 1`=`66 83 C0 01`、`inc eax`=`66 40`、`xchg eax, ebx`=`66 93`、`mov eax, [0x1234]`=`66 A1 34 12`、`in eax, dx`=`66 ED`，`0x66` 判据收口成 `want_size_prefix`，新增 `GPR.N64` 旗标与 `moffs32`/`eax` 类型词，`1` 处回滚：`push imm32`）；**`bits 32` 已全段落地**（S5a = TC-024：三个默认值、`push imm` 的 `68 id`、`pusha`/`popa`、`jcxz` 一族的地址尺寸；S5b = TC-025：`moffs` 偏移随模式、远指针 `seg:off32`、远间接 m16:32/m16:64，ADR-0024 §8） |
| 清单（`-l`）残留的可选增强 | **统计信息**（TC-091 / ADR-0060）、**交叉引用精确到列**（TC-093 / ADR-0062）、**宏展开来源**（TC-094 / ADR-0063）全部落地；仍缺：完整展开链（只给最内层宏名 + 最外层调用点）、`%rep` 迭代序号、`nobits` 的 `res*` 只显示源码不显示长度（`seg:off` 的冒号空格已由 TC-031 修掉） | 可选增强，未排期；已写入 `syntax-v0.1.md` §9.7 |
| 64 位 `mov` 段寄存器的 32/64 位写出形式 | **已收口**（TC-067 / ADR-0018 D3/D4，2026-11-20；内存侧宽度经 TC-068 订正）：`mov eax, es`=`8C C0`、`mov rax, es`=`48 8C C0`、`mov es, eax`/`mov es, rax`=`8E C0`（后者配 `D64` 不发 `REX.W`）。**内存目的恒写 2 字节**（硬件实测）：裸内存与 `mov word [rax], es` 都是 `66 8C 00`，`mov dword/qword [rax], es` 报宽度错误（BUG-023） | 收口 |
| E2/E3 迁移（若将来重启） | E2 需放弃「诊断不变」前提并同步 6 处诊断断言、单独决策 `sgdt qword [rax]` 是否放开；E3 字节与文案可不变但净删代码有限（约 25 行） | 前置条件写入 `design-insn-tables.md` §5「E」条 |
| `vfpclassps/pd` 普通内存源 | 无宽度前缀时按 128 位编码，与 NASM 一致；需要 256/512 位源时须写宽度前缀或改用广播形式 | 行为已定，文档已注明 |
| 64 位操作数的立即数长度择优 | **已实施**（TC-033 / ADR-0032 D1）：非负且 ≤ `0xFFFFFFFF` 走零扩展短形式 `B8+r id`，负数走 `C7/iz`，超界走 `B8/io`。仍不做的是内存目的（`C7 /0` 已是唯一编码） | 收口 |
| `prefetchw`/`prefetchwt1` 的门控过宽 | **已由 TC-050 / ADR-0044 收口**：新增正交键 `prefetchw`（`CPUID.80000001H:ECX[8]`，AMD K6-2 起 14 个型号 + Intel Broadwell 起 12 个型号补键）与 `prefetchwt1`（`CPUID.(EAX=7,ECX=0):ECX[0]`），后者另加 `knl` 型号行承载（否则这条指令谁也编不出来）；`cpu sse`/`cpu haswell` 不再放行 `prefetchw`、`cpu icelake` 不放行 `prefetchwt1`，属**故意的收紧** | 收口 |
| GFNI 一族（`vgf2p8affineqb`/`vgf2p8mulb` 等）未登记 | 不在 TC-044 建立的缺口清单内（清单是按当时的候选写法量的），属独立扩展 | 需要时单独一批，纯数据行 |
| 3DNow! 的 `pmulhrw` 只有 iced 验证 | **已有第二基线**（2026-11-20 复核）：NASM 3.02 是把这条编码登记成 `pmulhrwa`（AMD 版）、删了 `pmulhrw` 词条，`0F 0F /r B7` 的字节与 Tatum 逐字节一致；助记符名仍按 AMD APM Vol 3 取 `pmulhrw` | 收口（ADR-0043 D6 补记、`comparison/nasm-gap-analysis` §7.1） |
| `vmovq` 的编码长度不择优 | **已由 TC-044 / ADR-0042 收口**：VEX 部分拆成五行，内存形式改走 `WIG`（VEX2），与 NASM 逐字节一致，语料 30 条字节差归零 | 收口 |
| `vmovq` 的 **EVEX** 侧仍把 GPR 与内存合成一处 | `xmm16+` 或带掩码时走 EVEX 的 `r64/m64` 行，内存形式用 `W1` 而 SDM 写 `WIG`；**长度无差**（EVEX 前缀固定 4 字节），只差 W 位，语义相同 | TC-044 / ADR-0042 D4 明确不做；要做需另一套 `{k}{z}`/`NM`/`.T4`/`.T8` 对拍用例 |
| 全量 ctest 偶发遗留 `tests/golden/_temp_*.tmp` | **已由 `b3bc2c4` 硬化**：现象是单轮最多 43 个、累计 264 个，但无法确定性复现（串行/并行/Debug/Release/直跑/both 共 7 次全为 0），判定为 Windows 上句柄未完全释放导致的瞬态 `unlink` 失败。现在清理改为「重试 + 不抛」，并在 golden 类进出各清扫一次（扫到内容会打印 `[清扫] N 个`）；同一提交另修掉「`--tatum` 指向不存在路径时静默回落到旧构建树」的假失败。**2026-11-21 复现一次**：进入本轮时积了 43 个，`unit_python` 因宿主的批量删除闸（阈值 50/次调用）连删不动而失败两次，手工清掉 37 个后立即恢复——**是环境不是回归**，判据看的是 `SAFE_DELETE_BULK_CONFIRM_REQUIRED` 这行，不是断言失败 | 收口（环境性，见 `09-operations.md` §3） |
| 内存安全验证只补齐一半 | ASan + 变异 fuzz 已落地（TC-072 / ADR-0055）：`build-asan/` 独立树 + CTest `fuzz_smoke`，**两条出口都覆盖**（TC-085 / ADR-0055 D8：汇编 2/3、反汇编 1/3）。**压力基线已补**（TC-086 / `08-security-privacy.md` §2.1：源文本 ×19、反汇编 ×2、`%rep` 上限内 9.9 MB），但它给的是**数字不是上限**——文件大小与行长仍无硬上限。**仍缺** UBSan、libFuzzer 的覆盖率反馈、结构化变异；**泄漏检测做不了**（Windows 版 ASan 无 LSan）。2026-11-21 复验：3000 轮 fuzz（`disasm=1030`）与 ASan 树全量 262/262 零发现 | 复审触发条件见 ADR-0055 §6 与 `08-security-privacy.md` §9 第 7 条；补齐 UBSan/fuzz 时同步 `08-security-privacy.md` §2/§8 与 `testing.md` §1.1 |
| `tatum-dbg` 的 `U`（反汇编）有少数编码刻意不认 | 传统映射、VEX（`C4`/`C5`）与 EVEX（`62`）三批已全部可解，首批的 131 条缺陷由 TC-066 清口；全量往返仍不一致的 **12 条**全是文本表达力边界：立即数择优 7（长 `i32` 形式被重编成短的 `imm8` 形式）、`rip-rel` 4、cpu 门控二义 1（`vfmadd132ss`）；另有三类刻意不认：`WIG` 带 `W1`、Tatum 产不出的 MOFFS-64、数据表里没有的形式。理由见 `design-disassembler.md` §8/§8.1 | 表达力边界，不再是待做项 |
| `extrq`/`insertq` 的 imm8 长度语义（≤64）不校验 | 与 NASM 一致（两侧都不校验），编码期只按 imm8 值域拦到 255 | 行为已定，文档已注明 |
| `cpu sse2` 单独编不出 MMX 原始集 | `cpus.dat` 的 `mmx` 是独立键（父级 `-`，不在 sse 台阶上），故 `paddb mm0, mm1` 需要 `cpu mmx` 或含该位的型号（`core2`/`haswell`/`zen4`）；本批未改这条既有 `cpu` 语义 | 行为已定，`syntax` §9.7 已注明 |
| gather/scatter 的掩码可省略 | 与 NASM 一致（省略时 `EVEX.aaa=0`），SDM 视为非法编码；取字节一致优先，已在 `syntax` §9.7 注明 | 行为已定 |
| FMA 的两处既有语法差异 | NASM 收 NDS 两操作数简写与隐式内存尺寸，Tatum 要求写全三操作数与显式 `dword`/`qword`——属既有的「明确优先于隐式」选择，非本片引入 | 行为已定，文档已注明 |
| NASM 方言未支持项 | `%pragma`，`..gotoff`/`..got`/`..plt`/`..sym` 一族 `wrt` 修饰，对象格式 ELF bind/visibility 与 Mach-O `private_extern`；`incbin` 已落地但 `-M` 不含被嵌文件 | 逐条登记在 ADR-0074 §4.2；64 位 `es:` 等前缀与 `-f bin` 带类型 `global` 的 `gap` 为登记偏离；对象格式 `global sym:type` 已由 TC-125、`wrt ..gotpc` 已由 TC-126、`-O` 已由 TC-127 落地（GOTPC 的窄字段按 ADR-0090 D6 有意拒收，`-O0`/`-O1` 按 ADR-0091 D2 拒收）；`db`/`dw` 浮点中点值已由 TC-124 对齐；语料仅剩 `jchuff-sse2` 两个文件（只差 `struc`） |
| `--frontend=asm` 的诊断行号是中间流行号（BUG-025） | **已修（TC-131 / ADR-0095，TC-133 / ADR-0097，TC-134 / ADR-0098）**：diag 出口加线程局部位置重映射钩子、位置表前移到 parse 之前，`AS…`/`PA…`/`EX…` 全报源坐标；`LX001`–`LX004` 由 lex 前静默试扫早表补齐；NASM 的宏定义处附注由 `PP105` + `%line #def` 后缀补齐（只多行宏，外层→内层） | 结案，不再作为待做项 |
| `tatum-dbg` 实时高亮的**跨终端覆盖** | **主路径已实测通过**（2026-11-27 Windows Terminal "正常变色" → TC-144 后"工作正常"；2026-11-28 Windows pwsh 再次回执有颜色）：raw 生效、边敲边变色、Tab 制表位推进。2026-11-28 回执定位 **BUG-027**（折行重绘旧行残留、屏幕重复显示）已由 TC-150 修复（机器侧 `test_lineedit` 当时 115 项全绿、现 220 项，真终端同序列复测通过、无残影）；**BUG-028**（Windows `ReadConsoleInputW` 无括号粘贴标记，3 行粘贴逐行提交）的输入通道已由 TC-152 / ADR-0108 换成 VT 字节流：支持 `ENABLE_VIRTUAL_TERMINAL_INPUT` 的终端修好；收到标记后多行粘贴按行排队（TC-153 / ADR-0109），第一行进缓冲、其余逐条按 `Enter` 提交。拒绝该标志的终端按平台限制保留逐行提交。另有清单第 10 项 `--theme -` 命令勘误、第 9 项已澄清（Windows cooked 模式由 conhost 提供行编辑与历史，`↑`/`↓` 翻历史是控制台行为，非本程序 raw 历史）；第 1 项 `mov` 蓝色符合默认 `1;94`，非回归。**仍空**：老 conhost 的 VT 可用分支已回执（`error` 红、`AS024` 灰、无 warning），VT 失败分支已由只读 `CONOUT$` 探针确定性覆盖（`CL024`/`DB010`）；清单 2/5/7/8（行编辑按键、历史、Ctrl-C/Ctrl-Z、退出后回显）与 11–13（批处理着色、`--color=never` 无 ESC、错误格式）均已逐条回执通过；清单 3（中文宽字符 Del）已回执通过；Linux xterm 15 仍未跑 | BUG-027 人工项已收口（终端版本未提供，沿用 Windows pwsh 环境）；第 9 项按平台差异收口、不改代码；BUG-028 的输入通道已按 ADR-0108 改走 VT 字节流（失败回退 native 路径、不引入按键计时猜测），Windows Terminal 与老 conhost 的 3 行粘贴均已回执通过（2026-11-28T23:17 与 23:22；TC-153 后为第一行进缓冲、三次 `Enter` 逐行原样汇编，**conhost 也接受 `ENABLE_VIRTUAL_TERMINAL_INPUT`**，原先「conhost 只能逐行提交」的判断作废；TC-154 的行首灰色 `n/total` 提示与 D7 擦除在两者上同样回执「工作正常」，2026-11-29T00:20），仅 xterm 待补；清单 1–14 均已覆盖，仅剩 Linux xterm 15 待环境；终端残留「无回显」处置见 `09-operations.md` §3 |
| `tatum-dbg` 执行与调试命令的真终端回执（`R`/`T`/`G`/`E`/`P`/`F`/`C`/`M`，P18） | **主路径已回执（2026-11-29T22:25:52+08:00）**：用户在真终端按 A/B 两组序列实测，回执「A 组正常，B 组不支持 `x`」。A 组覆盖 `A` 汇编 → `C` 条件断点 → `P` → `R`/`F` → `T 2` → `G`；B 组覆盖 `M` 观察点 → `E`/`D` → `G` → `D` → `M` → `?`。其中 `x` 是清单里故意放入的未知命令，预期就是 `DB008`（`tatum-dbg: error[DB008]: unknown command 'x'`）且会话不退出——「不支持」是**预期行为、非缺陷**，机器侧 `tool_diagnostics_carry_codes` 已有同一断言。新命令不引入终端代码，行编辑路径沿用 TC-143/152/153/154 实测。TC-161/TC-162 卡均不覆盖此项 | 余项：老 conhost 的第二终端同序列回执、逐项配色细项（`x` 的 `DB008` 按既有 `error` 红路径判定，未单列）、Linux xterm 待环境 |
| P19 指令覆盖审计（ADR-0115 / TC-163，2026-11-30） | **已交付可复现脚本与报告**：`tools/probes/audit_insn_coverage.py` 以 NASM 3.02 手册 Appendix F 为手册层级候选全集（4404 条 addressing mode / 1877 唯一助记符），固定模板黑盒双汇编得两组计数，`--check` 重跑逐字节一致，报告落 `comparison/nasm-insn-coverage-audit-2026-11.md`。**随 TC-164/TC-165/TC-166/TC-167/TC-169/TC-170/TC-171/TC-172/TC-174、TC-185/TC-186/TC-187/TC-188/TC-190～TC-199、TC-202/TC-203 补码刷新
（2026-12-01）**：两侧成功 758→**1142**、候选 520→**136**、未定 599 不变。探针同时订正两处过时条目：清单 `res*` 长度已由 ADR-0106 D4 落地（本表 H 项「仍缺」作废）、NASM 3.02 本身不支持 `esc`（G 组「唯一未支持」作废） | 候选只表示「NASM 接受而 tatum 拒绝」，不是缺陷判定；补码须另开 ADR/TC 并逐条定逐字节判据；TC-201 的三向量操作数超出模板集，审计计数未变；TC-202 覆盖 `vmovd`/`vmovw` 两条候选；现行三判据（语法 921 / 宏 186 / 语料 71/71） |
| `vgetexpss`/`vgetexpsd` 的标量两操作数口径 | **既有已注册偏离**：SDM 与 NASM 3.02 的 `VGETEXPSS`/`VGETEXPSD` 都是三操作数 NDS（vvvv=src1）；本仓这两条仍按两操作数（vvvv=1111）编码，`syntax-v0.1.md` §9.7 已补限定 | 另案评估；改旧字节属 L2，须单独 ADR/TC（TC-203 的 `vgetexpsh` 已按 SDM 三操作数登记） |
| 词法 DFA 计划 4 条 deferred minors | **已清（TC-151，2026-11-28）**：golden 用例补 `//` 行注释；演示器 `EOF` 只由数据产出、多转移标签分行；`syntax-v0.1.md` §2.5 术语改为 Mealy 式。浏览器视觉确认仍为人工项 | 收口 |
| 差分测试依赖 Node | 缺失时 SKIP 77，不阻塞 CI | 保留 |
| corpus 不含 `\r` | C 文本模式会把 CRLF 翻译为 LF | 文档已注明 |
| 网站演示器视觉确认 | 无浏览器自动化，需人工 `file://` 检查 | 人工 |
| 8 个跟踪文件无末尾换行 | 本批未统一 `insert_final_newline`；保存时可能被编辑器补换行 | 如需统一另开一批 |
| 其它克隆/机器工作区可能仍为 CRLF | 拉取后重新签出一次即可；`.gitattributes` 保证后续提交为 LF | 一次性操作 |
| `development-log.md` 增长 | **已评估（2026-11-28）**：9550 行 / 643 KB，远超原设 1,000 行 / 100 KB 阈值；但文件开头已声明「禁止整读，用 `grep -n '^### '` 定位后按行号读」，体积不影响使用。分卷会打断 63 处跨文档引用、破坏 append-only，且改文档框架属红区 | **决定不分卷**；原「达到阈值再做」撤销，理由见 `development-log.md` 同日勘误条 |
| 无 ASan/UBSan 构建与 fuzz | **已撤销（2026-11-28）**：这是 2026-11-21 之前的旧状态。ASan 构建与 `fuzz_smoke`（TC-072 / ADR-0055）、UBSan 陷阱模式（TC-099 / ADR-0067）、UBSan 行定位（TC-148 / ADR-0107）、libFuzzer 覆盖率 harness（TC-145 / ADR-0105，TC-149 恢复运行）均已落地 | 不再是缺口；实测数字与残余边界见本文件「内存安全验证」行及 `08-security-privacy.md` §2 |
| 根目录 `Logo` / `nul` | **2026-11-30 核实**：根目录 `Logo` 是 2026-11-18 入库的 HEXMINDS TATUM 字标（`3240c8e`），`tests/Logo` 是 `unit_tests.py` 使用的终端字标，两者内容与用途不同；`nul` 当前不存在 | 无需清理 |

工作区状态：B2.1–B2.4 数据批次、新增指令指南、文档框架 P1 骨架
（`9aaa1a5`）、P2 机制补齐（`a8b024f`）、03/07 需求追踪矩阵（`46bd1be`）、
plan 拆分与 `AGENTS.md` 瘦身（`8827fda`）均已提交，B3 VL 门控（`48b467f`）、
B2.5 收窄族（`3e628f6`）、B2.5 DQ 族（`5c3ca22`）、C3 gather/scatter
（`6e68bc8`）、B4 ER/PF（`1625a79`）与 B5 七片同批提交，D1 FMA3
（`0ca0dcb`）连同测试报告补充（`3543e4a`）、D2 F16C（`92d7464`、
`c208d70`、`5182e70`）、D3 AES-NI/VAES（`003f868`、`088ddda`、
`260a827`）、D4 BMI2（`d02b1c2`、`74fe3e3`、`495e20d`）、D5 SSE4a
（`b2aa9d8`、`6421cfe`、`6115aaa`、`015fb8a`）、D6 MMX（`648b1b6`、
`4661302`）均已入库并推送；origin/master 与本地一致（D1–D6 全部落地）。
**2026-11-18 的 E 评估**（`6206d6d`/`8773913`）已推送；G1 16 位模式
改动（代码 `eca71ba`、文档 `9bbc8df`、哈希补记 `bc4a06b`）已入库并推送；
H1 清单输出（代码/测试 `f2c1716`、文档 `eba8de3`、哈希补记 `fad6047`）已
入库并推送；H1 补测与同文件保护修复（代码/测试 `e04669d`、文档
`9a671a4`、哈希补记 `61710db`）已入库并推送，origin/master 与本地一致。
文档架构统一（改名 + 新增 08 与 reference）早已入库。
TC-024（`e10d44e` + `e4e4a82`）、TC-025（`cdc1250` + `2ae9840`）、
TC-026（`b1d65e8` + `7ec4845`）、TC-027、TC-028、TC-029、TC-030 与 TC-031
均已推送到 `origin/master`；TC-032～TC-053 亦全部推送（`git rev-list
origin/master..HEAD` 为空）。Debug 完整 ctest **240/240**，`test_lang_asm`
**8495** 项检查；
生成物与检查脚本一致（`insns.dat` ↔ `lang_insn_tables.h` 双向核对通过）；
`.githooks/pre-commit` 已在本仓启用。

> **本机构建注意**：项目已从 `C:/Users/marcv/src/tatum` 迁到
> `C:/Users/marcv/src/hexminds/tatum`。**构建目录统一是仓库根的 `build/`**
> （TC-062，2026-11-20）：Debug 与 Release 共用这一棵 VS 多配置树，产物在
> `build/bin/<Config>/`、单测在 `build/tests/unit/<Config>/`，可直接
> `cmake --build build`。此前的 `temp/build-v2`/`temp/build-rel` 与迁移期的
> `temp/build-legacy-*` 都只作历史留档，不再更新。
> 构建前仍须 `unset https_proxy http_proxy`，跑 Python 测试前
> `unset PYTHONPATH`（详见 `docs/09-operations.md` §3 与 `.ai/bug-log.md`
> BUG-001~003）。

## 关键数字（2026-12-01）

| 指标 | 数值 |
| --- | --- |
| `insns.dat` 数据行 | 3857 行（含注释）；3158 个形式、1524 个助记符、81 个能力键 |
| 操作数类型词 | 87 个 |
| 编码规格 | 11 类（VEX / EVEX / SSE / FIXED / X87 / GPR / BR / FAR / MOFFS / ENTER / 3DNOW） |
| CTest 用例 | **284**（Debug/Release 均 284/284；另有 `fuzz_short` 只在 `-DTATUM_FUZZ=ON` 的 clang-cl 树注册、TC-149 后 2 万轮实测全绿，不计入此数；单元测试 21 个（新增 `test_exec`，**164** checks）+ Python 黑盒 **652** 条与 `tatum-dbg` **70** 条 + 对拍/检查脚本） |
| 可执行产物 | 2 个：`tatum`（批处理）、`tatum-dbg`（交互式前端） |
| 内存安全验证 | ASan 构建（`-DTATUM_SANITIZE=address`，独立树 `build-asan/`）+ CTest `fuzz_smoke`（120 轮短跑，**汇编 2/3 + 反汇编 1/3 两条出口**，ADR-0055 D8）；2026-11-21 复验：ASan Debug 树 **3000 轮零发现**（`assemble=1970 disasm=1030`，133.5 秒）+ 全量 ctest **262/262**；UBSan 陷阱模式（ADR-0067）+ 源码行定位模式 `undefined-report`（ADR-0107 / TC-148，19 个自定义 handler，282 项零 UB 触发）；libFuzzer 覆盖率 harness（ADR-0105 / TC-145）由 TC-149 恢复本机链接与运行，2 万轮全绿、同 seed 结果一致（ADR-0107 §8.2）；**无泄漏检测（Windows ASan 无 LSan）、fuzz 输入与 ASan 不能同开** |
| 内存压力基线 | `tools/bench/bench_memory.py`（**不入 CTest**，Release 口径，峰值取 `PeakWorkingSetSize` 而非轮询）：地板 9.7 MB；**源文本 ×19**（20 万行 / 3.3 MB → 74.2 MB，160 万行 / 26.7 MB → 521.7 MB，线性）；**超长行同系数**（单行 20 MB 文本 → 414.7 MB）；**`%rep` 上限内 9.9 MB**（流式，超上限 `PP068`）；**反汇编 ×2**（64 MB → 137.9 MB，但耗时 45 秒）；**已量化 ≠ 有上限**（T-02 / TC-086，`08-security-privacy.md` §2.1） |
| 反汇编吞吐 | `tools/bench/bench_disasm.py`（**不入 CTest**，Release，5 次中位）：`roundtrip` **4.7 MB/s**、`known-repeat` 7.2、`random` **3.4**、`prefix-dense` 13.1（整段一个 `db`）；成本随**指令条数**而非字节数。三轮优化累加：TC-088 剪枝 +4%…+20%、**TC-090 查表 `roundtrip` +81% / `random` +89%**。**只给基线不给目标**（无 NFR，`design-disassembler.md` §8.3） |
| 预处理读入基准 | `tools/bench/preproc_read.py`（**不入 CTest**，Release 7 轮中位）：71 文件真实语料相对 `N=0`（1.542 s）为 −1.2%…+1.1%；合成 2 万短行 −6%、单行 10 KB +6.8% 以内。没有普遍提速证据，默认仍为按行读入；报告见 `comparison/preproc-read-buffer-2026-11.md` |
| 词法诊断双扫基准 | `ADR-0097 §7`（**不入 CTest**）：带标记 vs 无标记的**上界**，Release 7 轮中位，`--dump-tokens` +12.7%/+35.8%/+83.1%（N=2000/10000/40000），完整 lang 装配 +1.9%/+25.8%/+58.9%。`ADR-0097 §7.1` 隔离复测（同一输入、只开关早表，A/B/B/A 交替 7 轮中位）：`--dump-tokens` +2.0%/+8.8%/+12.6%/+15.0%/+14.2%，完整 lang +5.1%/+8.9%/+9.7%/+16.7%/+20.1%（N=2000/10000/20000/40000/80000）；真实语料最大 `.pp`（1148 标记）为 +5.8%。真实增量在 N≈20000 处跨 10% 线，现有语料未跨线。`ADR-0097 §7.2` 增量建表取证（三个临时原型均还原）：骨架文本 / 逐行调词法器 / 词法器内跳行都未把增量稳定压到 10% 以下（N=80000 仍 +17.2%/+27.7%/+17.9%），且引入第二份「哪些行是 `%line`」判据，与 §3 否决路径冲突。**决定暂不立增量建表卡**；将来若万行级带标记输入成常规负载，优先重审诊断队列方案 |
| 反汇编成本分解 | 单形态 1 MiB/2 MiB、Release 实测（TC-089/090，`design-disassembler.md` §8.5–§8.6）：循环外恒 73–92 周期；组扩展桶（8 个不同 `def`）改前有 4508–7224 周期落在 `def_of_form()` 的**线性扫描**（3038–4986 步，**1.43–1.54 周期/步**），单 `def` 桶 0 步 / 87 周期；**改后组扩展族 122–185 万条/秒，与单 `def` 形态同档**（前 29–42 万，4–6 倍差距消失） |
| `test_lang_asm` 检查项 | **11584**（含 16 位正反例、8086 短编码与 moffs 的符号偏移、段超越/远指针/近间接、`push`/`pop` 裸内存、描述符类指令的宽度前缀、`cpu 8086`/`286`/`386` 三段能力门控、长条件分支展开、标签名的寄存器/宽度词拒绝、`FIXED.n64` 的 64 位拒绝、`fs`/`gs` 段寄存器与寄存器级 CPU 层级、`8C`/`8E` 的操作数宽度语义、`enter` 的双立即数形式与 80186 门控、32 位操作数的 `0x66` 前缀与 `N64` 守卫、386 新增指令的四组助记符与 `cl` 尾操作数、`pushf` 族的三档宽度、CR/DR/TR 的双向传送与无 `66`/无 REX.W 口径、32 位地址的 `0x67`
  前缀与 SIB/esp 位次校正、`bits 32` 的三个默认值与 `68 id`、jcxz 一族的地址尺寸、`les`/`lds` 的 32 位形式与 BUG-021 回归、`bits 32` 的 `moffs`/远指针 `seg:off32`/远间接的三种宽度与显式覆盖、短形式的三个模式与 `ibs` 的符号扩展值域、`push imm` 的 `iz` 模式宽度、`lar`/`lsl`/`arpl` 的三模式与源恒 r/m16、`invlpg` 的 386 门控、远指针的符号求值与段侧拒绝、清单的符号表/交叉引用/结构与边界、寄存器名索引的排列与有序性、`xchg` 的三档短形式、`les`/`lds` 的显式宽度、清单 `seg:off`、`mov rax, imm64` 的 `B8 io` 与 32→64 立即数的往返拒绝、`$arith`/`test` 的 64 位累加器短形式、`movsxd`/`pushfq`/`popfq`/`st0`–`st7` 别名、长模式 `fs:`/`gs:` 超越与其余段超越的拒绝、多字节字符常量与各宽度字符串、`mov r64, imm32` 的零扩展短形式与 `idz` 的值域/符号让位、无基址 `[reg*s]` 的四档改写与 `rsp`/`r12`/有基址三处边界、局部引用合并的四种用法、逐语句地址/字节收集 `LangAsmSpans` 与 flat binary 切片一致且不改变产物字节、SSE 谓词比较别名三模式与负例、SSE/VEX 近似倒数族的三模式与负例、谓词别名全族（含省略中位与 `eq_oq` 排除）、`pcmpgtq` 全族（SSE4.2 两操作数与 VEX 三操作数，含 MMX 形态与 CPU 门控负例）、内存缺显式尺寸的诊断优先级（与 VEX 形态口径一致）、AVX-512 整数补口五族的寄存器/`disp8×N`/广播/掩码逐字节用例与 `avx512bitalg`/`avx512vnni` 门控负例、FP16 标量转换的 20 个形式与 ER/SAE、NM、W 位正反例、BF16 转换与 NE-CONVERT 的 18 个形式与掩码/广播/门控/负例、AVX10.2 浮点非转换的 76 个形式与掩码/广播/`{sae}`/门控正反例、AVX10.2 整数 VNNI/媒体的 29 个形式与 VEX/EVEX 门控、AVX-512 FP16 遗留非转换的 14 个形式与比较/归约/复数乘正反例、NASM `{vex}` 正反例与 `AS259`、AVX-VNNI VEX 族三组能力键与默认 EVEX 守卫、零扩展部分向量拷贝四形态与 `avx10-2`/掩码负例、AVX-512 FP16 遗留非转换第二批的 20 个形式与 SAE/ER/广播/掩码正反例） |
| `test_lang_pool` 检查项 | 2029（内容去重返回同一指针、长度口径含内嵌 NUL 与同前缀串、跨 8 KiB 块与超块长串、3000 项跨扩容后全部命中） |
| `test_lang` 其它检查项 | `test_lang_obj` 702（含 elf32/win32/macho32 的最小产物、全链路与负例）、`test_lang_lexer` 264（含恢复后的记号数与错误条数）、`test_lang_parser` 251（含三错各报一条、好语句仍进 AST）、`test_lang_exec` 146、`test_lang_disasm` **5670**（含 5 例主题行与纯文本行一致性、操作数即地址的 `adsz` 选行与往返、AVX-512 整数补口的 `T1/T2` 位移缩放与广播渲染往返、浮点补口的通道 L1/L2 载体与标量元素压缩往返、VEX 修约与 EVEX 无符号转换的 `imm8`/`T4`/`T8` 渲染与 ER/SAE 往返、EVEX map 5/6 的 FP16/BF16 三宽度与 `m16bcst` 的 T2 位移往返、FP16 向量转换的 132 个形式与 FMA 的 48 个形式往返、FP16 标量转换的 20 个形式与 W0/W1 渲染往返、BF16 转换与 NE-CONVERT 的 8 个助记符与广播/掩码/`word` 源渲染往返、AVX10.2 浮点非转换的 42 个助记符与 `T2` 位移/`{sae}` 渲染往返、AVX10.2 整数 VNNI/媒体的 VEX/EVEX 往返、AVX-512 FP16 遗留非转换的 10 个助记符与 `T2`/`T4` 渲染往返、HINT_NOP 三宽度与固定 `/reg` 往返、NASM `{vex}` 强制 VEX 的正反例与 `AS259` 位置/无形式负例、AVX-VNNI VEX 16 助记符三组整段往返、零扩展部分向量拷贝四形态与整段往返、AVX-512 FP16 遗留非转换第二批的 11 助记符与 `T2`/NP 渲染往返）、`test_theme` 162（主题文件接受/拒绝路径、`tab` 数值键、`hint` 角色与默认值、分类器断言、关闭路径逐字节）、`test_lineedit` 256（编辑语义、Tab 制表位、重绘协议、旧行清除、共享字节解析器的括号粘贴与 UTF-8 三档解码、粘贴切行与待提交队列、排队行行首 `n/total` 提示、队列饱和的整行丢弃与顺序不变量）、`test_console` 3（控制台代码页对齐的三条性质断言）、`test_diag` 133、`test_config` 329 |
| 词法差分语料 | 100 条（`tests/lexer_diff/corpus.json`） |
| 受控文档 | **213** 份（`check_docs.py` 实测）；**4172** 处 ID 引用（ADR / INV / BUG / SESSION / RISK / FR / NFR）纳入校验；ADR **146** 条（另有 1 份模板） |
| 诊断错误码 | **500** 个；码表 `src/diag_codes.def` → `docs/diagnostics.md`；覆盖率 **856/856（100%）**且是硬门禁（含「裸 stderr 只允许在 `*_sink` 内」的第 7 条）；码是必需契约，`warning`/`note` 可按码抑制、`error` 不可（ADR-0056…0059）；`-W/-w` 非法规格报 `CL023`（ADR-0100） |
| 需求编号 | 103 条 FR + 8 条 NFR（`docs/03-requirements.md`），111 条全部在 `07-traceability.md` 有行（`check_docs` 已覆盖三位数编号） |
| 风险登记 | 9 条 RISK（`docs/plan/risks.md`），7 条活跃、2 条已缓解（RISK-04、RISK-08） |
| `AGENTS.md` 规模 | 204 行（606 → 484 → 204），契约形态见 ADR-0008 |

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

摘要模式（会话启动推荐；完整日志写入 `temp/`，成功只看尾部，失败看
对应日志末尾）：

```sh
mkdir -p temp
"$CMAKE" --build build --config Debug > temp/build-debug.log 2>&1; echo "build-debug rc=$?"
# 若 build rc 非 0，先 tail -40 temp/build-debug.log，不要继续 ctest
"$CTEST" --test-dir build -C Debug --output-on-failure > temp/ctest-debug.log 2>&1; echo "ctest-debug rc=$?"
tail -5 temp/ctest-debug.log
```

Release 同理替换 `Debug`/`debug`；失败时只读对应日志末尾（如
`tail -40 temp/build-debug.log`），不要整读日志。

HTML 测试报告（跑全量测试并渲染 `tests/report/index.html`）：

```sh
python tests/gen_test_report.py                       # 默认 build + Debug
python tests/gen_test_report.py -C Release            # 同一棵树的 Release
python tests/gen_test_report.py --no-run              # 复用已有 junit.xml 重渲染
```

也可用 `"$CMAKE" --build build --config Debug --target test-report`。

## 文档地图

**文档地图只在 `docs/00-index.md` 维护**（含全部文件、状态、单一事实源
归属与按角色的阅读顺序）。本文件此前重复的列表已移除，避免两处漂移；
职责分工的权威定义见 `00-index.md` §1，框架机制见 `00-index.md` §1、§4。

## 维护规则

权威规则见 `00-index.md` §1（文档分工）与 `process/ai-workflow.md` §2.1
（新会话启动）。本文件每批完成后**整体重写**；完整编年追加到
`docs/development-log.md`；每轮会话的细节写 `.ai/sessions/`；技术细节
写入设计/规范文档，本文件只做摘要与链接；关键数字必须由命令实测后填写。
