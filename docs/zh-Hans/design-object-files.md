---
title: Tatum 目标文件输出设计（ELF64 与 COFF）
doc_id: DESIGN-OBJ
version: 0.37
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-29
category: design
source_of_truth: true
---

# Tatum 目标文件输出设计（P9：ELF64 与 COFF）

> 本文档记录 P9"目标文件输出"阶段的设计决策与理由，供实现与审核对照。本阶段只实施 ELF64；COFF/Mach-O 沿用本文档的输出生成架构另行实施。语言行为以本文档与 [`docs/syntax-v0.1.md`](syntax-v0.1.md)（实施后同步更新）为准。状态：**已定稿**。

- 更新日期：2026-11-10
- 依据：[`docs/plan/roadmap.md`](plan/roadmap.md) §12（P9）、[`docs/high-level-design.md`](high-level-design.md)、[`docs/syntax-v0.1.md`](syntax-v0.1.md) 第 9 节、ELF64 System V ABI 规范。

## 1. 范围与验收基准

- **目标**：产出标准 ELF64 ET_REL 目标文件，可被 GNU ld / lld 链接成可执行文件或共享库。
- **验收基准**：
  1. 与 NASM `-f elf64` 输出做结构交叉核对（节/符号/重定位语义一致，文件布局不必逐字节相同）；
  2. 实际链接冒烟测试（ld 或 lld 链接本汇编器产出的目标文件）；
  3. 全部既有测试不回归（flat binary 字节行为不变）。
- **不纳入本阶段**：ET_EXEC 可执行输出、Mach-O、elf32、16/32 位输出、common 符号、TLS。符号 `type` 指令已随 ADR-0046 于 2026-11-19 落地（见 §3.1），COFF 见 §7。

## 2. 已定设计决策（用户已确认）

| # | 决策 | 内容 | 理由 |
| --- | --- | --- | --- |
| D1 | 验收基准 | 可被真实链接器（ld/lld）链接的 ET_REL | 用户选择 |
| D2 | 语法方向 | 语义自研 + 普适关键词（保留 `global`/`extern` 与 `section` 名字） | 与 `#` 语言"明确优于隐式"原则一致；交叉核对双写成本小 |
| D3 | 节属性语法 | 括号参数表：`section .text(exec, align=16)`，旗标裸词、键值 `name=value` | 与 `#macro`/`#expr` 参数表风格同构 |
| D4 | `org` 与 elf64 | elf64 下报错 `org requires flat binary output`；flat binary 不变 | ET_REL 节偏移从 0 开始、地址由链接器决定；`$` 仍可用 |
| D5 | 默认节属性 | `.text`→exec+alloc（对齐 16）、`.data`→write+alloc、`.bss`→nobits+write+alloc（对齐 8）、`.rodata`→alloc（对齐 8）；其余节名统一默认 alloc/progbits/noexec/nowrite/align=1；**内容抬升**：db/dw/dd/dq 与 float/double 把当前节对齐抬到 1/2/4/8（ADR-0031 D6）；显式属性独立覆盖 | 生态共识（GAS/LLVM 同款），防 segfault 与 bss 静默陷阱；`.data` 对齐不足会让 `dq`/`vmovdqa` 落不到自然边界 |
| D6 | 实现架构 | 第二趟产出"节缓冲 + 符号表 + 重定位表"中间表示；`bin`/`elf64` 两个 writer 消费；表达式求值升级为 `(常量, 符号引用集)` | 职责边界清晰，flat binary 行为由既有测试锁定，后续格式只增 writer |
| D7 | 非 mov 指令立即数引用符号 | elf64 下报错（初版只支持表 B 形态：db 系列、mov r64/r32、分支、内存操作数、`$`） | 范围最小、语义明确；后续阶段扩展 |
| D8 | 基址/变址寄存器 + 符号位移 | elf64 下 `[rbx+sym]` 等报错（只支持纯符号地址 `[sym+off]` 与 `[abs sym]`） | 初版只覆盖表 B 形态 |
| D9 | `常量 − sym` 语义 | 加数 = 常量部分，链接结果 = S + addend（符号恒以正号参与；`-sym`、`5 - sym` 均如此）。与 NASM 行为一致，便于交叉核对 | 重定位公式只有 S + A |
| D10 | nobits 节内数据 | db/dw/dd/dq/float/double 与指令在 nobits 节中报错 `cannot emit data in nobits section '<name>'`（resb 与 align 填充除外） | NASM/GAS 同款行为，防静默丢失数据 |

## 3. 语言语法与语义设计（已定稿）

### 3.1 `global` / `extern`

- 语法：`global name[, name...]`、`extern name[, name...]`，逗号分隔标识符列表；`.name` 形式按 9.4 引用规则先归属到当前归属基。
- **声明与引用的顺序**：
  - `global x` 允许写在 `x:` 定义之前（前置声明）；第一趟末校验 `x` 在文件中有定义。
  - `extern` 是文件作用域声明：对符号的引用可以出现在 `extern` 声明之前；声明顺序不影响输出（符号表与重定位与顺序无关）。
  - 两趟架构下 `undefined symbol` 在第一趟末统一判定：符号既无定义、也无 extern 声明才报错（与现有标签前向引用规则一致）。
- 校验规则（第一趟末统一执行）：
  1. `global x` 且 `x` 未在文件中定义 → 报 `global symbol 'x' is not defined`。
  2. `extern x` 且 `x` 在文件中有定义 → 报错（extern 与定义冲突）。
  3. 同一符号同时 `global` 和 `extern` → 报错。
  4. 重复 `extern x` / 重复 `global x` → 幂等，允许。
  5. 无隐式 extern：未定义且未声明 extern 的符号引用维持现有 `undefined symbol` 报错。
- 符号表：声明的 extern 即进符号表（`SHN_UNDEF`），即使从未被引用；被引用时按 3.3 规则生成重定位。
- `global` 的符号在 ELF 中 binding=GLOBAL，其余标签 binding=LOCAL。符号 type 默认 `STT_NOTYPE`，由 `type name kind` 指令改写（ADR-0046）：`function` → `STT_FUNC`、COFF `Type = 0x0020`；`object` → `STT_OBJECT`、COFF `Type = 0`。可作用于任意符号（定义或 extern），不要求 `global`；`st_size` 仍恒 0。
- flat binary 下 `global`/`extern` 一律报错（`'global' requires an object format (elf64 or win64)`，与 D4 的 org 报错一致）；COFF 侧对应 `StorageClass`：全局与 extern 为 `EXTERNAL`，本地为 `STATIC`（见 §7.4）。

