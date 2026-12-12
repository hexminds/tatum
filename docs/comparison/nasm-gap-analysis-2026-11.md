---
title: Tatum vs NASM 差距分析与改进落地报告（2026-11）
doc_id: COMPARE-NASM-GAPS
version: 1.8
status: Archived
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# Tatum vs NASM 差距分析与改进落地报告

> **本文件是对比分析报告，不是行为事实的权威来源。** 与 [`../syntax-v0.1.md`](../syntax-v0.1.md)、[`../design-insn-tables.md`](../design-insn-tables.md)、[`../development-status.md`](../development-status.md) 冲突时以那几份为准。文中的运行数字（形式数、用例数、门禁计数）一律以 [`../development-status.md`](../development-status.md) 为唯一出处，本文只记**对比实测**的中转数据，不另立数字。
>
> NASM 在本项目中的地位是「逐条字节对拍的基线」，不是设计标准（见 [`../reference/sources.md`](../reference/sources.md) §1、S-02 与 [`../01-charter.md`](../01-charter.md) §3.1 的 Non-goal）。凡与 NASM 不一致之处，判据都是「与 SDM 一致 + 解码能还原源码写法」，不是「NASM 怎么写」。

## 0. 怎么读这份报告

| 章节 | 内容 | 读者 |
| --- | --- | --- |
| §1 | 修复进度总览（哪批已落地、锚在哪个 TC/ADR） | 所有人 |
| §2 | 功能与兼容性差距：已修 / 仍缺 | 使用者、移植者 |
| §3 | 架构层面的天花板与建议 | 维护者 |
| §4 | 性能实测（横向对比 + 改前改后） | 维护者 |
| §5 | 剩余项的推进顺序与判断题 | 维护者 |
| §6 | 复现方法 | 维护者 |
| §7 | 本次确认的 **NASM 自身缺陷**（不要照抄） | 判责时 |

**范围**：架构 / 功能覆盖 / 编码长度 / 性能 / 诊断交互。**不在范围**：语法细节的逐条比对（那是 [`../syntax-v0.1.md`](../syntax-v0.1.md) 的职责）、目标格式覆盖（见 [`../plan/roadmap.md`](../plan/roadmap.md) §12）。

## 1. 修复进度总览

分析初始给出 T1–T8 八个批次。截至 2026-11-19，T1、T2、T4 全部、T5 的文本层已落地：

| 批次 | 内容 | 状态 | 锚点 |
| --- | --- | --- | --- |
| T1 | `mov r64, imm64`、`rax` 累加器短形式、`test rax, imm32`、`movsxd`/`pushfq`/`popfq`/`st0`–`st7` 别名 | **已落地** | TC-032 / ADR-0031 |
| T2 | 64 位 FS/GS 段超越 + 修正自相矛盾的错误文案 | **已落地** | TC-032 / ADR-0031 |
| T1′ | `db 'hello'` 多字节单引号、ELF64 节对齐跟数据走、`%assign` 误告警 | **已落地**（分析中顺带发现） | TC-032 / ADR-0031 |
| T6 | 长度择优：`mov r64, imm32` 零扩展短形式、`[reg*s]` 地址压缩 | **部分落地**（不做通用择优层） | TC-033 / ADR-0032 |
| T4 | 三条按名查表的二次路径（symtab 扩容、`global`、重定位下标） | **已落地** | TC-034 / ADR-0033 |
| T4 | `--list` 的 xref 去重 | **已落地** | TC-035 / ADR-0034 |
| T3 | 多错误恢复 + `--max-errors` | **未做** | 需单独立卡（跨模块） |
| T4 | 松弛轮与第一趟合并 | **已落地**（−23%，贴到不松弛的理论下限） | TC-037 / ADR-0036 |
| T4 | `#const` 作用域线性查找 | **已落地**（16k 常量 −94%） | TC-036 / ADR-0035 |
| T5 | 记号驻留 + arena | **部分落地**：文本驻留与 arena 已做（−18%），节点/记号数组 arena 未做 | TC-038 / ADR-0037（剩余项见 `../plan/roadmap.md` §12 P14） |
| T7 | 指令覆盖补口（PCLMUL/SHA/CET/系统族/BMI1/x87 环境/AVX-512/3DNow!） | **五批已落地、清点归零**（TC-045…049 共 136 条） | TC-045…048（纯数据行，无 ADR）、TC-049（新编码种类 → ADR-0043） |
| T8 | `-g` 调试信息（全对象格式） | **已落地**（TC-136/138/139，ADR-0099/0101）：ELF 的 DWARF 3、Mach-O 的 DWARF 2（`__DWARF` 四节）、win 的 CodeView 8（`.debug$S`/`.debug$T`）；同源码语义对拍一致 | ADR-0099 / ADR-0101 |
| T8 | `-w`/`-Werror` 警告分级 | **已落地**（TC-137 / ADR-0100，2026-11-26）：`-Werror`/`-w+error` 全局提升、`-Werror=<码或前缀>` 按规格提升、`-Wno-<码或前缀>` 作 `--suppress` 别名；抑制先于提升、note 不提升 | ADR-0100 |

