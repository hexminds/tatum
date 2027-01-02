---
title: 需求与验收标准
doc_id: REQ
version: 0.17
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
category: overview
source_of_truth: true
---

# 需求与验收标准

> 本文件是**需求的唯一权威来源**。需求与实现的对应关系见[`traceability.md`](./traceability.md)；语言行为的细节仍在 [`syntax-v0.1.md`](./syntax-v0.1.md) 与[`keywords.md`](./keywords.md)，本文件不重复。

## 1. 编号与粒度

- `FR-NN`：功能需求，从 `FR-01` 起编号，永不复用。
- `NFR-NN`：非功能需求（跨平台、依赖、告警、可复现性等横切品质）。
- 需求描述只在下表中维护；`traceability.md`只引用编号，从不复述需求文本。
- 粒度规则：**一条 FR 必须能由一组具名 CTest 用例证明**。做不到，它就是愿望而不是 FR；如果能拆成两种独立的失败模式，就拆成两条 FR。
- 为什么不逐指令编号：`insns.dat` 已有上千个助记符和两千多个形式，逐指令编号会产出一张数千行、无法维护的矩阵。指令覆盖按**编码家族**（VEX / EVEX / BW / DQ / CD …）分组；家族内新增指令不新增 FR，只在 `syntax-v0.1.md` §9 的覆盖表中登记。

合计 `105 FR + 8 NFR`。

## 2. 状态定义

| 状态 | 含义 |
| --- | --- |
| 已实现 | 已完整实现，并至少被一条 CTest 用例覆盖。 |
| 部分 | 已部分实现；剩余缺口列在 `development-status.md`。 |
| 未实现 | 尚未实现；在 `development-status.md` 中跟踪。 |
| 已废弃 | 需求已撤回；为历史保留。 |

「部分」与「未实现」的条目必须在 `development-status.md`的未完成事项表里有对应行，否则视为记录不一致。

## 3. 角色与场景

| 角色 | 典型场景 |
| --- | --- |
| 汇编器使用者 | 写 `.asm`，期望报错位置准确、输出字节与 NASM 一致 |
| 宏库作者 | 用多行宏与条件汇编生成代码，期望局部标签与递归保护可靠 |
| 工具链集成者 | 把汇编器嵌入构建流程，消费目标文件与诊断信息 |

## 4. 功能需求

编号永不复用；需求撤回时标 `已废弃` 并记录替代者；字段级细则以每行引用的权威文档为准。

### 4.1 预处理语言

| 编号 | 需求 | 状态 |
| --- | --- | --- |
| FR-01 | 词法分析：记号分类、转义、注释、非法字符诊断 | 已实现 |
| FR-02 | 单行宏 `%define`：无参、带参、括号零参形式 | 已实现 |
| FR-03 | `%xdefine` 立即展开与大小写不敏感匹配 | 已实现 |
| FR-04 | 记号拼接与字符串化（`%defstr` / `%deftok` / `%strcat` 等） | 已实现 |
| FR-05 | 续行与块注释（含嵌套、保留/丢弃策略） | 已实现 |
| FR-06 | 多行宏 `%macro` / `%endmacro`：定义、调用、递归与深度保护 | 已实现 |
| FR-07 | 宏局部标签、`%rotate`、`%rep` / `%endrep` | 已实现 |
| FR-08 | 上下文栈 `%push` / `%pop`（含空栈诊断） | 已实现 |
| FR-09 | 字符串宏指令：长度、子串、比较、替换 | 已实现 |
| FR-10 | 条件汇编 `%if` / `%ifdef` / `%ifidn` / `%ifenv` 及嵌套 | 已实现 |
| FR-11 | 文件包含 `%include` 与路径搜索、`%depend` 依赖输出 | 已实现 |
| FR-12 | 宏重载与参数默认值（含重载歧义诊断） | 已实现 |
| FR-13 | 命名空间、`%unmacro`、宏名引用 | 已实现 |

### 4.2 汇编语言与符号

| 编号 | 需求 | 状态 |
| --- | --- | --- |
| FR-14 | 标签定义与引用：普通标签、局部标签、前缀链、重复定义诊断 | 已实现 |
| FR-15 | 数据伪指令 `db`/`dw`/`dd`/`dq` 与对齐 | 已实现 |
| FR-16 | `org` / `section` / `cpu` 指令语义 | 已实现 |
| FR-17 | 表达式求值：优先级、除零、范围诊断 | 已实现 |
| FR-18 | 符号解析：未定义符号、重定义、符号表输出 | 已实现 |
| FR-19 | 语句 IR 生成：按首记号分类普通语句与伪指令 | 已实现 |

### 4.3 指令编码与覆盖