### 3.2 节属性语义

- 属性集（初版）：
  - 类型：`progbits`（默认，有文件内容）| `nobits`（无文件内容，仅占大小）；互斥，同现报错。
  - 旗标：`exec`、`write`、`alloc`；布尔，独立覆盖默认值。
  - `align=N`：N 为正的 2 的幂，默认取该节的自然对齐（见规则 2）。
- 规则：
  1. 属性只在节首次出现时声明；重开已有节时再写属性报错 `section '.x' attributes already declared`（防静默覆盖）；重开时不写属性 = 纯切换（现状行为不变）。
  2. 公认默认（D5）：精确拼写 `.text`→exec+alloc（自然对齐 16）、`.data`→write+alloc、`.bss`→nobits+write+alloc（自然对齐 8）、`.rodata`→alloc（自然对齐 8），均为 progbits 类型（`.bss` 除外）；其余节名（节名区分大小写，与现状一致）统一默认 alloc/ progbits/noexec/nowrite/align=1。**内容抬升**（ADR-0031 D6）：`db`/`dw`/`dd`/`dq` 与 `float`/`double` 把当前节的 `max_align` 抬到元素宽度 1/2/4/8，最终 `sh_addralign` 取三者最大值。显式属性独立覆盖。
  3. 隐式默认节（从不写 `section`）即 `.text`，沿用其公认默认：零属性源文件用 `-f elf64` 汇编即得可链接、可运行的代码节。
  4. `resb` 系列：`nobits` 节中不写文件字节、仅增大 `sh_size`；`progbits` 节中写零（与 flat binary 现状一致）；`align` 的填充字节在 `nobits` 节中同样不写文件字节。
  5. 节内 `align n`：elf64 下 `sh_addralign` 取节内最大对齐值；文件内仍填 fill 字节。
  6. flat binary 下写节属性报错 `section attributes require elf64 output`（与 D4 同风格）。

### 3.3 寻址默认与重定位产生规则

表达式求值器升级为产出"常量值 + 符号引用集"。

**A. 表达式级规则**：

| 表达式形态 | elf64 下的结果 |
| --- | --- |
| 纯常量（数字、同节标签差、`$` 与同节标签之差） | 常量，无重定位 |
| `sym`、`sym±常量`、`常量±sym`（sym 为标签或 extern） | 重定位：对 sym，加数=常量部分 |
| `$`、`$`±常量（作为写入值） | 对节符号的重定位，类型按写入宽度 |
| `sym1 - sym2`（均定义且**同节**） | 常量（汇编期可算差），无重定位 |
| `sym1 - sym2`（跨节） | 报错（初版不支持，ET_REL 无对应重定位语义） |
| `sym1 + sym2`、`ext1 - ext2`、含符号的乘除等 | 报错（extern 只能 ± 纯常量） |

**B. 写入形态 → 重定位类型表**：

| 写入形态 | 重定位 | 加数 |
| --- | --- | --- |
| `db`/`dw`/`dd`/`dq sym+off` | `R_X86_64_8/16/32/64` | off |
| `mov r64, sym`（64 位目标立即数） | `R_X86_64_64`（强制 movabs 形式，不用 C7 imm32sx） | 0 |
| `mov r32, sym` | `R_X86_64_32` | 0 |
| 直接 `call`/`jmp`/`jcc sym` | `R_X86_64_PLT32`（本地标签同样产生，不消解） | `disp字段值 − 4` |
| 内存 `[sym+off]`（默认 RIP-relative） | `R_X86_64_PC32` | `off − 4` |
| `[abs sym]`（显式绝对） | `R_X86_64_32S` | 0 |
| `$` 写入数据/立即数 | 对节符号（SECTION 符号）重定位，类型按宽度 | 偏移值 |

- elf64 下**任何**符号引用（含本地标签）都产生重定位，不消解（本地标签同样产生重定位，不消解；与 NASM 的本地标签消解及 `call extern` 默认 PC32 不同，差异见第 6 节交叉核对）；唯一消解语境是"同节标签差"。
- 带重定位的字段不做值域检查（链接期才知值）；纯常量保持现有值域检查。
- `float`/`double`、指令 imm8 等含符号引用一律报错。
- PC 相关公式：`addend = 字段值 − 4`（disp 字段写用户位移，addend 补偿 RIP 的 +4）。
- rel8 短分支：本地标签松弛照旧（两趟后距离确定 → 直接编码，无重定位）；extern 目标固定 near。

**C. 寻址默认**：

- elf64 下内存操作数默认 RIP-relative（`mov rax, [sym]` 即 `[rel sym]`），显式覆盖 `[rel ...]`/`[abs ...]`；flat binary 保持现有绝对寻址不变。
- 与 NASM/GAS 默认 abs 不同：SysV x86-64 惯例（PIE 友好、代码更小）；交叉核对时 NASM 侧写 `default rel`。此差异写入规范。

## 4. 输出生成架构（方案 D6 展开）

- `lang_asm_assemble` 增加格式参数（`opt->format`: `BIN`/`ELF64`）。两趟期间地址计算处区分格式：elf64 下符号值 = 节内偏移（`org_base=0`、`file_off=0`），bin 模式保持现状。
- 第二趟产出中间表示：
  - 节数组：`{名称, 字节, 属性, 重定位表}`；
  - 符号表：`{名称, (节, 偏移) | UNDEF, 绑定}`；
  - 每节的 SECTION 符号。
- 新模块 `src/lang_obj.h/.c`（输出生成独立模块，符合 AGENTS.md 模块职责）：中间表示类型 + `bin` writer（节按首现顺序拼接，字节与现状一致）+ `elf64` writer。
- 新语法的解析位置（不动 parser/IR）：
  - `section name(...)` 属性在 `asm_section` 解析（lang_asm.c 内直接消费语句 IR token，与现状 `section`/`cpu` 分发一致）；
  - `global`/`extern` 在语句分发处新增分支；
  - `[rel]/[abs]` 前缀加在内存操作数解析处。