一条经验已写进流程：**对比测试结论必须落到本目录**（`docs/comparison/`），临时目录里的分析稿在结论形成后要么转正、要么删除，不允许长期挂着当半权威。

## 2. 功能与兼容性

### 2.1 已修：四类「写不出代码」的硬缺口

四条 P0 里三条已修（TC-032）：

| 缺口 | 修前 | 修后 |
| --- | --- | --- |
| `mov r64, imm64` | 只有 `movabs` 能写，`mov rax, 0x100000000` 报越界 | `mov gpr64,imm` 增加 `B8/o+io` 行；`movabs` 保留为等价写法 |
| 64 位 FS/GS 段超越 | 两条语法都被拒（TLS / per-CPU 代码无法表达） | `fs:`/`gs:` 在长模式合法；其它段名报「在 64 位模式无效果」 |
| `db 'hello'` | 报「character constant must contain exactly one byte」 | 1..8 字节小端打包 |
| `%assign` 重复赋值 | 每次赋值都告警（`%rep` 里线性放大） | 只有 `#define` 一类才报重定义 |

另外顺带修掉一个**既有静默错码**：`imm8_ext_fits` 把宽度夹到 4 字节，导致 `and rax, 0xFFFFFFFF` 编成「与 -1 相与」的字节（值错但不报错）。根因是 `wb` 必须取**操作数宽度**（上限 8）而非 `min(width,4)`。

**仍未修**：多错误恢复。`asm_pass` 遇错立即返回，20 万行文件里每轮只能修一条错误——这是**交互成本 ×N**，比任何编码缺陷都更影响日常使用。要做需要三件事：① 每条语句独立 `ok`；② 出错后仍推进 `sec.size`（用估计长度），否则后续地址全错、产生大量伪错误；③ 上限（`--max-errors`，默认 10）。属跨模块改造（parse/emit/data/labels 都要能「失败但有长度」），必须单独立项。

### 2.2 已修：编码长度（原先与「无等长缺口」的结论冲突）

| 写法 | 修前 Tatum | NASM | 修后 Tatum |
| --- | --- | --- | --- |
| `add rax, imm32` 等 8 条算术 | `48 81 /r id`（7） | `48 05 id`（6） | `48 05 id`（6） |
| `test rax, imm32` | `48 F7 /0 id`（7） | `48 A9 id`（6） | `48 A9 id`（6） |
| `mov rax, imm32`（0..2³²-1） | `48 C7 /0 id`（7） | `B8+r id`（5） | `B8+r id`（5） |
| `mov r8, imm32` | `49 C7 C0 id`（7） | `41 B8 id`（6） | `41 B8 id`（6） |
| `mov rax, [rax*2]` | `48 8B 04 45 00000000`（8） | `48 8B 04 00`（4） | `48 8B 04 00`（4） |

- 前四条根因相同：累加器短形式原先只做到 `al/ax/eax`。修法是补 `rax` 数据行（类型词 `rax`，走 `OPK_FIXREG` 通用匹配分支），**不是**加特例代码。
- `mov r64, imm32` 那条不是「加个形式」能解决的：NASM 是**按值选路**。本仓在「首匹配 + 行序」模型里用**新增立即数码 `idz`**（4 字节、零扩展、不发 REX.W）+ 行序表达，等价于「值域窄的声明在前」（ADR-0032 D1）。
- `[reg*s]` 是地址优化：无基址时在**解析期**改写成 `[reg + reg*(s-1)]`，比例降到 1/2/4/8，省掉 disp32（ADR-0032 D2）。
- 实测总量：200k 行 `int` 语料 600000B → 与 NASM 的 587500B 持平（原先 +2.1%）。