| 编号 | 需求 | 状态 |
| --- | --- | --- |
| FR-20 | 指令表三层数据驱动：`insns.dat` + `cpus.dat` + 编码器，不在 C 中硬编码指令 | 已实现 |
| FR-21 | 形式匹配按行序首匹配，行序具有语义 | 已实现 |
| FR-22 | 操作数类型词与尺寸类（57 个类型词） | 已实现 |
| FR-23 | VEX 编码（AVX / AVX2 家族） | 已实现 |
| FR-24 | EVEX 编码与掩码装饰符 `{k}{z}` | 已实现 |
| FR-25 | EVEX 元组类型与 disp8 压缩 | 已实现 |
| FR-26 | 广播形式 `{1toN}` | 已实现 |
| FR-27 | AVX-512BW 覆盖（整数、比较、打包、移位、掩码传送） | 已实现 |
| FR-28 | AVX-512DQ 覆盖（位逻辑、分类、抽取插入、范围、全宽转换） | 已实现 |
| FR-29 | AVX-512CD 覆盖（冲突检测） | 已实现 |
| FR-30 | AVX-512VL 门控：xmm/ymm 的 EVEX 形式须由 `avx512vl` 许可（`.LIG.` 标量形式豁免） | 已实现 |
| FR-31 | 半宽目的/源转换与 `vfpclass` 广播 | 已实现 |
| FR-32 | gather / scatter（VSIB 寻址） | 已实现 |
| FR-33 | VEX 时代缺口：FMA3 / F16C / AES-NI / BMI2 / SSE4a | 已实现（FMA3 见 FR-56、F16C 见 FR-58、AES-NI 见 FR-60、BMI2 见 FR-62、SSE4a 见 FR-63） |
| FR-34 | 标量浮点与 x87 指令 | 已实现 |
| FR-35 | 手写编码器指令：`in`/`out`、描述符指令、字符串指令 | 已实现 |
| FR-36 | CPU 与 isa 门控：`cpu` 指令接受的名字与扩展键集合 | 已实现 |
| FR-47 | EVEX 装饰符语义：掩码/零合并/广播/舍入与 SAE 的权限分类、位置校验与尾部独立装饰符写法 | 已实现 |
| FR-48 | AVX512ER 与 AVX512PF 指令族覆盖 | 已实现 |
| FR-49 | 数据移动与广播的 EVEX 形式（vmovaps/ups/apd/upd、dup、vmovss/sd、vmovd/q、vmovnt*、vbroadcast*） | 已实现 |
| FR-50 | 打包整数的 EVEX 形式（vpabsb/w/d、vpmaddwd、vpmullw/hw/huw、vpsadbw、vpsubq、vpmuldq/udq、vpmulld、vpminsd/ud、vpmaxsd/ud；含 dword/qword 广播与 `NM` 无掩码行） | 已实现 |
| FR-51 | 洗牌/解包与 dword 变量移位的 EVEX 形式（vpshufd/hw/lw、vpslldq/rldq、vpsrad、vpermilps/pd 两形态、vshufps/pd、vunpck*、vpsllvd/vpsrlvd/vpsravd；含立即数移位形式的内存与广播补齐） | 已实现 |
| FR-52 | `vpmovsx`/`vpmovzx` 半宽源扩展传送的 EVEX 形式（bw/bd/bq/wd/wq/dq 共 12 助记符 × 三种宽度；源恒为半宽、无广播、元组按源元素宽度选） | 已实现 |
| FR-53 | 标量比较 `vcomiss`/`vucomiss`/`vcomisd`/`vucomisd` 的 EVEX 形式（LIG、无掩码、SAE 族 `{sae}`、W0/W1 区分、`NM` 旗标语义收窄为「只禁掩码与广播」） | 已实现 |
| FR-54 | 标量转换 `vcvtss2sd`/`vcvtsd2ss`、`vcvt{t,}ss2si`/`vcvt{t,}sd2si`、`vcvtsi2ss`/`vcvtsi2sd` 的 EVEX 形式（LIG；舍入权限逐条区分 SAE 与 ER；掩码仅 ss2sd/sd2ss 目的；元组按源元素宽度 T4/T8） | 已实现 |
| FR-55 | k 目的的比较形态 `vcmpps`/`vcmppd`/`vcmpss`/`vcmpsd` 的 EVEX 形式（结果写掩码寄存器、`{k2}` 合并掩码且无 `{z}`、谓词仍 imm8、打包有广播而标量无、`{sae}` 限 512 位并要求寄存器源；独立装饰符组位置放宽到任意操作数之后） | 已实现 |
| FR-56 | FMA3 全族（`vfmadd`/`vfmsub`/`vfnmadd`/`vfnmsub`/`vfmaddsub`/`vfmsubadd` × 132/213/231 × ps/pd/ss/sd，共 60 助记符）的 VEX 与 EVEX 形式（ER 族舍入、打包有广播而标量无、`addsub`/`subadd` 无标量、ss/sd 操作码为 ps/pd +1；`$group` 模板化，156 形式压成 62 行数据） | 已实现 |
| FR-57 | 混合 VEX/EVEX 助记符的扩展门控按**形式**而非助记符判定：能力不足记缺口继续试，全部形式试完仍无命中才诊断（修掉 `cpu avx512f` 下 EVEX FMA 不可用、以及同助记符其它形式被首个形式封死的缺陷） | 已实现 |
| FR-58 | F16C 转换 `vcvtph2ps`/`vcvtps2ph` 的 VEX 与 EVEX 形式（源/目的宽度恒差一档；`hvm` 元组按窄的一侧取 T8/T16/T32；强制前缀为 66；载入无广播、`{sae}` 只属 512 位且要求寄存器源；存储 512 位的 `{sae}` 只支持寄存器目的、内存目的配舍入明确拒绝；`vcvtps2ph` 的舍入由 imm8 低 2 位承担而非 `{rn-sae}`） | 已实现 |
| FR-59 | 存储形式（`/s`）的舍入/SAE 装饰符定位：尾随独立组要能取到被转换数据源（ModRM.reg）上的舍入语义，位置校验与取值口径统一，寄存器源判据按真实数据操作数取（修掉 `EVEX.b` 被静默丢弃） | 已实现 |
| FR-60 | AES-NI 与 VAES：传统六条（`aesenc`/`aesenclast`/`aesdec`/`aesdeclast`/`aesimc`/`aeskeygenassist`，66 前缀 SSE 形式）与 `vaesenc`/`vaesenclast`/`vaesdec`/`vaesdeclast`（NDS 三操作数的 VEX 128/256 与 EVEX 三宽度，EVEX 无任何装饰符、512 位按 TFV 压缩 disp8）、`vaesimc`/`vaeskeygenassist`（只有 VEX.128） | 已实现 |
| FR-61 | 组合能力要求：一个形式可同时要求多条扩展（`insns.dat` 的 `feat` 写 `a+b`，按位与判定），并可在 `cpus.dat` 用逗号父级定义跨分支的扩展（`vaes` = `avx,aes`）；诊断按位序列出全部缺口（`requires AVX-512F and VAES`），形状全中而能力不足时优先报缺口 | 已实现 |
| FR-62 | BMI2 八条（`pdep`/`pext`/`mulx`/`rorx`/`bzhi`/`sarx`/`shlx`/`shrx`）的 VEX 32/64 位形式，以及支撑 BZHI 形状的新编码角色 `NDS3`（vvvv 取第三操作数、ModRM.rm 前移到第二操作数）；无 16 位形式，vvvv 位置只收寄存器，RORX 的 imm8 为真值（0..255） | 已实现 |
| FR-63 | SSE4a 四条：`movntss`/`movntsd`（F3/F2 `0F 2B /s` 流式存储，m32/m64）与 `extrq`/`insertq`（`0F 79` 寄存器形式、`0F 78` 双立即数形式，EXTRQ 的 ModRM.reg 为固定 `/0`）；支撑双立即数的新后缀 `+ib2`（`InsnForm.ib` 由布尔改为计数 0/1/2，末尾 imm8 按操作数书写顺序逐个发出）；无 VEX/EVEX、无 16 位与内存源形式，`sse4a` 与 `sse4.1`/`sse4.2` 互不蕴含 | 已实现 |
| FR-64 | MMX 指令集：`mm0`–`mm7` 寄存器类（宽度 0，与掩码寄存器同域、靠 `RegDef.mmx` 区分）与 70 个助记符（MMX 原始集 + SSE/SSE2 追加的 `psadbw`/`pshufw`/`pextrw`/`pinsrw`/`pmovmskb`/`pavg*`/`pmin*`/`pmax*`/`pmulhuw`/`pmuludq`/`cvtpi2*`/`cvt*p2pi`/`movq2dq`/`movdq2q`）；全部为 `NP 0F` 编码（无强制前缀、无 VEX/EVEX），mm 无 REX 扩展位但内存基址可用 r8–r15；`movd`/`movq` 的 GPR 方向为 `/s` 存储形式，64 位 GPR 须写 `movq`；`mm`/`mm/m64` 两个类型词；`emms` 走 FIXED | 已实现 |
| FR-65 | 16 位模式（`bits 16`）与 8086 支持：`bits 16|64` 伪指令（默认 64，可中途切换；`bits 32` 见 FR-75）；16 位模式下默认操作数 16 位（不发射 `0x66`）、内存操作数按 SDM 表 2-2 的 8 种 16 位 rm 形态编码（无 SIB/无比例，`[bp]` 用 `mod=01`+`disp8=0`，无基址为绝对 disp16）、近分支/调用为 rel16、`loop`/`jcxz` 一族只有 rel8；新增段寄存器类 `es`/`cs`/`ss`/`ds`（`sreg`/固定段寄存器两个类型词，支持 `mov`、`push`/`pop`）；新增 16 位常用无操作数指令（`aaa`/`aas`/`daa`/`das`/`aam`/`aad`/`xlat`/`into`/`iret`/`retf`/`pushf`/`popf`/`wait`）与 `loop`/`loope`/`loopne`/`jcxz`（`pusha`/`popa`/`insb`/`insw`/`outsb`/`outsw` 同批可编，但它们是 **80186** 新增指令，归属见 FR-68）；支撑该批的数据格式扩展 `FIXED.o16/o32/m64` 与 `GPR.B16/B64`；`cpu` 门控改为按当前位宽判定（`bits 16` 下 8086 系型号可用） | 已实现 |
| FR-67 | 16 位段超越前缀与远指针：`es:`/`cs:`/`ss:`/`ds:` 前缀（`26`/`2E`/`36`/`3E`，只接受方括号外写法 `es:[bx]`，整条指令最多一个，仅 `bits 16` 与 `bits 32`）；`jmp <seg>:<off>`/`call <seg>:<off>` 编 `EA`/`9A`（**偏移在前、段在后**，段恒 16 位、偏移宽度随模式：`bits 16` 16 位、`bits 32` 32 位；**段必须是常量，偏移可以是含符号的常量表达式**（求值为绝对地址，ADR-0027））；`jmp far [mem]`/`call far [mem]` 编 `FF /5`/`FF /3`（必须写 `far`，避免与未实现的近间接 `FF /4` 静默混用）；`les`/`lds r16, mem` 编 `C4 /r`/`C5 /r`（`far` 为冗余修饰符）。数据层新增第 8 类编码规格 `FAR.<opc>` 与类型词 `ptrfar`（原名 `ptr1616`，偏移宽度自 ADR-0024 §8.2 起随模式）/`mfar`/`mfarld`（`F_FAR`=必须写 far、`F_NOSHARE`=mem_w 不参与共享宽度），GPR 规格新增 `D16`（默认 16 位操作数）；段前缀不进入 `MemEnc`，16 位寻址的 8 种 rm 形态零改动 | 已实现 |
| FR-68 | 16 位整数指令的世代门控：`[isa]` 新增 `i80186` 键（`i286` 通过 `parent` 链包含它），17 条 186 专有数据行登记 `feat = i80186`——`pusha`/`popa`、`insb`/`insw`/`outsb`/`outsw`、`leave`、`push imm8`（`6A`）与 `push imm`（`68`）、`imul` 三操作数与 `imul gprW,imm`、移位与循环移位的 `C0`/`C1` 立即数形式；`cpu 8086` 下命中这些形式报 `instruction '...' requires 80186, which is not enabled by cpu '8086'`，`cpu 80186`/`cpu 286` 正常编码，未出现 `cpu` 时不受限（既有字节零变化）；`D0`/`D1` 隐式 1 形式与 `...,cl` 仍属 8086，不受门控 | 已实现 |
| FR-69 | 16 位近间接分支：`jmp r16`/`jmp [mem]` 编 `FF /4`、`call r16`/`call [mem]` 编 `FF /2`（`jmp ax` → `FF E0`、`call ax` → `FF D0`、`jmp [bx]` → `FF 27`）；内存形式的裸写法按 16 位默认宽度编码（写 `word` 等价），支持 16 位 8 种寻址形态、段超越（`jmp es:[bx]` → `26 FF 27`）与 disp16 绝对地址；远指针在 16 位下只有 m16:16 一种，`far word [mem]` 的 `word` 是冗余前缀（`jmp far word [bx]` 与 `jmp far [bx]` 同为 `FF 2F`），`dword` 前缀报错。数据层只补 4 条行（既有类型词 `gpr16`/`m16`），并规定行序 `gpr16` → `mfar` → `m16` → `rm64`：`m16` 必须在 `mfar` 之后（否则 `far` 被丢弃、静默变近跳转）、在 `rm64` 之前（否则裸内存先被 `D64` 行接走并硬报 64 位错误）。顺带修正 `mfar`/`mfarld` 的 `mem_w` 由 4 改为 2——宽度按操作数书写的 16 位记，不再把远指针的 4 字节总长当操作数宽度 | 已实现 |
| FR-70 | `push`/`pop` 的内存操作数宽度由模式给出：`bits 16` 下 `push [mem]` 编 `FF /6`、`pop [mem]` 编 `8F /0`（`push [bx]` → `FF 37`、`pop [bx]` → `8F 07`），裸写法与写 `word` 同字节、不发射 `0x66`，支持 16 位 8 种寻址形态、段超越（`push es:[bx]` → `26 FF 37`）与 disp16 绝对地址（`push [0x1234]` → `FF 36 34 12`）；`bits 64` 的字节零变化（`push [rax]` → `FF 30`、`push word [rax]` → `66 FF 30`）。数据层靠模式门控分工而非拆行——同一助记符不能有两条同类型词的行（生成器按「操作数签名 + 立即数码」判歧义），故给 `m64` 加 `B64`、给 `m16` 加 `D16`，行序不变；`bits 16` 下 `push qword [mem]`/`dword`/`byte` 一律报错 | 已实现 |
| FR-71 | 描述符类指令的操作数宽度前缀：`sldt`/`str`/`smsw` 的**寄存器**目的在宽度不等于当前模式默认宽度时发射 `0x66`（`bits 64` 的 `sldt ax` → `66 0F 00 C0`、`sldt eax` → `0F 00 C0`、`sldt rax` → `48 0F 00 C0`；`bits 16` 反过来，`sldt ax` → `0F 00 C0`、`sldt eax` → `66 0F 00 C0`），**内存**形式一律不发（`sldt word [rax]` → `0F 00 00`，宽度由操作码固定为 r/m16）；`bits 16` 下`sldt rax`/`str rax`/`smsw rax` 报 `64-bit operand is not available in 16-bit mode`（此前静默降级成 16 位形式）；`lmsw`/`lldt`/`ltr`/`verr`/`verw` 只有 r/m16 形式，字节零变化；`smsw ax` 发 `0x66` 属**刻意偏离 NASM 3.02**（NASM 漏发、编出的是 `smsw eax`），记入 `syntax` §9.6 的偏离清单（ADR-0011） | 已实现 |
| FR-72 | `bits 16` 的 8086 原生短编码与三个别名：`inc r16`/`dec r16` 用 `40+r`/`48+r`（`inc ax` → `40`、`dec si` → `4E`，而非 `FF /0`）、`xchg ax, r16` 用 `90+r`（`xchg ax, bx` → `93`、`xchg ax, ax` → `90`，即 `nop`）、`mov al/ax, [disp16]` 与反向用 `A0`–`A3`（`mov ax, [0x1234]` → `A1 34 12`，可组合段超越 → `26 A1 34 12`，只接受**常量**偏移，含符号时回退 ModRM 形式）、ALU 与 `test` 的累加器立即数用 `04`/`05`…`3C`/`3D` 与 `A8`/`A9`（`add al, 0x12` → `04 12`；`add ax, 0x12` 与 `83 /N+ib` 同长时按 NASM 选 `83 C0 12`，放不进 imm8 才用 `05 34 12`）；别名 `retn` ≡ `ret`、`loopz` ≡ `loope`、`loopnz` ≡ `loopne`；内存形式无短编码（`inc word [bx]` → `FF 07`）。ADR-0025 D1 起**三个模式都生效**（`bits 32`/`bits 64` 的 `inc ax` → `66 40`、`xchg ax, cx` → `66 91`、`add al, 1` → `04 01`、`test al, 1` → `A8 01`、`shl eax, 1` → `D1 E0`；长模式的 `inc`/`dec` 例外，`40` 在那里是 REX 前缀，仍 `66 FF C0`）；`A0`–`A3` 的偏移宽度随模式（`bits 32` 4 字节，ADR-0024 §8.1），长模式不走 moffs（`mov al, [0x1234]` 仍 `8A 04 25 …`）。同一批的立即数宽度择优（ADR-0025 D2/D3）：imm8 短形式（`83`/`6A`/`6B`）的判据是「**符号扩展到操作数宽度能还原**」而非 `-128..127`（`push 0xFFFF` → `6A FF`、`add ax, 0xFFFF` → `83 C0 FF`、`bits 32` 的 `push 0xFFFFFFFF` → `6A FF`），但原值必须落在操作数宽度内（`push 0x10000` 在 `bits 16` 仍报错，不做静默截断）；`push imm` 的 `68` 用单行 `iz` 表达三模式宽度（`bits 16` 2 字节、`bits 32`/`bits 64` 4 字节符号扩展，`bits 64` 的 `push 0x80000000` → `68 00 00 00 80` 由报错变合法） | 已实现 |
| FR-73 | 隐含内存访问指令的**段前缀词**：内存操作数由指令隐含、源码里没有方括号可挂段超越时，段寄存器作语句首词（与 `rep`/`lock` 同层）——`cs xlatb` → `2E D7`、`es xlatb` → `26 D7`、`ss lodsb` → `36 AC`、`cs movsb` → `2E A4`、`cs movsd` → `2E 66 A5`（段前缀在 `0x66` 之前）、`ds cmpsb` → `3E A6`。可作用集合 = `xlat`/`xlatb`（`AL ← DS:[BX+AL]`）+ `lods*`（`DS:[SI]`）+ `movs*`/`cmps*` 的源操作数；`stos*`/`scas*` 的唯一访问是 `ES:[DI]` 而 ES 不可超越，报 `cannot be overridden`；无隐含内存访问报 `no implicit memory access`；有显式操作数仍写 `cs:[bx]`。前缀词不跨行（`cs` 独占一行报 `must be followed by an instruction`）、不叠加（`rep cs movsb` 报错），只在 `bits 16` 生效（ADR-0013） | 已实现 |
| FR-74 | `cpu` 能力边界的两条通用规则：①`0F`/`0F38`/`0F3A` 是 80286 引入的**整段**操作码空间，`cpu 8086` 下任何非分支的 `0F` 形式报 `'<mn>' requires 80286 or later (0F-prefixed opcodes do not exist on the 8086)`，且该文案**覆盖**该行自身的行级要求（`movzx` 在 8086 上报「0F 指令不存在」而非「需要 i386」）；手写编码路径（`sldt`/`smsw`/`lgdt` 一族）同样门控。`cpu 286` 放行 `0F`，386 及以上族按行级能力标注逐档门控（`movsx`/`movzx`/`setcc`/`bt` 族/`bsf`/`bsr`/`imul` 双操作数 → i386，`cpuid`/`xadd`/`cmpxchg`/`bswap`/`invd`/`wbinvd` → i486，`rdtsc`/`rdmsr`/`wrmsr` → i586，`cmovcc`/`sysenter`/`sysexit`/`rdpmc` → i686）。②`cpu` 不支持 i386 时，`jcc` 目标超出 rel8 由「发 `0F 8x`」改为**展开**为取反短跳 + `jmp rel16`（`cpu 8086`/`cpu 286` 下 `je` 目标 +200 → `75 03 E9 C8 00`，共 5 字节），`cpu 386` 及以上仍发 `0F 8x`、字节不变；`jmp rel16` 是 8086 原生 `E9` 不展开，`loop`/`jcxz` 只有 rel8、越界仍报 `branch target out of range`（ADR-0012 D2/D3） | 已实现 |
| FR-75 | `bits 32` 模式（G4 的 S5a，ADR-0024）：`bits` 接受 32 且与 `bits 16` 一样只允许 flat binary（`-f elf64` 报 `bits 32 requires flat binary output`）；三个默认值同时换 32 位——默认操作数 32（`mov eax, ebx` → `89 D8`、`mov ax, bx` → `66 89 D8`）、默认地址 32（`mov ax, [bx]` → `67 66 8B 07`、`mov eax, [eax+ecx*4+8]` → `8B 44 88 08`）、无 REX（`r8d`… 拒绝）；近分支/调用 rel32；段超越与段前缀词可用（`mov eax, es:[eax]` → `26 8B 00`）；`push imm` 的立即数宽度跟模式默认（`68 iz`，`push 0x1234` → `68 34 12 00 00`，ADR-0025 D3）；`pusha`/`popa` 压模式默认宽度（`60`/`61`）；`les`/`lds` 收 32 位目的寄存器（`C4 00` / `66 C4 00`），64 位模式拒绝（`C4`/`C5` 是 VEX）；`jcxz` 一族的计数寄存器由助记符固定、与模式默认不一致时发 `0x67`（`bits 32` 的 `jcxz` → `67 E3`、新增 `jecxz`/`jrcxz`）；64 位操作数、REX 寄存器、`movsq`、`[rel]`、`[rax]` 一律拒绝且文案带 `in 32-bit mode`；唯一形式被模式门控排除时不得静默零字节输出（BUG-021）。支撑该批的生成器扩展：`B32` 模式旗标与 `BR.A16|A32|A64` 指令级地址尺寸限定。S5b（TC-025）补齐三处「宽度随模式」：绝对地址形式 `A0`–`A3` 的偏移在 `bits 32` 取 4 字节（`mov eax, [0x1234]` → `A1 34 12 00 00`、`mov ax, [0x1234]` → `66 A1 34 12 00 00`），长模式回落 ModRM；远指针偏移同理（`jmp 0x1234:0x56789ABC` → `EA BC 9A 78 56 34 12`，段恒 2 字节）；远间接 `jmp`/`call far [mem]` 的宽度随模式（m16:16 / m16:32 / m16:64），显式宽度可覆盖（`bits 16` 的 `dword` → `66 FF 2F`、`bits 32` 的 `word` → `66 FF 28`、`bits 64` 的 `dword` → `FF 28`），`qword` 只在 `bits 64` 合法。 | 已实现 |
| FR-76 | 80286 系统指令族的收尾（ADR-0026）：`lar`/`lsl`（`0F 02/03 /r`）的宽度由**目的寄存器**决定（`bits 32` 的 `lar ax, bx` → `66 0F 02 C3`、`lar eax, bx` → `0F 02 C3`、`bits 64` 的 `lar rax, bx` → `48 0F 02 C3`），**源恒 r/m16**（`lar eax, [eax]` 与 `lar eax, word [eax]` 同为 `0F 02 00`，`dword` 源与 32 位寄存器源报错，与 NASM 的静默忽略/静默接受不同）；`arpl`（`63 /s`）两个操作数恒 16 位、任何模式不发 `66`（`bits 32` 的 `arpl bx, cx` → `63 CB`、`arpl word [bx], cx` → `67 63 0F`），`bits 64` 报 `instruction 'arpl' is not available in 64-bit mode`（`63` 在那里是 MOVSXD）；新增类型词 `rm16s`（16 位源、宽度词可省、不参与共享宽度）；顺带补齐 `invlpg` 的 80386 能力门控（BUG-022：`cpu 286` 由静默编出 `0F 01 3F` 改为 `requires i386`）。三处刻意偏离 NASM 3.02 记入 `syntax` §9.6 | 已实现 |
| FR-77 | 远指针的符号求值（ADR-0027）：`jmp`/`call <seg>:<off>` 的**偏移**接受常量表达式（含符号），求值为**绝对地址**（`org` 参与、不做段基折算，与 `moffs`/`[disp]` 同口径）——`bits 16` + `org 0x7C00` 的 `jmp 0x1000:target`（`target` 在 `0x7C05`）→ `EA 05 7C 00 10`、`jmp 0x1000:target+4` → `EA 09 7C 00 10`、`bits 32` 的同类写法 → `EA 07 00 01 00 00 10`，均与 NASM 3.02 同字节；**段侧写符号报错**（`far pointer segment must be a constant (0..0xFFFF); a label's value is an address, not a segment selector`，NASM 会把标签的绝对地址当段基编出字节 `EA 10 00 05 7C`，属刻意偏离）。偏移宽度只随模式（2/4 字节）、与值无关，故两趟定长；值域（`0..0xFFFF` / `0..0xFFFFFFFF`）在第二趟按真实值判。**不引入重定位类型**：`elf64` 恒为 `bits 64`，长模式无 `ptr16:16`/`ptr16:32`，没有可重定位的字段，`far pointer is not available in 64-bit mode` 即最终答复 | 已实现 |
| FR-78 | 清单的符号表与交叉引用附录（ADR-0028）：`-l` 的产物在语句记录之后追加两节——`; symbols (<n>)` 按**定义顺序**列本文件符号（局部标签用完整名 `main.loop`），`value` 与语句行地址**同算法同宽度**（`org` + 段拼接偏移 + 段内偏移），另有节名与定义行，elf64 跳过 NULL 与节符号；`; xref (<m>)` 只列**被引用过**的符号，行号升序去重、按首次引用行排序，定义行不算引用。引用在符号求值的**唯一入口**收集（立即数/位移/分支/moffs/远指针全覆盖），仅 `-l` 开启时记录；两节只写进清单文件，产物字节零变化。空表只打一行计数不打空表头 | 已实现 |
| FR-79 | 既有编码/清单小问题的收口（ADR-0030）：①`xchg r64, rN` 走**短形式**（`90+r` + `REX.W`，`xchg rax, rbx` → `48 93`，比 `87 /r` 少一字节；短形式的判据「一个是累加器」不变）；②`les`/`lds` 的源接受**显式宽度词**，但必须与目的寄存器一致（`les eax, dword [eax]` → `C4 00`，`les ax, dword [eax]` 报 `operand size mismatch`）；③清单的 `seg:off` 冒号后不留空格（`0x1234:0x5678`）。**不做**的两条（等价编码）在 `syntax` §9.6 登记：`xchg` 的寄存器定向、`rep` 与 `0x66`/`0x67` 的位次 | 已实现 |
| FR-80 | 与 NASM 对拍暴露的正确性补口（ADR-0031）：①`mov gpr64, imm` 在 `C7/0+iz` 之后增加 `B8/o+io` 兜底，`mov rax, 0x100000000` 可编（10 字节）；②64 位操作数配 32 位立即数必须满足 `(int64_t)(int32_t)v == v`，`mov rax, 0xFFFFFFFF` / `and rax, 0xFFFFFFFF` 报越界而不是静默编出值错的字节（NASM 只警告，属刻意偏离）；③`$arith rax, imm` 与 `test rax, imm` 累加器短形式（`add rax, 0x1234` → `48 05 id`，6 字节）；④别名 `movsxd`、`pushfq`、`popfq`、`st0`–`st7`；⑤长模式接受 `fs:`/`gs:` 段超越，其余段超越报「no effect in 64-bit mode」；⑥数据指令的字符串可写进任意宽度（按元素宽度零填充），表达式里 1–8 字节的字符常量按小端打包；⑦ELF64 节对齐按内容自然对齐抬高（`.text` 16、`.data`/`.rodata`/`.bss` 8、自定义节 1），`%assign` 重定义不再告警 | 已实现 |
| FR-81 | 编码长度择优（ADR-0032）：①`mov reg64, imm` 按值三选一——非负且 ≤ `0xFFFFFFFF` 走**零扩展短形式** `B8+r id`（5 字节，r8–r15 加 `REX.B` 为 6 字节，目标写 32 位寄存器、硬件零扩展，故不发 `REX.W`），负数且能往返 int32 走 `C7 /0 id`（7 字节），其余走 `B8+r io`（10 字节）；②无基址 `[reg*s]`（s ∈ {2,3,5,9}）改写成 `[reg + reg*(s-1)]`，省掉 disp32 的 4 字节；有基址时 3/5/9 报错，`[reg*4]`/`[reg*8]` 不改写。**不做**通用「多匹配取最短」层 | 已实现 |
| FR-82 | 按名查表的规模化（ADR-0033）：①符号表桶数由固定 1024 改为**动态扩容**（初始 1024，装载因子 1 时翻倍 rehash，节点不复制）；②`global` 声明应用与重定位符号下标由「每项线性扫全表」改为「排序一次 + 每项二分」，`section_sym` 跳过规则与符号出现序不变。**不做**：`--list` 的 xref 去重、松弛轮复用、`#const` 作用域、记号驻留/arena（ADR-0033 D4） | 已实现 |
| FR-83 | 清单交叉引用的规模化（ADR-0034）：①`(名字, 行)` 去重由「每条引用线性扫已收集表」改为**开放寻址哈希集**（FNV-1a，初始 256 槽、装载因子 0.7 翻倍，槽只存名字指针，名字副本归 `xrefs[]`）；②渲染期按符号聚合由「每条引用线性扫聚合表 + 每组线性查重行号 + 逐组 `qsort`」改为「下标数组按 `(名字, 行)` 排序 + 一次分组」；③聚合排序由插入排序改 `qsort`，键为「最小引用行 + 首次引用序」，保证同一行引用多个符号时的次序与原先逐字节一致。清单产物字节不变 | 已实现 |
| FR-84 | `#const` 作用域查找的规模化（ADR-0035）：①绑定数 > 16 的作用域建**开放寻址索引**（FNV-1a、32 槽起、装载因子 0.7 翻倍，槽存「名字指针 + `v[]` 下标」，名字归 `Binding` 不复制）；②`n ≤ 16` 的作用域保持线性扫——宏/表达式调用帧是 1–5 项，建表要一次 `malloc`，`#macro` 循环里会赔回去；③`scope_lookup`/`scope_find` 沿父链逐层查找，每层各自决定走哈希还是线性，就近遮蔽与 `#local` 新鲜名语义不变 | 已实现 |
| FR-85 | 末轮松弛结果复用为第一趟（ADR-0036）：①松弛轮不再「建完即销毁」，收敛（`changed == false`）时的 `Asm` 直接作为第一趟结果，省掉一次重复的完整第一趟；②`want_list`/`list` 在松弛轮内就绪，清单的语句地址仍由第一趟语义产生；③第二趟前统一重置 `has_cur_override`/`cur_override`、`cur`、`last_label`、`collect_branches`、`cpu_*`；④`--branch-relax none` 仍单独跑第一趟，两条路径共用后半段。布局、字节、符号序、重定位、清单与 xref 均不变 | 已实现 |
| FR-87 | 记号数组改为切片别名（ADR-0038）：①`LangStmt.u.raw` 增加 `owned`，模块解析出的普通语句不再复制记号，而是**别名** `LangModule.toks` 的连续切片（`lang_parse` 从 `LangTokVec` 接管该数组）；②`LangIrStmt` 增加 `owned`，`subst_tokens` 未发生替换（`changed == false`）时 IR 直接别名 AST 切片，改写过的语句才新建数组；③`owned == false` 的数组**不得** `free`，释放顺序固定为 IR → 模块（含 `toks`）→ 池；④宏的语句实参（`lang_parse_stmt_tokens`）切片指向调用方临时缓冲，仍复制并置 `owned = true`。字节、诊断、清单与 xref 全部不变 | 已实现 |
| FR-86 | 前端文本驻留与所有权收敛（ADR-0037）：①新增 `LangPool`——FNV-1a 开放寻址去重 + 8 KiB 分块 arena，相同内容返回同一指针，整池一次性释放；②`LangTok.text`、`LangExpr` 的文本/函数名/运算符、AST 与 IR 语句的记号文本、模块各类名字、`Exec` 的绑定名与新鲜名全部改为 `const char *` **借用**池，释放路径（`lang_tokvec_free`、`lang_toklist_free`、`lang_expr_free`、`lval_free`、`lang_ir_free`）不再释放文本；③`merge_local_refs` 降级为指针复制——无 `.` 局部引用时直接沿用原切片（零分配），有 `.` 时只为「归属基.局部」驻留一次；④符号表、对象文件符号与重定位名保持自有（生命周期长于一次前端）。字节、诊断、清单与 xref 全部不变 | 已实现 |