- 重定位收集点：第二趟各"写值"处（数据伪指令、指令立即数、分支、内存操作数）检查表达式是否带符号引用并记录 `{节内偏移, 类型, 符号, 加数}`；侵入面全部在 lang_asm.c 内。

## 5. ELF64 writer 细节

- ELF header：ET_REL、EM_X86_64、ELFCLASS64、LSB、无程序头。
- 节布局（自定，与 NASM 不必逐字节一致）：NULL → 用户节按首现顺序（含空节与 nobits 节，全部输出）→ `.rela.<name>` 紧随对应节 → `.symtab` → `.strtab` → `.shstrtab`。
- 属性映射：`progbits/nobits` → `SHT_PROGBITS/NOBITS`；`exec/write/alloc` → `SHF_EXECINSTR/WRITE/ALLOC`；`sh_addralign` = max(属性 `align=N`, 节内 `align` 指令值, 数据的自然对齐)；`.rela.*` 为 SHT_RELA（entsize 24）、`.symtab` SHT_SYMTAB（entsize 24）；sh_link/sh_info 按 ELF 规则。
- 符号表顺序（NASM 风格）：NULL 符号 → 各节 SECTION 符号 → 用户符号按出现序（binding：global 标签=GLOBAL、其余=LOCAL、extern=GLOBAL+SHN_UNDEF）；`st_value`=节内偏移，`st_size=0`（不算标签距离，链接器不依赖；`type` 只改 `st_info` 的类型半字节，见 ADR-0046 D6）。节符号恒 `STT_SECTION`，用户符号取 `LANG_SYM_*`：`NOTYPE`(0)/`OBJECT`(1)/`FUNC`(2)/`IFUNC`(10)，与 `STT_*` 数值对齐。`st_info` 的绑定半字节取 `LANG_BIND_*`（LOCAL/GLOBAL/WEAK，对齐 `STB_*`），`st_other` 取 `LANG_VIS_*`（DEFAULT/INTERNAL/HIDDEN/ PROTECTED，对齐 `STV_*`）——二者由 NASM 的 `weak` 与 `hidden`/`protected`/`internal`/`default` 声明改写（TC-129 / ADR-0093），默认 GLOBAL/DEFAULT。
- `nobits` 节字节不写入文件（resb 只增长 sh_size）。
- 字符串表初版不去重，直接追加。
- 符号表分组（对"用户符号按出现序"的澄清）：NULL → 各节 SECTION 符号 → 用户 LOCAL 符号按出现序 → 用户 GLOBAL 符号按出现序。sh_info = 首个 GLOBAL 符号下标（ELF 要求 LOCAL 符号连续在前，NASM 同款分组）。
- `.rela.<name>` 仅在该节存在重定位项时输出（NASM 同款）；节布局序列中"紧随对应节"指相对顺序。

## 6. 测试方案与 CLI

**CLI**：新增 `-f, --format <bin|elf64>`（默认 bin）；`--format=elf64` 要求处于汇编模式（`--syntax=tatum` 汇编；`--syntax=nasm|masm|asm86` 经预处理后在内存中汇编或配合 `--no-preprocess`；`-E` 只产出文本并报 `CL006`，ADR-0260），与 `--emit-asm` 互斥报错。

**测试组成**：

1. **单元测试**（新增 `test_lang_obj.c`）：elf64 writer 字节级 golden（布局确定，可精确断言）；错误路径负例全覆盖：`org` 在 elf64 下报错、节属性在 flat 下报错、跨节差、extern 与定义冲突、global 未定义、extern 参与算术、`float`/指令 imm8 带符号引用、rel8 遇 extern 强制 near 等。
2. **交叉核对**：等价源码分别用 Tatum `-f elf64` 与 NASM `-f elf64` 汇编（NASM 侧写 `default rel`），用 MSYS2 `readelf -S/-s/-r` 输出对比节（名/类型/旗标/对齐）、符号（名/绑定/shndx/值）、重定位（偏移/类型/目标符号/加数）语义一致。
3. **链接冒烟**：MSYS2 clang64 `ld.lld -m elf_x86_64` 链接 Tatum 产出的目标文件，验收 = 成功产出 ET_EXEC 且无错误（已用 NASM 对象验证本机工具链可用；Windows 无法运行 ELF 可执行，运行验证留 Linux 侧）。
4. **CTest golden 用例** + 既有用例全量回归（flat binary 字节行为不变）。
5. **符号类型**：单元测试直接断言 `st_info` 的类型半字节与 COFF `Type`；与 NASM 的语义核对走 `tests/manual/check_elf64_cross.py`（人工步骤），该类用例两侧源不同，用 `--nasm-src` 传入 NASM 侧源码。

**工具路径**（本机已验证）：

- NASM：`~/github/netwide-assembler/nasm/build/Release/nasm.exe`
- readelf/objdump：`~/Tools/msys64/usr/bin/readelf.exe` 等
- 链接器：`~/Tools/msys64/clang64/bin/ld.lld.exe`（`-m elf_x86_64`）

**文档同步清单**（AGENTS.md 第 9 节，实施时随代码更新）：

- [`docs/syntax-v0.1.md`](syntax-v0.1.md)：§9.3 节属性语法与默认规则、§9.4 符号解析（global/extern、重定位）、§9.6 限制（org 与 flat 的边界）。
- [`docs/design-frontends.md`](design-frontends.md)：§2 输出与 CLI（`-f`）。
- [`docs/high-level-design.md`](high-level-design.md)：模块列表新增 `lang_obj`（输出生成）。
- [`docs/plan/roadmap.md`](plan/roadmap.md) §12：P9 从「展望」转为进行中/完成记录。
- [`docs/testing.md`](testing.md)：测试规模数字同步。

## 7. COFF（win64）writer 细节

`-f win64` 产出 COFF AMD64（`Machine = 0x8664`），与 ELF64 共用同一份 `LangObj` 中间表示。决策依据见 ADR-0045，这里只记实现口径。

### 7.1 文件布局

