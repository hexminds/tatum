---
title: ELF64 可执行文件链接（静态与 glibc 动态）
adr_id: ADR-0220
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: true
---

# ADR-0220 ELF64 可执行文件链接（静态与 glibc 动态）

- **状态**：Accepted（2026-12-10 用户批准开工）
- **日期**：2026-12-10
- **影响范围**：`tatum-link` 的 ELF64 输出契约与 CLI（新增 `--dynamic-linker`）、
  `src/link/` 新模块、`LK` 诊断号段、设计/测试/状态文档
- **相关**：[ADR-0219](0219-linker-introduction.md) D5 第 2 阶段；
  [`design-object-files.md`](../design-object-files.md) §5（ELF64 ET_REL）；
  [`design-linker.md`](../design-linker.md)

## 1. 背景与问题

ADR-0219 已授权 `tatum-link` 分五阶段落地，第 1 阶段（TC-308）
完成 COFF AMD64 → PE32+。第 2 阶段要求把 `tatum -f elf64` 产出的
ELF64 ET_REL 链接为 Linux x86-64 可执行文件，并按 D4 的要求接入系统库与动态链接。

本阶段必须回答的问题：

1. 输出是固定基址的 `ET_EXEC` 还是 `ET_DYN`（PIE）；入口与段布局如何确定。
2. 如何表达对 glibc 的依赖：读取哪个文件、如何构造
   `.dynsym`/`.dynstr`/`.rela.plt`/`.dynamic`、PLT/GOT 采用惰性还是立即绑定。
3. 未定义的数据符号（copy relocation）
   与符号版本（`printf@GLIBC_2.2.5`）是否在本批实现。
4. CLI 增加哪些选项；`-l` 在 ELF64 语境下的搜索规则。
5. 新增哪些诊断码，既有 `LK` 语义是否泛化。

## 2. 决策

### D1 输入与输出

- 输入：ELF64 `ET_REL`（`EI_CLASS = 64`、`e_machine = EM_X86_64`），
  包括本仓 `tatum -f elf64` 与 ABI 兼容的同类对象；
  读取 `.text`/`.rodata`/`.data`/`.bss` 等节、`.symtab`/`.strtab` 与 `.rela.*`。
- 输出：ELF64 `ET_EXEC`，默认基址 `0x400000`，
  页对齐 `0x1000`；静态与动态两种形态由是否给出 `-l` 决定。
- 入口：`-e <symbol>` 必需，写入 `e_entry`（基址 + 节内偏移）。

### D2 静态链接

- 多个 ET_REL 的同名节按对齐取最大值合并，符号按全局/弱/局部解析，
  重复强定义报 `LK004`，未定义报 `LK005`。
- 支持的重定位：`R_X86_64_64`（`S + A`）、`R_X86_64_PC32`（`S + A - P`）、
  `R_X86_64_PLT32`（有定义时同 PC32）、`R_X86_64_32`、
  `R_X86_64_32S`、`R_X86_64_16`、`R_X86_64_8`；
  32/16/8 位结果必须落在对应无符号或有符号范围内，否则报 `LK008`。
- `GOTPCREL`/`GOTPC32`/`GOT32`/`GOT64`/`GOTOFF64`
  等 GOT 相对重定位本批报 `LK016`，留后续批次（固定基址的非 PIC 代码不需要）。

### D3 动态链接（glibc）

- `-l <name>` 在 ELF64 语境下指向共享库：按 `-L` 目录、
  再按系统目录（`/lib64`、`/usr/lib64`、`/lib/x86_64-linux-gnu`、
  `/usr/lib/x86_64-linux-gnu`、`/lib`、`/usr/lib`）
  搜索；名字依次尝试原样、`lib<name>.so`、`lib<name>.so.6`、
  `lib<name>.so.1`；遇到链接脚本（非 ELF 魔数）跳过继续尝试。
- 打开共享库优先用节头 `SHT_DYNSYM`；
  节头缺失时经 `PT_DYNAMIC` 的 `DT_SYMTAB`/`DT_STRTAB`/`DT_STRSZ`
  与 `DT_HASH`/`DT_GNU_HASH` 计算符号范围后线性扫描，不实现完整哈希查找。
- 未定义符号按名字查库导出（`STB_GLOBAL`/`STB_WEAK` 且 `st_shndx != SHN_UNDEF`）；
  函数与 `STT_NOTYPE`/`STT_GNU_IFUNC` 生成 PLT 导入，
  `STT_OBJECT`/TLS 报 `LK017`（不实现 copy relocation）。
