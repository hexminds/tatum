---
title: 新增 macho64（Mach-O x86-64）目标文件输出
adr_id: ADR-0047
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-19
source_of_truth: true
---

# ADR-0047 `-f macho64`：Mach-O x86-64 目标文件输出

- **状态**：Accepted（2026-11-19 落地，TC-055）
- **日期**：2026-11-19
- **影响范围**：`src/lang_obj.{c,h}`（第三个 writer）、`src/cli.c`（`-f` 取值）、
  `src/lang_asm.c`（32 位绝对寻址的诊断）、`tests/compare_nasm/`（新对拍
  脚本）、`docs/design-object-files.md`、`docs/syntax-v0.1.md`；
  语言可见行为：新增一个 `-f` 取值，且该格式下部分重定位报错
- **相关**：`roadmap` §12 的 P9（ELF64 已完成 TC-053 之前的批次，COFF AMD64
  见 ADR-0045，符号 `type` 见 ADR-0046）；本条是 P9 的最后一项

## 1. 背景与问题

`LangObj` IR 是格式无关的，前两个 writer（`bin`/`elf64`、`win64`）已经证明
「只增 writer」这条路可行。Mach-O 与前两者有四处实质差异，不是换个魔数
就能糊过去：

1. **头部是「头 + 加载命令」而不是「头 + 节表」**。节挂在 `LC_SEGMENT_64`
   里，`nsects` 个 80 字节的节头紧随其后；没有符号时连 `LC_SYMTAB` 都不发。
2. **重定位挂在节上**，每条 8 字节：`int32 addr` + 打包的
   `info`（`symnum` 低 24 位、`pcrel` bit24、`length` bit25–26、`extern`
   bit27、`type` bit28–31）。类型只有三种可用：`UNSIGNED`(0)、
   `SIGNED`(1)、`BRANCH`(2)。
3. **32 位绝对寻址整个不接受**。`mov eax, sym`、`dd sym`、`dw sym`、
   `[abs sym]` 在 `nasm -f macho64` 下**一律**报
   `Mach-O 64-bit format does not support 32-bit absolute addresses`；
   ld64 同样拒绝（64 位镜像布局下 32 位绝对地址不可链接）。
4. **节名是「段名 + 节名」两级**，各 16 字节；`.text`/`.data`/`.bss`/
   `.rodata` 有公认映射，其余名字 NASM 直接拒收（要两段式
   `section __DATA,mysec`）。

### 实测基线（`nasm -f macho64`，NASM 3.02）

三节用例（`call g` / `mov eax,[g+8]` / `mov rbx,[rel g+16]` / `ret` +
`dq g` + `rodata`）：

| 项 | 值 |
| --- | --- |
| 头 | `magic 0xfeedfacf`、`cputype 0x01000007`、`cpusubtype 3`、`filetype 1`（MH_OBJECT）、`flags 0` |
| 加载命令 | `ncmds 2`：`LC_SEGMENT_64`(0x19, 312) + `LC_SYMTAB`(0x2, 24) |
| 段 | `segname ""`、`vmaddr 0`、`vmsize 0x28`（Σ 节大小）、`fileoff 368`（=32+336）、`filesize 40`（Σ progbits）、`maxprot=initprot=7` |
| 节 | `__text/__TEXT` 20 字节 `flags 0x80000700`、`__data/__DATA` 16 `0x300`、`__const/__TEXT` 4 `0x0` |
| 符号 | `local1`(N_SECT) → `f`(N_SECT\|N_EXT) → `gv`(同) → `g`(N_UNDF\|N_EXT) |
| 重定位 | `__text` 三条按 addr **降序**：`0xe SIGNED`、`0x7 SIGNED`、`0x1 BRANCH`；`__data` 一条 `UNSIGNED`（len=3，8 字节） |

另外四条实测事实：`__text` 无重定位时 `flags 0x80000400`（少了
`LOC_RELOC|EXT_RELOC` 两位）；完全没有符号时**不发** `LC_SYMTAB`；
`nasm` 的节 `align` 字段恒 0；纯 `.bss` 源也会带一个 `size 0` 的 `__text`。

## 2. 决策

### D1 格式名取 `macho64`

NASM 的 32 位变体叫 `macho32`，别名 `macho`。沿用 `-f macho64` 这个名字，
`macho`/`macho32` **不占名**，留给将来的 32 位输出（P10）。`LangAsmFormat`
追加 `LANG_FMT_MACHO64`，`cli.c` 的 `-f` 解析与错误文案同步。

### D2 只支持 `bits 64`

与 win64 同一口径：`bits 16`/`bits 32` 报
`format 'macho64' requires bits 64`，不做「自动当 64 位」的猜测。

### D3 单个 `LC_SEGMENT_64`，`segname` 为空

MH_OBJECT 的惯例是一个无名段覆盖全文件：`vmaddr = 0`、
`vmsize = 末节 addr + 末节 size`（含 zerofill 与节间填充）、
`fileoff = 32 + sizeofcmds`、`filesize = 各节文件占用之和`（含垫在首节前的
对齐填充）、`maxprot = initprot = 7`。节头紧随 `LC_SEGMENT_64`，每节 80
字节。