| 段 | 大小 | 说明 |
| --- | --- | --- |
| 文件头 | 20 | `TimeDateStamp = 0`（可复现）、`SizeOfOptionalHeader = 0`、`Characteristics = 0` |
| 节头表 | 40 × N | 顺序即 IR 中节的首次出现顺序 |
| 节数据 | 各节 `bytes.len` | 只写 `PROGBITS`；**首尾相接、不填充**（与 NASM 实测一致） |
| 重定位 | 10 × 各节项数 | 每节连续，`PointerToRelocations` 指向首项 |
| 符号表 | 18 × M | 空符号 → 每节 STATIC 节符号 + 1 个 aux → 其余符号 |
| 字符串表 | 4 + Σ(名+1) | 首 4 字节为表长（含自身），长名字在这里 |

节头字段：`VirtualSize` 恒 0（对象文件）；`SizeOfRawData` 对 `PROGBITS` 写实际字节数、对 `NOBITS` 写节大小且 `PointerToRawData = 0`（NASM 同）。

### 7.2 节特征

`Characteristics = 对齐特征 | 内容特征 | 访问特征`：

- 对齐：`align` 折算成 `IMAGE_SCN_ALIGN_*`（1…8192，越界按 8192）；
- 内容：`.text`（IR 带 `SHF_EXECINSTR`）→ `CNT_CODE`；`NOBITS` → `CNT_UNINITIALIZED_DATA`；其余 → `CNT_INITIALIZED_DATA`；
- 访问：代码节 `MEM_EXECUTE|MEM_READ`，可写节 `MEM_READ|MEM_WRITE`，只读数据 `MEM_READ`。

### 7.3 重定位与加数

COFF 没有显式加数，加数隐含在被重定位字段里。现有发射点写进字段的值恰好就是加数，因此 writer **只换类型、不改字段**：

| IR 类型（ELF 常量） | COFF 类型 | 说明 |
| --- | --- | --- |
| `R_X86_64_64` | `ADDR64` (0x01) | `dq sym`、`mov rax, imm64` |
| `R_X86_64_32` / `32S` | `ADDR32` (0x02) | `dd sym`、`[abs sym]` |
| `R_X86_64_PC32` / `PLT32` | `REL32` (0x04) | `[sym]`（RIP 相对）、`call`/`jmp` 外部目标 |
| `R_X86_64_8` / `16` | 无 | **发射阶段报错**：`COFF (win64) has no 8/16-bit relocation` |

PC 相对两条要注意：ELF 的加数是「字段 − 4」（公式 `S + A − P`），COFF 的 `REL32` 公式是 `S + A − (P + 4)`，字段里的常量直接就是 A，所以丢掉那个 −4 即可，最终位移一致。

### 7.4 符号表

- 空符号占下标 0（18 字节全 0）；
- 每个节一个 `IMAGE_SYM_CLASS_STATIC` 符号（`SectionNumber = 节序 + 1`，`Value = 0`）+ 1 个 aux 节定义（`Length`、`RelocCount`、行号数 0、`CheckSum = 0`、`Number = 0`、`Selection = 0`）——链接器做 `SECTION`/ `SECREL` 与 `/Gy` 折叠要读它；
- `section < 0`（extern）→ `EXTERNAL` + 节号 0；`global` → `EXTERNAL` + 节号；其余本地符号 → `STATIC` + 节号；
- `Type` 字段：`function` 写 `0x0020`（`DTYPE_FUNCTION << 4`），其余写 0。NASM 的 win64 后端只认 `function`、拒收 `object`，本实现接受并把 `Type` 写 0（ADR-0046 D4）——`IMAGE_SYM_TYPE_*` 是调试符号的基本类型码，链接器不读，MSVC 对数据符号同样写 0；
- 名字 ≤ 8 字节内联，超过写 `/偏移` 指向字符串表（节名同理）。

### 7.5 与 ELF64 的差异清单

| 项 | ELF64 | COFF（win64） |
| --- | --- | --- |
| 位宽 | 16/32/64 都可（但 16/32 需 flat binary，见 §3.3） | 只有 64，其它位宽直接报错 |
| 加数 | `.rela.*` 显式字段 | 折进被重定位字段 |
| 8/16 位重定位 | 支持 | 无对应类型，报错 |
| 时间戳 / `.file` | 无 | 无（NASM 有，Tatum 刻意不写） |
| 长名字 | `.shstrtab` | 符号/节名共用字符串表，`/偏移` 表示 |

### 7.6 验证口径

**不做整文件逐字节对拍**：NASM 写 `TimeDateStamp`（每次不同）与记录源码绝对路径的 `.file` 符号，逐字节比较必然失败。改为结构对拍（`tests/compare_nasm/coff_struct.py`）：同名的节字节、重定位四元组 `(节名, offset, 类型, 目标符号名)`、全局符号集合 `(名字, 节名, 值, Type)` 三张表相等；`NOBITS` 比大小不比字节。符号 Type 一并比较，`type` 指令（ADR-0046）因此也被覆盖；该类用例两侧源不同（Tatum 写 `type f function`，NASM 只能写 `global f:function`），脚本对每个用例接受可选的第二份源。

## 8. Mach-O（macho64）writer 细节

`-f macho64` 产出 Mach-O x86-64 对象（`MH_OBJECT`），同样消费同一份 `LangObj`。决策依据见 ADR-0047，这里只记实现口径。

### 8.1 文件布局

| 段 | 大小 | 说明 |
| --- | --- | --- |
| 头 | 32 | `magic 0xfeedfacf`、`cputype 0x01000007`、`cpusubtype 3`、`filetype 1`、`flags 0`（`%pragma macho subsections_via_symbols` 时为 `0x2000`）、`reserved 0` |
| `LC_SEGMENT_64` | 72 + 80 × N | 单个无名段：`vmaddr 0`、`fileoff = 32 + sizeofcmds`、`maxprot = initprot = 7` |
| `LC_SYMTAB` | 24 | **完全没有符号时不发**，`ncmds` 随之从 2 变 1 |
| 节数据 | 各 progbits 节 | 按节 `align` 上抬后顺序写，空隙填 0；zerofill 节不占文件 |
| 重定位 | 8 × 各节项数 | 每节连续，`reloff` 指向首项，按 `r_address` **升序** |
| 符号表 | 16 × M | `nlist_64`，本地定义 → 全局定义 → 未定义 |
| 字符串表 | 1 + Σ(名+1) | 首字节 `\0`，按符号表顺序追加，不去重 |

