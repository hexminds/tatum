---
title: tatum-ar 命令手册（OMF/COFF/ELF64/Mach-O 归档器）
doc_id: REF-AR
version: 0.2
status: Draft
owner: funnyddq
last_reviewed: 2026-12-29
source_of_truth: false
---

# tatum-ar 命令手册（OMF/COFF/ELF64 归档器）

> `tatum-ar` 生产并维护对象归档。它写出 16/32 位 OMF 与 COFF 成员的 Microsoft Library（`!<arch>`）归档（双链接器成员布局）以及 ELF64 可重定位成员的 GNU/SVR4 归档（单索引布局）；一个归档只有一种 flavor。它闭合 `tatum -f omf` → 归档 → `tatum-link -l` 的循环，也覆盖 binutils `ar`/`ranlib` 的创建/合并、快速追加、重建索引、删除、列出与解包角色。决策见 [ADR-0226](../adr/0226-ar-archive-writer.md)、[ADR-0227](../adr/0227-ar-incremental.md) 与 [ADR-0254](../adr/0254-ar-quick-append-and-reindex.md)。

## 1. 用法与子命令

```text
tatum-ar r <archive> <object>...    create when missing; merge when present
tatum-ar q <archive> <object>...    append members; never replace
tatum-ar s <archive>                rebuild the symbol index in place (ranlib)
tatum-ar d <archive> <member>...    delete the named members
tatum-ar t <archive>                list member names, one per line
tatum-ar x <archive> [member...]    extract all or the named members to the current directory
tatum-ar -h | --help
tatum-ar --version
```

| 子命令 | 效果 | 操作数 |
| --- | --- | --- |
| `r` | 归档不存在时创建；存在时合并（同名成员原位替换，新名字追加） | ≥1 个对象文件 |
| `q` | 把成员追加到末尾；拒绝覆盖同名成员（`AR005`） | ≥1 个对象文件 |
| `s` | 重新扫描每个成员的符号并原子重建符号索引（即 `ranlib` 操作）；不增删成员 | 恰好一个归档 |
| `d` | 删除指定成员；剩余成员保持顺序并重建索引 | ≥1 个成员名 |
| `t` | 把成员名逐行列出到 stdout（链接器成员 `/` 与 `//` 被隐藏） | 恰好一个归档 |
| `x` | 把全部或指定成员解包到当前目录 | 归档 + 可选成员名 |

`r` 不带对象文件、`d` 不带成员名、`q` 不带对象文件、`s` 不是恰好一个归档、缺少归档名，以及未知子命令，都是用法错误（`AR001`，退出 2）。`t`/`x`/`s`/`d` 要求归档已存在（否则 `AR004`）。

## 2. 归档 flavor 与布局

- 全局头部为 `!<arch>\n`，其后是 60 字节成员头部，每个以反引号 + LF 结尾，数据用 `\n` 填充到偶数长度。
- OMF 与 COFF 归档使用 Microsoft 布局：两个链接器成员（大端符号表 `/`、小端符号表 `/`）、可选的长名表（`//`），然后是普通成员。
- ELF64 归档使用 GNU/SVR4 单索引布局。
- Mach-O 64/32 `MH_OBJECT` x86 成员使用 Darwin/BSD 布局（ADR-0283 D6/D7）：首个 `__.SYMDEF SORTED` 索引成员（`t`/`x` 隐藏），含按符号名排序的 ranlib 项 `(strx u32, member_header_off u32)`、字符串表长度与 NUL 结尾字符串；成员头 8 字节对齐并用 `\n` 填充；16 字符及以下成员名内联，更长名字用 `#1/<len>` 并把名字字节前置到成员数据。清空的 Darwin 归档保留索引成员。
- 时间、uid、gid 与 mode 始终写为 `0`，从不写系统时间——归档逐字节可复现（INV-08）。
- 成员名是输入路径的 basename；对 OMF/COFF/ELF64，15 个字符及以下的名字原样写入，更长的写入 `//` 长名表，形式为 `/<十进制偏移>`。
- 一个归档持有一种 flavor；flavor 从成员推断，并由 `r`/`q`/`s` 保留（包括被清空的 GNU 或 Darwin 归档仍保持其 flavor）。混入 OMF/COFF/ELF64/Mach-O 不同格式报 `AR008`；损坏的 Mach-O 成员报 `AR002`。

## 3. 子命令细节

### 3.1 `r` — 创建 / 合并

- 归档不存在时，用给定成员按命令行顺序从头创建。
- 归档存在时，读取它，保留成员保持原顺序，每个新输入被合并：名字匹配某个保留成员的输入**原位替换**（位置保留，数据与符号来自新文件）；新名字则追加。
- 一条命令行内重复的 basename 报告 `AR005`（不静默「后者胜出」）。
- 符号字典整体重建；跨成员重复的公共符号报告 `AR006`。

### 3.2 `q` — 快速追加（绝不替换）

- 复用 `r` 的合并流水线，只有一处不同：basename 匹配某个已有成员的输入报告 `AR005`，整批保持未写入，而不是原位替换。
- 它是 `r` 的「原位替换」之上的一层「绝不覆盖」护栏；它**不**实现 GNU `ar` 的「追加而不重建索引」快路径——本归档器总是重写一个正确的索引。

### 3.3 `s` — 重建符号索引（`ranlib`）