### 4.4 输出、CLI 与诊断

| 编号 | 需求 | 状态 |
| --- | --- | --- |
| FR-37 | flat binary 输出（默认格式） | 已实现 |
| FR-38 | ELF64 目标文件输出（`-f elf64`，含重定位与符号） | 已实现 |
| FR-39 | CLI 选项解析、参数校验与退出码契约 | 已实现 |
| FR-40 | 配置文件加载、合并优先级与 `--show-config` | 已实现 |
| FR-41 | 诊断格式：级别、源位置（文件:行:列）、致命错误处理 | 已实现 |
| FR-42 | 方言选择（`--syntax`）与执行模式（`-E`/`--no-preprocess`）及其非法组合诊断（ADR-0260） | 已实现 |
| FR-43 | 输出文件安全：空输出、重复输出、输入输出同文件、不可写 | 已实现 |
| FR-66 | 清单（listing）输出：`-l/--list <file>` 逐语句列出源行号、段内地址、机器码字节与规范化源码，含表头与段标记；地址列宽随位宽（16 位 4 位、64 位 8 位），超 8 字节续行；仅限汇编模式（`-E -l` 对 `nasm`/`masm`/`asm86` 是预处理清单，对 `tatum` 报 `CL006`），与 `--emit-asm`/`--dump-tokens`/`-M` 互斥，不得与二进制输出同文件或同为 stdout | 已实现 |
| FR-88 | 多错误恢复（ADR-0039）：①词法、语法、执行三层**层内继续、层间不级联**（上一层有错则不进入下一层）；②汇编层第一趟收全后跳出松弛轮，但仍用本轮布局跑第二趟收「值 / 未定义符号」类错误，随后跳过声明校验、global 应用与写出；③一条失败语句只报一条错误，恢复过程不产生次生诊断；④`--max-errors <n>` 控制错误条数上限（默认 20，`0` = 不限制；作用于汇编/展开路径，纯文本预处理的 `-E` 循环不查上限），达到上限后仍计数但只补一条 `too many errors (limit N), stopping`；⑤合法输入的字节、清单、`--emit-asm` 与 `--dump-tokens` 渲染零变化 | 已实现 |
| FR-89 | 诊断码体系（ADR-0056 / ADR-0057 / ADR-0058 / ADR-0059）：①每条诊断都带 `<两字母阶段前缀><三位序号>` 的码，11 个前缀按模块划分（`CL`/`IO`/`LX`/`PA`/`EX`/`PP`/`AS`/`SY`/`OB`/`DS`/`DB`），**无码输出路径不存在**（漏传码由内部码兜底且判红）；②码与级别以 `src/diag_codes.def` 为单一数据源，生成 `docs/diagnostics.md` 与 `src/diag_codes_table.h`，编号连续、前缀已登记；③覆盖率是硬门禁——`diag_*` 调用点必须 100% 带码，且**裸 `fprintf(stderr)` 只允许出现在 `*_sink` 渲染器内**；④`warning`/`note` 可按码或前缀抑制，三来源取并集（`TATUM_SUPPRESS` → 配置 `"suppress"` → `--suppress`），`error` **不可抑制**（指定即 `CL017` 退 2）；⑤抑制是原地丢弃（不输出、不计数、不改退出码），`--show-suppressed` 在运行末尾补一条 `CL020` 统计（按命中的码分档、绕过抑制表）；⑥输出侧两个出口各有自己的 sink 与前缀——`--disasm` 用 `DS` 且坐标是「输入文件 + 字节偏移」，`tatum-dbg` 用 `DB` 且工具级形态为 `tatum-dbg: error[DBxxx]:`（语句级仍是 `<dbg>:<会话序号>: error[ASxxx]:`） | 已实现 |