**节地址与文件偏移都按节 `align` 上抬**（`.text`/可执行节 16、其余 8），
`addr` 是节在地址空间里的偏移、`offset` 是节在文件里的偏移，两者用同一
个对齐值，段内的映射关系才自洽；`align` 字段写 `log2(align)`，zerofill
节的 `offset = 0`。

**与 NASM 的刻意差异**：`nasm -f macho64` 把每节的 `align` 一律写 0、
节与节之间不留缝隙，因此 `addr`/`offset`/`vmsize`/`filesize` 都更小。本
实现取「真实对齐 + 填零」：产物对链接器更友好（ld64 反正会自己对齐），
且与 elf64/win64 writer 的现有口径一致。代价是这四个字段不可与 NASM 对拍，
对拍脚本按 D6 的口径跳过它们。同理，纯 `.bss` 源**不补** `size 0` 的
`__text`（NASM 会补一个），空源则只发一个 `nsects = 0` 的段命令。

### D4 节名映射：四个公认名 + 其余落到 `__DATA`

| IR 节名 | 段名 | 节名 | 节类型位 |
| --- | --- | --- | --- |
| `.text` | `__TEXT` | `__text` | `S_REGULAR \| PURE_INSTRUCTIONS \| SOME_INSTRUCTIONS` |
| `.data` | `__DATA` | `__data` | `S_REGULAR` |
| `.bss` | `__DATA` | `__bss` | `S_ZEROFILL`（`offset = 0`，不进文件字节） |
| `.rodata` | `__TEXT` | `__const` | `S_REGULAR` |
| 其余 `.foo` | `__DATA`（IR 带 `SHF_EXECINSTR` 则 `__TEXT`） | `__foo` | 按 IR 的类型与旗标 |

额外的位：节内有重定位时置 `LOC_RELOC|EXT_RELOC`（NASM 同）；
`PURE_INSTRUCTIONS|SOME_INSTRUCTIONS` 只给可执行节。

**与 NASM 的刻意差异**：NASM 对未知名要求两段式 `section __DATA,mysec`，
单名一律报 `unknown section name`。本实现按上表自动映射——理由是本项目
的 `section <name>` 只有一段，若照抄 NASM 就等于让自定义节在 macho64 下
不可用，破坏「同一份源跨格式」。节名（含 `__` 前缀与 NUL）超过 16 字节
时报 `section name '__…' is longer than 15 characters in Mach-O`，
**不静默截断**（截断会让两个不同的节撞名）。

### D5 重定位类型映射；32 位绝对寻址报错

| 内部类型 | Mach-O 类型 | `pcrel` | `length` |
| --- | --- | --- | --- |
| `R_X86_64_64` | `UNSIGNED`(0) | 0 | 3（8 字节） |
| `R_X86_64_PC32` | `SIGNED`(1) | 1 | 2（4 字节） |
| `R_X86_64_PLT32` | `BRANCH`(2) | 1 | 2（4 字节） |
| `R_X86_64_32` / `32S` / `16` / `8` | 无 | — | **发射阶段报错** |

诊断（带行列号）：

```text
tatum: a.asm:4:13: error: Mach-O (macho64) has no 32-bit absolute relocation;
use a 64-bit absolute or RIP-relative form
```

理由与 ADR-0045 D4 同：ld64 本身拒绝 32 位绝对地址（64 位镜像里不可
链接），报错是对的；放在发射期而不是 writer 是为了保住源码位置。

**加数不重写**（与 COFF 同一结论，理由不同）：Mach-O 的重定位没有显式
addend 字段，加数就是被重定位字段里的值；`X86_64_RELOC_SIGNED` 的语义是
「从**指令末尾**起的 32 位位移」，即 `S + A − (P + 4)`，与 COFF 的 `REL32`
一致。实测也印证：`mov eax,[g+8]` 的 disp 字段就是 `08 00 00 00`，不折 −4。

### D6 符号表：`nlist_64`，本地在前，无符号则不发 `LC_SYMTAB`

- `nlist_64` 16 字节：`n_strx u32`、`n_type u8`、`n_sect u8`、`n_desc u16`、
  `n_value u64`；
- `n_type`：本地定义 `N_SECT`(0x0e)、全局定义 `N_SECT|N_EXT`(0x0f)、
  未定义 `N_UNDF|N_EXT`(0x01)；`n_sect` 为 1 基节号，未定义为 0；
- 顺序：**本地定义 → 全局定义 → 未定义**（NASM 实测就是这个分组，与
  ELF 的「LOCAL 连续在前」同一个理由）；
- `n_desc` 恒 0（NASM 同；库序号留给链接期）；
- 字符串表以 `\0` 开头，符号名依次追加，不去重（与 ELF writer 现状一致）；
- **完全没有符号时不发 `LC_SYMTAB`**（NASM 同）。

