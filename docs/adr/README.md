---
title: 架构决策记录（ADR）索引与规则
doc_id: ADR-INDEX
version: 1.46
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# 架构决策记录（ADR）

ADR 记录**为什么这样设计**，而不是「设计了什么」。设计内容在
`design-insn-tables.md`、`05-high-level-design.md`、`syntax-v0.1.md`；
规则在 `../AGENTS.md`。ADR 只负责决策与理由。

## 1. 何时必须新开 ADR

按 `../process/change-control.md` 的分级，**L2 / L3 变更一律需要 ADR**。
本项目的具体触发条件：

- 语言可见行为变化：`syntax-v0.1.md` 中的规范性条款、语法或语义调整，
  新增/删除助记符的**语义**（纯数据补行不算）。
- 公共契约变化：`include/tatum/tatum.h` 的 API、诊断格式
  （`file:line:col: error|warning|note:`）、CLI 选项、stdout/stderr 分工、
  退出码语义。
- 指令表三层边界变化：新增编码种类（需要改 `lang_asm.c`）、
  类型词语义调整、寄存器类扩展机制变化。
- 生成物契约变化：新增生成物、改变生成器与检查脚本的对应关系、
  允许手改生成物。
- 验证与门禁策略变化：验证矩阵（`../testing.md` §1.1）、跳过语义
  （如 Node 缺失 → SKIP 77）、外部核对工具引入或版本要求。
- 构建与跨平台策略变化：构建系统、编译器选项基线、平台抽象层边界、
  换行/编码策略。
- 引入新的**运行时**依赖（测试期/生成期工具不算，但必须在
  `testing.md` 登记版本与缺失时的跳过语义）。

**不需要 ADR**：修 bug、第一层纯数据补行（只改 `insns.dat`）、
补测试、文档措辞、不改变契约的内部重构（L0/L1）。

> 判断不清时开 ADR。写一份被否决的 ADR 几乎没有成本；漏记一个决策
> 造成的漂移很难回收。

## 2. 状态机

```
Proposed ──▶ Accepted ──▶ Superseded（由新 ADR 明确指向）
    │              └────▶ Deprecated（不再适用，但无替代）
    └──────▶ Rejected（记录否决理由，编号不回收）
```

- 只有 `Accepted` 的 ADR 具有约束力。
- `Superseded` / `Deprecated` 的 ADR **不删除**，正文顶部必须写明替代者。
- 编号四位递增、全局唯一、**永不复用**；被否决的提案也保留编号。
- 修改 `Accepted` ADR 的实质内容应新开 ADR 并把旧的标为 `Superseded`，
  而不是原地改写。

## 3. 索引

| 编号 | 标题 | 状态 | 影响范围 |
| --- | --- | --- | --- |
| ADR-0001 | 指令表采用三层数据驱动边界 | Accepted | 指令表 / 编码器 / 生成器 |
| ADR-0002 | 指令匹配采用首匹配，用数据行序表达优先级 | Accepted | 编码器 / `insns.dat` |
| ADR-0003 | 生成物必须由生成器产出且逐字节一致 | Accepted | 生成器 / 测试 / 提交 |
| ADR-0004 | 宏实参按 depth/brace 规则分解，在语法层之前完成 | Accepted | 预处理器 / 宏系统 |
| ADR-0005 | 纯文档改动免于重跑构建，仅跑文档检查 | Accepted | 验证矩阵 / 流程 |
| ADR-0006 | 预处理器与汇编器共用一个可执行程序、两个前端 | Accepted | CLI / 架构 |
| ADR-0007 | 契约瘦身以章节编号不变为前提 | Superseded | 文档 / 流程 |
| ADR-0008 | AGENTS.md 改为契约摘要形态，并引入任务卡门禁 | Accepted | 文档 / 流程 / 任务卡 |
| ADR-0009 | 16 位段超越与远指针的语法与编码边界 | Accepted | 语言行为 / 编码器 / 指令表 |
| ADR-0010 | 8086 目标的编码正确性：能力边界与隐式 1 形式 | Accepted | 语言行为 / 编码器 / 指令表 / CPU 表 |
| ADR-0011 | 描述符类指令的 16 位操作数必须发射 `0x66` | Accepted | 语言行为 / 编码器 |
| ADR-0012 | 8086 目标的功能全集：短编码、0F 门控与长条件分支展开 | Accepted | 语言行为 / 编码器 / 指令表 / 验证矩阵 |
| ADR-0013 | 隐含内存访问指令的段前缀词（`cs xlatb` / `cs movsb`） | Accepted | 语言行为 / 编码器 |
| ADR-0014 | `FIXED` 规格补「非 64 位」模式限定（`n64`） | Accepted | 指令表 / 生成器 / 编码器 / 语言行为 |
| ADR-0015 | 标签名不得是「操作数位置被优先吃掉」的名字（寄存器 / 宽度词） | Accepted | 语言行为 / 汇编器 |
| ADR-0016 | `moffs` 绝对地址接受符号偏移（修订 ADR-0012 D5） | Accepted | 汇编器 / 编码器 |
| ADR-0017 | `fs`/`gs` 段寄存器与「寄存器级 CPU 层级」 | Accepted | 寄存器表 / 生成器 / 编码器 / 语言行为 |
| ADR-0018 | `mov` 与段寄存器（`8C`/`8E`）的操作数宽度语义 | Accepted | 指令表 / 生成器 / 语言行为 |
| ADR-0019 | `enter` 指令的双立即数形式（`imm16` + `imm8`） | Accepted | 指令表 / 生成器 / 编码器 |
| ADR-0020 | 80386 指令集补完（阶段一：32 位操作数尺寸） | Accepted | 指令表 / 生成器 / 编码器 / 语言行为 |
| ADR-0021 | 80386 指令集补完（阶段二：386 新增指令） | Accepted | 指令表 / 生成器 / 编码器 / 语言行为 |
| ADR-0022 | 80386 指令集补完（阶段三：控制/调试/测试寄存器） | Accepted | 寄存器表 / 生成器 / 编码器 / 语言行为 |
| ADR-0023 | 80386 指令集补完（阶段四：32 位地址） | Accepted | 编码器 / 语言行为 / 前缀组 |
| ADR-0024 | 80386 指令集补完（阶段五：`bits 32`） | Accepted | 编码器 / 生成器 / 指令表 / 语言行为 |
| ADR-0025 | 短形式与立即数宽度择优 | Accepted | 编码器 / 指令表 / 语言行为 |
| ADR-0026 | 80286 系统指令族：LAR/LSL/ARPL（其余 13 条已在手写路径） | Accepted | 指令表 / 生成器 / 编码器 / 语言行为 |
| ADR-0027 | 远指针的符号求值（bin 收符号、段侧拒绝、不做重定位） | Accepted | 语言行为 / 编码器 / 文档 |
| ADR-0028 | 清单的符号表与交叉引用附录 | Accepted | 清单输出 / 测试 / 文档 |
| ADR-0029 | 性能：寄存器查找改为生成期排序索引 + 二分 | Accepted | CPU 表生成器 / 汇编器 / 工具链 |
| ADR-0030 | 既有编码/清单小问题清理（xchg 短形式、les 显式宽度、清单 seg:off） | Accepted | 指令表 / 汇编器 / 清单输出 |
| ADR-0031 | 正确性补口（imm64、rax 累加器、别名、64 位段超越、ELF 对齐、字符常量） | Accepted | 指令表 / 汇编器 / 对象文件 / 词法语义 |
| ADR-0032 | 编码长度择优（mov imm32 零扩展短形式、`[reg*s]` 地址压缩） | Accepted | 指令表 / 汇编器 |
| ADR-0033 | 按名查表的规模化（符号表扩容、global 与重定位的排序二分） | Accepted | 汇编器 / 符号表 |
| ADR-0034 | 清单交叉引用的规模化（(名字,行) 哈希集 + 排序分组） | Accepted | 汇编器 / 清单 |
| ADR-0035 | `#const` 作用域查找的规模化（小作用域线性、大作用域哈希） | Accepted | 前端 / 作用域 |
| ADR-0036 | 末轮松弛结果复用为第一趟（省掉一次重复的第一趟） | Accepted | 汇编器 / 趟结构 |
| ADR-0037 | 前端文本驻留池：记号/AST/IR 文本改为借用，`merge_local_refs` 降级为指针复制 | Accepted | 前端 / 文本所有权 |
| ADR-0038 | 记号数组改为切片别名：AST 别名词法向量、IR 别名 AST，用 `owned` 表达数组归属 | Accepted | 前端 / 内存布局 |
| ADR-0039 | 多错误恢复：层内继续、层间不级联，并引入 `--max-errors` | Accepted | 诊断 / 前端 |
| ADR-0040 | 真实语料对齐：接受 `.nolist` 修饰，单行宏重定义与 `%undef` 未定义改为静默 | Accepted | 预处理 / NASM 兼容 |
| ADR-0041 | 16/32 位模式的寄存器可用性校验收到 `emit_insn_form` 唯一入口，不再静默错码 | Accepted | 汇编 / 诊断 |
| ADR-0042 | `vmovq` 的内存形式改用 `WIG` 编码（拆开 GPR 与内存源的数据行），与 NASM 逐字节一致 | Accepted | 指令表 / 编码长度 |
| ADR-0043 | 3DNow! 采用「`0F 0F /r` + 后缀 imm8」的独立编码种类（`kind=10`） | Accepted | 指令表 / 生成器 / 编码器 |
| ADR-0044 | `prefetchw` / `prefetchwt1` 改用各自的特征位，不再挂在 `sse` 上（新增 `knl` 型号行） | Accepted | `cpus.dat` / 能力门控 |
| ADR-0045 | 新增 `-f win64`（COFF AMD64）目标文件输出；格式名取 `win64`、加数不重写、8/16 位重定位在发射期报错 | Accepted | `lang_obj` / `cli` / `lang_asm` 判据 |
| ADR-0046 | 新增符号 `type` 指令（`function`/`object`），映射到 ELF `STT_*` 与 COFF `Type`；独立指令而非 `global` 后缀 | Accepted | `lang_asm` / `lang_obj` 符号表 |
| ADR-0047 | 新增 `-f macho64`（Mach-O x86-64）目标文件输出；32 位绝对寻址在发射期报错、未知节名自动映射到 `__DATA`、节按 `align` 上抬、节内重定位按 `addr` 升序 | Accepted | `lang_obj` / `cli` / `lang_asm` |
| ADR-0048 | 新增 32 位目标文件输出 `-f elf32` / `-f win32` / `-f macho32`；位宽与格式强制绑定（缺省 bits 32）、`[sym]` 在 bits 32 改为绝对寻址、`dq sym` 在 32 位格式下发射期拒收、win32 拒 8/16 位重定位、macho32 允许 32 位绝对地址 | Accepted | `lang_obj` / `cli` / `lang_asm` |
| ADR-0049 | P13 语言侧对齐项定案：`%rotate`、`%00`、`%?` 与字符串宏指令在 lang 前端一律不纳入（`#for`/`#local` 已有等价机制，`%+` 与 `%imacro` 这两个前提在 lang 不存在）；preproc 前端不动 | Accepted | `syntax-v0.1` §10/§11 / 用户手册 §4.1 |
| ADR-0050 | `%assign` 遇到纯字符常量（单个 `TK_STRING` 记号）时保留原文、按 `MK_LAZY` 形态展开，不再折成十进制数值；`db ch` 因此写出字符常量的字节而不是触发值域错误（刻意偏离 NASM 的截断行为），参与运算时仍求值为整数 | Superseded（ADR-0051） | `preproc` 的 `MK_NUM` 分支 |
| ADR-0051 | `%assign` / `%iassign` 恢复纯数值语义（删除字符常量保留原文的例外）；折叠字符常量时在定义点发一条 warning 指向 `%define`；`db ch` 仍按 ADR-0031 D2 报值域错误，不引入截断 | Accepted | `preproc` 的 `MK_NUM` 分支 / `diag_warn` |
| ADR-0052 | 新增交互式汇编前端 `tatum-dbg`（DOS DEBUG 式 `A` 模式）：独立可执行目标不动 `tatum` 的 CLI 契约；逐行重汇编整个会话取新增语句字节（错误行回滚）；默认 `bits 16` + `org 0x100`；命令集 `A/D/O/B/W/Q/?`，`U` 只给 P12 未实现提示；逐语句字节由汇编器新增的 `LangAsmSpans` 导出而非解析清单文本；提示符只在终端输出、诊断位置映射到会话语句序号 | Accepted | `src/dbg.c` / `lang_asm` / `lang_run` / 构建目标 / `09-operations` §2 §4 |
| ADR-0053 | 反汇编器与汇编器**共享同一份 `tools/insns.dat`**：不另立解码表，按 (class, map, opc) 建候选索引、桶内保持表序，命中后按 `kind` 分派渲染；输出判据是「能被 Tatum 重新汇编出相同字节」（往返），源语言无法表达的编码（RIP 相对、`tatum` 产不出的 MOFFS-64）显式标注或退化成 `db`；两个出口 `tatum --disasm` 与 `tatum-dbg` 的 `U` 共用同一渲染函数 | Accepted | `src/lang_disasm.c` / `src/disasm_cmd.c` / `src/dbg.c` / `09-operations` §2 §4 |
| ADR-0054 | 匹配 / 选择 / 编码三层职责写死；**行序仍是唯一真相**（不改 ADR-0002），宽度自由形状（`push [rax]`、`mov [rax], es` 一类）改用**见证套件**取证——断言实际字节、并把「本该报错」的形状钉成反例；明确否决逐对裁决表（实测 632 → 379 对、误报为主）、运行期 `smsize` 求交（数据缺尺寸规格列）、数值评分与全局宽度秩；运行时旋钮只允许作 L1 过滤器；反汇编补 `strict` 以保往返；**宽度唯一时不强制标注**（D7，只借 MASM 的诊断分级、不借其拒收口径）；取证层级写死为**硬件实测 > 手册形式表 > 参考实现 > 解码器**（0.5 撤回「同一 iced 码 = 等价」；0.6 按 TC-069 落地 D7——34 个宽度唯一助记符放开、29 个真多解保持报错；0.7 按 TC-070 落地 D8——择优可及的长立即数标 `strict`，全量往返 12 → 5） | Proposed | `src/lang_disasm.c` / `tests/unit/` / `design-insn-tables.md` §3 / `insns.dat` 头注释 |