`vmsize = 末节 addr + 末节 size`；`filesize` 覆盖从 `fileoff` 到最后一个 progbits 节末尾的全部字节（含垫在首节前的对齐填充）。节头的 `align` 字段写 `log2(节 align)`；`zerofill` 节 `offset = 0`。

头的 `flags` 只有一位会置：写了 `%pragma macho subsections_via_symbols`（ADR-0094）时写 `MH_SUBSECTIONS_VIA_SYMBOLS`（`0x2000`），其余情况恒 0。同一个 pragma 还按 NASM 语义关闭跳转短形择优（所有 `jmp`/`jcc` 走近形，见 [`design-frontends.md`](design-frontends.md) §2）；两者是同一开关的两半，writer 只看对象上的 `macho_subsections_via_symbols` 字段。macho32 同款。

### 8.2 节名映射

| IR 节名 | 段名 | 节名 | 节类型位 |
| --- | --- | --- | --- |
| `.text` | `__TEXT` | `__text` | `S_REGULAR \| PURE_INSTRUCTIONS \| SOME_INSTRUCTIONS` |
| `.data` | `__DATA` | `__data` | `S_REGULAR` |
| `.bss` | `__DATA` | `__bss` | `S_ZEROFILL` |
| `.rodata` | `__TEXT` | `__const` | `S_REGULAR` |
| 其余 `.foo` | `__DATA`（IR 带 `SHF_EXECINSTR` 则 `__TEXT`） | `__foo` | 同上规则 |

节内有重定位时追加 `LOC_RELOC | EXT_RELOC`（NASM 同）。拼接后的节名（含 `__` 前缀）超过 15 字符时报 `section name '__…' is longer than 15 characters in Mach-O`，不截断。

### 8.3 重定位与加数

| IR 类型 | Mach-O 类型 | `pcrel` | `length` | 说明 |
| --- | --- | --- | --- | --- |
| `R_X86_64_64` | `UNSIGNED` (0) | 0 | 3（8 字节） | `dq sym` |
| `R_X86_64_PC32` | `SIGNED` (1) | 1 | 2（4 字节） | `[sym]`（RIP 相对） |
| `R_X86_64_PLT32` | `BRANCH` (2) | 1 | 2（4 字节） | `call`/`jmp` 外部目标 |
| `R_X86_64_32` / `32S` | 无 | — | — | **发射阶段报错**：`has no 32-bit absolute relocation` |
| `R_X86_64_8` / `16` | 无 | — | — | **发射阶段报错**：`has no 8/16-bit relocation` |

`info` 字的打包：`symnum` 低 24 位、`pcrel` bit24、`length` bit25–26、`extern` bit27、`type` bit28–31。`extern = 0` 时低 24 位放**节号**（1 基），那是「重定位目标是节符号」的本地形式。

**加数不重写**：Mach-O 没有显式 addend，`SIGNED`/`BRANCH` 的语义是「从**指令末尾**起的 32 位位移」（`S + A − (P + 4)`，同 COFF `REL32`），字段里就是 A，因此 writer 不动节字节。

32 位绝对寻址的诊断与其他格式共用 `reloc_add()` 这一个关口（`reloc_type_supported()`），所以 `dd sym`、`mov eax, sym`、`[abs sym]` 三条路径都会在发射期带行列号报错。

### 8.4 符号表

`nlist_64`：`n_strx u32` + `n_type u8` + `n_sect u8` + `n_desc u16` + `n_value u64`。`n_type`：本地定义 `N_SECT`(0x0e)、全局定义 `N_SECT|N_EXT`(0x0f)、未定义 `N_UNDF|N_EXT`(0x01)；NASM `private_extern` 只给**已定义**符号再加 `N_PEXT`(0x10) → `0x1f`，未定义的 extern 仍是 `0x01`（TC-129 / ADR-0093）；`n_sect` 为 1 基节号，未定义写 0；`n_desc` 恒 0。节符号不进 Mach-O 符号表（那边没有这个概念），只写用户符号。

`type` 指令（ADR-0046）在 macho64 下**接受但不产生任何字节**：`nlist_64` 没有 size 字段，也没有函数/对象类型位。

### 8.5 与 NASM 的差异清单

| 项 | Tatum | NASM 3.02 |
| --- | --- | --- |
| 节 `align` / 节间缝隙 | 真实对齐（16/8），文件里填 0 | 一律 0，首尾相接 |
| 节内重定位顺序 | `r_address` 升序 | 创建顺序（实测是降序） |
| 纯 `.bss` 源的 `__text` | 不补 | 补一个 `size 0` 的 |
| 未知节名 | 自动映射（`__foo`） | 报 `unknown section name`，要两段式 `section __DATA,mysec` |

### 8.6 验证口径

不做整文件逐字节对拍：上面第 1、2 两条使 `addr`/`offset`/`vmsize`/ `filesize` 全部错位。改为结构对拍（`tests/compare_nasm/macho_struct.py`），比五组事实：头字段（`magic` 到 `sizeofcmds`）、单个无名段的 `vmaddr`/`maxprot`/`initprot`、节的 `(sectname, segname, size, flags, 字节)`、重定位**集合** `(节名, 节内 offset, pcrel, length, extern, type, 目标符号名)`、符号**集合** `(名字, n_type, 节名, n_value − 节 addr)`。

`type` 用例两侧源不同：Tatum 写 `type f function`，NASM 的 macho64 没有符号类型语法，断言的是「加了 `type` 产物逐字节不变」。

## 9. 32 位目标文件（elf32 / win32 / macho32）

`-f elf32` / `-f win32` / `-f macho32` 产出 i386 对象，消费同一份 `LangObj`。决策依据见 ADR-0048，这里只记实现口径。

### 9.1 共同口径