### 4.5 工具链与文档

| 编号 | 需求 | 状态 |
| --- | --- | --- |
| FR-44 | 生成物一致性：指令表、CPU 表、测试文档由生成器产出且可校验 | 已实现 |
| FR-45 | 词法 DFA 文档化：图、JS 演示、文档 AUTOGEN 区与差分测试 | 已实现 |
| FR-46 | 文档框架与门禁：frontmatter、ADR、ID 引用、版本提交锁 | 已实现 |
| FR-90 | 清单的统计信息附录（ADR-0060）：`-l` 的产物在符号表与交叉引用之后追加一节 `; stats (N section(s))`——每段一行给 `size`（字节，段大小）、`stmts`（落进该段的语句数，按**展开后**计、与清单行一一对应）、`insns`（指令条数）、`data`（`db`/`dw`/`dd`/`dq`/`float`/`double` 的声明条数），末行 `; total` 给总计；三列同单位（条），`stmts − insns − data` 即布局类语句（`section`/`org`/`align`/`global`/`extern`/`type`/`res*`/`bits`/`cpu` 与纯标签行）。「指令/数据」在语句分派点标注（`LstRec.kind`），不在渲染期按伪指令名判断；`align` 归布局类；`nobits` 段与空段照列；无段时仍打 `; stats (0 sections)` 与全 0 总计。产物字节零变化 | 已实现 |
| FR-91 | 数据伪指令的显式截断构造 `trunc(...)`（ADR-0061）：`db`/`dw`/`dd`/`dq` 的每个操作数可整体写成 `trunc(<expr>)`，按**元素宽度**取低位（`expr & (2^(8*width)-1)`）并跳过 `AS023` 值域检查，写入字节数不变；三条句法——`trunc` 起首、配对的 `)` 必须是该操作数的最后一个记号（否则报 `AS239` 并指向 `trunc(expr + n)`）、逐操作数独立；六条边界——`db trunc` 无括号按普通符号（允许同名常量）、`trunc()`/`trunc(a, b)` 报「恰好一个操作数」、字符串操作数报「requires a numeric operand」、object 模式需重定位的符号同样拒绝（截断是编译期断言）、嵌套 `trunc(trunc(x))` 合法；`trunc(...)` 是**操作数外壳**而非表达式函数，`db foo(1)` 仍报 `AS013`；`trunc(x)` 与 `x & 0xFF` 必须同字节。新增诊断码 `AS239`（一类三文案） | 已实现 |
| FR-92 | 清单交叉引用精确到列（ADR-0062）：`; xref` 的 `refs` 列由行号改为 **`行:列`**（与诊断坐标同读法，不用逗号以免与列表分隔符冲突）；列号取**标识符记号的起始列**（1 起），`db msg - start` 在同一行记两个不同的列；去重键从 `(名字, 行)` 扩为 `(名字, 行, 列)`（ADR-0034 D1 的修订）——同一行两处引用各记一条（`db msg - msg` → `4:8, 4:14`），而两趟求值与松弛轮重复命中的**同一处**仍只记一次；分组排序 `(名字, 行, 列)`、聚合排序 `(最小 (行, 列), first_seen)`，ADR-0034 D2/D3 的性质保持；不新增开关（行号仍在前缀） | 已实现 |
| FR-93 | 清单标注宏展开来源（ADR-0063）：preproc 的 `--line-markers` 在位置后追加可选第三字段 `"<宏名>"`（`%line 7 "a.asm" "two"`，取回溯帧里最近的非 `%rep` 帧＝最内层宏名，行号取最外层调用点），去重键从 `(文件, 行)` 扩为 `(文件, 行, 宏名)`；lang 前端把 `%line` 当**位置指令**消费（不产生语句、不计入 `stmts`、形态不对报 `AS240`），于是 `--line-markers` 的产物可直接喂给汇编模式（ADR-0260：文本预处理方言用 `--no-preprocess` 喂入；`tatum` 同样消费 `%line`）；清单的表头补 ` (source <文件>)`、宏体语句行尾标 `; <- %<宏名>`，语句行号 / 符号表 `line` / xref `refs` **三处坐标一并切到源行**，落在宏体内的引用只到行、不带列；输入不带标记时三者退回 `.pp` 行号且输出一字不变（既有 golden 零改动）；不新增命令行开关 | 已实现 |
| FR-94 | 清单的展开链与 `%rep` 迭代序号（ADR-0064）：`%line` 的尾随字段从「一个宏名」扩成**任意多个、由内向外**，`%rep` 帧写成 `"@<轮次>"`（`@` 不是标识符字符，与宏名不撞），链深上限 **8**、超出写 `"..."`；去重键从 `(文件, 行, 宏名)` 扩成 `(文件, 行, 整条链)`（同一 `%rep` 两轮只差 `@n`）；lang 侧记 `chain`（显示串）与 `in_macro` 两位——顶层 `%rep` 的链只有 `@n`，其列号必须保留；清单行尾标 `; <- %m <- @2 <- %outer`；xref 改按**映射后的源位置**排序（无列按列 0，宏内行 9 不再排在宏外行 5 之前）；`"@0"`/`"@x"` 报 `AS240`；不加命令行开关 | 已实现 |
| FR-95 | 清单交叉引用的访问分类（ADR-0065）：`; xref` 的每个引用位置后面跟访问标记 **`R`/`W`/`RW`/`A`**（`A` = 只取地址不访存），`msg 5:14 R, 6:10 W, 7:15 RW, 8:13 A`；口径——`W` 只给「指令不读这个值」的目的，算术/逻辑/移位/位测的读改写是 `RW`，`lea` 的内存操作数、立即数里的符号、数据初值、分支与调用目标都是 `A`，隐式操作数（字符串指令的指针、栈、`rdx:rax`、x87 栈顶）不进表；分类数据源是 `tools/xref_access.dat`，键为 `(助记符, 操作数个数)`，**覆盖率由生成器强制**（缺项 / 字母个数不符 / 可访存位置写 `-` 一律拒绝生成，`check_insn_tables` 另有用例证明这三条会红）；访问类作为参数贯穿求值链而非全局状态；xref 去重键扩成 `(行, 列, 访问)`，同一调用点行上不同访问的两条都列；**顺带修既有缺陷**——obj 格式的`; xref` 原先只记分支目标（`asm_eval_refs` 不记引用），`-f elf64` 下`mov eax, [msg]` 一类全部缺失 | 已实现 |

