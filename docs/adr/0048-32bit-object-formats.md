---
title: 新增 32 位目标文件输出（elf32 / win32 / macho32）
adr_id: ADR-0048
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-19
source_of_truth: true
---

# ADR-0048 P10：`-f elf32` / `-f win32` / `-f macho32`

- **状态**：Accepted（D1–D8 于 2026-11-19 确认并落地；D4/D7 按实测口径修订，见 D9）
- **日期**：2026-11-19
- **影响范围**：`src/lang_obj.{c,h}`（三个新 writer）、`src/cli.c`（`-f` 取值）、
  `src/lang_asm.c`（`[sym]` 的 RIP-relative 判定收窄）、`tests/compare_nasm/`、
  `docs/design-object-files.md`、`docs/syntax-v0.1.md`、`docs/guide-user-manual.{md,tex}`；
  **语言可见行为**：`[sym]` 在 bits 32 下不再是 RIP-relative（elf64/win64/macho64 不变）
- **相关**：`plan/roadmap.md` §12 的 P10；三个 64 位 writer 见 ADR-0024 / ADR-0045 /
  ADR-0047；符号 `type` 见 ADR-0046

## 1. 背景与问题

P9 收口后三种对象格式齐备，但**都只接受 `bits 64`**。P10 补 32 位，用户已定范围
为 **elf32 + win32 + macho32 三种一起做**，且 `bits` 与格式**强制绑定**
（`-f elf32` 只接受 `bits 32`）。

编码层其实早已就绪：`bits 32` 的默认操作数/默认地址、`0x66`/`0x67`、`SIB` 位次、
`push imm` 的 `68 id`、jcxz 一族的地址尺寸都由 TC-024/025 收口。这次缺的只有
「writer + 格式门控」和**一处语义**（见 D3）。

### 实测基线（`nasm 3.02`，同一份源：`call g` / `mov eax,[g]` / `ret` / `dd g`）

| 项 | `-f elf32` | `-f win32` | `-f macho32` |
| --- | --- | --- | --- |
| 产物大小 | 640 | 329 | 313 |
| 头 | Ehdr **52**、`EM_386`(3) | `Machine 0x14c` | **28 字节**、`cputype 7`、`sub 3` |
| 节表项 | Shdr **40** | 40 | `LC_SEGMENT`(0x1) **56 + 68×N** |
| 重定位项 | `Rel` **8**（`sym<<8 \| type`） | 10（同 64 位） | 8（同 64 位） |
| 符号项 | `Elf32_Sym` **16** | 18 | `nlist` **12** |
| 节 `align` | `.text` 16 / `.data` 4 | 编码进 `Characteristics` | **恒 0**（同 macho64） |

**重定位类型（同一写法在三种格式下的实测结果）**

| 写法 | elf32 | win32 | macho32 |
| --- | --- | --- | --- |
| `call g` | `R_386_PC32`(2) | `REL32`(0x14) | `VANILLA`(0) + `pcrel=1` + len=2 |
| `mov eax,[g]` | **`R_386_32`(1)** | **`DIR32`(0x6)** | `VANILLA` + `pcrel=0` + len=2 |
| `dd g` | `R_386_32` | `DIR32` | 同上 |
| `dw g` | `R_386_16`(20) | **报错** `does not support non-32-bit relocations` | `VANILLA` + len=1 |
| `db g` | `R_386_8`(22) | 同上报错 | `VANILLA` + len=0 |
| `bits 16` | **接受**（产 16 位代码） | 接受 | 接受 |

**最关键的一条**：32 位模式**没有 RIP-relative 寻址**，所以 `[g]` 是**绝对**的
32 位地址（`R_386_32` / `DIR32` / `pcrel=0`），不再是 64 位那套 `PC32`/`SIGNED`。
当前 `lang_asm.c` 对「对象格式 + 无基址 + 位移含符号」**无条件**置 `rip_rel`，
这条必须收窄——否则 32 位产物会写出 `8B 05 …`（disp32 相对）而不是 `8B 05 …` 的
绝对语义，链接后偏移整体错位。

## 2. 决策

### D1 三个格式名：`elf32` / `win32` / `macho32`

与 NASM 同名，`LangAsmFormat` 追加 `LANG_FMT_ELF32`/`LANG_FMT_WIN32`/
`LANG_FMT_MACHO32`（取值 4/5/6），`TATUM_FORMAT_*` 同步。不做
`--format elf --bits 32` 那类组合开关：格式与位宽是一对一，组合只会让
「哪些组合合法」变成一张需要维护的表。

### D2 只接受 `bits 32`

`bits 16` 与 `bits 64` 报 `format 'elf32' requires bits 32`（三种格式同一写法，
复用现有 `bits` 门控那一处）。**与 NASM 的刻意差异**：NASM 允许 `bits 16` 混进
elf32/macho32（重定位表仍按 32 位宽度写）。照抄会让「一个文件里两种位宽」的
重定位语义变成隐式约定；本项目按「一份源 = 一种位宽」处理，要 16 位代码就
`-f bin`。