| 项 | 规则 |
| --- | --- |
| `bits` | 三种格式**只接受 `bits 32`**，且缺省就是 32；`bits 16`/`bits 64` 报 `format 'elf32' requires bits 32` |
| `[sym]` | 32 位没有 RIP-relative：无基址的符号位移是**绝对** `disp32`（`R_386_32`/`DIR32`/`VANILLA pcrel=0`），`[abs sym]` 与之等价 |
| `mov eax, [g]` | 命中 `A0–A3`（moffs），偏移字段走重定位；与 `dd g` 同一套映射 |
| `dq sym` | **发射期拒收**：`<fmt> has no 64-bit relocation; use 'dd' or a 64-bit output format` |
| `db`/`dw` 的符号 | elf32（`R_386_8`/`R_386_16`）与 macho32（`VANILLA` len=0/1）支持；win32 报 `COFF (win32) has no N-bit relocation` |
| 加数 | ELF32 的 REL 无显式加数 → writer 把 `addend` 回填进字段；COFF/Mach-O 仍「加数不重写」 |
| 对齐与排序 | 沿用 64 位口径：节 `addr`/`offset` 按 `align` 上抬填零、节内重定位按 `addr` 升序 |

COFF 与 Mach-O 的 32 位 writer 是 `coff_write(obj, out, is64)` / `macho_write(obj, out, is64)` 的 `is64 = false` 分支——**同形结构只有一份代码**，差异只有几个常量和一张重定位映射表。

### 9.2 ELF32（elf32）

| 段 | 大小 | 说明 |
| --- | --- | --- |
| `Ehdr` | 52 | `ELFCLASS32`、`EM_386`(3)、`ET_REL`、`e_ehsize 52`、`e_shentsize 40` |
| 节数据 | 各 progbits 节 | 按 `align` 上抬填零；NOBITS 不占文件 |
| `.rel.<name>` | 8 × 项数 | 紧随用户节之后；`link` = `.symtab` 下标、`info` = 目标节下标、`entsize` 8、`sh_addralign` 4 |
| `.symtab` | 16 × N | `Elf32_Sym`：`name/value/size u32` + `info/other u8` + `shndx u16` |
| `.strtab` / `.shstrtab` | 1 + Σ | 与 64 位同构 |

节顺序：NULL → 用户节（IR 首现顺序）→ `.rel.<name>` → `.symtab` → `.strtab` → `.shstrtab`（与 ELF64 writer 一致；NASM 的节序号不同，但序号无语义）。

`r_info` 是 `sym << 8 | type`（**不是** ELF64 的 `sym << 32`）。

### 9.3 COFF i386（win32）

结构与 win64 完全相同（文件头 20、节头 40、符号 18、重定位 10），只有两处不同：

| 项 | win32 |
| --- | --- |
| `Machine` | `0x014C` |
| 重定位类型 | `R_X86_64_32`/`32S` → `IMAGE_REL_I386_DIR32`(0x6)、`PC32`/`PLT32` → `IMAGE_REL_I386_REL32`(0x14)；8/16 位没有可用类型（发射期拒收） |

`TimeDateStamp = 0`、不写 `.file`（可复现）；空符号 + 每节 1 个 `STATIC` 节符号 + 1 aux 与 win64 共用同一段代码。

### 9.4 Mach-O i386（macho32）

| 段 | 大小 | 说明 |
| --- | --- | --- |
| 头 | 28 | `magic 0xfeedface`、`cputype 7`、`cpusubtype 3`、`filetype 1`、`flags` 同上（`0` 或 `0x2000`）（无 `reserved`） |
| `LC_SEGMENT` | 56 + 68 × N | 字段各窄一半；`vmaddr 0`、`prot 7/7` |
| `LC_SYMTAB` | 24 | 无符号时不发 |
| 节数据 | 各 progbits 节 | 按 `align` 上抬填零，zerofill 不占文件 |
| 重定位 | 8 × 项数 | `r_address` 升序 |
| 符号表 | 12 × M | `nlist`：`n_strx u32` + `n_type u8` + `n_sect u8` + `n_desc u16` + `n_value u32` |

重定位：i386 **只有 `GENERIC_RELOC_VANILLA`(0)**，语义全在 `pcrel`/`length` 里：

| IR 类型 | `pcrel` | `length` | 说明 |
| --- | --- | --- | --- |
| `R_X86_64_32`/`32S` | 0 | 2（4 字节） | **合法**——32 位镜像里绝对地址是常态（与 macho64 相反） |
| `R_X86_64_PC32`/`PLT32` | 1 | 2 | `call`/`jmp`/`[sym]` |
| `R_X86_64_16` | 0 | 1 | `dw sym` |
| `R_X86_64_8` | 0 | 0 | `db sym` |
| `R_X86_64_64` | — | — | 发射期拒收 |

### 9.5 与 NASM 的差异清单

| 项 | Tatum | NASM 3.02 |
| --- | --- | --- |
| pc 相对字段的加数 | 写 0（与自家 macho64 一致，靠重定位） | macho32 写 `0 − 指令末尾偏移`（`call` → `fbffffff`） |
| 本地符号重定位 | ELF32 指向真实符号、字段写 0 | 指向节符号、字段写节内偏移 |
| macho32 本地目标的 `extern` 位 | `extern=1` + 符号下标 | `extern=0` + 节号 |
| 节 `align` / 缝隙 | 真实对齐，填 0 | macho32 恒 0、elf32/win32 按元素宽度 |
| ELF32 节序号 | 用户节 → `.rel.*` → `.symtab`… | `.text`/`.data`/`.shstrtab`/`.symtab`/`.strtab`/`.rel.*` |
| COFF 的 `.rodata` 节 flags | 数据/可读 | 当代码节（`0x60500020`） |
| COFF 空符号 | 写（`IMAGE_SYM_CLASS_NULL`） | 不写 |

前三条都只影响字段里的加数/目标编码，**重定位语义等价**；有 ld 真机验证后按实际接受情况统一（ADR-0048 §5 第 3、4 条）。

### 9.6 验证口径

同一份源喂三种格式，与 NASM 同格式产物比结构（`tests/compare_nasm/obj32_struct.py`，4 个用例 × 3 格式）：格式标识与结构尺寸、节的 `(名字, 大小, 字节)`、重定位集合 `(节名, 字段偏移, 归一类型, 目标)`、符号集合 `(名字, 绑定, 所在节, 节内值[, COFF Type])`。