| FR-96 | 收窄点两族与越界档位（ADR-0068）：把「表达式按 64 位整数求值、按使用位置收窄」的后半句落成可选机制。**收窄点**指字段宽度由编码结构或伪指令固定、而表达式值是 64 位整数的位置，分两族——**A 族**（字段宽度固定、截断即语义：数据伪指令的每个数值项、指令立即数字段、8 位立即数操作数、8 位端口号）；**B 族**（值域参与**形式选择**：`imm8` 符号扩展短形式的可行域、`AS200`、`AS201`、`AS205`、`EX011`）。新增 `--number-overflow <error\|warn>` 与配置键 `"number-overflow"`，默认 `error`（既有行为零变化）；`warn` 档下 A 族越界报新码 `AS241`（warning，可被 `--suppress` 静默）、按字段宽度取低位写字段、照常出产物、退出码 0；B 族不受该选项影响，恒为错误。两档都不改变编码长度与两趟定长（`check_value` 只在第二趟生效），warn 档产物与 `trunc(...)` / `&` 掩码同字节。不承诺与 NASM 逐字节相同：形式选择不受截断影响（`push 0x100000000` 我们出 `68 00 00 00 00`、NASM 出 `6A 00`） | 已实现 |
| FR-97 | 字符常量的转义口径统一与 `PP027` 收窄（ADR-0068 D9）：修既有缺陷——preproc 的 `parse_charconst` 原先不解转义、按原文字节数打包（`%assign X '\n'` 折成 28252 = `0x6E5C`），而 lang 的 `decode_quoted` 解转义（`db '\n'` 出 `0A`），两段口径不一致且与 `decode_char_const` 自称「一致」的注释矛盾。改为两段共用同一份解码规则：`\\` `\'` `\"` `\n` `\r` `\t` `\0` `\xHH`；非法转义新增 `EX055`（未闭合 / 未知 / `\x` 后非十六进制共用一码，修复动作相同）。`%assign X '\n'` 从 28252 变 10、`db X` 从 `AS023` 变 `0A`、`db trunc(X)` 不再静默写出 `5C`。同时把 `PP027` 收窄到「解码后 ≥2 字节」——单字节（`'A'`、`'\n'`）折成字符码不丢信息，`%define` 之后字节相同，那条「改用字符串宏」的建议在单字节场景是错的噪声 | 已实现 |
| FR-98 | 引号字面量的转义语义对齐 NASM（ADR-0069）：转义从「绑在引号上」改为「绑在反引号上」——单引号 `'...'` 与双引号 `"..."` 不处理任何转义，反引号 `` `...` `` 处理 NASM 全集（`\\ \' \" \?` 与反斜杠+反引号、`\a \b \e \f \n \r \t \v`、八进制 `\NNN` 取低 8 位、`\xH`/`\xHH`、`\uHHHH`/`\UHHHHHHHH` 编 UTF-8）。字符常量接受单引号与反引号、双引号仍只用于数据串。顺带修掉 preproc → lang 的字符串断裂：`string_encode()` 输出反引号串，而 lang 词法器原先不认（`LX004`）。新增唯一解码实现 `src/quote.c`，`expr.c` / `lang_asm.c` / `preproc.c` 三处薄包装；字符串实参的转义错误新增 `PP075`。严格侧偏离三处（未知转义、零位数值转义、代理区/超范围码点）有意报错，NASM 静默通过 | 已实现 |

