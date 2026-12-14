---
title: Mach-O 64 可执行文件链接（静态与 libSystem 动态）
adr_id: ADR-0221
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: true
---

# ADR-0221 Mach-O 64 可执行文件链接（静态与 libSystem 动态）

- **状态**：Accepted（2026-12-10，用户确认范围：
  静态 + libSystem 动态、立即绑定与 ad-hoc 签名）
- **日期**：2026-12-10
- **影响范围**：`tatum-link` 的 Mach-O 64 输出契约与 CLI 语义、
  `src/link/` 新模块、`LK` 诊断号段、设计/测试/状态文档
- **相关**：[ADR-0219](0219-linker-introduction.md) D5 第 3 阶段；
  [ADR-0047](0047-macho64-output.md)（Mach-O 64 目标文件）；
  [`design-object-files.md`](../design-object-files.md) §8；
  [`design-linker.md`](../design-linker.md)

## 1. 背景与问题

ADR-0219 已授权 `tatum-link` 分五阶段落地，第 1 阶段（TC-308）
完成 COFF AMD64 → PE32+，第 2 阶段（TC-309）完成 ELF64 → ET_EXEC。
第 3 阶段要求把 `tatum -f macho64` 产出的 Mach-O 64
`MH_OBJECT` 链接为 macOS x86-64 可执行文件，并按 D4 接入系统库与动态链接。

本阶段必须回答的问题：

1. 输出是固定基址 `MH_EXECUTE` 还是 PIE；
   入口用 `LC_MAIN` 还是 `LC_UNIXTHREAD`。
2. 如何表达对 libSystem 的依赖：读取哪个文件、
   如何生成 `__stubs`/`__got` 与 dyld 绑定信息，采用惰性还是立即绑定。
3. macOS 的代码签名策略：是否写 ad-hoc 签名，如何保证签名覆盖范围正确。
4. `-l` 在 Mach-O 语境下的搜索规则；是否新增 CLI 选项。
5. 新增哪些诊断码；`LK013`（格式混用）与 `LK017`（只导入函数）如何复用。

## 2. 决策

### D1 输入

- 接受 Mach-O 64 小端 `MH_OBJECT`（`magic 0xfeedfacf`、
  `cputype CPU_TYPE_X86_64`、`cpusubtype 3`），
  包括本仓 `tatum -f macho64` 与 ABI 兼容的同类对象。
- 节按 `（segname, sectname）` 与节属性归并：`__TEXT,__text` → `.text`；
  `__TEXT,__const` → `.rodata`；`__DATA,__data` → `.data`；
  `__DATA,__bss`（`S_ZEROFILL`）→ `.bss`；
  其余 `S_REGULAR` 节按 `segname` 与指令属性归入四类，`__DWARF` 与调试节丢弃。
- 重定位读取 `LC_SEGMENT_64` 节的 8 字节项：`X86_64_RELOC_UNSIGNED`（`S + A`，
  8 字节）、`SIGNED`（`S + A - (P + 4)`）、
  `BRANCH`（同 `SIGNED`，`call`/`jmp` 外部目标）。
  `r_extern = 0` 时低 24 位是 1 基节号，按“目标输出节基址 + 输入节基址 + 字段值”换算。
- `GOT_LOAD`/`GOT`/`SUBTRACTOR`/`TLVP`
  等未由本仓 writer 产生的类型报 `LK021`，留后续批次。
- 符号读取 `LC_SYMTAB` 的 `nlist_64`：`N_UNDF|N_EXT` 为未定义，
  `N_SECT` 为节内定义，`N_ABS` 为绝对；本地符号按对象唯一化，
  弱定义/弱引用按 `n_desc` 的 `N_WEAK_DEF`/`N_WEAK_REF` 处理。

### D2 静态输出

- 输出 `MH_EXECUTE`，默认固定基址 `0x100000000`，页大小 `0x1000`；
  `--image-base` 可改，必须 4 KiB 对齐（否则 `LK009`）。
- 段序：`__PAGEZERO`（vmaddr 0、vmsize `0x100000000`、不占文件）
  → `__TEXT`（ELF 头与加载命令、`__text`、`__const`）
  → `__DATA`（`__data`、`__bss`）→ `__LINKEDIT`（dyld 信息与签名）。
- 即使不链接 libSystem，也发 `LC_LOAD_DYLINKER`（`/usr/lib/dyld`）
  与 `LC_MAIN`（入口为 `__TEXT` 内 `entryoff`），
  避免 `LC_UNIXTHREAD` 的栈与线程状态硬编码；静态程序可用 BSD `syscall` 直接退出。
- 发 `LC_BUILD_VERSION`（platform macOS、min OS 按需可配，
  默认 `11.0`）与 `MH_NOUNDEFS`；不写 `LC_SYMTAB`，除非后续需要调试。
- 静态不生成 `__stubs`/`__got`/`LC_LOAD_DYLIB`/`LC_DYLD_INFO_ONLY`。

### D3 动态链接（libSystem）

- `-l system`、`-l System` 与 `-l libSystem` 特判为
  `/usr/lib/libSystem.B.dylib`；其他名字按 `-L`、`/usr/lib`、
  `/usr/local/lib`、`/System/Library/Frameworks` 搜索，候选名为原名、
  `lib<name>.dylib`、`lib<name>.B.dylib`、`<name>.dylib`。
- 打开 `.dylib` 读 `LC_SYMTAB` + `LC_DYSYMTAB`
  的导出范围（优先 `SHT` 等价的 `LC_DYSYMTAB` 外部定义区间），
  按名线性扫描 `nlist_64`；只导入函数，数据与 TLS 符号报 `LK017`。