- **重定位字段先清零再比字节**：加数放哪儿是格式细节（9.5 前三条）。
- 已定义目标折成「节 + 节内有效偏移（符号值 + 字段值）」，未定义目标比符号名。
- 不比 `align`、节文件偏移、Mach-O 的 `addr` 与节 flags 的 `LOC/EXT_RELOC` 位、COFF 的节 flags（ALIGN 位 + `.rodata` 归类差异）。
- win32 的 16/8 位用例要求两侧**都失败**（NASM 也不支持）。

## 10. OMF（16/32 位，omf，ADR-0223 / ADR-0224）

- **范围**：`tatum -f omf` 产出 Intel OMF-51 子集：16 位节供 `tatum-link` 生成 MZ EXE 或 `.COM`；32 位节写 OMF-386 记录，`tatum-link` 读入后生成 PE32（ADR-0225），也可供外部工具链消费。接受 `bits 16` 与 `bits 32`，`bits 64` 报 `AS283`。
- **记录**：`THEADR`（模块名 `tatum`）→ `LNAMES` → `SEGDEF*` → `GRPDEF*` → `PUBDEF` → `EXTDEF` → `COMDEF*` → `LEDATA`/`LIDATA`/`FIXUPP`* → `MODEND`；`COMENT` 不写，链接器读取时忽略。
- **长度与校验**：每条记录 `type(1) + length(2, 含 checksum) + data +checksum(1)`；`length` 含 checksum，整条记录字节和 mod 256 为 0。`SEGDEF` 的段名/类名/overlay、`PUBDEF` 的 group/segment、`EXTDEF`/`PUBDEF` 的 type index、`FIXUPP` 的 frame/target datum 均为 1 或 2 字节变长索引（`0x80 | 高 7 位` 加低 8 位）。
- **段**：`SEGDEF` 的 ACBP 写 `0x68`（paragraph 对齐、public 组合，16 位节）或 `0x69`（同一组合加 P=use32，32 位节）；段长、名字与类名来自 `LangObjSection`；可执行段类名 `CODE`、`NOBITS` 段类名 `BSS`、其余 `DATA`。`LEDATA` 每 1 KiB 一条，被修正字段不跨块边界。
- **位宽与记录宽度（ADR-0224）**：节级 `bits` 决定 SEGDEF 的 P 位；段长 ≤ `0xFFFF` 用 `SEGDEF(0x98)` + 2 字节长度，超过用 `SEGDEF32(0x99)` + 4 字节长度；`PUBDEF` 同段偏移全 ≤ `0xFFFF` 用 `0x90`，否则整条用 `0x91` + 4 字节偏移；`LEDATA`/`LIDATA` 按块偏移选 `0xA0`/`0xA2`（2 字节）或 `0xA1`/`0xA3`（4 字节），`LIDATA32` 的 Repeat Count 为 4 字节、Block Count 仍 2 字节；含 32 位节时 `MODEND` 写 `0x8B`。同一节内多次 `bits` 以最后一次为准（OMF 的段属性只有一位）。
- **重复数据**：1 KiB 块内周期为 1–4 字节、展开长度至少 8 字节且为周期整数倍的重复串写 `LIDATA`（16 位节 `0xA2`、32 位节按偏移 `0xA2/0xA3`，ADR-0223 D13 / ADR-0224 D4）：`Repeat Count = 展开长度 / 周期`、`Block Count = 0`、字面 `count = 周期` 后跟周期字节；重定位字段（2 或 4 字节）旁路为 `LEDATA`，`FIXUPP` 紧随其数据记录。只写平铺字面块，不写嵌套块。
- **组**：`--syntax nasm` 的 `group <name> <sec>...` 写 `GRPDEF`（`0x9A`）：组名 `LNAMES` 索引 + 每个成员 `0xFF + SEGDEF 索引`。组名同时登记为 `section == LANG_SEC_GROUP` 的符号，`mov ax, dgroup` 产出 target 为组的段基址修正。组 frame 的组内偏移修正仍只按 16 位字段处理。
- **符号**：全局已定义符号写 `PUBDEF`（group 字段为所属组索引，无组写 0），未定义外部符号写 `EXTDEF`；局部符号不发布，引用本文件定义的符号时 `FIXUPP` 直接指向其 `SEGDEF`，目标偏移留在字段（绝对）或 Target Displacement（PC 相对）里。
- **公共符号**：`--syntax nasm` 的 `common name size[:align]` 写 `COMDEF`（`0xB0`，ADR-0223 D11）：`name` + type index `0` + data type `0x61`（near）+ communal length `size/align` + segment alignment `align`，数值用 `0x81/0x84/0x88` 变长编码。外部索引空间固定“先全部 `EXTDEF`、后全部 `COMDEF`”，`FIXUPP` 引用公共符号用外部目标（16 位偏移 `0x56`、`SEG` 为 `0x56` + `LOC=2`）。纯 16 位模块的 `size` 必须是 `1..65535`；含 32 位节时放开到 `0xFFFFFFFF`（ADR-0224 D7）。`align` 默认 1 且必须整除 `size`，否则 `AS285`。
- **修正**：内部 `LANG_R_X86_64_16` 写 16 位段内偏移（M=1）；目标在组内时 frame 写组（`FIXDAT=0x14` + 组索引 + 段索引），否则 `FIXDAT=0x54` 段目标 / `0x56` 外部目标。`LANG_R_X86_64_PLT32` 写近 call/jmp 的 PC 相对（M=0；段目标用 `FIXDAT=0x50` + 目标位移，外部目标用 `0x56`）。`LANG_R_SEG16`（`SEG sym` 与裸组名）写段基址修正（`LOC=2`、M=1、无目标位移，字段写 0）：组名或组内符号的 target 是组（`FIXDAT=0x55` + 组索引），其余为 `0x54` 段 / `0x56` 外部。32 位节的 4 字节段基址用 `LANG_R_SEG32` 写 `LOC=13`（M=1、无目标位移、字段 4 字节 0，ADR-0230）：段目标 `0x54`、外部目标 `0x56`，组目标在发射期报 `AS020`；2 字节字段仍走 `SEG16`/`LOC=2`。32 位节（ADR-0224 D6）另有 `LANG_R_X86_64_32`/`32S`（`LOC=9`、M=1）与 32 位 `PLT32`（`LOC=9`、M=0），记录用 `FIXUPP32(0x9D)`、目标位移 4 字节；16 位节仍用 `0x9C`/2 字节。
- **远指针**（ADR-0229）：`jmp/call far <sym>` 只在 `-f omf` 的 `bits 16/32` 接受，`sym` 是本文件标签、`extern` 或 `common` 符号（组名报 `AS282`，带宽度前缀报 `AS058`）。内部类型 `LANG_R_FAR16` 写 16:16 指针（2 字节偏移 + 2 字节选择子），`LANG_R_FAR32` 写 48 位指针（4 + 2）。字段口径与 NASM 的偏移半一致：偏移字段写「符号偏移 + 加数」、选择子写 0；`FIXUP` 为 `M=1`、`P=1`、`FRAME=5`（目标 frame），段目标 `FIXDAT=0x54`、外部目标 `0x56`。16 位节写单条 `LOC=3`（`0x9C`），32 位节写单条 `LOC=11`（`0x9D`）；整个指针在一个 `LEDATA` 块内，不跨 1 KiB 边界，重复串旁路。8 位与 64 位重定位在发射期报 `AS020`。
- **诊断**：`AS020`（OMF 无对应重定位）、`AS283`（OMF 只接受 bits 16 或 bits 32）、`AS284`（`group` 声明无效）、`AS285`（`common` 声明无效）、`OB004`（段长/符号偏移超过对应位宽或名字超过 255 字节）。
- **与 NASM 的差异**：不写 NASM 的 `COMENT` 与“The Netwide Assembler”注释；段默认 paragraph 对齐（NASM 默认 byte）；`THEADR` 模块名固定 `tatum`；`MODEND` 不带起始地址；重复串写 `LIDATA`（NASM 3.02 仍写 `LEDATA`）；NASM 的 OMF 段名去掉前导点（`.text` → `text`），`tatum` 保留源名。远指针（ADR-0229）NASM 写 `LOC=9`/`LOC=1` + `LOC=2` 两条，`tatum` 写单条 `LOC=11`/`LOC=3`；偏移字段与加数口径相同，链接结果按语义归一后一致。除这些登记差异外，记录布局、变长索引与 `FIXUPP` 位域与 NASM `-f obj` 一致。
- **验证**：`tests/unit/test_lang_omf.c` 逐记录核对字节与校验和（含 16/32 位记录选择、`LIDATA` 记录体与重定位旁路）、`tests/link/dos_omf_e2e.py` 做 16 位结构 Golden 并在有 NASM 时交叉读取 `nasm -f obj` 产物、`tests/link/omf32_writer.py` 对 32 位记录做结构 Golden 并与 NASM 的 `use32` 产物比较语义模型，`tests/link/omf32_link.py` 做 OMF-386 → PE32 的结构与运行 Golden（含 NASM `use32` 互操作与负例）。