**明确不做**：「收集前 K 个匹配形式、各编码取最短」的通用择优层（ADR-0032 D3）。`emit_*_form` 内部会发诊断，试编多个形式必须区分「试编失败」与「真的写错」，风险与 E 批拒绝迁移手写编码器相同。本批两条缺口各用十行内的显式写法拿到收益。

### 2.3 仍缺：指令覆盖

| 类别 | 缺失项 | 影响 |
| --- | --- | --- |
| SSE2 | ~~`pmovmskb r32, xmm`~~ **已补**（TC-042，另有 `pinsrw`/`pextrw` 的 xmm 形式） | 收口 |
| AES 邻域 | ~~`pclmulqdq` 完全没有~~ **已补**（TC-045：legacy 与 VEX 两形式；EVEX 512 位由 TC-135 补，EVEX 128/256 由 TC-257 补齐） | 收口 |
| SHA | ~~`sha1rnds4`/`sha256msg1`~~ **已补**（TC-045，整族七条） | 收口 |
| CET | ~~`endbr64`/`endbr32`~~ **已补**（TC-046，含 `rdssp*`/`incssp*`/`wrss*`/`wruss*`/`saveprevssp`/`rstorssp`/`setssbsy`/`clrssbsy`） | 收口 |
| 系统/特权 | `sysret`、`xsave` 族、VMX 全族、`rdfsbase`/`wrfsbase`、`clflushopt`/`clwb`、`prefetchw`/`prefetchwt1`、`icebp`/`int1`、`clac`/`stac` —— **已补**（TC-046）；`fxsave`/`fxrstor`/`fxsave64`/`fxrstor64`、`ldmxcsr`/`stmxcsr`、x87 环境/状态块六条、`fcmov*` 八条 —— **已补**（TC-047） | 收口 |
| BMI1/ADX | **BMI1 几乎整族缺失**：`andn`、`bextr`、`blsi`、`blsmsk`、`blsr`（只有 `tzcnt`）；另有 `adcx`、`adox`。BMI2 反而齐全 | 优化代码 |
| 3DNow! | ~~24 条算术 + `femms` + `prefetch`~~ **已补**（TC-049）：`0F 0F /r` + 后缀 imm8 是新编码种类 | 收口（清点归零） |
| AVX-512 | ~~`vpbroadcastb/w`~~、~~`vpcompressd`/`vpexpandd`~~、~~`vp2intersect*`~~、~~`vpmadd52*`~~、~~`vmulti…`~~ **已补**（TC-048，24 条，含 `vreduce*`/`vrndscale*`/`vgetexp*`/`vscalef*` 的标量与打包形式）；~~`vpclmulqdq` 的 EVEX 形式~~（512 位 TC-135、128/256 位 TC-257）、~~`vgf2p8affineqb`（GFNI）~~ 均已补 | 收口 |
| gather | 只接受 2 操作数（`vgatherdps xmm, vsibx`），NASM 是 3 操作数（目的、VSIB 内存、掩码） | 现有数据行与 NASM 源不兼容，需设计判断 |

已修的别名：`movsxd`、`pushfq`/`popfq`、`st0`–`st7`（原先只认 `st(N)`）。x87 名字现在由 `x87_name_index()` 统一收 `st`/`st(N)`/`st0`–`st7` 三种写法。

数量级判断：这些不是「AVX-512 边角」，而是 2005–2020 年间最常用的几十条。按三层模型，绝大多数是**第①层纯数据改动**（改 `insns.dat` + 重生成），成本低、收益直接，但每条都要与 NASM 逐字节对拍。

### 2.4 伪指令与语法（既定设计，不做改动）

