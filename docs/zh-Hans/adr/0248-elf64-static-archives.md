---
title: "tatum-ar 中的 ELF64 `.a` 静态归档与 tatum-link 中的按需拉取（L2）"
adr_id: ADR-0248
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-21
category: decision
source_of_truth: true
---

# ADR-0248 tatum-ar 中的 ELF64 `.a` 静态归档与 tatum-link 中的按需拉取（L2）

- **状态**：Accepted（2026-12-18）
- **日期**：2026-12-18
- **范围**：`tatum-ar` 接受 ELF64 `ET_REL` 成员并写出 GNU/SVR4 `!<arch>` 归档；`tatum-link` 在静态 ELF64 输出上将 `-l <name>` 解析为 `lib<name>.a`，并只拉取定义当前未解析符号的成员。OMF/Microsoft Library 归档、ELF32、COFF/PE、Mach-O 与平铺二进制输出不变。
- **前序**：PLAN-P28 §3 M5 与路线图 §18 M5；ADR-0226/0227（`tatum-ar`）、ADR-0238（COFF 归档）、ADR-0223 D14（OMF 按需拉取）、ADR-0247（`-g` 静态 ELF64）、`matum` T-22。

## 1. 背景与问题

`tatum-ar` 只处理成员为 OMF 或 COFF 对象的 Microsoft Library 归档，`tatum-link` 对 ELF 读取 `-l` 时仅作为动态共享对象（`.so`、`ET_DYN`）。一个静态 ELF64 程序无法通过 `libuser.a` 共享代码：`tatum-ar` 拒绝 ELF64 成员（`AR002`），`tatum-link -l user` 报告 `LK014`。`matum` T-22（独立 Ring-3 Shell 与基于共享 `libuser.a` 的用户程序）两者都需要。

容器 `!<arch>\n` 为 Microsoft Library 与 GNU/SVR4 归档所共用；差异在于链接成员（`/`）的数量、长名表条目的终止符，以及成员名字段（GNU 追加 `/`）。`tatum-ar` 写入器目前只生成 Microsoft 双链接成员布局，其长名读取器也只接受 NUL 结尾的条目。

## 2. 决策

### D1. ELF64 成员识别与符号收集（`tatum-ar`）

新增 `src/ar/ar_elf.c` 与 `AR_KIND_ELF`。识别（在 `ar_member_scan` 中）：成员以 `\x7fELF` 开头，且 `EI_CLASS = ELFCLASS64`、`EI_DATA = ELFDATA2LSB`、`e_type = ET_REL`、`e_machine = 62`。任何其他 ELF 对象报 `AR002`。扫描器校验 ELF 头、节头表与 `SHT_SYMTAB` 节（连同其 `sh_link` 指向的 `SHT_STRTAB`），并把每个已定义（`st_shndx != SHN_UNDEF`）、既非 `STT_SECTION` 也非 `STT_FILE` 的 `STB_GLOBAL` / `STB_WEAK` 符号追加到 `member->syms`；`SHN_ABS` 与 `SHN_COMMON` 算作已定义。缺失或越界的符号表报 `AR002`。把 ELF 与 OMF 或 COFF 成员混用报 `AR008`（消息泛化为列出全部三种类型）。

### D2. GNU/SVR4 归档布局（`ar_lib_build`）

`ar_lib_build()` 增加一个 `ArKind kind` 参数。`AR_KIND_NONE` 保持现有 Microsoft 布局（两个 `/` 链接成员、`//` 长名），因此每个现有归档与空归档逐字节一致。`AR_KIND_ELF` 写出 GNU/SVR4 布局：

1. 全局头 `!<arch>\n`；
2. 一个 `/` 符号索引成员：大端 32 位符号数量、大端 32 位成员头偏移，然后是 NUL 结尾的名字，先按成员顺序再按符号顺序；
3. 当任一成员名超过 15 字节时，生成一个可选的 `//` 长名表，条目为 `name/\n`（GNU 惯例）；
4. 普通成员按命令行顺序；长度不超过 15 字节的名字存为 `name/`，更长的名字存为 `/<十进制偏移到 //>`。

数值头字段保持确定性：date/uid/gid/mode 为空格，size 是字节 48–57 处的纯十进制串，终止符 `\n``，奇数成员体以 `\n` 填充。4 GiB 归档上限、重复成员名（`AR005`）与重复符号（`AR006`）拒绝不变。长度超过 15 字符的长名引用（超出 10^15 字节的表）报 `AR003`；超过 4 GiB 的归档同样报 `AR003`。

### D3. 读取两种归档风格

`ar_lib_parse_mem()` 在解析出的 `ArArchive` 中报告容器风格：一个 `/` 链接成员表示 GNU 布局，两个表示 Microsoft 布局。长名表读取器同时接受 NUL 结尾条目（`tatum-ar` 写出的 Microsoft 布局）与 GNU `name/\n` 条目，因此 GNU `ar` 写出的归档也能读取。`t` 与 `x` 不变；现有的尾部 `/` 成员名剥离覆盖 GNU 名字。在 `tatum-ar` 中，`r`（合并）与 `d`（删除）即便删掉最后一个成员也保留归档风格，因此清空的 ELF 归档仍是 GNU 布局，清空的 Microsoft 归档仍是 Microsoft 布局。

### D4. 静态 ELF64 的 `tatum-link -l` 解析

对 ELF64 输出，每个 `-l <name>` 按此顺序解析：

1. 现有共享对象搜索（`lib<name>.so…`、显式路径）——不变，因此动态链接保持今天的结果；
2. 未找到共享对象时，进行静态归档搜索：显式路径或带 `.a` 后缀的名字直接使用；否则在每个 `-L` 目录中按顺序尝试 `lib<name>.a`，然后尝试当前目录。

若两者都不存在，链接以 `LK014` 失败（消息更新为“找不到共享对象或静态归档”）。ELF32 输出保持仅共享对象搜索（静态 ELF32 归档不在本批次）。`-g` 与任何 `-l` 组合仍按 ADR-0247 D2 拒绝（见复审触发条件）。

解析出的归档用现有 Microsoft Library 读取器（`link_lib_load_file`）加载，该读取器解析 GNU 单索引布局与 `//` 名字。