## 11. 未决事项

- 无（CLI、测试方案已随第 6 节定稿；32 位三格式见第 9 节）

## 13.2 Mach-O、OMF 与归档分派（ADR-0283 D8 / TC-466）

- **TLS 节契约（ELF64）**：`.tdata` 为 `SHF_ALLOC | SHF_WRITE | SHF_TLS`（`0x403`）的 PROGBITS
  节，`.tbss` 为同标志的 NOBITS 节，默认对齐 8；其中的符号类型为 `LANG_SYM_TLS`（`STT_TLS`，6）。
  `wrt ..tpoff` 生成 `R_X86_64_TPOFF32`（23）的 4 字节非 PC 重定位，加数为符号值；宽度或 PC
  相对误用报 `AS256`，非 ELF64 格式（含 ELF32）报 `AS020`。
- **Mach-O 符号视图（`src/nm/nm_macho.c`）**：读取小端 64/32 位 `MH_OBJECT` x86 文件；地址取
  `n_value`；节字母按节标志/段映射：`__TEXT,__text` 或指令节 → `T`/`t`，`__data` → `D`/`d`，
  `__bss`/`S_ZEROFILL` → `B`/`b`，`__const` 与其他只读节 → `R`/`r`，`N_ABS` → `A`/`a`；
  `N_UNDF` 值为 0 → `U`、非 0 → `C`；弱定义（`N_EXT | N_WEAK_DEF`）→ `W`/`V`，其他 → `?`；
  `N_STAB` 调试项跳过。宽度 64 位 16 位十六进制、32 位 8 位；`-S` 大小恒为 0。fat/universal、
  大端、非 x86 或非 `MH_OBJECT` 报 `NM004`，损坏报 `NM003`。
- **OMF 符号视图（`src/nm/nm_omf.c`）**：解析 `THEADR`（必须首个）、`LNAMES`、`SEGDEF`/`SEGDEF32`、
  `PUBDEF`/`PUBDEF32`、`EXTDEF`、`COMDEF`、`MODEND` 并校验记录框架与校验和。`PUBDEF` 字母按段
  类名：`CODE` → `T`，`BSS`/`STACK` → `B`，`CONST` 与其他只读类 → `R`，其余 → `D`；地址为段内
  偏移。`EXTDEF` → `U`。`COMDEF`（`dtype 0x61`）→ `C`，地址 `len * align`。纯 16 位模块宽度
  4 位十六进制，含任一 32 位段（`acbp` P 位）时为 8 位；`-S` 大小恒为 0；损坏 OMF 报 `NM003`。
- **归档分派（`src/nm/nm_archive.c`）**：独立文件与归档成员按内容魔数而非文件名分派：ELF
  （`7F ELF`）、COFF（`0x014C`/`0x8664`）、小端 Mach-O（`0xFEEDFACF`/`0xFEEDFACE`）、OMF
  （首记录字节 `0x80`）。归档输出头为 `member:` 或 `path:member:`；GNU/SVR4、Microsoft 与
  Darwin/BSD 归档均经 `ar_lib.c` 读取。
- **验证**：`tests/nm/nm_e2e.py` 覆盖 ELF `.tdata`/`.tbss` 字母、Mach-O 64/32 与 OMF 16/32 列表
  与过滤、`NM003`/`NM004` 负例，以及经 `tatum-ar` 打包的归档分派。