| ADR-0055 | 内存安全验证立项：`-DTATUM_SANITIZE=address` 的 ASan 构建（实测与静态 CRT `/MT` 可共存，运行时动态 DLL 目录由 CTest 注入 `PATH`，缺失时进程以 127 静默退出）+ CTest 变异 fuzz `fuzz_smoke`（确定性 PRNG、种子变异、只判「退出码 ∈ {0,1,2} / 无 sanitizer 报告 / 不超时」）；**D8（0.2 / TC-085）：覆盖面按出口算——每轮按约 1/3 概率走 `--disasm`，两条出口共用一份判据，确定性口径收紧为「同一 seed + 同一版脚本」**；UBSan 与 libFuzzer 因本机无 clang 明确不纳入，缺口仍登记 | Accepted | `CMakeLists.txt` / `tests/fuzz` / `tests/CMakeLists.txt` / `docs/testing.md` / `08-security-privacy` §2 / `09-operations` §2 |
| ADR-0056 | 诊断码 `<两字母阶段前缀><三位序号>`（`CL`/`IO`/`LX`/`PA`/`EX`/`PP`/`AS`/`SY`/`OB`/`DS`/`DB`），渲染 `error[CL005]:`；**码是必需契约**（TC-080 收紧：无码输出路径已删除、覆盖率是硬门禁、`too many errors` 归 `CL016`）；分级上升为公共常量 `TATUM_DIAG_*`；`TatumDiagSink` 增加 `code` 参数（破坏 ABI，0.x 接受）；CLI 43 处裸 `fprintf` 收进诊断系统，配置错误去掉 `tatum: ` 前缀；码表单一数据源 `src/diag_codes.def` + 生成 `docs/diagnostics.md` + `diag_codes_check` 门禁 | Accepted | `include/tatum/tatum.h` / `src/diag.c` / `src/cli.c` / `src/diag_codes.def` / `tests/gen_diag_codes.py` |
| ADR-0057 | 按码抑制诊断：`--suppress <码或前缀>`、`TATUM_SUPPRESS` 环境变量、配置项 `suppress` 三来源取并集；`error` **不可抑制**（指定即 `CL017` 退 2），抑制是原地丢弃（不输出、不计数），生效表在 `--show-config actual` 回显；C 侧码级别表由 `.def` 生成为 `src/diag_codes_table.h`，`diag_codes_check` 增加第 6 条校验；`tatum-dbg` 首版不覆盖 | Accepted | `src/diag.c` / `src/diag_suppress.h` / `src/config.c` / `src/cli.c` / `tests/gen_diag_codes.py` |
| ADR-0058 | 反汇编与交互前端长出自己的诊断：`LangDisasmInsn` 加 `reason`（`UNKNOWN`/`TRUNCATED`/`PREFIX_ONLY`/`UNENCODABLE`）而上报仍在出口层，引擎「永不失败」契约不变；`DS001`–`DS004` 四类分开 + `DS005` 汇总，坐标是**文件 + 字节偏移**（`s.bin:+0x1:`，由 `disasm_sink` 渲染，不改 `TatumDiagSink`）；默认开、按类只报首条、末尾一行汇总（被抑制的类不计数）；`--disasm` **开始读配置文件**（推翻「不读配置」的既有契约），三来源抑制与批处理对齐，配置非法即 `CL012`/`CL013` 退 2；`tatum-dbg` 的 21 处工具级消息打 `DB001`–`DB008`，形态 `tatum-dbg: error[DBxxx]:`，退出码不由诊断驱动；`U` 首版不发 DS；门禁增加第 7 条——裸 stderr 只允许出现在 `*_sink` 函数体内（ADR-0056 D2 的承诺由此可校验） | Accepted | `src/lang_disasm.h` / `src/lang_disasm.c` / `src/disasm_cmd.c` / `src/dbg.c` / `src/cli.c` / `tests/gen_diag_codes.py` / `design-disassembler.md` §8 |
| ADR-0059 | 复审 ADR-0057 §6 的两个触发条件：①**按文件抑制维持不做**——Tatum 一次只编一个输入文件，抑制表本来就是单文件作用域，再加路径 glob 只会引入「相对谁/大小写/`-` 怎么算」一类新 bug；②`--show-suppressed` 落地为**末尾一条统计 note**（`CL020`）：`tatum: note[CL020]: suppressed 15 diagnostics: AS014 x3, PP072 x12`，被抑制的诊断仍**完全丢弃**（不推翻 D4），计数按**命中的码**而不按用户写的规格、顺序为首次命中、上限 32 个不同码 + 溢出标记；汇总行**绕过抑制表**直接走 sink（否则 `--suppress CL` 会把自查关掉）；只做 CLI 开关，不进配置与环境变量；退出码不变 | Accepted | `src/diag.c` / `src/diag.h` / `src/preproc.c` / `src/cli.c` / `src/disasm_cmd.c` / `src/opts.h` |
| ADR-0060 | 清单追加第四节 `; stats (N sections)`：`name` + **`size`（字节）** + `stmts`/`insns`/`data`（三列都是「条」，不混单位）；`stmts` 是**展开后**的语句数，与清单逐行对应，差值即布局类语句（`section`/`org`/`align`/`global`/`extern`/`type`/`res*`/标签行）；**「指令/数据」在分派点标注**（`LstRec` 加类别），不在渲染期比伪指令名；`nobits` 段与空段**照列**（`size` 有值、两条为 0）；不加开关（沿用 ADR-0028 D1）；否决「字节恒等式 `bytes=insn+data+pad`」（`nobits` 段直接破）与「并进 `; section` 头行」（打断逐行对照）；顺带把清单哨兵断言从「第 N 行」改为**按节头定位** | Accepted | `src/lang_asm.c` / `tests/unit/test_lang_asm.c` / `tests/golden/` / `syntax-v0.1.md` §9.7 / `guide-user-manual.md` |
| ADR-0061 | 数据伪指令的显式截断构造：`db`/`dw`/`dd`/`dq` 的操作数可整体写成 `trunc(<expr>)`，按元素宽度取低位并**跳过 `AS023` 值域检查**（掩码由伪指令宽度决定，不用手写 `& 0xFF`）；三条句法——`trunc` 起首、配对的 `)` 必须是操作数末尾（**必须占满**，否则报错指向 `trunc(expr + n)`）、逐操作数独立；六条边界（`db trunc` 无括号仍按符号、参数个数、字符串、object 模式 reloc 报错，嵌套合法）；新码 `AS239` 一类三文案；`trunc` 是**操作数外壳**不是表达式函数（`AS013` 对其他 `ident(...)` 照旧拒绝）；与 `strict`（指令立即数编码宽度）不交叉；`trunc` 必须与 `& 0xFF` 同字节。否决前缀修饰词（`db trunc -1` 有歧义）、通用函数 `trunc(v,8)`、`--data-wrap`、`as byte`、借用 `strict` | Accepted | `src/lang_asm.c` / `src/diag_codes_table.h` / `tests/gen_diag_codes.py` / `syntax-v0.1.md` §9.7 / `tests/unit/test_lang_asm.c` |
| ADR-0062 | 清单交叉引用精确到列：`; xref` 的 `refs` 列从 `4, 7, 9` 改为 `4:13, 7:13, 9:13`（**`行:列`**，与诊断坐标同读法）；列号取**标识符记号的起始列**（1 起）；去重键从 `(名字,行)` 改为 `(名字,行,列)`——同行两处引用各记一条；分组排序与聚合排序都扩到列，ADR-0034 的「组内已升序」「次序确定」两条性质保持；`XrefSlot` 加 `col` 后仍在原有填充位内（24 B 不变），`XrefRec` 16→24 B（10 万引用 +800 KB）；**不加开关**（行号仍在前缀，旧读者按 `:` 截断）；否决保持只到行、`行,列` 逗号分隔（与列表分隔符冲突）、`行(列)`、拆两列 | Accepted | `src/lang_asm.c` / `tests/unit/test_lang_asm.c` / `tests/golden/expected/lang_listing.lst` / `syntax-v0.1.md` §9.7 / `guide-user-manual.md` |
| ADR-0063 | 清单标注宏展开来源：`%line` 追加可选第三字段（最内层宏名），`<行>` 仍取最外层调用点；`%line` 去重键加宏名（否则同一行两个宏第二段不发光标）；lang 侧把 `%line` 当**位置指令**消费（不产生语句、不进 `stmts`），顺带修掉 `--line-markers` 产物喂回 lang 报 `AS165` 的既有缺口；清单左列行号、表头 `(source …)`、宏体行尾 `; <- %名`；符号表与 xref 行号一并切到源坐标（宏体内引用只到行、不带列）；`.pp` 无标记时表头给提示、不推断；不加命令行开关。否决独立 `%origin` 标记（要配对清除）、旁文件映射（按 `.pp` 行号做键，管道与会话内编辑即错位）、只修行号不标宏名、合流单前端（留独立议题） | Accepted | `src/preproc.c` / `src/lang_asm.c` / `tests/golden/expected/line_markers*` / `syntax-v0.1.md` §9.7 / `keywords.md` |
| ADR-0064 | 清单的展开链与 `%rep` 迭代序号：`%line` 的尾随字段从「一个宏名」扩成**任意多个、由内向外**，`%rep` 帧写成 `"@<n>"`（`@` 不是标识符字符，与宏名不撞）；链深上限 **8**，超出写 `"..."`；去重键从 `(文件, 行, 宏名)` 扩成 `(文件, 行, 整条链)`（同一 `%rep` 两轮只差 `@n`）；lang 侧 `LangSrcMark` 换成 `chain`（池内驻留的显示串 `%m <- @2 <- %outer`）+ `in_macro` 位（顶层 `%rep` 的链只有 `@n`，列号必须保留）；清单行尾 `; <- <链>`；xref 改按**映射后的源位置**排序（宏内行 9 不再排在宏外行 5 之前，无列按列 0）。否决独立 `%trace` 配对标记、单字段拼 `m<-outer`、路径式 `outer/2/m`、只给最内层+深度计数、链放独立附录节、不设上限 | Accepted | `src/preproc.c` / `src/lang_ir.{c,h}` / `src/lang_exec.c` / `src/lang_asm.c` / `tests/golden/expected/rep_line_markers.asm` / `syntax-v0.1.md` §9.5.1 |
| ADR-0065 | 清单 xref 的访问分类：`refs` 从 `4:13` 扩成 `4:13 R`，四类 `R`/`W`/`RW`/`A`（`A` = 只取地址不访存：`lea` 的内存操作数、立即数里的符号、数据初值、分支/调用目标）；`W` 刻意排除「指令也读它」（那种是 `RW`）；分类数据源是**新增的 `tools/xref_access.dat`**，键为 `(助记符, 操作数个数)`（1244 组合，`insns.dat` 的操作数序即源序、目的在前，故不必逐形式；33 个助记符有多种操作数个数，用 `助记符:个数` 写），字母只描述**内存解释**；**覆盖率由生成器强制**（缺项/字母个数不符/可访存位置写 `-` 一律报错退出，`check_insn_tables` 兜「改表忘重生成」）；访问类**作为参数**贯穿 `asm_eval`/`asm_eval_refs`/`eval_write`/`eval_maybe_symbol`/`mem_analyze`（让编译器逐个点名，不用全局状态——防「漏设一处静默继承」）；`InsnForm` 加 `acc`（3 位 × 4 操作数）；xref 去重键扩成 `(行, 列, 访问)`（宏体两处不同类引用映射到同一调用点行时都保留）；**顺带修既有缺陷**：obj 格式的引用原先只记分支目标（`asm_eval_refs` 不记引用 + 第一趟符号短路），实测 `-f elf64` 下 `msg` 的 4 处全丢。否决抄 iced 的 `OpAccess`（未安装且是别人的观点）、按编码方向自动推导（`mov`/`add` 的 `/r` 相同）、省掉 `A`、只分「写/非写」、缺项默认 `W` 不加门禁、另起 `; access` 汇总节、逐形式写字母 | Accepted | `src/lang_asm.c` / `src/lang_insn_tables.h` / `tools/xref_access.dat` / `tools/gen_insn_tables.py` / `tests/unit/test_lang_asm.c` / `tests/golden/expected/lang_listing.lst` / `syntax-v0.1.md` §9.5.1 |
| ADR-0066 | 反汇编吞吐的判据与输出文本生成的改造：新增 **NFR-08**（只按 `tools/bench_disasm.py` 四档 + `--shapes` 的端到端口径判定，Release、中位、**不设 CI 计时门槛**，且要求反汇编文本逐字节不变；理由同 NFR-07——共享机器计时必抖、口径比数字重要、输出是用户可见产物）；目标值不进 NFR 而进任务卡（本批：`out` 周期/行 ≤800、四档 ≥1.4×、行/秒 ≥2.0 M）；改造 `lang_disasm_print_row()` 为**手写拼接 + 单次 `fwrite`**（地址小写十六进制查表、字节列两字符查表，去掉逐字节 `snprintf` 与三处 `fprintf`），**行长度没有上限**（`db` 退化行会把整段并成一条）——字节列尾巴按块刷出、指令行仍一次写出，文本按 192 上限有界拷贝。否决 `setvbuf` 全缓冲（破坏 `tatum-dbg` 与管道的逐行可见性）、只合并 `fprintf`、SIMD 渲染、文本生成挪进 `lang_disasm_one`、缓存上一行列、绝对数值门槛、`--no-bytes` 类开关 | Accepted | `docs/03-requirements.md`（NFR-08）/ `src/lang_disasm.c` / `docs/design-disassembler.md` §8.8 / `07-traceability.md` |
| ADR-0067 | 引入 clang-cl **验证基线**（不是发布基线）并落地 **UBSan 陷阱模式**：同一份 CMake 只换 `CMAKE_C_COMPILER`，独立树 `build-clang/`，判据是**全量 CTest 全绿 + golden 逐字节一致**（不一致即说明依赖未定义行为）；`TATUM_SANITIZE` 扩为 `OFF`/`address`/`undefined` 并按编译器 ID 守卫（**收紧**了原 `if(MSVC)`——clang-cl 也满足它，会静默走进 ASan 分支）；UBSan 用 `-fsanitize=undefined -fsanitize-trap=undefined` 而**不用**官方 `clang_rt.ubsan_standalone`（该库按 `/MD` 构建、依赖 MSVC 私有的 `__coe_win` 且符号不随包发布，三条实测都不通），UB → `ud1` 非法指令、零运行时、与 `/MT` 共存，代价是无诊断文字；不覆盖：无源码行定位、不替代 ASan、Windows 仍无 LSan、发布树不插桩。libFuzzer 运行时其实存在（clang 与 MSVC 都带 `clang_rt.fuzzer*`），缺的是进程内 harness，留给下一张卡 | Accepted | `CMakeLists.txt` / `docs/08-security-privacy.md` §2/§8/§9 / `docs/testing.md` §6/§8 / `docs/09-operations.md` §3 |
| ADR-0068 | 收窄点的语义与 `--number-overflow` 两档：把「按使用位置收窄」落成可选机制。**A 族**（字段宽度固定、截断即语义：数据项 / 立即数字段 / 8 位立即数 / 8 位端口号）在 `warn` 档报新码 `AS241` 并按字段宽度取低位出产物；**B 族**（值域参与形式选择：`imm8` 符号扩展可行域 / `AS200` / `AS201` / `AS205` / `EX011`）恒为错误。默认 `error`，配置键同名；不复用 `AS023`（error 不可抑制，同码两级别会毁掉抑制表的静态可判性）；两档都不改编码长度与两趟定长；`trunc` 是逐点断言、warn 是全局放宽，不互相替代。D9 顺带统一两个前端对字符常量的转义口径（新增 `EX055`）并把 `PP027` 收窄到 ≥2 字节。否决「默认对齐 NASM」「只写条款」「把 `trunc` 推广成表达式函数」| Accepted | `src/lang_asm.c` / `src/expr.c` / `src/preproc.c` / `src/cli.c` / `src/config.c` / `src/diag_codes.def` / `docs/syntax-v0.1.md` §9.7 |
| ADR-0069 | 引号字面量的转义语义对齐 NASM：转义从「绑在引号上」改为「绑在反引号上」——单引号 `'...'` 与双引号 `"..."` **不处理**任何转义，反引号 `` `...` `` 处理 NASM 全集（`\\ \' \" \` \?`、`\a \b \e \f \n \r \t \v`、八进制 `\NNN` 取低 8 位、`\xH`/`\xHH`、`\uHHHH`/`\UHHHHHHHH` 编 UTF-8）。字符常量允许单引号与反引号、双引号仍拒（有意偏离）。顺带修掉 preproc → lang 在字符串上的断裂：`string_encode()` 输出反引号串，而 lang 词法器原先不认。新增唯一解码实现 `src/quote.c`（`expr.c` / `lang_asm.c` / `preproc.c` 三处薄包装）。严格侧偏离三处：未知转义、零位数值转义、代理区/超范围码点均报错，NASM 静默通过。不留兼容开关；ADR-0068 D9 的语义结论由此取代 | Accepted | `src/quote.c` / `src/quote.h` / `src/lang_lexer.c` / `src/lang_asm.c` / `src/expr.c` / `src/preproc.c` / `docs/syntax-v0.1.md` §2.4 |
| ADR-0070 | 传统前端（preproc）也支持 `-l`，输出预处理清单：内容按前端分两类——lang 是汇编清单（地址、字节、符号、xref、stats，现状不变），preproc 是预处理清单（行号 + 展开后语句 + 宏展开链 + `; file` 文件切换标记，**不含地址与字节**，编不出来就不假装给）。来源状态与 `--line-markers` 解耦：每条语句无条件更新、不去重（`%rep` 同一行两轮在清单里是两行，marker 仍按「文件+行+链」去重）。删掉 `--list requires --frontend=lang` 那条 `CL007`，新增 `-l` 与 `-M` 的 `CL006` 互斥；清单先攒 `SBuf` 成功后一次写出，失败不留半个清单。格式见 `syntax` §9.5.2 | Accepted | `src/cli.c` / `src/preproc.c` / `src/preproc.h` / `docs/keywords.md` §7 / `docs/syntax-v0.1.md` §9.5.2 |
| ADR-0071 | 传统前端一条命令走完「宏替换 + 汇编」：`--frontend` 增加 `asm`（等价 `-a/--assemble`），先预处理再汇编；`-E/--preprocess` 显式表示只做宏替换。两段之间走 `tmpfile()` 内存流、不落中间 `.pp`，预处理失败立即返回不级联；流水线内部恒开行标记，因此 `-l` 的汇编清单行号回指**源文件**、带宏展开链。默认前端仍是 `preproc`（**D2 已由 ADR-0072 取代**），`lang` 语义不变；`-o` 按模式承载唯一产物。 | Accepted | `include/tatum/tatum.h` / `src/cli.c` / `src/preproc.c` / `src/lang_asm.c` / `docs/keywords.md` §7 / `docs/syntax-v0.1.md` §9.5 |
| ADR-0072 | 默认前端从 `preproc` 翻到 `asm`：`tatum a.tasm` 一条命令走完宏替换 + 汇编并出产物；无 `-o` 时按输入名派生（`bin`→`.bin`、`elf`/`macho`→`.o`、`win`→`.obj`，落在 cwd），标准输入无法派生报新码 `CL021`；`-E` 成为「只出展开文本」的唯一入口；`-M` 未指定前端时回落 `preproc`；`-l` 随默认变成汇编清单。三类例外不派生（`-E`、`--emit-asm`/`--dump-tokens`、`--disasm`/`--show-config`）。取代 ADR-0071 D2，破坏性变更附迁移表 | Accepted | `src/cli.c` / `src/diag_codes.def` / `docs/keywords.md` §7 / `docs/syntax-v0.1.md` §9.5 / `tests/golden/run_case.cmake` |
| ADR-0073 | 引入 `times <count> <statement>` 前缀式伪指令与 `$$` 段首偏移，让布局按当前位置反算重复次数（`times 510-($-$$) db 0` + `dw 0xAA55` 产出恰好 512 字节、末两字节 `55 AA` 的引导扇区）。计数是 **critical expression**：只在布局期求值，可依赖 `$`/`$$`/已定址标签，前向引用与未定义报新码 `AS242`、负数报 `AS243`；`0` 合法，上限复用 `--max-rep` 且先判后编码。body 限定一条可重复语句（数据伪指令或指令），拒收带标签、位置类伪指令与嵌套。`$$` 在 flat binary 是节拼接起始、对象格式为 0，`$-$$` 恒为节内偏移。`resb` 的 `AS129` 不放宽（与 D1 不冲突，留作独立提案）。`times` 是上下文关键字，`times:` 仍是标签 | Accepted | `src/lang_lexer.c` / `src/lang_parser.c` / `src/lang_asm.c` / `src/diag_codes.def` / `docs/syntax-v0.1.md` / `docs/keywords.md` |
| ADR-0074 | 引入 `--syntax <tatum|nasm>`（默认 `tatum`）显式方言，与 `--frontend` 正交：nasm 模式复刻 NASM 3.02 的词法（标识符含 `.`/`@`/`?` 与非 ASCII、`;` 行注释、`readnum` 的基数前缀/后缀与 `_` 分隔、`$` 的三种歧义）与基础伪指令（`equ`、`section .n align=`、裸内存默认 byte、`align` 填 `0x90`），判据是**逐字节相同**而非「能编过」。默认方言不变、既有 280 条用例零迁移；`incbin`/`struc`/`default rel`/`[es:di]`/`wrt ..gotpc` 等留后续卡并在偏离表登记。不新增诊断码，方言只改「什么算合法」 | Accepted | `include/tatum/tatum.h` / `src/cli.c` / `src/lang_lexer.c` / `src/lang_asm.c` / `src/lang_run.c` / `tests/` |
| ADR-0075 | 单行宏与表达式向 NASM 对齐（TC-111）：`%[...]` 括号内**完整展开**取文本当宏名（判据是 `%[foo_%[name]]` 在 name→bar、bar→7 时出 `foo_7` 而不是 `foo_bar`）；`%?`/`%??`/`%*?`/`%*??` 统一为「调用拼写 / 声明拼写」（`*` 形态是同义历史拼写，作废 `macro-system.md` §9 的「单行宏不纳入」记录）；`%,` 条件逗号；`%defalias` 家族**不复制宏体**、按 target 当前定义展开（§aliases off 按未定义）；`%clear` 只清单行宏、`%clear defalias` 只清别名；`%idefstr`/`%ideftok`；`=` 与 `<>` 进两条表达式路径的相等层级；`f()` 对有形参的单行宏是**一个空实参**；`%strcat` 逗号可选。**破坏性**：`%substr` 改 NASM 口径（缺省长度 1、start ≤ 0 当 1、越界空串、负长度到 `len+n`、长度必须跟在逗号后），`PP063`–`PP065` 由 error 降为 warning（NASM 静默、Tatum 告警的严格侧偏离），新增 `PP076`。矩阵 130 条 38 same → 136 条 63 same，13 条 `diff` 仅剩 6.x 标准宏 | Accepted | `src/preproc.c` / `src/preproc.h` / `src/macro.{h,c}` / `src/expr.c` / `src/lang_parser.c` / `src/lang_eval.c` / `src/lexer.c` / `src/lang_lexer.c` / `src/diag_codes.def` / `tests/` |
| ADR-0076 | 多行宏参数规格向 NASM 对齐（TC-112）：`MIN+` 贪婪（最后一个形参吸收剩余实参、`argc = min`）、`MIN-*` 无上界（`max_params = INT_MAX` 复用重载匹配与 overlap 检查）、`%{A:B}`/`%{A}` 范围（正向/反向、负索引按补齐后个数、越界报新码 `PP077`）、`%+N`/`%-N` 条件码校验与反转（15 对反向表，`pe↔po`/`nae→ae`/`na→a` 不能按「加去 n」推，非条件码报新码 `PP078`）、`%unimacro`（与 `%unmacro` 同语义，按名删不看计数）。**破坏性**：默认值补齐口径改为「补到 `min + 默认值个数`」，`%0` 因而不是传入个数（`%macro r 1-3 7` 调 `r 5` 时 `%0` 是 2、`r 5` 于 `1-3` 无默认值时是 1），文档 §3.6「计数口径 = 调用事实」随之改写。矩阵 5.6 节 19 条全 same，总数 136 条 63 same → 142 条 77 same | Accepted | `src/preproc.c` / `src/preproc.h` / `src/macro.h` / `src/macro.c` / `src/diag_codes.def` / `tests/` |