| 特性 | NASM | Tatum | 说明 |
| --- | --- | --- | --- |
| `incbin` | 有 | 无 | 嵌二进制固件/字库，无替代（只能靠预处理器） |
| `times` | 有 | 无 | `resb`/`#repeat` 可替代，但移植要改代码 |
| `equ` | 有 | 无（`#const`） | 明确的设计选择，但 NASM 代码全要改 |
| `dq 1.5` | 有 | 报错（要 `double`） | 小摩擦 |
| `dw "hi"` | 有 | 报错（字符串只允许 `db`） | 小摩擦 |
| `mov [eax], 1` | 默认 byte，**不警告** | 报错 | Tatum 更安全；依赖默认值的 NASM 代码会编不过 |

这些是**语言设计**差异，按 [`../syntax-v0.1.md`](../syntax-v0.1.md) 执行，不因为「NASM 能编」而改。

### 2.5 诊断与交互

- **领先项**：`file:line:col` 全覆盖、`operand N of 'x' must be ...` 级别的文案、宏展开回溯链。这块领先 NASM 一档，应保持。
- **warning 分级已补**（TC-137 / ADR-0100）：`-Werror`/`-w+error` 全部提升，`-Werror=<码或前缀>` 按规格提升，`-Wno-<码或前缀>` 等于 `--suppress`；非法规格报 `CL023`。有意偏离：规格只用 Tatum 的 11 个两位前缀或五位码，不照搬 NASM 的 `user`/`pp-*` 语义类；纯 enable（`-WPP072`）明确拒收，因为 Tatum 没有默认 off 的 warning。配置键与 `--disasm` 出口不在范围。
- **`-g` 调试信息**：ELF32/ELF64 的 DWARF 3（TC-136 / ADR-0099）、Mach-O 32/64 的 DWARF 2（TC-138）、win32/win64 的 CodeView 8（TC-139）均已补齐，语义对拍与 NASM 3.02 一致；有意偏离：producer/绝对路径不同、逐字节不可比；局部变量/类型 DIE 与 `.debug_frame` 未实现。本机无 gdb / llvm-pdbutil，消费者端到端验证仍待补。
- `--help` 首行仍写「macro preprocessor for assembly」，与汇编器定位不符。

## 3. 架构

### 3.1 首匹配模型的天花板（结构性，已部分缓解）

`enc_insn_db()` 按 `insns.dat` 行序遍历，第一条全匹配即发射。优点是零歧义、可解释；代价是**任何「按值/按上下文择优」的优化都无处安放**。

已用两条路径缓解，都**没有推翻首匹配**：

1. **行序表达值域秩**：窄值域的形式必须声明在前（生成器用 `IMM_RANK` 校验）。`mov r64, imm32` 的三选一、`add r64, imm8` 的 `83` 先于 `81` 都是这一条。
2. **新增立即数码**：`idz` 把「4 字节 + 零扩展 + 不发 REX.W」压成一个码，一个码固定三件事，不必给编码串加旗标。

仍然表达不了的：`-O0/-O1/-Ox` 这类**全局优化级别**。真要引入，才需要考虑通用择优层（并解决「试编失败 vs 真写错」的诊断区分）。

### 3.2 三趟重复解析：松弛轮与第一趟可以合并（未做，收益最高）

当前流程：

```
relax_step × N   ← 每轮一次完整的「第一趟」（重建符号表、重新解析全部操作数）
pass 1           ← 再来一次
pass 2           ← 再来一次
```

实测代价：无分支文件（20 万行 `mov rax, rbx`）默认 0.475s、`--branch-relax none` 0.374s → **21% 的时间花在一个什么都不会改变的松弛轮上**。

而且 `changed == false` 退出时，**最后一轮的布局与符号表恰好等于 pass 1 会算出的结果**（`a.syms`、`sec.size`、`branch_near` 都已就位），可以直接复用，省掉一次完整 pass。收益 −15%～−21%，零语义风险，但要把 relax 轮的 `Asm` 提升为最终布局：listing 记录、`asm_validate_decls`、global 应用、pass 2 的尺寸重置四处语义都要重新确认——ADR-0033 D4 因此判定单独立卡。

### 3.3 常数开销（部分已降，其余仍可做）