### D5. 按需成员拉取（`link_elf`）

在 `src/link/link_lib.c` 新增 `link_lib_resolve_elf()`，镜像 `link_lib_resolve_coff()`：遍历每个归档符号直到不动点；当成员的索引符号在 `LinkImage.syms` 中作为未定义（`sec == -1`）存在、被至少一条重定位引用（`used`）且不是公共符号时，该成员被拉取。拉取前，成员必须是 ELF64 `ET_REL` x86-64 对象；否则链接以 `LK030` 失败（描述从“仅 OMF”泛化为“不是期望格式的对象”）。拉取的成员用 `link_elf_load_mem()` 加载，使其符号、节与重定位完全像直接传入的对象一样并入 `LinkImage`；已拉取的成员不会加载两次。`link_main.c` 中 ELF 分支的顺序：加载输入对象，解析静态归档到不动点，针对剩余未定义符号解析动态导入，然后布局/修补/重定位/写出。

### D6. 诊断

不新增诊断代码。复用：`AR002`（不可读或无效的输入对象，含 ELF）、`AR003`（归档写失败 / 过大）、`AR004`（不可读或无效的归档）、`AR005`/`AR006`/`AR007`/`AR008`（重复名字、重复符号、不安全成员名、混合类型或缺失成员）、`LK005`（全部拉取后仍有未定义符号）、`LK012`（损坏的 ELF 对象）、`LK014`（ELF `-l` 库未找到 / 无效）、`LK029`（无效归档）、`LK030`（成员对象格式错误）。`src/diag_codes.def` 中 `AR002`、`AR004`、`AR008`、`LK014`、`LK029`、`LK030` 的描述更新为覆盖 ELF 归档；编号与级别不变，`docs/diagnostics.md` 重新生成。

## 3. 替代方案与拒绝理由

| 方案 | 拒绝理由 |
| --- | --- |
| 为独立的 `tatum-ar` ELF 模式增加第二个归档写入器 | 容器与大部分代码是共享的；一个 `kind` 参数即可保持一个写入器、每种类型一个字节布局。 |
| 把 GNU 布局设为唯一布局 | 破坏每个逐字节精确的 Microsoft Library 归档测试与现有 OMF/COFF `-l` 消费者。 |
| 在头中匹配 GNU `ar` 的时间戳/模式 | 破坏字节可复现性与现有测试；空格与确定性零已是项目惯例。 |
| `ld -r` 风格的全归档拉取 | 静态链接必须只拉取所需成员；全归档超出范围（无消费者）。 |
| 直接在 `link_main.c` 解析归档 | 不动点循环会重复 `link_lib_resolve_coff`/`_omf` 逻辑；放在 `link_lib.c` 可共享归档表示与计数。 |
| 本批次支持 ELF32 归档与 `/SYM64/` | 无消费者（`matum` T-22 是 ELF64）；格式规则记录为复审触发条件。 |
| 为 ELF 归档错误新增 `LK`/`AR` 码 | 现有码本义就是“无效对象/归档/成员格式”；只需让描述与实际用法一致。 |

## 4. 影响

**正面**

- `tatum-ar r libuser.a user_a.o user_b.o` 生成带大端符号索引与 `//` 长名的、GNU 可读的归档；`t`/`x`/`d` 与增量 `r` 对 ELF 成员可用。
- `tatum-link -L dir -l user app.o -o app` 只拉取 `app.o` 需要的成员，产出的字节与直接传入那些对象完全相同。
- 现有 Microsoft Library 归档、OMF/COFF 链接与动态 ELF64 链接不变。

**负面**

- `tatum-ar` 仍拒绝 ELF 与 OMF/COFF 成员混用；一个归档只有一种风格。
- 不支持超过 4 GiB 的归档与 64 位符号索引（`/SYM64/`）。
- 静态归档尚不能与 `-g` 一起链接（ADR-0247 D2 门禁）。
- 跨成员重复的公共符号仍是归档创建错误（`AR006`），比 GNU `ar`（保留两者）更严格。

## 5. 复审触发条件

满足以下任一条件时重新评估本决策：

- 有消费者需要 ELF32 `.a` 归档、`/SYM64/` 或超过 4 GiB 的归档。
- 有消费者需要 `-g` 调试输出与静态归档一起使用 → 放宽 ADR-0247 D2，并测试拉取成员的 `.symtab`/`.debug_*` 合并。
- 有消费者需要跨归档成员的弱符号覆盖或公共符号合并。
- 有消费者需要 `--whole-archive`/`--start-group` 语义。

## 6. 依据

- 上游计划：`docs/plan/p28-os-kernel-toolchain.md` §3 M5；路线图 §18 M5；`matum` T-22。
- ADR-0226/0227（`tatum-ar` Microsoft Library 写入器/读取器）、ADR-0238（COFF 归档成员）、ADR-0223 D14（OMF 按需拉取）、ADR-0247（静态 ELF64 `-g` 门禁）。
- 代码：`src/ar/ar_internal.h`、`src/ar/ar_lib.c`、`src/ar/ar_coff.c`、`src/ar/ar_main.c`、`src/link/link_lib.c`、`src/link/link_main.c`、`src/link/link_internal.h`、`src/link/link_elf.c`（`link_elf_load_mem`）。