### D3 `[sym]` 在 bits 32 保持绝对寻址

`lang_asm.c` 的 `rip_rel` 判定从「对象格式 + 无基址 + 含符号」收窄为
**再要求 `a->bits == 64`**。这是本次唯一改动语言可见行为的点：
- 三个 64 位格式行为**完全不变**（它们恒为 `bits 64`）；
- 三个 32 位格式下 `[sym]` 走绝对 `disp32`，重定位按 D4 映射。

`[abs sym]` 在 32 位下与 `[sym]` 等价（都绝对），保留写法不报错。

### D4 重定位映射（三个 writer 各一张表）

| 内部类型 | elf32 | win32 | macho32 |
| --- | --- | --- | --- |
| `R_X86_64_64`（`dq sym`） | **发射期拒收** | 同左 | 同左 |
| `R_X86_64_32`/`32S` | `R_386_32`(1) | `DIR32`(0x6) | `VANILLA` + `pcrel=0` |
| `R_X86_64_PC32` | `R_386_PC32`(2) | `REL32`(0x14) | `VANILLA` + `pcrel=1` |
| `R_X86_64_PLT32` | `R_386_PC32`(2)（i386 无 PLT32 语义差） | `REL32`(0x14) | `VANILLA` + `pcrel=1` |
| `R_X86_64_8` / `16` | `R_386_8`(22) / `R_386_16`(20) | **发射期报错**（NASM 同） | `VANILLA` + len=0/1 |

`dq sym` 在 32 位格式里**拒收**（`<fmt> has no 64-bit relocation; use 'dd' or a
64-bit output format`）。初稿写的是「拆两条 32 位重定位」，但实测 NASM 3.02 在
`-f elf32`/`-f win32`/`-f macho32` 下都**只发一条 32 位重定位并警告
`64-bit unsigned relocation zero-extended from 32 bits`**——它把 `dq` 的高 4 字节
当无重定位的零扩展。照抄等于让高位静默丢符号；拆两条又会让「一份源两种位宽」
的语义变成本项目独有的隐式约定。选择第三条路：**发射期拒收**，把「这里无法
表达」变成显式诊断（D2 的同一取舍）。仍然只在 `reloc_add()` 这一个关口裁决格式
支持性（ADR-0047 D5 的教训）。

**绝对地址里的符号也算一种 `R_X86_64_32` 来源**：`mov eax,[g]` 在 bits 32 下命中
`A0–A3`（moffs）行，偏移字段同样走重定位（NASM 实测 `a1 00000000` + `R_386_32`）。
初稿漏了这条（`emit_moffs_form` 以前只接受常量偏移），实现时补上，否则
`mov eax,[g]` 在 32 位格式下会报 `undefined symbol`。

### D5 8/16 位重定位：ELF32 与 macho32 支持，win32 拒

与 NASM 一致。win32 的 `IMAGE_REL_I386_*` 只有 `DIR8/16/32`/`REL32`，但 NASM
选择「一律拒收 8/16」（`COFF format does not support non-32-bit relocations`），
`link.exe` 也确实不消费 `DIR8`。照抄拒收，文案沿用
`COFF (win32) has no %d-bit relocation`。

### D6 32 位绝对寻址在 macho32 下**合法**

macho64 拒收 32 位绝对地址（64 位镜像里不可链接，ADR-0047 D5）；**32 位镜像里
32 位绝对地址是常态**，所以 macho32 照常写 `VANILLA`+`pcrel=0`。这条差异必须
在 `reloc_type_supported()` 里按格式分派，不能沿用「Mach-O ⇒ 拒」的粗判。

### D7 磁盘结构常量

| | elf32 | win32 | macho32 |
| --- | --- | --- | --- |
| 头 | 52（`e_ident` 16 + 13 个字段） | 20（同 64 位） | 28 |
| 节 | 40 | 40 | `LC_SEGMENT` 56 + 68×N |
| 符号 | 16（`name/val/size/info/other/shndx`） | 18（同 64 位） | 12（`strx/type/sect/desc/value`） |
| 字符串表 | `.strtab`，`\0` 开头 | 4 字节长度前缀 | 同 macho64 |
| 其他 | `.rel.<sec>` 独立节：`link`=`.symtab` 下标、`info`=目标节下标、`entsize`=8 | `TimeDateStamp = 0`（可复现） | `flags 0`、`LC_SYMTAB` 无符号不发 |

ELF32 的节顺序沿用 **ELF64 writer 的那一套**：NULL → 用户节（IR 首现顺序）→
`.rel.<name>`（紧随用户节之后）→ `.symtab` → `.strtab` → `.shstrtab`。NASM 的顺序
不同（`.text`/`.data`/`.shstrtab`/`.symtab`/`.strtab`/`.rel.text`/`.rel.data`），
但节序号在 ELF 里没有语义，对拍不比序号、只比「节名→内容」的映射。`macho32` 的
`vmsize` 按 NASM 实测向上取整到 16（`__text` 11 + `__data` 4 → `0x10`）——**不照抄**，
仍按「末节 addr + size」写，理由同 ADR-0047 D3。