- `dispatch_insn()` 先 `string_lookup(mn)`（20 条 `strcasecmp` 线性扫，每条语句都跑），然后 `insn_db_lookup()` 二分，表里没有的再走 14 条 `strcasecmp` 的 if 链。建议：字符串指令表排序 + 二分、手写链改静态表 + 二分。零风险，预计 3–5%。
- `merge_local_refs()` 在**每条语句**上 `malloc` 一份操作数记号副本并逐字符 `strcpy`，即使其中没有任何局部标签引用。无 `.` 记号时直接返回原切片即可。
- `is_punct()` 可用 `text[0]`/`text[1]` 快判，避免 `strcmp` 调用（每语句 5–10 次）。
- 助记符单条缓存（`last_mn` → `InsnDef*`）：真实代码同助记符连续出现很常见。

已降的：`reg_lookup` 生成期排序索引 + 二分（ADR-0029）；三处按名查表（ADR-0033）；清单 xref 去重（ADR-0034）。

### 3.4 没有错误恢复框架

见 §2.1 末段。需要「失败但有长度」贯穿 parse/emit/data/labels，建议单独立项。

### 3.5 ELF64 节对齐（已修）

```
section .data + dq 0    → sh_addralign 由 1 改为 ≥8
section .text + nop     → sh_addralign 由 1 改为 ≥16
```

修法：`asm_data`/`asm_float_data` 按元素宽度抬 `max_align`，`sec_default_attrs` 给每节的默认下限，最终 `sh_addralign = max(attr_align, max_align)`（TC-032）。

后果说明：修前 `.data` 可能被链接器放到任意地址，`movdqa`/`vmovdqa` 这类**要求对齐的访存会直接 #GP**。

### 3.6 双前端的重复实现（长期成本）

`preproc`（`preproc.c` + `lexer.c` + `macro.c` + `expr.c`）与 `lang`（`lang_*` 一族）各自实现了一套词法、宏系统、表达式求值。`expr.c` 与 `lang_eval.c` 的运算符语义必须手工保持同步。

建议写成硬约束：`%` 前端定位为**兼容层**——只做文本级宏展开，明确不再扩展；所有新能力只进 `lang`。当前 roadmap 事实上就是这个态势，但没写成规则。

### 3.7 库化 API 的短板

`tatum.h` 只有 `tatum_run_file/stream`（文件进、文件出），没有：

- 内存进 / 内存出（`tatum_assemble(src, len, ...)`）——嵌入 IDE、编辑器插件、WebAssembly 版都卡在这；
- 结构化诊断（只有 sink 回调，错误不可检索）；
- `TatumOptions` 无 `abi_version`，二进制兼容无从判断；
- 无「只解析不出码」的接口（语法检查/格式化需要）。

### 3.8 生成物与编译期耦合

`lang_insn_tables.h` 是 C 静态数组，好处是可校验、可 diff；代价是改一个数据行要重编整个 `lang_asm.c`。若形式数破万，可考虑紧凑 SoA + 字符串池把每形式降到 ~16 字节，改善首匹配循环的 cache line 数。当前不是瓶颈（形式 ~2300）。

## 4. 性能实测

### 4.1 横向对比（2026-11-19，Release）

| 场景 | Tatum | NASM 3.02 | 比值 |
| --- | --- | --- | --- |
| 200k 行 `int`（汇编） | **0.585s** | 1.290s | 0.45× |
| 200k 行 `vec`（AVX/SSE） | **0.613s** | 1.390s | 0.44× |
| 150k 行宏密集（预处理器 vs `-E`） | 0.411s | 0.351s | 1.17× |
| 峰值内存 200k 行（TC-038 前） | **156 MB** | 13 MB | 12× |
| 峰值内存 200k 行（TC-038 后） | **128 MB** | 13 MB | 9.8× |
| 峰值内存 800k 行（TC-038 前） | **597 MB** | 23 MB | 26× |
| 产物大小 200k `int` | 600000 B → **587500 B** | 587500 B | 持平（修前 +2.1%） |

**结论**：速度优势真实（约 2.2×），但**内存是数量级的劣势**，且随规模放大。

内存去向（分阶段采样，80 万行）：

```
只词法(--dump-tokens)      270 MB
前端全流程(--emit-asm)     587 MB   ← +317MB：AST + IR 记号副本
完整汇编                   595 MB   ← 汇编趟只多 8MB（节字节很省）
```

根因清楚：`push_tok()` 每个记号 `str_dup` 一次，`lang_tokvec_free` 逐个 free；IR 又把执行结果**再复制一份**（`tb_push_clone`）。3.7M 个记号 × (24B 结构 + 16B malloc 头 + 文本) ≈ 200MB/份，两份就是 400MB+。