| FR-99 | 传统前端（preproc）支持 `-l` 输出预处理清单（ADR-0070）：行号 + 展开后语句 + 宏展开链 + 文件切换标记，不含段内地址与机器码字节；lang 侧汇编清单语义不变。`-l` 与 `-M`、`--emit-asm`、`--dump-tokens` 互斥，且不得与 `-o` 同路径或与默认 stdout 输出冲突；预处理失败不产出清单 | 已实现 |

| FR-100 | 传统前端支持一条命令走完「宏替换 + 汇编」（ADR-0071）：`--frontend=asm`（等价 `-a/--assemble`）先做预处理再汇编，`-o` 是产物、`-l` 是**汇编清单**（行号回指源文件、带宏展开链、含段内地址与机器码字节）；`-E/--preprocess` 显式表示只做宏替换。两段之间走内存临时流、不落中间文件；预处理失败立即返回、不级联。本条落地时默认前端仍是 `preproc`，`lang` 与既有 271 条用例行为不变（默认值其后由 FR-101 / ADR-0072 改为 `asm`，2026-12-18 又改为 `lang`、取代 ADR-0072；被 FR-106 / ADR-0260 取代，即移除 `--frontend`/`-a`/`--assemble`） | 已实现 |

| FR-101 | 默认前端改为汇编流水线（ADR-0072，取代 ADR-0071 D2）：不给 `--frontend` 时一条命令走完宏替换 + 汇编并出产物。无 `-o` 时按输入名派生——取 basename、去掉最后一个扩展名、按格式补后缀（`bin`→`.bin`、`elf32`/`elf64`/`macho32`/`macho64`→`.o`、`win32`/`win64`→`.obj`），落在**当前目录**；派生名与输入同名按「输入与输出是同一个文件」拒绝。标准输入无法派生，新增 `CL021`（rc=2，提示用 `-o`）；`-o -` 仍是显式的 stdout。`-E/--preprocess` 成为取展开文本的**唯一**入口；`-M` 未显式点名前端时回落 `preproc`（依赖生成不被堵死），与 `-a`/`--frontend=asm|lang` 同时给仍拒绝；`-l` 的内容随实际前端（默认即汇编清单，`-E -l` 是预处理清单）。`-E`、`--emit-asm`、`--dump-tokens`、`--disasm`、`--show-config` 不派生（它们写 stdout 或不写文件）。破坏性变更：旧「不给 `-o` 拿展开文本」与「`-o` 指向 `.pp`」的命令须加 `-E`。默认值其后于 2026-12-18 改为 `lang`（取代 ADR-0072；见 `keywords.md` §7），于是不给 `--frontend` 时一条命令汇编已展开的输入（被 FR-106 / ADR-0260 取代：`--syntax` 是唯一选择器，派生名规则保留） | 已实现 |
| FR-102 | `times` 伪指令与 `$$` 段首偏移（ADR-0073）：`times <count> <statement>` 是**语句前缀**，计数在布局期求值（critical expression），可依赖 `$`、`$$`、本语句之前已定址的标签——前向引用与未定义报 `AS242`（文案须点出未定址的符号）、负数报 `AS243`、`0` 合法、上限复用 `--max-rep` 且先判上限再编码。body 限**一条可重复语句**（数据伪指令或指令），带标签、`org`/`section`/`align`/`bits`/`cpu` 与嵌套 `times` 一律拒绝。`$$` 为当前节基址（flat binary = `org` 基址 + 该节拼接起始，对象格式 = 0），`$-$$` 恒为节内偏移，于是 `times 510-($-$$) db 0` + `dw 0xAA55` 产出恰好 512 字节、末两字节 `55 AA`。`times` 是**上下文关键字**（`times:` 仍是标签、`db times` 仍是符号）；`resb` 的计数规则不变（`AS129` 不放宽）。清单记**一行**（`times 3 nop` 的字节是 `90 90 90`，语句类别跟随 body：body 是指令算 insns、是数据算 data），计数里的符号 xref 记 `A` | 已实现 |