### D8 沿用 64 位 writer 的既有口径

节 `addr`/`offset` 按 `align` 上抬并填零（ADR-0047 D3）、节内重定位按 `addr`
升序（ADR-0047 D8）、加数不重写（ADR-0045 D3）、`type` 指令在 COFF/ELF 落
`Type`/`st_info`、在 Mach-O 无落点。三份 writer 的结构差异只在 D7 那张表。

### D9 落地时按实测补的三条口径

1. **`-f elf32|win32|macho32` 缺省 `bits 32`**：`asm_init` 的默认位宽随格式
   （32 位格式 32、其余 64）。D2 只管「显式写了别的位宽要报错」，没说缺省值；
   若沿用 64 就会默认产出 64 位指令流塞进 i386 对象。
2. **macho32 的 pc 相对加数也写 0**（与 macho64 一致）。NASM 的 i386 后端把字段
   写成 `0 − 指令末尾偏移`（`call` 5 字节 → `fb ff ff ff`），本地符号则写成节内
   偏移。两者的链接语义都成立（`S+A` 与 `S+A−P` 两套约定），但**本项目没有 ld
   真机验证**，所以选与自家 macho64 一致的写法，对拍脚本相应地屏蔽重定位字段后
   再比字节。复审见 §5 第 4 条。
3. **COFF 仍写空符号 + 每节一个 `STATIC` 节符号 + aux**（与 win64 同一份实现），
   NASM 只写后者。空符号是 `IMAGE_SYM_CLASS_NULL`，链接器按「非符号」跳过；
   保留是为了 win64/win32 共用一条代码路径（D8）。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| `--format elf --bits 32` 组合开关 | 格式与位宽一对一，组合合法表要额外维护，且与既有 `-f` 语义冲突 |
| 照 NASM 允许 `bits 16` 混进 elf32 | 一份源两种位宽的重定位语义会变成隐式约定；要 16 位就用 `-f bin` |
| 32 位下仍让 `[sym]` 走 RIP-relative | i386 没有该寻址方式，写出来必错 |
| macho32 沿用「Mach-O 拒 32 位绝对」 | 32 位镜像里绝对地址是常态，拒了等于半个格式不能用 |
| 照抄 NASM 的 `dq sym`（一条重定位 + 零扩展警告） | 高 4 字节静默丢符号，链接后高位地址来源不明 |
| `dq sym` 拆两条 32 位重定位 | 加数 0/4 的约定没有 ld 验证，且会给「一份源两种位宽」开口子；改为发射期拒收 |
| 一次只做一个格式（先 elf32） | 用户已定三格式一起做；三者共用同一份 IR 与同一套对拍骨架，分批反而重复三次接线 |
| 三份 writer 各自复制 64 位实现 | 两份同形代码必然漂移（ADR-0041「新增发射点必漏」的同类教训）；COFF/Mach-O 改成 `is64` 参数共用 |

## 4. 后果

- `lang_obj.c`：新增 `lang_obj_write_elf32()`；COFF 与 Mach-O 各收成一份共用实现
  （`coff_write(obj, out, is64)` / `macho_write(obj, out, is64)`），32 位变体只多
  几个常量与一张重定位映射表——两份代码并存必然会各自漂移（ADR-0041 的教训）。
- `lang_asm.c`：`rip_rel` 判定加 `a->bits == 64`；`bits` 门控扩成四档；
  `reloc_type_supported()` 按格式给出 8/16 位与「32 位绝对」的裁决；
  `emit_moffs_form` 支持符号偏移（D4 末段）。
- `cli.c`：`-f` 三取值 + `format_name()` + usage/非法值文案；`lang_run.c` 三路分派。
- **验证**：`tests/compare_nasm/obj32_struct.py` 一条 CTest 覆盖 4 个用例 × 3 格式
  （`obj32_struct`）；`test_lang_obj` 补三格式的最小产物、全链路与负例
  （552 → 700 项）。
- 文档：`design-object-files.md` 增 §9（32 位三格式），`syntax-v0.1.md` 的
  `-f` 取值与 `[sym]` 语义，手册与状态同步。

## 5. 复审触发条件

1. 需要在 32 位格式里混用 `bits 16`（那时要重新设计「一份源两种位宽」的重定位语义）。
2. 需要在 32 位下支持 GOT/PLT 或 `SECTDIFF`/`SUBTRACTOR`。
3. 有真机链接验证（Linux `ld`、Windows `link.exe`、macOS `ld`）后，D4 的
   `dq sym` 拒收结论与 D9 第 2 条的 macho32 加数口径都要复核。
4. macho32 的 `dq`/`dd` 本地符号引用目前指向真实符号（`extern=1`），NASM 用
   `extern=0` + 节序号 + 字段偏移。有 ld 验证时按实际接受情况统一。