- 动态产物包含：`.interp`（`--dynamic-linker`，
  默认 `/lib64/ld-linux-x86-64.so.2`）、`.plt`、
  `.got.plt`、`.dynsym`、`.dynstr`、`.rela.plt`、
  `.dynamic`，以及程序头 `PT_INTERP` 与 `PT_DYNAMIC`。
- `.dynsym[0]` 为空符号；每个导入函数一项，`st_info = GLOBAL | FUNC`、
  `st_shndx = SHN_UNDEF`、`st_value = st_size = 0`。
- `.rela.plt` 每项 `R_X86_64_JUMP_SLOT`，`r_offset` 为 GOT 槽地址，
  `r_info = sym << 32 | 7`，`r_addend = 0`。
- PLT 桩为 6 字节 `FF 25 <disp32>`，
  `disp32 = GOT槽地址 - (桩地址 + 6)`；调用点的 `PLT32` 重定位指向桩。
- 采用**立即绑定**：`.dynamic` 写入 `DT_FLAGS = DF_BIND_NOW` 与 `DT_BIND_NOW`，
  不实现惰性绑定的 `PLT0` 与 `GOT[1]/GOT[2]` 协议；
  `.got.plt` 仍保留 3 个保留槽，`DT_PLTGOT` 指向其首地址。
- `.dynamic` 条目：`DT_NEEDED`、`DT_STRTAB`、`DT_SYMTAB`、
  `DT_STRSZ`、`DT_SYMENT`、`DT_JMPREL`、`DT_PLTRELSZ`、
  `DT_PLTREL = DT_RELA`、`DT_PLTGOT`、`DT_FLAGS`、`DT_BIND_NOW`，
  `DT_NULL` 结束；`.rela.dyn` 为空时不写 `DT_RELA`/`DT_RELASZ`。
- 不生成 `DT_HASH`/`DT_GNU_HASH`：可执行文件不导出符号供他人查找，
  加载器处理 `JUMP_SLOT` 按索引取符号，不需要哈希表。
- `DT_NEEDED` 使用解析后的库文件名（如 `libc.so.6`），
  保证运行期加载器能按默认路径再次找到同一库。

### D4 布局与程序头

- 文件顺序：ELF 头 → 程序头表 → `.interp`（仅动态）
  → `.text` → `.plt`（仅动态）→ `.rodata` → `.data` → `.got.plt`（仅动态）
  → `.dynsym` → `.dynstr` → `.rela.plt` → `.dynamic`（仅动态）
  → `.bss`（NOBITS，只计内存）→ `.shstrtab` → 节头表。
  `.bss` 放在末尾，避免其中间位置使后续文件段出现填充空洞（实现时由本节最初的顺序调整而来，
  见 TC-309 卡的「偏离项」）。
- 两个 `PT_LOAD`：只读可执行段覆盖 ELF 头、程序头、`.interp`、`.text`、
  `.plt`、`.rodata`；读写段覆盖 `.data`、`.got.plt`、
  动态节与 `.bss`。两段均满足 `p_offset ≡ p_vaddr (mod 0x1000)`。
- `PT_GNU_STACK` 标记不可执行栈（`R|W`）。
- 动态相关节放在读写段内，不做 `GNU_RELRO`（记录为限制）。
- `.bss` 只计 `p_memsz`，不占文件字节；空节不写入节表（`.text` 例外）。

### D5 CLI

- 既有 `-o`/`-e`/`-l`/`-L`/`--image-base`/`-h`/`--help`/`--version`
  语义不变；`--image-base` 对 ELF64 生效（默认 `0x400000`）。
- 新增 `--dynamic-linker <path>`：
  覆盖 `PT_INTERP` 的解释器路径；仅在动态链接时有效。
- `--subsystem` 只属 PE；ELF64 输入下使用报 `LK009`。
- 输入格式按文件魔数探测（`\x7fELF` vs COFF）；
  COFF 与 ELF64 混用报 `LK013`；输出格式随输入格式确定，不新增 `-f` 选项。

### D6 诊断

- 新增 `LK012`（目标文件无法读取或不是合法 ELF64 ET_REL）、
  `LK013`（输入格式混用）、`LK014`（共享库打不开或不是 ELF64 ET_DYN）、
  `LK015`（共享库中找不到导出符号）、`LK016`（不支持的 ELF 重定位类型，
  如 GOT 系列）、`LK017`（暂不支持的数据或 TLS 符号导入）。