| FR-103 | 清单展开链的可读性增强（ADR-0106）：① `%line` 尾随字段新增 `"#at" "<文件>" "<行>"`，按宏帧顺序给**每层宏的调用点**，与链里的宏名按出现顺序一一对应（多轮帧不占位），清单渲染成 `%m (a.asm:12) <- %outer (main.asm:3)`；② `%rep` 的轮次字段写成 `"@<轮次>/<总数>"`（总数在展开前求值），旧形态 `"@<轮次>"` 仍被接受并原样显示；③ `nobits` 段里 `b_len == 0 && size > 0` 的行（`res*` 与段内 `align`）在源码后标 `; 占 N 字节`，`size` 取第一趟布局结果、不按源码重算。三条都只改清单文本：产物字节、诊断码、`--show-config` 与 `tatum-dbg` 不变 | 已实现 |
| FR-104 | 引入 `tatum-link` 链接器（ADR-0219）：独立可执行文件，首批把 COFF AMD64 目标文件链接为 PE32+ 控制台程序；从 `-l <dll>` 的导出表解析未定义符号，生成 IAT 与 `FF 25` 跳转桩；固定基址、无 CRT、无 `.reloc`；退出码 0/1/2，诊断前缀 LK。后续按 ADR-0219 D5 补 ELF64、Mach-O 64、32 位与 16 位 | 已实现 |
| FR-105 | 引入 OMF 归档工具 `tatum-ar`（ADR-0226 / ADR-0227）：独立可执行文件，把 16/32 位 OMF 目标文件打成 Microsoft Library；子命令 `r`（归档不存在则创建、存在则合并，同名成员原位替换、新成员追加）、`d`（删除成员，允许删空）、`t`（列成员）、`x`（提取）；`PUBDEF`/`COMDEF` 入符号索引，`EXTDEF` 不入；跨成员重复公共符号与同名成员拒绝；归档写出走临时文件原子替换；新增 `AR001`–`AR008`，退出码 0/1/2；产物供 `tatum-link -l` 直接消费 | 已实现 |
| FR-106 | 把 CLI 统一到 `--syntax` 并移除前端选择器（ADR-0260）：`--syntax=tatum|nasm|asm86|masm` 是唯一选择器，把汇编方言绑定到其宏/展开阶段（默认 `tatum`）；`--frontend`、`-a`、`--assemble` 已移除（`CL011`，退出码 2）。`-E/--preprocess` 在方言的宏/展开阶段后停止（`tatum` 为不含 `#` 指令的纯汇编文本）；新增 `--no-preprocess` 为三种文本预处理方言汇编已展开的输入（`tatum` 下报 `CL007`，与 `-E`/`-M` 同给报 `CL006`）。原生 `-D NAME[=VAL]` 在 `tatum` 下绑定顶层 `#const`（非法名/值报 `CL002`，退出码 1）。宏隔离：`tatum` 下的 `%` 指令报 `AS165`，其它方言下的 `#` 元指令报 `LX004`；`masm` 与 `asm86` 共用 MASM 文本预处理器；`--line-markers` 作用于文本预处理方言的 `-E` 产物；`-M` 对四种方言均可用，且与仅汇编的输出互斥。API 以 `TatumOptions.mode`（`TATUM_MODE_*`）取代 `frontend`（`TATUM_FRONTEND_*`），`TatumOptions.syntax` 选择方言；零初始化的选项表示汇编原生 tatum 源；CLI 默认方言仍为 `tatum`，派生产物名不变 | 已实现 |

