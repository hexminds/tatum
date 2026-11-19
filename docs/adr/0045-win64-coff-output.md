---
title: 新增 win64（COFF AMD64）目标文件输出
adr_id: ADR-0045
version: 0.2
status: Proposed
owner: funnyddq
last_reviewed: 2026-11-19
source_of_truth: true
---

# ADR-0045 `-f win64`：COFF AMD64 目标文件输出

- **状态**：Accepted（用户 2026-11-19 选「全量开工」，本条按 §2 的 D1–D6
  落地；卡见 TC-053，实测校正见 D6 的 `VirtualSize`/填充说明）
- **日期**：2026-11-19
- **影响范围**：`src/lang_obj.{c,h}`（新 writer）、`src/cli.c`（`-f` 取值）、
  `src/lang_asm.c`（「是否对象模式」的判据、8/16 位重定位的诊断）、
  `docs/design-object-files.md`、`docs/syntax-v0.1.md`；语言可见行为：
  新增一个 `-f` 取值，且该格式下 `bits 16/32` 与 8/16 位符号重定位报错
- **相关**：`roadmap` §12 的 P9（ELF64 已完成，COFF/Mach-O 留待后续）

## 1. 背景与问题

`lang_obj` 的 IR 已经是格式无关的（节缓冲 + 符号表 + 重定位表），`bin` 与
`elf64` 两个 writer 消费同一 IR，`lang_obj.h` 的注释就写着「后续格式
（COFF/Mach-O）只增 writer」。但真正加 COFF 时有四个不是「只增 writer」
就能糊过去的问题：

1. **`lang_asm.c` 里 20 处 `format == LANG_FMT_ELF64`** 在表达「这是对象
   模式，允许未定义符号、要发重定位」。多一个格式后，这些判断要么逐个
   改成「非 bin」，要么收敛成一个判据——不改就会出现「win64 下符号被当
   常量、静默编错」。
2. **COFF 没有显式加数**。ELF 用 `.rela.*` 存 `r_addend`，COFF 的重定位项
   只有「偏移 + 符号下标 + 类型」，加数隐含在被重定位字段里。好在现有
   发射点的字段值天然就是加数（见 §2 D3 的表）。
3. **COFF AMD64 没有 8/16 位重定位**。`reloc_type_for_width()` 会为 8/16 位
   符号字段产出 `R_X86_64_8/16`，这两种在 COFF 里无对应类型，必须报错而不是
   猜一个。
4. **NASM 的 `-f win64` 不可整文件对拍**。实测一份三行源（`call g` /
   `mov eax,[g]` / `ret`）产出的 223 字节里含 `TimeDateStamp = 0x6AFEE116`
   与一个记录绝对路径的 `.file` 符号——同一份源在不同时刻、不同目录下
   字节不同。逐字节对拍这个口径在这里**用不了**。

实测基线（`nasm -f win64`，同上三行）：

| 项 | 值 |
| --- | --- |
| 文件头 | Machine `0x8664`、1 个节、`SizeOfOptionalHeader = 0` |
| `.text` | `VirtualSize 0`、`SizeOfRawData 13`、`PointerToRawData 60`、`Flags 0x60500020` |
| 重定位 | `off=0x01 type=0x04`（REL32，`call g`）、`off=0x08 type=0x02`（ADDR32，`mov eax,[g]`） |
| 符号 | `.file`（含 aux）、`.text`（STATIC + aux）、`.absolut`、`g`（EXTERNAL, sec 0）、`f`（EXTERNAL, sec 1） |

## 2. 决策

### D1 格式名取 `win64`，不取 `coff`

NASM 里 `-f coff` 是 **32 位 i386 COFF**，`-f win64` 才是 64 位 COFF。既然
`bin`/`elf64` 已经沿用 NASM 的名字，这里继续沿用：`-f win64` 表示 COFF
AMD64；`coff`（i386）**不占名**，留给将来的 32 位输出（P10）。

`LangAsmFormat` 追加 `LANG_FMT_WIN64`，`cli.c` 的 `-f` 解析与错误文案
（`expected 'bin' or 'elf64'`）同步加一项。

### D2 只支持 `bits 64`，其他模式直接报错

COFF AMD64 只有 64 位一种解释。`-f win64` 遇到 `bits 16` / `bits 32` 时
报 `format 'win64' requires bits 64`，**不做**「自动当 64 位」的猜测——
本项目的既有口径是模式不符必须报错（ADR-0041 之后一致）。

### D3 加数不重写；writer 只做类型映射

现有发射点写进字段的值已经是加数，COFF 链接器正是把字段当加数：

| 内部类型（ELF 常量） | 发射时字段 | 现有 ELF 加数 | COFF 类型 | 折进字段的值 |
| --- | --- | --- | --- | --- |
| `R_X86_64_64` | `field`（用户加数） | `field` | `ADDR64`（`0x01`） | 不变 |
| `R_X86_64_32` / `32S` | `field` / `disp` | 同字段 | `ADDR32`（`0x02`） | 不变 |
| `R_X86_64_PC32` | `field` | `field − 4` | `REL32`（`0x04`） | 不变 |
| `R_X86_64_PLT32` | `field` | `field − 4` | `REL32`（`0x04`） | 不变 |

关键点在 PC 相对两条：ELF 的 `A = field − 4` 是因为公式是 `S + A − P`；
COFF 的 `REL32` 公式是 `S + A − (P + 4)`，字段里的 `field` 直接就是 A。
两条路径算出的最终位移相同（`S + field − (P + 4)`），所以**不需要改写
字段**，只把类型换成 `REL32`、丢掉那个 `−4`。