- 既有 `LK005`（未定义符号）、`LK009`（选项非法）、
  `LK010`（入口缺失）、`LK011`（写出失败）沿用，语义泛化到两种输出格式。
- 退出码不变：`0` 成功、`1` 链接错误、`2` 用法错误。

### D7 明确范围外

- PIE/`ET_DYN` 可执行文件、`GNU_RELRO`、`-z now` 之外的加固选项。
- 数据符号导入（copy relocation）、TLS、符号版本段、`DT_VERSYM`。
- 归档库（`.a`）、静态 glibc（`libc.a` 与 `crt*.o`）、调试信息、LTO。
- 惰性绑定、`dlopen`/`dlsym` 所需导出哈希表。

### D8 验证

- 单元测试：`test_link_elf`（ET_REL 读取、合并、静态布局与重定位、
  GOT 重定位报错）、`test_link_elf_dyn`（dynsym/dynstr/rela.plt/PLT/GOT/`.dynamic`
  条目与 `JUMP_SLOT`，重复链接逐字节一致）。
- 端到端 `elf64_e2e`（仅 Linux，其他平台返回 77，不计通过）：
  静态夹具用 `syscall` 退出 42；动态夹具 `-l c` 调 `puts` 与 `exit(42)`。
- 非 Linux 宿主仍执行结构 Golden：Python `struct` 解析 ELF 头、程序头、
  节表、`.dynamic`、`.dynsym` 与 `.rela.plt`，断言地址关系与可复现性。
- 按 `AGENTS.md` §2.2「编码器/解析器/执行器核心代码」
  行执行完整 Debug/Release ctest 与文档门禁。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 输出 PIE（`ET_DYN`） | 需要完整的 GOT/重定位模型与 `R_X86_64_RELATIVE` 处理；固定基址 ET_EXEC 足以闭环，风险更小 |
| 惰性绑定（`PLT0` + `GOT[1]/[2]`） | 需要精确复刻加载器与 `_dl_runtime_resolve` 协议；立即绑定行为确定、桩更短、测试更稳 |
| 实现 copy relocation 支持数据导入 | 需要为每个数据符号预留复制空间并生成 `R_X86_64_COPY`，还牵涉初始化时序；首版只承诺函数导入 |
| 解析 `ld.so.cache` 定位库 | 需要解析二进制缓存格式；固定目录列表加 `-L` 已覆盖常见发行版 |
| 首版静态链接 glibc | 需要归档解析与系统 CRT 对象，链路长且与「无 CRT」原则冲突 |
| 以完整 GNU hash 实现符号查找 | 线性扫描符号表对首版规模足够，避免实现两种哈希格式 |
| 复用 PE 布局代码生成 ELF | 两种格式的段/节模型差异大，强行共用会让布局逻辑难以验证 |

## 4. 后果

**正面**

- `tatum-link` 覆盖 Linux x86-64，从汇编到可运行动态链接程序的闭环成立。
- 静态与动态共用同一套符号合并与重定位核心，后续 Mach-O 64 可复用。
- 立即绑定与无哈希表让产物结构可预测，结构 Golden 能精确断言。

**负面**

- 只支持函数导入；引用 glibc 数据符号（如 `stdout`）的源码无法链接。
- 无 PIE 与 RELRO，产物不具备地址随机化与只读重定位表。
- 共享库定位依赖固定目录列表，非常规发行版需要显式 `-L`。
- 新增一个公共 CLI 选项与 6 个诊断码，需要长期维护兼容性。

## 5. 复审触发条件

满足任一条件时重新评估本决策：

- 需要链接引用 glibc 数据符号的程序（copy relocation 需求出现 2 次以上）。
- 需要 PIE、ASLR 或 RELRO 等加固特性。
- 需要归档库、静态 glibc 或符号版本。
- 目标发行版的解释器路径或库目录与默认列表长期不符。

## 6. 依据

- ADR-0219 D4/D5（动态链接与阶段划分）
- [`design-object-files.md`](../design-object-files.md) §5（ELF64 ET_REL
  的节、符号与重定位写法）
- [`design-linker.md`](../design-linker.md)（链接器数据流与诊断约定）
- System V ABI x86-64（重定位计算与程序头约束）、ELF gABI（动态段标签）
- glibc 动态加载器行为（`DT_BIND_NOW`、`JUMP_SLOT`、`DT_NEEDED` 搜索）