## 5. 非功能需求

| 编号 | 需求 | 验收方式 |
| --- | --- | --- |
| NFR-01 | 跨平台：Windows / Linux / macOS 均可构建并通过完整 ctest | 各平台构建 + ctest |
| NFR-02 | 零第三方运行时依赖：产物只链接 C 标准库 | 依赖清单审查（`technology-selection.md` §4） |
| NFR-03 | 构建零新增告警（MSVC `/W4`、GCC `-Wall -Wextra -Wpedantic`） | 构建日志 `grep -ci warning` = 0 |
| NFR-04 | 生成物幂等：重新生成后 `git status` 无差异 | 各 `--check` 脚本 |
| NFR-05 | 测试期望值来自独立来源（SDM / NASM / iced-x86），不以被测实现自证 | 用例注释与 `../../tracking/development-log.md` 记录 |
| NFR-06 | 诊断可定位：每条错误带源位置，普通错误不中断后续检查 | `golden_fail_location` 等用例 |
| NFR-07 | 性能结论可复现：只按 `tools/bench/bench_assemble.py` 的端到端口径判定，**不设 CI 计时门槛**（共享机器上必然抖动），改动同时要求产物逐字节不变 | 基线脚本人工核对 + `adr/0029` §4 记录 |
| NFR-08 | 反汇编吞吐结论可复现：只按 `tools/bench/bench_disasm.py` 的四档（`roundtrip`/`known-repeat`/`random`/`prefix-dense`）与 `--shapes` 单形态口径判定——Release 二进制、每类取中位、**不设 CI 计时门槛**；同时报告 **MB/s、行/秒、周期/行**三个量（`MB/s` 会被「字节/行」污染，单看它会误判瓶颈）；任何相关改动要求**反汇编文本逐字节不变** | 基线脚本人工核对 + `adr/0066` §2 记录 + `golden_disasm_*` 逐字节比对 |

## 6. 维护规则

1. 新增功能先在本文件立 FR，再实现；FR 编号取当前最大值 +1。
2. FR 状态变化时**同时**更新本表与 `traceability.md`，两者不一致即视为文档缺陷。
3. 删除需求不删行：改状态为 `已废弃` 并写替代者。
4. 需求措辞必须能被判定：不写「更好的错误提示」，写「错误必须带文件:行:列」（即 NFR-06）。
5. 需求本身变更属 L2 变更，须在交接记录里说明理由。