- 每个导入在 `__TEXT,__stubs` 生成 6 字节 `FF 25 disp32` 桩，
  指向 `__DATA,__got` 的 8 字节槽；采用**立即绑定**，
  `__got` 槽由 dyld 在加载时写为真实地址。
- 发 `LC_LOAD_DYLIB`（libSystem）与 `LC_DYLD_INFO_ONLY` 的 bind opcodes：
  `SET_DYLIB_ORDINAL_IMM`、`SET_SYMBOL_TRAILING_FLAGS_IMM`、
  `SET_TYPE_IMM(BIND_TYPE_POINTER)`、
  `SET_SEGMENT_AND_OFFSET_ULEB`（`__DATA,__got` 槽）、
  `DO_BIND`、`DONE`；lazy bind、weak bind 与 export trie 不写。
- `__LINKEDIT` 保存 bind opcodes 与代码签名；
  节与段的文件偏移按页对齐，地址与文件偏移同余。

### D4 ad-hoc 代码签名

- 默认写 `LC_CODE_SIGNATURE`，使用 ad-hoc 签名（无证书、无 CMS）：
  SuperBlob 内含 CodeDirectory 与空 requirements/entitlements 槽。
- CodeDirectory 使用 SHA-256（`hashType = 2`）、页大小 `0x1000`、
  `codeLimit` 为签名数据起始偏移；每页 32 字节哈希，另有特殊槽哈希。
  identifier 固定为 `tatum-link`，`flags = CS_ADHOC(0x2)`，`platform = 0`。
- 签名数据放在 `__LINKEDIT` 末尾，不包含自身；
  若签名构造失败报 `LK022`，不产出“看起来成功但无法运行”的文件。
- 不引入外部 `codesign` 工具；
  SHA-256 以 C11 实现在 `src/link/` 内，满足 INV-05。

### D5 CLI

- 复用 `-o`、`-e`、`-l`、`-L`、`--image-base`；
  `-l` 的语义按输入格式分派，不新增格式专用选项。
- Mach-O 下 `--subsystem` 与 `--dynamic-linker`
  报 `LK009`（与 ELF/PE 的专用选项校验一致）。
- 退出码维持 `0/1/2`；诊断前缀 `LK`，`tatum`/`tatum-dbg` 契约不变。

### D6 诊断

- 新增：`LK018`（不是合法 Mach-O 64 x86-64 `MH_OBJECT`）、
  `LK019`（`.dylib` 打不开或不是合法 Mach-O 动态库）、
  `LK020`（动态库中找不到导出符号）、`LK021`（不支持的 Mach-O 重定位类型）、
  `LK022`（可执行布局、dyld 绑定或签名构造失败）。
- 复用：`LK004`（重复强定义）、`LK005`（未定义符号）、
  `LK008`（重定位越界/溢出）、`LK009`（选项误用）、
  `LK010`（入口缺失）、`LK011`（输出写入失败）、
  `LK013`（输入格式混用）、`LK017`（数据/TLS 符号导入）。

### D7 验证

- 单元测试：手工构造 `MH_OBJECT` 与最小 `.dylib`，验证节合并、符号、
  `UNSIGNED/SIGNED/BRANCH` 重定位、绑定 opcodes 与可复现性。
- 结构端到端：Python 标准库解析产物头、`LC_SEGMENT_64`、入口、
  `__stubs`/`__got` 字节与 bind opcodes；所有宿主都运行。
- 运行端到端：仅 macOS 宿主执行“汇编 → 链接 → 运行”，
  静态与 libSystem 动态均断言退出码；非 macOS 返回 77 SKIP，SKIP 不计通过。
- 全量 Debug/Release ctest 与文档门禁，按 `AGENTS.md` §2.2 执行。

## 3. 被否决的方案

| 方案 | 理由 |
| --- | --- |
| 只做静态、不接 libSystem | 不满足 ADR-0219 D4 的“系统库与动态链接”要求，macOS 上无法调用 libc |
| 用 `LC_UNIXTHREAD` 直接设 RIP/RSP | 需要硬编码线程状态与初始栈，且无法复用 dyld 的 `LC_MAIN` 约定 |
| 惰性绑定（`__stub_helper` + `__la_symbol_ptr`） | 首批只需立即绑定；惰性绑定多一层 dyld 状态，验证成本更高 |
| 调用系统 `codesign` 完成签名 | 引入外部工具依赖，违反 INV-05，且非 macOS 宿主无法执行 |
| 不签名，依赖用户手工 `codesign -s -` | 产物在 Apple Silicon/新版 macOS 上不可直接运行，CLI 契约不完整 |
| 读取 `__got`/`GOT_LOAD` 重定位做数据导入 | 本仓 macho64 writer 不产生 GOT 重定位；数据导入留后续批次 |

## 4. 负面后果

- 需要新增 SHA-256 与 CodeDirectory 生成代码，实现面比 PE/ELF 阶段大。
- ad-hoc 签名对文件任何字节变化敏感，
  布局或 bind opcodes 改动都必须重新计算哈希；调试时需要结构化解析而不是逐字节猜。
- 只能在 macOS 上做运行验证；
  在 Windows/Linux 上只能做结构 Golden，真实 dyld 行为存在盲区。
- 立即绑定使所有导入在启动时解析，导入很多时启动变慢；首批可接受。

## 5. 复审触发条件

- macOS 运行端到端连续失败且结构 Golden 无误，说明 dyld 契约判断有误。
- Apple 更改 Mach-O 签名或 dyld 绑定要求（例如强制 chained fixups）。
- 需要支持 arm64、PIE、归档库或数据符号导入时，重新评估本 ADR。