| ADR-0077 | 预处理器函数向 NASM 对齐（TC-113）：手册 5.5 的 26 个函数按「内建单行宏」模型落在 `pp_expand` 的 `%name` 分支上，表驱动分派、参数切分复用 `parse_args()`（`{}` 剥离/顶层逗号/括号配平），`%str()` 由特判并入表内（行为不变）。惰性口径按实测钉住：`%sel`/`%cond`/`%selbits` 只展开选中项、`%null` 全不展开、`%find` 命中即停、**`%count` 只做 `%[...]` 间接展开**（`%count(%count(1,2,3))` 是 1）。数值口径：`%abs` 按无符号幅值、`%hex` 小写 `0x`、`%eval` 多值逗号。字符串口径：`%chr` mod 256、`%b2hs` 小写、`%num` 的位数（短补零/长留末位/上限 255）与进制（2..64，负值只认 -2/-8/-10/-16）。`%substr()` 函数版缺省长度 **-1**（指令版 1）而 `%ord()` 缺省长度 **1**，两套并存不统一。`%limit()` 用 Tatum 自有键名（`rep`/`macro-levels`/`include`/`errors`），只有 `rep` 与 NASM 同名同义同默认值。`%selbits` 需预处理器跟踪 `bits`/`[bits]`（`PP.bits`；`nasm -E` 的 BITS 上下文不可信，只信字节）。`%is*()` 族 26 个复用既有 `cond_*()` 求值器，值域限 Tatum 已有的 `%if` 条件；`%isdef(%fn)` 认函数名而 `%isdef(fn)` 不认。新增 `PP079`–`PP084` | Accepted | `src/preproc.c` / `src/preproc.h` / `src/diag_codes.def` / `tests/` |
| ADR-0078 | 条件与杂项指令补齐（TC-114）：`%ifdirective`/`%ifndirective` 与 `%iffile`/`%ifnfile` 各成一个条件种类（`CA_DIR`/`CA_FILE`），`%is*()` 对应项复用同一求值器；**`%ifdirective` 回答的是 Tatum 自己的能力**，两张名字表（预处理器指令 / 汇编伪指令）分别与 `pp_directive_depth()` 与 `asm_body()` 的分派链同步，参数只看第一个记号、引号串先解码、手册说的 `[]` 形式 3.02 实测不认故不做；与 NASM 的差异（`align`/`struc` 族 Tatum 1 nasm 0、`dt`/`incbin`/`%use` Tatum 0 nasm 1）逐条列出。`%iffile` 只按给定路径找、不搜 include 路径、目录不算文件、多余实参告警后忽略。`%note` 只进预处理清单（汇编清单不渲染，记偏离）。`%pragma` 的未知命名空间/未知键**一律静默**（手册明确「不是错误」），只实现 `ignore`、`preproc sane_empty_expansion`（只记账）与 `limit`。`%line` 只改报告（清单与标记跟着走；`asm` 前端诊断仍受 BUG-025 影响），作用域按文件、`%include` 还原。`%limit` 的 `current` 与 `reset` 分开、`maximum` 改 4294967295，`%pragma limit rep 0` = 不限制。`%!` 后接引号串是**手册与实测唯一支持**的形态（没有 `%!{...}`）。`%ifusable`/`%ifusing` 推迟到 TC-117（先答 1 是谎报能力、先答 0 是静默 diff）。新增 `PP086`–`PP089` | Accepted | `src/preproc.c` / `src/preproc.h` / `src/diag_codes.def` / `tests/` |
| ADR-0080 | 标准宏（TC-116）：`__?…?__` 族按无参内置宏实现、名字大小写敏感；`__?LINE?__` 取记号所在行（宏体内是定义处），与 `__LINE__` 分开；版本族报**方言兼容级别 3.02**，`__?NASM_LIMITS?__` 与 `%limit` 同源报 Tatum 自己的极限名；`__?SECT?__` 只跟裸 `section NAME`（方括号形式不更新）；`struc NAME, base` 第二参数可选但必须带逗号，成员偏移 = base + 累加；`alignb N` 默认填 0（struc 内只推进绝对偏移），`sectalign N` 单调抬节对齐、`on/off` 只切标志。新增 `AS248` | Accepted | `src/preproc.c` / `src/lang_asm.c` / `src/diag_codes.def` / `tests/` |
| ADR-0081 | 标准宏包（TC-117）：`%use` 走编进二进制的六包表，不搜 include 路径；包名大小写不敏感、可带引号、重复加载无副作用，加载时抑制包源码输出但执行其宏定义副作用；`__USE_<PKG>__` 别名按 NASM 笔误指向不存在的目标。`%ifusable`/`%ifusing` 及负向/elif/函数形态按「在包表中 / 本实例已加载」判定。`floatize`/`ilog2`/`masm ptr` 三类 NASM 内建 token 落在预处理器内建宏上，`float*` 产整数位模式；MASM `ptr`/`flat` 只在包加载后做记号改写，`default rel` 被吞掉。新增 `PP098`–`PP103` | Accepted | `src/preproc.c` / `src/preproc.h` / `src/macro.h` / `src/nasm_use_pkgs.h` / `src/diag_codes.def` / `tests/` |
| ADR-0082 | `-f bin` 多节按 NASM 对齐拼接（TC-118）：只在 `--syntax=nasm -f bin` 下启用；预建空 `.text`、后续新节按首现序，`.bss` 为 nobits 不写文件；无显式 `align=` 的节默认 4，节起始按 `org_base` 与上一非空节末尾上取整，节间写零填充，显式 `align=N` 覆盖；空节与 nobits 节不推进文件游标；默认 Tatum 方言与对象格式字节不变，不支持 `start=`/`follows=`/`vfollows=` | Accepted | `src/lang_asm.c` / `src/lang_obj.{c,h}` / `tests/` |
| ADR-0083 | NASM `default rel|abs`（TC-119）：只在 `--syntax=nasm` 下认位置伪指令，参数按记号流读取、逗号分隔、最后生效；`Asm.default_mode` 控制无基址/变址且位移含符号时的 RIP-relative 默认值，显式 `[rel]`/`[abs]` 优先，`default abs` 可关掉对象格式既有默认；16/32 位接受但不产生相对寻址；`%ifdirective default` 转 1，新增 `AS249` | Accepted | `src/lang_asm.c` / `src/preproc.c` / `src/diag_codes.def` / `tests/` |
| ADR-0084 | NASM 方括号内段超越（TC-120）：只在 `--syntax=nasm` 下接受 `[es:di]`，默认方言仍报 `AS029`；只认方括号内首位的段寄存器 + `:`，错位与冲突写法拒收；与方括号外路径共用 `apply_seg_override()`，cpu 层级、64 位只认 `fs:`/`gs:`（`AS056`）与最多一个（`AS228`）三处门控一致；64 位其余段前缀维持拒绝，矩阵登记为 `gap`；不新增诊断码 | Accepted | `src/lang_asm.c` / `tests/` |
| ADR-0085 | NASM `incbin`（TC-121）：只在 `--syntax=nasm` 下接受 `incbin "file"[, skip[, count]]`，默认方言仍报 `AS121`；字符串文件名、`-I` 回退搜索，skip/count 布局期求值且非负，夹到文件剩余长度；汇编层直接读文件（不走 `%pathsearch`/`%depend`，`-M` 不含被嵌文件，登记偏离）；`times` 复用既有分派，`%ifdirective incbin` 转 1；新增 `AS250`–`AS252` | Accepted | `src/lang_asm.c` / `src/lang_run.c` / `src/preproc.c` / `src/diag_codes.def` / `tests/` |
| ADR-0086 | `-f bin` 无类型 `global`/`extern`（TC-122）：只在 `--syntax=nasm -f bin` 下放宽，默认方言仍报 `AS155`、对象格式不变；裸符号名声明无操作、不产字节；带类型与 `..name` 报 `AS253`（声明处即拒，比 NASM 的符号定义处更早，登记为 gap）；末尾空冒号可接受；对象格式的带类型声明仍是另一缺口 | Accepted | `src/lang_asm.c` / `src/diag_codes.def` / `tests/` |
| ADR-0087 | NASM `db`/`dw` 浮点（TC-123）：只在 `--syntax=nasm` 下把 1.5 一类字面量写成 NASM 的 exp4/mant3 与 exp5/mant10 位模式，默认方言仍报 `AS011`；单次 tie-down 舍入加规格化/非规格化/Inf 饱和，两个 dw 中点值与 NASM 两段舍入差 1 LSB，矩阵以 `diff:` 显式登记；新增 `AS254`（D3 舍入已由 ADR-0088 取代） | Accepted | `src/lang_asm.c` / `src/diag_codes.def` / `tests/` |
| ADR-0088 | `db`/`dw` 浮点舍入改 round-half-even（TC-124）：取代 ADR-0087 D3 的 ties-down；`nasm_small_float_bits()` 规格化与非规格化两处改 ties-to-even（保留位奇才进位）；上界中点（如 `dw 65520.0`）不进位 clamp 到 maxfinite，严格超过才写 Inf；矩阵 `dw-float-tie1`/`tie2` 由 `diff:` 转 `same`、新增上界用例，diff 归零；默认方言与 `dd`/`dq` 路径不变，不新增诊断码 | Accepted | `src/lang_asm.c` / `tests/` |
| ADR-0089 | 对象格式接受 NASM `global sym:type`（TC-125）：只在 `--syntax=nasm` + 对象格式下解析；ELF 收 function/data/object/notype，COFF 只收 function，Mach-O 全拒；复用 ADR-0046 的 `TypeDecl` 单一路径，不扩符号字段；ELF bind/visibility 与 Mach-O `private_extern` 登记 gap；新增 `AS255` | Accepted | `src/lang_asm.c` / `src/diag_codes.def` / `tests/` |
| ADR-0090 | NASM ELF `wrt ..gotpc`（TC-126）：只在 `--syntax=nasm` + ELF32/ELF64 下识别；非 PC 相对 32 位字段发 `R_386_GOTPC` / `R_X86_64_GOTPC32`（字段或加数 = 表达式值 + 字段节内偏移），ELF64 的 `call`/`jmp` 发 `R_X86_64_GOTPCREL`（加数 = 表达式值 − 4）；其他特殊符号/格式/上下文报 `AS256` 并登记 gap；`..gotoff`/`..got`/`..plt`/`..sym` 不在范围 | Accepted | `src/lang_asm.c` / `src/lang_obj.{c,h}` / `src/diag_codes.def` / `tests/` |
| ADR-0091 | NASM `-O` 优化级别开关（TC-127）：新增 `-O<level>`，`level >= 2`（含 `-Ox`、`-O3`…`-O10`、溢出饱和）接受且**不改变产物**（Tatum 唯一择优口径 ≡ NASM `-O2`/`-Ox`，18 条写法逐字节相同）；`level <= 1`、非数字、缺参数报新码 `CL022`——NASM 在 `-O0`/`-O1` 下产出不同字节，静默接受会变成 `diff`；不实现三档、不支持 `--optimize` 长选项 | Accepted | `src/cli.c` / `src/diag_codes.def` / `tests/` |
| ADR-0092 | NASM ELF `wrt ..gotoff/..got/..plt/..sym`（TC-128）：在 `--syntax=nasm` + `elf32`/`elf64` 下按 NASM 3.02 实测补齐其余四个 PIC 修饰；`..gotoff` 非 PC（ELF32 32 位 / ELF64 8 字节，本地符号落节符号），`..got` 裸符号（ELF32 `GOT32`、ELF64 `GOT32`/`GOT64`/`GOTPCREL`），`..plt` 仅 PC 相对 32 位（加数 −4），`..sym` 非 PC 1/2/4/8 字节强制符号级重定位；不合法格式/宽度/上下文/符号报 `AS256`；不复刻 NASM 的 ELF32 `..sym` 丢常量缺陷，登记为偏离 | Accepted | `src/lang_asm.c` / `src/lang_obj.{c,h}` / `tests/` |
| ADR-0093 | 对象格式符号 bind/visibility 与 Mach-O `private_extern`（TC-129）：`--syntax=nasm` + 对象格式下，ELF32/64 接受 `weak`（`STB_WEAK`）、`hidden`/`protected`/`internal`/`default`（`st_other` 可见性）与 `gnu_ifunc`（`STT_GNU_IFUNC`=10）；Mach-O 接受 `private_extern`（已定义符号置 `N_PEXT`，未定义的 extern 不置）。一个符号只允许一个特殊词，同值幂等、异词报新码 `AS257`（类型词之间沿用 `AS160`）；COFF 与跨格式词仍 `AS255`，默认方言/bin 分支零变化 | Accepted | `src/lang_asm.c` / `src/lang_obj.{c,h}` / `src/diag_codes.def` / `tests/` |
| ADR-0094 | Mach-O `%pragma macho subsections_via_symbols`（TC-130）：`--syntax=nasm` + `macho32`/`macho64` 下把 mach 头 flags 置 `MH_SUBSECTIONS_VIA_SYMBOLS`（0x2000），并按 NASM 语义同时关闭跳转短形择优（所有 `jmp`/`jcc` 走近形，显式 `short`/`near`、`call`、`loop`/`jcxz` 与立即数择优不变）；命名空间须与当前格式匹配（`macho` 通吃 macho32/macho64）、大小写不敏感，非 macho 格式静默无效；多余实参报新码 `PP104`；空 `%pragma macho` 与 `no_dead_strip`（3.02 恒报错）登记为 gap；跨段状态用新头 `src/pragma.h` 的 `TatumPragmas` 显式传递，不引全局、不改公共 API；与 `--syntax` 正交（默认方言写它同样生效） | Accepted | `src/preproc.{c,h}` / `src/pragma.h` / `src/lang_run.{c,h}` / `src/lang_asm.c` / `src/lang_obj.{c,h}` / `src/diag_codes.def` / `tests/` |
| ADR-0096 | 预处理器可切换流式读入与缓冲区扩容（TC-132）：新增 `--read-buffer <N>` 与配置键 `read-buffer`，`N=0`（默认）保持 `fgets` 按行路径，`N>0` 为每次 `fread` 的块大小（1…16 MiB，非法复用 `CL003`）；环形缓冲（head/tail 双段填充，refill 不 `memmove`），满且未遇换行时容量翻倍并线性化（用户选定）；读入状态挂 `Src` 实例以隔离 `%include` 递归；两种模式的 `-E` 文本、`%line`、诊断位置与对象产物必须逐字节相同；NUL 字节不承诺兼容；不改 `lang_run.c` 的 `read_all()`、不新增诊断码 | Accepted | `src/preproc.{c,h}` / `src/cli.c` / `src/config.{c,h}` / `include/tatum/tatum.h` / `tests/` |
| ADR-0097 | 让词法诊断报源坐标（TC-133，补 ADR-0095 的 `LX…` gap）：`lang_run` 在正式 lex 前对含 `%line` 的中间流做一次 `quiet` 静默试扫，复用 `lang_srcmap_build()` 建早表并把诊断重映射钩子临时指向它，使 `LX001`–`LX004` 报源文件/源行；lex 返回即清钩子，成功路径换回 ADR-0095 的正式表，`AS…`/`PA…`/`EX…` 仍查正式表；标记形态错误继续由执行器报 `AS240`；无 `%line` 输入零额外开销，产物与其它诊断零变化 | Accepted | `src/lang_run.c` / `src/lang_lexer.{c,h}` / `tests/unit_tests.py` |
| ADR-0098 | 宏体诊断补宏定义处附注（TC-134，补 ADR-0095 D5 gap）：NASM 3.02 实测主位置在调用行，附注按外层→内层指向每层宏体里实际产生/转交诊断的行（不是 `%macro` 开头行），单行宏不附注；pp 在定义时记报告文件名、执行时逐行刷新回溯帧坐标并沿帧链发新码 `PP105` note，`%line` 追加可选 `"#def" "<宏名>" "<文件>" "<行号>"` 三元组，由 `lang_srcmark_parse()` 唯一解析，lang trace 钩子逆序发同一附注；两段 `.pp` 工作流同样生效；`AS…`/`PA…`/`EX…`/`LX…` 与 `PP073`/`PP074` 不变，对象产物与清单链零变化 | Accepted | `src/macro.{c,h}` / `src/preproc.c` / `src/lang_ir.{c,h}` / `src/lang_exec.c` / `src/lang_run.c` / `src/diag_codes.def` / `tests/` |
| ADR-0099 | 汇编前端 `-g` DWARF 调试信息第一阶段（TC-136）：只覆盖 ELF32/ELF64 的 DWARF 3 最小可用子集（NASM 3.02 实测 CU version=3、行表 `(地址→源行)` 只记产生字节的语句）；新增 `-g`/`--debug-info` 与配置键 `debug-info`，不合法格式组合复用 `CL006`；坐标来自 `LangAsmSpans` + `LangSrcMap`，不新立位置判据；DWARF 节作为普通 `LangObjSection` 追加，复用 ELF writer 现有 `.rela.*` 机制；验证用 `pyelftools` 语义对拍（非运行时依赖、不入门禁），win CodeView/Mach-O/局部变量 DIE 另卡 | Accepted | 新模块 `src/dwarf.{c,h}` / `src/cli.{c,h}` / `src/config.{c,h}` / `src/lang_run.{c,h}` / `src/lang_obj.{c,h}` / `include/tatum/tatum.h` / `tests/` |
| ADR-0100 | 警告分级（TC-137）：照抄 NASM 3.02 的 `-Werror`/`-w+error` 拼写并补 `-Werror=<码或前缀>`、`-Wno-error[=<码或前缀>]`、`-Wno-<码或前缀>`；抑制先于提升，`note` 不提升，纯 enable（`-WPP072`）与不指向 warning 的规格报新码 `CL023`；类别词表沿用 Tatum 的 11 个两位前缀/五位码，不照搬 NASM 的 `user`/`pp-*` 语义类；提升只走 CLI 与公共 `TatumOptions`，本卡不加配置键、不接 `--disasm` | Accepted | `src/cli.c` / `src/diag.{c,h}` / `src/diag_suppress.h` / `src/preproc.c` / `include/tatum/tatum.h` / `tests/` |
| ADR-0101 | `-g` 调试信息的其它目标格式（TC-138/139）：Mach-O 走 DWARF 2（`__DWARF` 段 4 个 `__debug_*`、字符串用 `DW_FORM_strp`、地址写节内偏移不挂重定位、flags `0x02000000`）；win 走 CodeView 8（`.debug$S` sig=4 + 子节 f3/f4/f2/f1、`.debug$T` sig=4 + LF_ARGLIST/LF_PROCEDURE，flags `0x42100040`）；`-g` 放开六种对象格式、bin 仍报 `CL006`，不新增诊断码；坐标仍来自 span+srcmap，语义对拍非逐字节；两格式分卡不合并 | Accepted | 新模块 `src/codeview.{c,h}` / `src/dwarf.{c,h}` / `src/lang_obj.{c,h}` / `src/lang_run.c` / `src/cli.c` / `src/CMakeLists.txt` / `tests/` |
| ADR-0102 | 调试产物消费者兼容性修复（TC-140/141）：ELF `.debug_aranges` 的 `high_pc` 写常量而非重定位占位；COFF 去掉全零首符号、`-g` 时补 `.file` 符号与 aux；CodeView 子节 4 字节对齐、`LF_PROCEDURE` 12 字节数据、f2 C13 line block、`S_LABEL32` segment 2 字节、地址/segment 分别用 `SECREL`/`SECTION`、COFF addend 写回字段；验收分门禁级字段断言与证据级真实消费者（`llvm-symbolizer` / MSVC `link.exe`）两级，外部工具不进 CI 硬依赖 | Accepted | `src/dwarf.c` / `src/codeview.c` / `src/lang_obj.{c,h}` / `tests/` |
| ADR-0103 | 终端配色与可配置主题（TC-142）：新增共享 `src/theme.{c,h}` 与扁平 JSONC `tatum-theme.jsonc`（独立于 `tatum.jsonc`），17 个角色 + SGR 覆盖；默认 `auto` 按 stdout/stderr 分别判定（isatty、`NO_COLOR`、`TERM=dumb`、Windows VT）；`tatum` 只给诊断与 `--disasm` 上色，`tatum-dbg` 给交互输出上色，数据类输出（`-o`/`-l`/`-E`/`--emit-asm`/`-M`/`--show-config`）保持纯文本；`--disasm` 颜色关闭仍走 `print_row` 快路径，开启才用流式 `lang_disasm_print_row_themed()` 按四段着色（原设计的 `lang_disasm_format_row()` 见 §6 偏离 1）；新增 `DB009`/`DB010`/`CL024`，不引第三方库（实时输入高亮由 ADR-0104 取代）；§7 增补：`mnemonic` 默认改 `1;94`、主题文件新增数值键 `"tab": N`（1..16，默认 4） | Accepted | 新模块 `src/theme.{c,h}` / `src/dbg.c` / `src/cli.c` / `src/diag.{c,h}` / `src/disasm_cmd.{c,h}` / `src/lang_disasm.{c,h}` / `src/lang_asm.{c,h}` / `src/diag_codes.def` / `docs/reference/tatum-dbg.md` / `tests/` |
| ADR-0104 | tatum-dbg 的 raw-mode 行编辑器与实时语法高亮（TC-143）：`stdin`/`stdout` 都是终端且颜色开启时关掉行规程，逐键读取并整行重绘，用 ADR-0103 的 `theme_text()` 给正在输入的半行着色；Windows 走 `ReadConsoleInputW`、POSIX 走 `termios` raw；含 UTF-8 码点边界编辑、East Asian 宽度折行、括号粘贴、会话内历史；编辑器核心与平台层分离以保证可测；任一前置条件不满足即整条退回 `fgets` 行模式（管道零 `ESC`）；`le_render` 写 `FILE*`（复用 `theme_text` 的接口）、光标用 `\r`+`ESC[<n>C` 回位、折行续段按纯文本渲染、Windows 的 `Ctrl-Z` 也当 EOF（见 §7）；取代 ADR-0103 D7 | Accepted | 新模块 `src/lineedit.{c,h}` / `src/dbg.c` / `tests/unit/test_lineedit.c` / `docs/reference/tatum-dbg.md` |
| ADR-0105 | 覆盖率引导 fuzz：libFuzzer 进程内 harness（TC-145）：`tests/fuzz/fuzz_tatum.c` 按首字节分派到 `asm` 全前端 / `lang` 前端 / `lang_disasm_one()` 三条路径（2/3 + 1/3，沿用 ADR-0055 D8）；汇编侧只走公共 `tatum_run_stream()`，输出进 `tmpfile()`、诊断换只计数 sink；新选项 `TATUM_FUZZ`（默认 `OFF`，只接 clang-cl）编进 `-fsanitize=fuzzer-no-link,address`，`fuzz_short` 不进默认 CTest；实施后**不叠 ASan**（本机 LLVM 只有动态 ASan，与自带静态 CRT 的 fuzzer 运行时混链会在 libFuzzer 内部假崩，§7.2）、链接改由 clang-cl 驱动（§7.3）、fuzz 树只产 harness（§7.4）；实测 2 万轮 465 exec/s、cov 3452 / ft 13280 | Accepted | 新文件 `tests/fuzz/fuzz_tatum.c` / `tests/fuzz/tatum.dict` / `tests/fuzz/corpus/` / `CMakeLists.txt` / `tests/CMakeLists.txt` / `docs/08-security-privacy.md` / `docs/testing.md` |
| ADR-0106 | 清单（`-l`）的展开链与空字节行增强（TC-146）：`%line` 标记的尾随字段新增 `"#at" "<file>" "<line>"` 三元组，链上每个宏名缀 `(文件:行)`；`%rep` 改写 `@<i>/<n>`（旧形态 `@<n>` 仍接受）；`nobits` 段里 `b_len == 0 && size > 0` 的行（`res*`/`align`）在源码后追加 `; 占 N 字节`；**0.2 修订**：D3 作废（tatum 无 `%while`/`%for`，`@i/?` 形态删除）、`lang_srcmark_parse()` 改两趟（`#at` 在链字段之后）；不改产物字节、不加诊断码 | Accepted | `src/preproc.c` / `src/preproc.h` / `src/lang_ir.{c,h}` / `src/lang_exec.c` / `src/lang_asm.c` / `docs/syntax-v0.1.md` §9.7 / `docs/03-requirements.md`（FR-103）/ `tests/golden/` |
| ADR-0107 | UBSan 源码行定位与 libFuzzer 结构化变异（TC-148 / TC-149）：新增 `undefined-report`（自定义 `__ubsan_handle_*` 打印 `runtime error: ... at file:line:col`，不链本机不可用的官方运行时）；`LLVMFuzzerCustomMutator` 由 TC-149 恢复链接并实测（2 万轮全绿、同 seed 结果一致）。§8 记录 19 个 handler、探针行号、四条回退的链接尝试与 `munmap` 误报的定位 | Accepted | `CMakeLists.txt` / `tests/ubsan/` / `tests/fuzz/fuzz_tatum.c` / `tests/fuzz/win_sanitizer_shims.c` / `docs/08-security-privacy.md` / `docs/testing.md` / `docs/09-operations.md` |
| ADR-0108 | Windows raw 输入改用 VT 字节流以支持括号粘贴（TC-152）：`le_term_init()` 在输入句柄上尝试 `ENABLE_VIRTUAL_TERMINAL_INPUT`，成功则 `ReadFile` 读 VT 字节、与 POSIX 共用一份 ESC/UTF-8 解析器；失败回退现有 `ReadConsoleInputW` native 路径（仍无括号粘贴）。公开 `LeKey`/`LeEvent`、CLI、诊断与产物不变；不引入计时/剪贴板猜测。实现前须 Accepted + TC-152 Confirmed | Accepted | `src/lineedit.{c,h}` / `tests/unit/test_lineedit.c` / `docs/reference/tatum-dbg.md` |
| ADR-0109 | 多行粘贴按行排队，不再合并为一行（TC-153）：解析器把粘贴内 `\r`/`\n` 变为 `LE_KEY_PASTE_LINE`（成对序列合并）、`ESC[201~` 变为 `LE_KEY_PASTE_END`；编辑器核心把当前缓冲压入会话内 FIFO（上限 256 行），粘贴结束时缓冲显示第一行、其余待提交，每次 Enter 提交一行并在下次读行时自动预填。缓冲区仍不含 `\n`，单行渲染协议、`le_read_line` 签名、CLI、诊断码与产物字节不变；粘贴仍不触发提交。取代 ADR-0104 §D4 的「换行当普通字符插入」 | Accepted | `src/lineedit.{c,h}` / `tests/unit/test_lineedit.c` / `docs/reference/tatum-dbg.md` / `docs/adr/0104-dbg-raw-mode-line-editor.md` |
| ADR-0110 | 粘贴排队行显示行首位置提示（TC-154）：`LeState` 增 `pend_total`/`pend_shown`，`le_render` 在 prompt 之后、内容之前输出灰色 `n/total`（如 `1/3`）并把它算进起点列宽，折行/光标/擦除协议不变；仅当 `pend_total >= 2` 且当前行来自队列时显示，用户自输入与历史回填不显示。新增主题角色 `hint`（默认 `90`）；窄终端（前缀占满列宽）不显示以防渲染空转。`le_read_line` 签名、CLI、诊断码与产物字节不变 | Accepted | `src/lineedit.{c,h}` / `src/theme.{c,h}` / `tests/unit/test_lineedit.c` / `tests/unit/test_theme.c` / `docs/reference/tatum-dbg.md` |
| ADR-0111 | 粘贴队列饱和时整行丢弃并显式告知（TC-156，修 BUG-030）：ADR-0109 §2.4 的「队满退回落空格」在 `PASTE_END` 里又跳过了队首回填，后果是第 257 行之后被空格连成一行、还抢在已排队的 256 行之前提交，顺序与语义同时报废且全程无声。改为：队满即**整行丢弃**（`pend_dropped` 计数，不再落空格）、`PASTE_END` 一律回填队首（先入队先提交）、`tatum-dbg` 取一次计数并发 `warning[DB011]`，`Ctrl-C`/EOF 出口清零不报。上限仍 256；`le_read_line` 签名、CLI、产物字节不变 | Accepted | `src/lineedit.{c,h}` / `src/dbg.c` / `src/diag_codes.def` / `src/diag_codes_table.h` / `tests/unit/test_lineedit.c` / `docs/reference/tatum-dbg.md` |
| ADR-0095 | 诊断位置的源映射（TC-131，修 BUG-025）：默认前端 `asm` 的中间流带 `%line`，lang 侧只把标记收进 `LangSrcMap` 给清单/符号表/xref 用，诊断出口直接印中间流行号（约 2× 源行，`%include` 内错误还报成主文件）——`AS…` 257 码 / `PA…` 23 码 / `EX…` 全受影响。改为在 `diag` 的 `report()` 加线程局部的位置重映射钩子（照抄 `diag_set_trace()`，400+ 调用点零改动），并把建表从 `lang_exec` **前移到 parse 之前**（按行扫记号建表，否则 `PA…` 修不到）；标记解析抽成 `lang_srcmark_parse()` 一处，`AS240` 八条文案逐字不变；`in_macro` 为真时列号置 0；链串不参与诊断（NASM 的附注指向宏定义处，Tatum 的链里没有定义位置；该 gap 已由 ADR-0098 用独立 `#def` 后缀补齐，链串仍只给清单用）；`LX…` 在表建好之前跑，也在范围外；`lang_exec()` 仍保留兜底建表（表为空才建），因为 C 单测与 `lang_run_image` 直接调它，「产出的 IR 总带位置表」不能破 | Accepted | `src/diag.{c,h}` / `src/lang_ir.{c,h}` / `src/lang_exec.c` / `src/lang_run.c` / `tests/unit_tests.py` |
| ADR-0079 | 上下文局部名与栈帧（TC-115）：`%$name`/`%$$name` 按**连续的 `$` 个数**上溯上下文层，命中本层局部宏就展开、否则降级成标识符 `..@<上下文序号>.<名字>`（序号是创建序号、弹出不回收，与 `%%label` 的宏调用序号分开计数）；局部宏名**大小写敏感**，而 `%pop NAME` 的上下文名比较**不敏感**且不匹配时**不弹栈**。`%push`/`%repl` 允许匿名（`PP044`/`PP047` 语义收窄），名字后的杂物只告警。`%stacksize` 是**全局**状态、与 `bits` 无关（flat 4/ebp/8、flat64 8/rbp/16、large 2/bp/4、small 2/bp/6，照抄 NASM 的 `case PP_STACKSIZE`）；`%arg`/`%local NAME:SIZE` 按 `ALIGN(size, StackSize)`累加并定义 `(寄存器±偏移)` 形态的**全局**单行宏，`%local` 结束时把 `%$localsize` 累加赋值，且**带冒号才是 TASM 局部变量**、无冒号保持 Tatum 既有的宏局部标签（NASM 3.02 对后者报 syntax error，属有意偏离）。新增 `PP090`–`PP097` | Accepted | `src/preproc.c` / `src/preproc.h` / `src/diag_codes.def` / `tests/` |