**已实施（TC-038 / ADR-0037）**：记号文本驻留 + arena 落地后，200k 行 `--emit-asm` **156 → 128.1 MB**、完整汇编 **159 → 130.9 MB**、`--dump-tokens` **87 → 69.4 MB**（各 −18%～−20%）；耗时顺带降到 0.382s → **0.262s**（无分支语料）。估的「597MB → 120–180MB」在 200k 尺度的对应区间内，没有偏离。

**剩下的地板与文本无关**：200k 行 131 MB 里 83 MB 是**三份 `LangTok`**（词法向量、AST 原始记号、IR 记号）各 ≈28 MB，再叠 `LangTokVec` 的倍增容量（115 万记号 ⇒ 容量 210 万槽 ≈ 50 MB）。要再降只有两条路——节点/记号数组的 arena，或 IR 直接别名 AST 的记号切片（未展开的语句零复制）。两者都动结构生命周期，登记在 `../plan/roadmap.md` §12 的 P14。

### 4.2 二次复杂度路径（四条已修，一条未修）

| 路径 | 修前实测 | 修后实测 | 锚点 |
| --- | --- | --- | --- |
| symtab 桶数固定 1024 | 16 万标签 0.862s | **0.473s**（−45%） | ADR-0033 D1 |
| `global` 应用线性扫符号序 | 16k 符号 + 16k global 0.640s | **0.408s**（−36%） | ADR-0033 D2 |
| 重定位符号下标线性扫全表 | 8k 重定位 0.119s | **0.063s**（−47%） | ADR-0033 D3 |
| `--list` 的 xref 去重 | 5 万引用 0.414s → 10 万 **11.128s**（规模 ×2 → 时间 ×3.9） | 10 万引用 **0.689s**（xref 开销 10.658s → 0.212s，−98%） | ADR-0034 |
| `#const` 作用域线性查找 | 8k 常量 0.245s（≈15µs/行，基线 3µs） | **0.029s**（16k 0.713s → 0.042s，−94%） | ADR-0035 |
| 松弛轮重跑第一趟 | 20 万行 0.498s / 0.470s | **0.382s / 0.361s**（−23%，贴 `--branch-relax none` 下限） | ADR-0036 |

三条经验值得复用：

1. **「排序 + 二分/分组」是本仓的统一套路**（`reg_lookup`、`name_idx_*`、xref 聚合），不必另起哈希；只有**在线去重**（插入时就要求唯一）才用开放寻址表。
2. **性能数字必须自己前后各测一遍**：把源码 stash 掉重建再测，别引用旧报告。
3. **产物零变化是最好的验收**：三批改动没有改任何一条 golden 或单测期望，全量 ctest 双配置通过即为证据。

### 4.3 每条语句的固定开销

> 本节数字是 TC-037/TC-038 之前的基线（0.585s），留作拆解参考；两批之后同一语料已降到 0.262s，比例结构未再重测。

20 万行 0.585s ≈ 2.9µs/行。用开关拆解（`--emit-asm` 含文本渲染，所以「前端」一项略高估）：前端 ≤0.22s（约 35%）、汇编两趟 ≥0.235s（约 40%）、松弛轮 0.13s（22%）。

每语句每趟的重复工作：`merge_local_refs` 复制全部记号、`split_operands` 分配切片数组、`parse_operand` 为每个操作数建表达式 AST、`lang_expr_free` 再逐个释放。**同一语句被解析 3–4 次**，每次都重新 `malloc`/`free` 一遍 AST。

中期方向：把解析出的操作数缓存在 IR 旁挂表里，两趟复用，只在 `$`/符号求值上重算；配合 arena 分配器。与 §4.1 的记号驻留是同一批工作。

## 5. 剩余项的推进顺序