- 加载归档，重新扫描每个成员的符号，重建规范布局并原子替换归档。
- 修复过期或损坏的索引，并把其他工具（GNU `ar`、`llvm-ar`、`lib.exe`）写出的归档规范化为 tatum 的规范字节。
- 成员仍受与 `r`/`d` 相同的扫描限制（例如带远 `COMDEF` 的 OMF 成员报告 `AR002`）。

### 3.4 `d` — 删除

- 删除指定成员，剩余成员按原顺序重建并配全新索引。
- 成员名与通过长名表解析出的完整名字精确匹配；不支持通配，不支持路径形式。
- 允许全部删除（140 字节的空归档）；任何不存在的指定成员报告 `AR008`，整批保持未写入。

### 3.5 `t` — 列出

- 解析归档并逐行打印成员名；链接器成员 `/` 与 `//` 从不出现。只写 stdout。

### 3.6 `x` — 解包

- 不带成员名时，把每个普通成员解包到当前目录。
- 带名字时，只解包这些；不存在的指定成员报告 `AR008`。解包按安全名规则校验（`AR007`）。

## 4. 原子性与输入校验

- `r`/`q`/`s`/`d` 先在相同目录写出 `<archive>.tmp` 再原子替换目标来重写归档；失败报告 `AR003` 并删除临时文件，因此不会有半写成的归档残留。
- 读取归档、读取输入、成员扫描、名字存在性与符号冲突检查都先于任何文件写出完成。
- 每个成员都在框架层面校验（记录类型最高位、界内长度、校验和、OMF 前导 `THEADR`、结尾 `MODEND`）；非 OMF/non-COFF/non-ELF64 文件、校验和错误或缺失 `THEADR`/`MODEND` 报告 `AR002`。
- 成员名必须是安全 basename（非空、不是 `.`/`..`、不含 `/`、`\` 或 `:`）；`r` 在写出前拒绝它（`AR007`），保证归档可解包。

## 5. 示例

```sh
# create an archive from two 16-bit OMF objects (overwrites an existing file)
tatum-ar r libtest.lib foo.o bar.o

# add a member (replaces foo.o in place if it already exists)
tatum-ar r libtest.lib foo.o

# append without ever overwriting
tatum-ar q libtest.lib baz.o

# rebuild the symbol index (repair / normalize)
tatum-ar s libtest.lib

# list members
tatum-ar t libtest.lib
# foo.o
# bar.o
# baz.o

# extract everything into the current directory
tatum-ar x libtest.lib

# extract one member
tatum-ar x libtest.lib bar.o

# delete members
tatum-ar d libtest.lib bar.o baz.o
```

与工具链端到端：

```sh
tatum -f omf foo.asm -o foo.o          # 16-bit OMF object
tatum-ar r libtest.lib foo.o           # archive it
tatum-link -o foo.com -e start -l libtest.lib main.o   # link, pulling members on demand
```

## 6. 退出码与诊断

| 退出码 | 含义 |
| --- | --- |
| `0` | 成功 |
| `1` | 运行时失败（非法输入、归档读写失败、成员缺失、符号冲突） |
| `2` | 用法错误（坏选项、未知子命令、缺少操作数） |

`r`/`q`/`s`/`d`/`x` 成功时不写 stdout；`t` 写 stdout；诊断始终以 `AR` 前缀走 stderr（`docs/diagnostics.md`）：

| 代码 | 含义 |
| --- | --- |
| `AR001` | 非法命令行选项或子命令，或缺少操作数 |
| `AR002` | 输入对象无法读取，或不是有效的 OMF/COFF/ELF64 对象 |
| `AR003` | 归档无法打开写入，或写入失败 |
| `AR004` | 归档无法打开或不是有效归档（由 `s`/`d`/`t`/`x` 使用） |
| `AR005` | 一条命令内成员名重复，或 `q` 与已有成员冲突 |
| `AR006` | 跨成员重复的公共符号 |
| `AR007` | 成员名不是安全文件名，或解包文件无法写出 |
| `AR008` | 指定成员不存在（由 `d` 与 `x` 使用），或归档混入不同格式（OMF/COFF/ELF64/Mach-O）的成员 |

## 7. 已知限制

- 无 `u`（基于 mtime 的更新）：归档时间戳为可复现性固定为 `0`，因此无可比较之物（ADR-0227 §3）。
- 一个归档持有一种 flavor；不支持在单个归档中混入 OMF/COFF/ELF64/Mach-O 成员（flavor 被推断并保留）。`tatum-link` 不拉取 Mach-O 归档成员。
- `q` 总是重建索引；GNU 的「追加而不建索引」快路径被刻意省略。
- 符号索引覆盖**定义**（OMF 的 `PUBDEF`/`COMDEF`）；`EXTDEF` 引用不被索引。
- 成员名是输入 basename——来自不同目录的同名输入会冲突（`AR005`）。

## 8. 参考

- [ADR-0226 — OMF 归档器 tatum-ar](../adr/0226-ar-archive-writer.md)
- [ADR-0227 — 增量操作：r 合并与 d 删除](../adr/0227-ar-incremental.md)
- [ADR-0254 — 快速追加（`q`）与符号索引重建（`s`）](../adr/0254-ar-quick-append-and-reindex.md)
- [design-linker.md §18 — 归档生产](../design-linker.md)
- [diagnostics.md](../diagnostics.md)