`st_size` 在 Mach-O 里的对应物：`nlist_64` 没有 size 字段，`type` 指令
声明的函数/对象在 Mach-O 侧**没有落点**，接受但不产生字节差异（见 D7）。

### D7 `type` 指令对 macho64 无影响

Mach-O 的符号表没有「函数/对象」类型位（那是 COFF `Type` 与 ELF
`st_info` 才有的概念）。`type` 在 `-f macho64` 下**不报错**，只是不产生
任何字节——与 `-f win64` 下 `object` 写 0 同一取舍：同一份源要能跨格式
编译，格式表达不了的属性就静默降级，写进文档。

### D8 节内重定位按 `addr` 升序写出

NASM 的 `__text` 重定位实测是**降序**（`0xe`、`0x7`、`0x1`，即创建顺序的
倒序）。本实现在 writer 里对每节的重定位做一次**稳定**排序（插入排序，
同 `offset` 的多条保持发射顺序），按 `r_address` 升序落盘。

理由是升序有两个实际好处：一是与 elf64/win64 两个 writer 的观感一致
（那边的顺序就是地址顺序），二是重定位表按地址有序时肉眼核对与 `otool -rv`
逐行对照都不必来回跳。与 NASM 的顺序差异不影响链接语义（重定位表本身是
集合），对拍脚本按集合比较。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 格式名用 `macho` | 与 NASM 相反（`macho` 是 32 位），将来做 32 位输出时无名字可用 |
| 未知节名照 NASM 一样报错 | 本项目的 `section <name>` 只有一段，报错等于自定义节在 macho64 下不可用，破坏跨格式 |
| 节名超 16 字节时截断 | 两个不同的节会撞成同名节，静默错链接 |
| 32 位绝对重定位写 `UNSIGNED` + `length 2` | ld64 拒绝（`32-bit absolute addressing is not supported`），写出来也是废文件 |
| 把加数改写成 `field − 4`（照抄 ELF） | `SIGNED` 的语义是「从指令末尾起」，多减 4 会让位移整体偏 4 字节 |
| 逐节发多个 `LC_SEGMENT_64` | MH_OBJECT 惯例是一个无名段；多发只会让产物更难比、收益为零 |
| 用 `LC_DYSYMTAB` 标局部符号区间 | MH_OBJECT 不要求，NASM 也不发；多发一条命令徒增失败面 |
| 节的 `align` 照抄 NASM（恒 0、节间不留缝隙） | 三个 writer 的对齐口径会分叉；且产物把「16 字节对齐的代码」声明成 1 字节对齐，链接器仍要重排，等于把责任推给下游 |
| 重定位照 NASM 的创建顺序（实测是降序） | 与 elf64/win64 的观感相反，核对重定位表要来回跳；顺序对链接语义无影响，改成升序零代价 |

## 4. 后果

- `lang_obj.c` 新增约 300 行 `lang_obj_write_macho64()`；`LangObj` IR 不动
  （节名映射在 writer 内做，不进 IR——IR 的节名是语言层概念）。
- `lang_asm.c` 新增一条发射期诊断（32 位绝对寻址），与 ADR-0045 D4 的
  8/16 位诊断共用同一个调用点，按格式分派文案。
- `cli.c` 的 `-f` 增加取值；`lang_run.c` 的 writer 分派加一路。
- **验证口径**：不能整文件逐字节对拍——D3 的对齐策略与 D8 的重定位顺序
  两处刻意不同，`vmsize`/`filesize`/`addr`/`offset`/`align` 因此全部错位。
  新增 `tests/compare_nasm/macho_struct.py` 比五组事实：头字段（`magic`
  到 `sizeofcmds`）、单个无名段的 `vmaddr`/`maxprot`/`initprot`、节的
  `(sectname, segname, size, flags, 字节)`、重定位**集合**
  `(节名, 节内 offset, pcrel, length, extern, type, 目标符号名)`、符号
  **集合** `(名字, n_type, 节名, 节内 value = n_value − 节 addr)`。
- 文档：`design-object-files.md` 增 §8（Mach-O）；`syntax-v0.1.md` 的
  `-f` 取值与「32 位绝对寻址在 macho64 下不可用」。
- **不做的事**：不做 `macho32`、不做 `LC_DYSYMTAB`/`LC_BUILD_VERSION`/
  `LC_UUID`、不做 `X86_64_RELOC_GOT*`/`SUBTRACTOR`/`SIGNED_1/2/4`、
  不做 `@rpath` 之类的 dyld 语义。

## 5. 复审触发条件

1. 需要产出 `macho32` 或链接期符号（`LC_DYSYMTAB` 的局部/外部区间）时。
2. 需要在 macOS 上真正链接运行时（本机无 ld64，只能结构对拍；一旦有
   真机验证，D5 的加数结论要复核）。
3. NASM 的 `macho64` 产物结构发生变化时（`reference/sources.md` 的基线
   版本升级）。