| 批次 | 内容 | 收益 | 风险 |
| --- | --- | --- | --- |
| **T3** | 多错误恢复 + `--max-errors` | 日常效率（交互成本 ×N） | 中（跨 parse/emit/data 的长度估计） |
| **T4′** | 合并松弛轮与第一趟 | −15%～−21% 时间 | 低（局部复用）但语义面广，需先补设计文档 |
| **T4″** | `#const` 作用域改小型开放寻址表 | 大常量集 −80% | 低（`lang_exec.c` 局部） |
| **T5** | 记号驻留 + arena | 内存 −3～4×，词法 −20%～−30% | 中（改动面广，需全量回归） |
| **T6′** | 通用长度择优层（若引入 `-O`） | 产物再降 | 中-高（诊断不得回退） |
| **T7** | 指令覆盖补口 | 真实代码可编 | 低（纯数据，逐条对拍） |
| **T8** | `-g` 调试信息（ELF DWARF3 / Mach-O DWARF2 / win CodeView8，TC-136/138/139）、`-w/-Werror`（TC-137） | 可调试 + 可控噪声 | 已收口；消费者端到端验证待补 |

前置动作（按 `process/change-control.md`）：T3/T4′/T5/T6′/T8 属黄区，需先写 ADR + TC 卡；T7 是纯数据改动，仍要卡但可合并成一张「数据补口」卡。

### 5.1 仍待决策的判断题

1. **gather 的 3 操作数形式**：现有数据行是 2 操作数，NASM 是 3 操作数。是**修数据**（改语法，破坏既有用例）还是**加别名**（两套都收，引入歧义）？
2. **是否引入 `-O` 概念**：只做「等长之内取最短」（无级别），还是照 NASM 分 `-O0/-O1/-Ox`？前者成本低得多，且与「可解释」的定位一致。
3. **`%` 前端是否冻结**：建议写成硬约束（§3.6），但会影响既有 NASM 兼容代码。
4. **T3 的长度估计粒度**：出错语句按「最大可能长度」还是「0 字节」推进 `sec.size`？前者不产生连锁伪错误，但会让地址列与最终产物不一致。

已决策的两条，作为结论记在这里：`mov r64, imm64` 走「给 `mov` 加 `B8+io`」（与 `movabs` 等价，ADR-0031 D1）；单引号多字节**改成字符串语义**（ADR-0031 D5），并用 `NOT_NAMES` 让文档门禁知道 `db/dw/dd/dq/float/double` 不是 CPU 名。

## 6. 复现方法

```bash
export PATH="/c/Program Files/Microsoft Visual Studio/18/Enterprise/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin:$PATH"
unset http_proxy https_proxy HTTPS_PROXY HTTP_PROXY PYTHONPATH
cmake --build temp/build-rel --config Release
```

- **端到端耗时**：`python tools/bench/bench_assemble.py --exe
  temp/build-rel/bin/Release/tatum.exe --lines 200000 --profile int`（`int`/`vec`
  两种画像，预热后多次取最小值；判据见 ADR-0029 §4，不入 CTest）。
- **逐指令字节对拍**：`tests/compare_nasm/nasm_diff.py`（CTest `nasm_diff_8086`）与 `tests/compare_nasm/iced_check.py`；单条指令的临时探针**每例独立目录**，否则旧输出文件会把「报错」误读成「静默错码」。
- **清单 xref 的规模曲线**：语料是 `L_i: nop` + `jmp L_i`，各 N 组——引用能就地解析、全部进 `asm_note_ref`，是去重路径的最坏情况；对照组是同一语料不开 `-l`。本报告的 5 万/10 万两档即由此生成，脚本是一次性的，未入库。
- **内存**：`tasklist` 30ms 轮询取峰值，分 `--dump-tokens` / `--emit-asm` / 完整汇编三档采样。
- **判责**：字节差异一律用 iced-x86 回读，解释器是唯一装了 `iced-x86` 的那个 Python 3.15；NASM 3.02 只作基线，不作标准。

## 7. 本次确认的 NASM 自身缺陷（不要照抄）