对外部类型 `sym` 字段（`section_sym` 之外）一律映射到 `LangObjSym` 的
符号下标；重定位项的 `sym` 字段在 COFF 里就是符号表下标（1 基、0 是
空符号），与 IR 的下标语义一致，不需要再转。

### D4 8/16 位重定位在**匹配/发射阶段**报错，不留给 writer

`R_X86_64_8` / `R_X86_64_16` 在 COFF AMD64 无对应类型。报错点在
`reloc_type_for_width()` 的调用方（`-f win64` 且宽度 < 32 且带符号时），
诊断带源码位置：

```text
tatum: a.asm:7:5: error: COFF (win64) has no 16-bit relocation; widen the field or use -f elf64
```

放在发射期而不是写文件期的理由：写文件期已经丢了行列号，用户拿不到
「哪一行」。这与 BUG-021「唯一形式被门控排除时静默零字节」的教训同源。

### D5 符号表：不复制 NASM 的 `.file` 与时间戳

- **不写** `TimeDateStamp`（写 0）、**不写** `.file` 符号与 aux：这两项让
  产物不可复现，而本项目所有产物都要能做 diff。NASM 写 `0x6AFEE116` 与
  源码绝对路径，属于它的可复现性缺口，不是我们要对齐的行为。
- **每个节一个 STATIC 节符号 + 1 个 aux 节定义**（Length、重定位数、
  行号数 0、Checksum 0、Number 0、Selection 0）：这是链接器做
  `SECTION`/`SECREL` 重定位与 `/Gy` 折叠时要读的信息，NASM 也这么写。
- 符号分类：`section < 0` → `IMAGE_SYM_CLASS_EXTERNAL`(2) + 节号 0；
  `global` → EXTERNAL + 节号；其余本地符号 → `IMAGE_SYM_CLASS_STATIC`(3)
  + 节号。`syms[0]` 是空符号（18 字节全 0）。
- 名字 ≤ 8 字节直接内联；超过则写 `/偏移` 并把名字放进字符串表
  （表尾长度字段含自身 4 字节）。

### D6 节映射与验证口径

| IR 节 | COFF 特征 |
| --- | --- |
| `PROGBITS` 且名以 `.text` 开头 | `CNT_CODE \| MEM_EXECUTE \| MEM_READ`，`6` 字节对齐特征按 `align` 折算 |
| 其它 `PROGBITS` | `CNT_INITIALIZED_DATA \| MEM_READ \| MEM_WRITE` |
| `NOBITS` | `CNT_UNINITIALIZED_DATA \| MEM_READ \| MEM_WRITE`，`PointerToRawData = 0` |

`VirtualSize` 恒 0（对象文件，与 NASM 一致）；`SizeOfRawData` 对 `PROGBITS`
写实际字节数、对 `NOBITS` 写节大小且 `PointerToRawData = 0`。**不做任何
填充**：实测 NASM 把各节数据首尾相接（13 字节的 `.text` 之后立刻是重定位表，
`PointerToRawData` 不按 4 对齐），本实现照此，避免为「看起来整齐」引入与
基线不一致的字节。

**验证不做整文件逐字节对拍**（D5 已说明原因），改为三段结构对拍：
节字节、重定位三元组 `(offset, 类型, 目标符号名)`、全局符号
`(名字, 节号, 值)` 全部与 `nasm -f win64` 相等；用 Python 解析两个 `.obj`
后比较（脚本进 `tests/`，不进 CTest 的逐字节族，单独一条 CTest）。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 格式名用 `coff` 表示 64 位 | 与 NASM 相反（NASM 的 `coff` 是 i386），将来做 32 位输出时无名字可用 |
| 把加数写进 `.reloc` 之外的附加结构 | COFF 格式里没有这个字段，链接器不认 |
| 复制 NASM 的 `.file` 与时间戳以换取逐字节一致 | 产物不可复现；且 `TimeDateStamp` 每次不同，逐字节对拍本身就不成立 |
| 8/16 位重定位留到 writer 再报错 | 丢失源码位置，诊断质量低于 `09-operations` 的要求 |
| 引入 `LangRelocKind` 抽象层，两个 writer 各自映射 | 20 处发射点全部要改，收益只是命名更中性；本版先用 ELF 常量做内部规范，代价是 `lang_obj.h` 里要注明「类型值是内部规范，不是磁盘格式」 |

## 4. 后果

- **`lang_asm.c` 的判据收敛**：新增 `static bool lang_fmt_is_obj(LangAsmFormat)`
  （`!= LANG_FMT_BIN`），把 20 处 `== LANG_FMT_ELF64` 改为它。这是本 ADR
  里唯一触及编码器的地方，且是纯判据替换，不改任何字节。
- **新增诊断**：`format 'win64' requires bits 64`、`COFF (win64) has no
  8/16-bit relocation`。
- **文档**：`design-object-files.md` 增 COFF 节；`syntax-v0.1.md` 的 `-f`
  取值补 `win64`；`development-status.md` 的格式矩阵加一列。
- **不做的事**：不实现 32 位 i386 COFF、不实现 `.drectve` / `.seh` 等
  MSVC 伪指令、不实现 `/Gy` 函数级折叠、不写行号表（`NumberOfLinenumbers`
  恒 0）。

## 5. 复审触发条件

1. 需要产出 32 位 COFF（`-f coff`）或 Mach-O 时——那时才值得引入
   `LangRelocKind` 抽象层。
2. 需要行号表或 `.seh` 展开信息时（异常处理的链接需求）。
3. NASM 的 COFF 产物格式发生不兼容变化时（`reference/sources.md` 记的
   基线版本变了）。