| ADR-0112 | 界定机器码执行引擎的范围与启动条件（TC-158 方案 → TC-159 实施，**2026-11-29 用户批准**）：撤销 Non-goal 第 4 条、ADR-0052 D4 执行部分标注被取代、roadmap 新增 P18；授权 16 位整数子集的 `T`/`R` 最小闭环，32/64、向量、I/O 另案 | Accepted | `docs/01-charter.md` / `docs/adr/0052` / `docs/plan/roadmap.md` |
| ADR-0113 | `tatum-dbg` 调试命令集扩展（TC-161，**2026-11-29 用户批准完整方案**）：`D` 数据源由汇编镜像改为执行内存 `d->mem`（显式地址放宽到 64 KiB）；新增 `E`（写执行内存）、`P`（持久断点）、`F`（单标志位读写）；`G` 无显式 bp 时并入 `P` 断点。诊断复用 `DB004`/`DB005`，`W` 仍落汇编镜像，指令白名单与 `tatum` 批处理零变化 | Accepted | `src/exec.{c,h}` / `src/dbg.c` / `docs/reference/tatum-dbg.md` / `docs/design-execution-engine.md` |
| ADR-0114 | `tatum-dbg` 条件断点与只写观察点（TC-162，**2026-11-29 用户批准完整方案**）：新增 `C <addr> <expr>`（单比较条件断点）与 `M [addr\|-addr\|*]`（指令边界快照的只写观察点），全部在 `src/dbg.c` 层实现、`exec.{h,c}` 零改动；读观察点/复合表达式另案，诊断复用 `DB004` | Accepted | `src/dbg.c` / `tests/unit_tests_dbg.py` / `docs/reference/tatum-dbg.md` / `docs/design-execution-engine.md` |
| ADR-0115 | 指令覆盖审计的判据与语料（TC-163，**2026-11-30 用户批准完整方案**）：以 NASM 3.02 手册 Appendix F 为手册层级候选全集，固定操作数模板黑盒双汇编（`nasm` + `tatum --syntax nasm`），只输出「NASM 接受而 tatum 拒绝」的候选并分三类；两侧都失败归未定，不把字面差集当缺口；只读产出脚本与报告，不补指令、不改三判据 | Accepted | `tools/audit_insn_coverage.py` / `docs/comparison/nasm-insn-coverage-audit-2026-11.md` |
| ADR-0116 | SSE 谓词比较助记符别名（TC-164，**2026-11-30 用户批准完整方案**）：补 20 个 `cmp<cc>{ps,pd,ss,sd}` 别名（`cc` 为 eq/lt/le/unord/ord），在 `lang_asm.c` 源码层注入 imm8 后复用基础指令编码（表结构已由 ADR-0118 换成解析式入口），不动指令表与反汇编；判据是与 NASM 3.02 逐字节相同（60/60 实测） | Accepted | `src/lang_asm.c` / `tests/compare_nasm/nasm_syntax_matrix.py` / `tests/unit/test_lang_asm.c` / `docs/syntax-v0.1.md` |
| ADR-0117 | SSE/VEX 近似倒数与倒数平方根补码（TC-165，**2026-11-30T01:24:41+08:00 用户批准完整方案**）：补 `rsqrtps`/`rsqrtss`/`rcpps`/`rcpss`（`0F 52/53`，门控 `sse`）与 VEX 版 `vrsqrtps`/`vrsqrtss`/`vrcpps`/`vrcpss`（门控 `avx`），只加 `insns.dat` 数据行与 `xref_access.dat` 访存分类，反汇编随唯一源自动解码；不改编码器源码、不新增诊断码 | Accepted | `tools/insns.dat` / `tools/xref_access.dat` / `src/lang_insn_tables.h` / `tests/compare_nasm/nasm_syntax_matrix.py` / `tests/unit/test_lang_asm.c` / `tests/unit/test_lang_disasm.c` |
| ADR-0118 | vcmp 谓词别名全族（TC-166，**2026-11-30T02:13:29+08:00 用户批准完整方案**）：把 TC-164 的 20 条静态别名表换成「前缀解析 + 谓词表」（46 项 token → SDM 谓词编号 0–31），覆盖传统 `cmp` 的 8 个短名与 `vcmp` 的 45 个 token × 4 类型，xmm/ymm 与 k 目标两种形状都接受；`eq_oq` 整族排除（VEX 形式 NASM 自拒，k 目标形式登记为已知缺口）。`insns.dat`/生成器/反汇编零改动 | Accepted | `src/lang_asm.c` / `tests/compare_nasm/nasm_syntax_matrix.py` / `tests/unit/test_lang_asm.c` / `docs/syntax-v0.1.md` |
| ADR-0119 | pcmpgtq 全族（TC-167，**2026-11-30T07:39:00+08:00 用户批准并实现**）：补 SSE4.2 两操作数 `pcmpgtq xmm,xmm/m128`（`66 0F 38 37 /r`）与 VEX 三操作数 `vpcmpgtq vx,vx,vx/mvx`（`W0`），共 2 行数据 + 1 条访存分类；同族 `pcmpgtb/w/d` 与 `W1` 的 k 目标形式早已在表内，判为遗漏。生成器要求同助记符形式相邻，VEX 行落点在既有 k 形式之后 | Accepted | `tools/insns.dat` / `tools/xref_access.dat` / `src/lang_insn_tables.h` / `tests/compare_nasm/nasm_syntax_matrix.py` / `tests/unit/test_lang_asm.c` / `tests/unit/test_lang_disasm.c` / `docs/syntax-v0.1.md` |
| ADR-0120 | 内存操作数缺显式尺寸时的诊断优先级（TC-168，**2026-11-30T07:46:09+08:00 用户批准**）：`enc_insn_db()` 的失败候选原用 `pos > best_pos` 严格大于，同位置平局时行序在前的「只收寄存器」形式会抢走诊断，使 `cvtsi2sd xmm0, [eax]` 报类型错误而同族 VEX 形态报缺尺寸；改为平局时「内存 + `MATCH_NEED_SIZE` 胜过 `MATCH_KIND`」，不动行序（INV-04）、不特判助记符（INV-03）、不改诊断码集 | Accepted | `src/lang_asm.c` / `tests/unit/test_lang_asm.c` |
| ADR-0121 | PCLMULQDQ 别名族（TC-169，**2026-11-30T09:55:09+08:00 用户批准并实现**）：`pclmul{lq,hq}{lq,hq}dq` 与 `v` 前缀版共 8 个名字按 SDM 定义为 `pclmulqdq`/`vpclmulqdq` 加固定 imm8（首段 `lq`/`hq` 选 bit0、次段选 bit4，即 `00h`/`01h`/`10h`/`11h`）；探针确认基础形式两侧字节已全同，缺的只是名字。实现为纯源码层注入（`CmpAlias` 改名 `InsnAlias` + 8 项静态表 + `pclmul_alias_parse()`），`insns.dat`/生成器/反汇编零改动；别名不收立即数，VEX 两操作数只在 `--syntax nasm` 下成立 | Accepted | `src/lang_asm.c` / `tests/compare_nasm/nasm_syntax_matrix.py` / `tests/unit/test_lang_asm.c` / `docs/syntax-v0.1.md` |
| ADR-0122 | x87 控制字与 BCD/整数比较族（TC-170，**2026-11-30T10:12:00+08:00 用户批准完整方案**）：补 `fstcw m16`（`X87.WAIT.D9:7/m`）、`ficom`/`ficomp` 的 `m16!`+`m32!` 四行（`DE /2`、`DA /2`、`DE /3`、`DA /3`）、`fbld`/`fbstp` 的 `m80` 两行（`DF /4`、`DF /6`）；新增类型词 `m80`（与 `m16` 同构、宽度可省略，`X87_MEM_TYPES` 白名单同步），类型词 84→85；并修 WAIT 的 `0x9B` 排在地址尺寸前缀之后的字节差（BUG-032：语句拼装处剥离指令体首字节 `0x9B` 先发，`body_shift` 相应减 1）。`ficom [eax]` 这类多宽度写法仍要求显式尺寸，不跟随 NASM 的 32 位缺省（D6 登记偏离） | Accepted | `tools/insns.dat` / `tools/xref_access.dat` / `tools/gen_insn_tables.py` / `src/lang_insn_tables.h` / `src/lang_asm.c` / `tests/compare_nasm/nasm_syntax_matrix.py` / `tests/unit/test_lang_asm.c` / `tests/unit/test_lang_disasm.c` / `docs/syntax-v0.1.md` |
| ADR-0123 | VEX 遗留移动与 MXCSR 状态族（TC-171，**2026-11-30T10:44:50+08:00 用户选定本族**）：补 `vmovhlps`/`vmovlhps` 的三操作数 NDS 形式、`vmovhpd`/`vmovhps`/`vmovlpd`/`vmovlps` 的载入（`xmm,xmm,m64`）+ 存储（`m64,xmm`）八行、`vmovntdqa xmm,m128`、`vmaskmovdqu xmm,xmm`、`vldmxcsr`/`vstmxcsr`（`0F AE /2`、`/3`）共 14 行数据，全部 VEX.128、门控 `avx`；复用 `xmm`/`m64`/`m128`/`m` 类型词与 `NDS`/`/s` 机制，不改生成器与编码器；两操作数缩写由 `--syntax nasm` 的「省略中位取目的」展开（ADR-0074 D3） | Accepted | `tools/insns.dat` / `tools/xref_access.dat` / `src/lang_insn_tables.h` / `tests/compare_nasm/nasm_syntax_matrix.py` / `tests/unit/test_lang_asm.c` / `tests/unit/test_lang_disasm.c` / `docs/syntax-v0.1.md` |
| ADR-0124 | 系统新指令小族（TC-172，**2026-11-30T15:20:00+08:00 用户选定本族**）：补 `rdpid` r32/r64、`cldemote m`、`movdiri` m32/r32 与 m64/r64、`ptwrite` r32/r64、`senduipi r64`、`umwait r32`、`tpause r32`、`lkgs` r32/r16/m16 共 13 行数据，全部传统前缀（kind 1），复用 `/s`、`W`、`F2`/`F3`/`66` 与既有类型词；新增 7 个 CPUID 粒度扩展键（`rdpid`/`cldemote`/`movdir`/`ptwrite`/`uintr`/`waitpkg`/`lkgs`），`[isa]` 达 **64/64**，下一批新增键前须先扩容掩码；`umonitor`/`movdir64b`/`enqcmd(s)` 因需要「操作数即地址」的 `0x67` 发射与寄存器宽度↔地址尺寸配对，留待下一批 | Accepted | `tools/cpus.dat` / `tools/insns.dat` / `tools/xref_access.dat` / `src/lang_cpu_tables.h` / `src/lang_insn_tables.h` / `tests/compare_nasm/nasm_syntax_matrix.py` / `tests/unit/test_lang_asm.c` / `tests/unit/test_lang_disasm.c` / `docs/syntax-v0.1.md` |

> 0001 ~ 0006 为 2026-11-15 **回溯型 ADR**：记录的是既有实现中已经生效
> 的决策，出处见各文件「依据」节。回溯型 ADR 不改变任何行为，只把
> 分散在设计与规范文档中的理由集中留痕。此后的新决策走
> `Proposed → Accepted` 流程。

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

`tests/check_docs.py` 会验证：ADR 编号连续、frontmatter 完整、状态合法、
索引与实际文件一致、正文引用的 `ADR-NNNN` 都能在索引中找到。