| 写法 | NASM 3.02 | 判据结论 |
| --- | --- | --- |
| `crc32 rax, byte [rbx]` | 漏 `REX.W`（`F2 0F 38 F0`，iced 回读成 `crc32 eax, …`） | **Tatum 正确**（`F2 48 0F 38 F0`） |
| `and rax, 0xFFFFFFFF` | 发 `48 83 E0 FF`（值错字节，只告警） | **Tatum 报错**（不静默出值错字节） |
| `add rax, 0xFFFFFFFF` | 发 `48 83 C0 FF`（同上） | 同上 |
| `smsw`（16 位）、描述符族的 64 位形式 | 漏 `0x66` / `REX.W` | Tatum 正确（BUG-015） |
| `[rax*2]` | 用 base/index 技巧编成 `[rax+rax]`，更短 | 语义等价，属优化（TC-033 已跟上） |
| `xchg eax, eax` | `87 C0` | Tatum 发 `90`（NOP），等价且更短 |
| `vgetexpss xmm0, xmm1`（旧的两操作数写法） | **拒收**（`invalid combination of opcode and operands`） | **Tatum 同样拒收**：SDM/NASM 都是三操作数 NDS，旧两操作数口径（vvvv=0）会静默算错源寄存器，已由 ADR-0192 修正；三操作数写法与 NASM 逐字节相同（`62 F2 75 08 43 C2`），`vgetexpsd` 同 |
| `vreducess xmm3, xmm4, 3`（目的兼中位的简写） | 接受，vvvv=目的（`62 F3 65 08 57 DC 03`） | **Tatum 已对齐**（ADR-0193）：旧行把 vvvv 固定为 0（`62 F3 7D …`），目的非 `xmm0` 时静默换源；现按三操作数 NDS 保留简写，展开后 vvvv=目的，字节与 NASM 相同；`vrndscaless/sd` 与 FP16 两条同 |
| `vreducess xmm0, xmm1, 1`（旧的三操作数写法） | **拒收**（SDM/NASM 要四个操作数） | **Tatum 同样拒收**（`AS081`，expects 4 operands），已由 ADR-0193 修正 |
| `vgetmantss xmm0, xmm1, 3`（省略中位简写） | **拒收**（`invalid combination of opcode and operands`） | **Tatum 同样拒收**（ADR-0193 给标量 `vgetmant*`/`vgetexpsh` 标 `NOOPT`）；四操作数写法与 NASM 逐字节相同 |
| `sysretq` | 不认（当孤儿标签，0 字节 + `label-orphan` 警告） | 不是判据：Tatum 的助记符名按 SDM 收窄（SYSRET 只有 `sysret`），与 NASM 认不认无关 |
| `pmulhrw mm1, mm2`（3DNow! `0F 0F /r B7`） | **不认这个写法**（`instruction expected`）——3.x 只留 AMD 的 `pmulhrwa`，字节同为 `0F 0F CA B7` | **Tatum 登记**（`0F 0F CA B7`）：3DNow! 不在 SDM 里，权威是 AMD APM Vol 3（`pmulhrw`）；字节基线与 NASM 的 `pmulhrwa` 逐字节一致（2026-11-20 复核，见 §7.1） |
| `cpu athlon`（NASM 的 `cpu` 指令） | 不认这个型号名（`unknown CPU type or flag`） | 与本实现无关（两边 cpu 名词表本就不同） |

判据始终是「与 SDM 一致 + 解码能还原源码写法」，不是「NASM 怎么写」。

### 7.1 `pmulhrw` 的第二份字节基线（2026-11-20 补）

TC-049 收口时 `pmulhrw` 只有 iced-x86 回读这一道，缺口记为「缺第二基线」。复核发现不是没有基线，而是**基线用了另一个助记符**：NASM 3.x 把 3DNow! 的 `0F 0F /r B7` 登记为 `pmulhrwa`（AMD 版），删掉了 `pmulhrw` 这个名字——所以「NASM 不认 `pmulhrw`」是命名差异，不是编码缺失。实测：

```
; NASM 3.02
pmulhrwa mm1, mm2   →  0F 0F CA B7
pmulhrwa mm3, [eax] →  0F 0F 18 B7
; tatum
pmulhrw  mm1, mm2   →  0F 0F CA B7
pmulhrw  mm3, [eax] →  0F 0F 18 B7
```

两条（寄存器形式与内存形式）逐字节一致，`ndisasm 3.02` 反读同一字节也给出 `pmulhrwa mm1, mm2`。**助记符名仍取 `pmulhrw`**（AMD APM Vol 3 的写法，与 iced-x86 一致，ADR-0043 D6），NASM 的 `a` 后缀只作字节基线。至此 T7 的「`pmulhrw` 缺第二基线」一项**关闭**。

