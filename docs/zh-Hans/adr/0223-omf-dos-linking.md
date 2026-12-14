---
title: 16 位 OMF 目标文件与 DOS MZ/COM 链接（L2）
adr_id: ADR-0223
version: 0.11
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-11
source_of_truth: true
---

# ADR-0223 16 位 OMF 目标文件与 DOS MZ/COM 链接（L2）

- **状态**：Accepted（2026-12-11，用户选定 OMF 并要求继续开发）。
- **影响范围**：`tatum` 新增 `-f omf` 输出；
  `tatum-link` 新增 OMF 输入与 MZ EXE / `.COM` 输出；`LK` 诊断码；链接器与目标文件验证矩阵；文档。
- **前置**：ADR-0219 D2/D3/D5（16 位阶段与格式选择）、
  ADR-0048（32 位目标文件）、ADR-0222（位宽模型）。

## 1. 背景

ADR-0219 D5 第 5 阶段要求在 16 位目标格式落地后输出 MZ EXE 与 `.COM`。
仓库此前只有 `-f bin` 成品，没有可重定位的 16 位对象格式。
用户在 OMF 与 16 位 COFF 之间选择 OMF，
以获得与 DOS 工具链一致的目标文件语义。

## 2. 决策

### D1 格式子集

- 采用 Intel OMF（OMF-51 记录格式）的小端 16 位子集；
  本 ADR 的 `tatum-link` 只处理 `bits 16` 源文件，
  32 位 OMF 与 32 位段属性报错。`tatum -f omf` 的 32
  位 writer 由 ADR-0224 扩展，链接器读入仍受本 ADR 约束。
  32 位 OMF 的读入与 PE32 输出由 ADR-0225 另行扩展，16 位路径不变。
- 记录：`THEADR(0x80)`、`LNAMES(0x96)`、`SEGDEF(0x98)`、
  `GRPDEF(0x9A)`、`EXTDEF(0x8C)`、`PUBDEF(0x90)`、
  `LEDATA(0xA0)`、`LIDATA(0xA2)`、`FIXUPP(0x9C)`、
  `MODEND(0x8A)`；忽略 `COMENT(0x88)` 等非语义记录。
- 批次 2 前不支持 `GRPDEF`；批次 3 支持（D9）；批次 5 支持 `COMDEF`（D11）；
  批次 6 在唯一组时把公共符号并入该组（D12）；批次 7 支持 16 位 `LIDATA` 读写（D13）；
  批次 8 支持读取 Microsoft Library 归档（D14）。
  仍不支持 `LIDATA` 的 32 位形式 `A3`、`LINNUM`、
  覆盖层与 32 位段；遇到即报 `LK025`（不支持）或 `LK024`（记录损坏）。
- 段对齐固定 paragraph(16)；
  `CODE`/`DATA`/`BSS` 由节属性决定 class；未命名节用序号生成名字。

### D2 `tatum -f omf`

- 每个可分配节输出一条 `SEGDEF`，按出现顺序编号（1 基）。
- `group` 声明（仅 `--syntax nasm` + `-f omf`）输出 `GRPDEF`：
  组名 `LNAMES` 索引 + 每个成员 `0xFF + SEGDEF 索引`；组名同样进 `LNAMES`。
- 全局已定义符号输出 `PUBDEF`（group 字段写所属组索引，
  无组为 0）；未定义外部符号输出 `EXTDEF`；
  局部符号不发布到 `PUBDEF`：
  被引用时 `FIXUPP` 直接指向其所属 `SEGDEF`，
  符号偏移留在被修正字段里（与 NASM `-f obj` 实测一致，避免跨模块局部名冲突）。
- 节数据按 1 KiB 分块输出 `LEDATA`，
  其中足够长的重复串改写为 `LIDATA`（D13）；BSS 不输出数据。
- 重定位输出 `FIXUPP`：16 位段内偏移与自相对（PC 相对）
  修正见下；段基址（paragraph）修正见 D7。
- `MODEND` 写入模块结束；暂不写入口地址（入口由链接器 `-e` 指定）。
- 段内加数直接写入被修正字段；`FIXUPP` 只表达目标与位置。

### D3 `tatum-link` 输入与符号

- 按首记录识别 OMF：首字节最高位为 1、长度与校验和合法，
  且在前若干记录内出现 `THEADR`；与 COFF/ELF/Mach-O 互斥（`LK013`）。
- 解析 `LNAMES`/`SEGDEF`/`GRPDEF`/`EXTDEF`/`PUBDEF`/`LEDATA`/`FIXUPP`/`MODEND`；
  段按 paragraph 对齐合并到 `LinkImage`，符号沿用全局/弱/未定义模型。
- 位宽固定 16：`LinkImage.bits = 16`；
  与 32/64 位 OMF 或其他格式混链报 `LK023`。
- 修正：16 位偏移（frame=目标段或组）、PC 相对与段基址（D8）；组 frame 由 D9 支持；
  external/absolute frame 与 thread 仍不支持（`LK026`）。

### D4 输出

- `-o *.com` → `.COM`：只允许单段、无段基址修正；
  文件 = 段数据（DOS 装入到 `PSP:0x100`，文件内不加前缀），
  入口 IP = `0x100 + 入口偏移`；不写 MZ 头。
- 其他输出名 → MZ EXE：段按 paragraph 顺序装入，
  镜像从 `header_paragraphs * 16` 开始；入口为 `CS:IP`；
  链接器在镜像后合成 4 KiB 栈（`SS = 镜像末段 + 1`，`SP = 0x1000`，
  `minalloc = 0x100`，`maxalloc = 0xFFFF`）。
- MZ 头字段：`MZ`、最后页字节数、页数、重定位项数、头长度（最小 0x20 段）、
  `minalloc`/`maxalloc`、`SS:SP`、校验和 0、`IP`、
  `CS`、重定位表偏移（`0x1C`）、覆盖号 0；`SEG` 修正表见 D8。
- `.COM` 只允许单段、无段基址修正（`LK028`）。
- 不写 DOS 头扩展、不压缩、不做 overlay；不产 `.LIB`。

### D5 诊断

- 新增 `LK024`（OMF 记录损坏：长度/校验和/索引越界）、
  `LK025`（不支持的 OMF 记录或属性）、`LK026`（不支持的 FIXUPP 形态：
  external/absolute frame、thread、
  段修正带目标位移等）、`LK027`（MZ/COM 布局失败：
  段/入口/栈越界或组结构无效）、`LK028`（`.COM` 约束不满足：多段或含段修正）。
- `AS283`：`-f omf` 要求 `bits 16`；`AS284`：
  `group` 声明无效（非 nasm+omf、成员未知/重复、组重名）；`OB004`：
  OMF 段/符号或组名超过 16 位/255 字节。符号重复/缺失、
  入口缺失沿用 `LK004`/`LK005`/`LK010`，不支持的 32 位重定位沿用 `AS020`。

### D6 验证

- 单元测试：OMF 记录读写、`LNAMES`/`SEGDEF`/`GRPDEF` 索引、
  `PUBDEF`/`EXTDEF`、`LEDATA` 分块、
  `LIDATA` 展开（平铺/嵌套/多顶层块/紧随 `FIXUPP`）、
  `FIXUPP` 偏移/PC 相对/段基址/组 frame、校验和、
  损坏记录错误码；MZ 头字段、段布局、栈、入口、重定位表；COM 前缀与约束。
- 端到端：`tatum -f omf` + `tatum-link` 产出 MZ/COM，
  Python 解析头与镜像并核对入口与字节；无 DOS 运行环境，
  所有宿主只做结构 Golden，不以运行断言代替。
- 可选交叉验证：若宿主有 NASM，用 `nasm -f obj` 产出 OMF，
  再由 `tatum-link` 读取并做结构核对；缺失时 SKIP 77。
- 全量 Debug/Release ctest 与文档门禁。

### D7 批次 2：`SEG` 段基址修正（2026-12-11 增补）

- `tatum -f omf --syntax nasm` 接受 `SEG ident` 一元运算符：
  绝对段（`SEGMENT AT`）仍返回段落常量；
  可重定位段或未定义外部符号产生段基址重定位（内部 `LANG_R_SEG16`），被修正字段写 0。
- 字段宽度必须是 16 位；其他宽度报 `AS020`。
  非 OMF 格式维持原行为：`SEG` 只对绝对段求值，否则 `AS282`。
- OMF writer 写 `FIXUPP`：M=1、LOC=2、FRAME=5（目标）、
  无 Target Displacement；
  本文件内定义的符号指向其 `SEGDEF`（`FixDat=0x54`），外部符号 `FixDat=0x56`。
- 与 NASM `-f obj` 实测形态一致；`--syntax nasm` 之外不改方言。

### D8 批次 2：MZ 重定位表（2026-12-11 增补）

- 链接器接受 `FIXUPP` LOC=2（target 为 `SEGDEF` 或外部符号），
  转内部 `LINK_R_SEG16`；组 frame、thread 与段修正带目标位移报 `LK026`。
- 布局后回填：字段值 = 目标输出节相对装入模块起点的段号（`rva / 16`）。
  MZ 头 `e_crlc` = 表项数，`e_lfarlc = 0x1C`，
  每项 `{偏移, 段号}`；
  表超出 0x200 字节头时按 paragraph 扩展（最小 `0x20` 段），镜像随头后移。
- `.COM` 拒绝 `LINK_R_SEG16`（`LK028`）：
  COM 的段值由装入段决定，链接期不可知。

### D9 批次 3：组（`group` / `GRPDEF` / DGROUP）（2026-12-11 增补）

- **语法与范围**：仅 `--syntax nasm` + `-f omf` 接受
  `group <name> <sec> [<sec>...]`；成员必须是此前已出现的节，
  节名可带前导点（NASM 3.02 的 `group` 不接受 `.data`，
  属外部工具限制，oracle 用无点节名）。一个节只属于一个组；组名不得与符号或组重名。
- **组符号**：组名是可重定位的段值符号；`mov ax, dgroup` / `dw dgroup` 发 16 位段基址修正，
  字段写 0，`FIXUPP` 用 `FixDat=0x55`（M=1、
  LOC=2、FRAME=5、TARGET=组），目标索引为 `GRPDEF` 序号。
- **组内符号**：16 位偏移修正（`mov r16, sym`、`dw sym`）
  的 frame 写所属组（`FRAME=1`，frame datum=组索引），
  target 仍是节或外部符号，字段保留符号偏移；`SEG sym` 若 `sym` 在组内，
  target 改为组（`FixDat=0x55`），字段写 0。与 NASM `-f obj` 实测一致。
- **PUBDEF**：组内全局符号的 group 字段写组索引，无组写 0。
- **链接器**：读 `GRPDEF`（组名 + `0xFF <SEGDEF 索引>` 列表），
  按组名合并；成员映射到输出节。组员在最终节序中必须连续，否则 `LK027`。frame 解析：
  `FRAME=5` 取 target 的 frame（target 在组内则组基址，
  否则节基址）；`FRAME=1` 取组基址；`FRAME=0` 取指定节基址；
  `FRAME=2/3` 与 thread 报 `LK026`。`FRAME=4` 只用于 PC 相对。
- **取值**：16 位偏移 = `target_rva + addend - frame_base`；
  段基址 = `frame_base / 16 + addend`。
  `.COM` 仍拒绝段基址修正（`LK028`）；单节组在 `.COM` 中偏移以 0 为基。
- **MZ 重定位表**：表项仍只由段基址修正产生，
  记录被修正字段的位置（`{字段节内偏移, 字段所在节 rva/16}`）；组 frame 不改变表项位置。
- **限制**：批次 3 不做自动节重排（组员不连续即报错），
  批次 4 由 D10 改为自动重排；不做库、`COMDEF`、
  `LIDATA` 与 32 位 OMF；MASM 方言的 `GROUP` 仍不支持（`AS282`）。

### D10 批次 4：组自动重排（2026-12-11 增补）

- **触发**：D9 的 `LK027`（组员不连续）要求用户手工保证节序；
  普通 `section .text` / `.data` / `.bss` 源不应依赖这一点。
- **算法**：布局前把输出节按“块”重排：每个组是一个块，
  成员按原节下标升序；不属于组的节是单节块。
  块按块内最小原下标升序排列。于是每个组的成员在最终节序中连续；
  非组节保持相对顺序，但可能被整体移到某个组块之前或之后。
- **索引映射**：重排后重建 `LinkImage.secs`，
  同步重映射符号的 `sec`、
  每条重定位的 `target_sec`/`frame_sec` 与每个组的成员下标。
  入口在重排之后才解析，不需要额外映射。MZ 镜像、段基址与重定位表按新顺序与 RVA 生成。
- **并发组**：一个节只属于一个组（D9），块之间不重叠，
  因此重排总能满足所有组；组引用失效（内部不变量破坏）仍报 `LK027`。
- **影响**：非组输入字节零变化；含组输入的段序、
  段基址与 MZ 表项位置会变化，属预期行为。`.COM` 单节不受影响。

### D11 批次 5：`COMDEF` 公共符号（2026-12-11 增补）

- **语法与范围**：仅 `--syntax nasm` + `-f omf` 接受
  `common name size[:align]`；其他方言/格式报 `AS285`。
  `size` 是 `1..65535` 的常量表达式；`align` 默认 1，
  必须是 2 的幂、不超过 `size`，且 `size % align == 0`，
  否则 `AS285`。`common` 隐含全局，
  与同名 `global`/`extern` 冲突报 `AS285`，与标签同名按重复定义（`SY001`）。
  NASM 对非整除会静默截断、`:0` 会写 `0x62`（非 near），本仓不复刻。
- **编码**：写 `COMDEF(0xB0)`：每个符号 `name`（pstring）+
  type index `0` + data type `0x61`（near）+ communal
  length `size/align` + segment alignment `align`；
  两个数值沿用 `0x81 + 16 位`变长编码。外部索引空间固定为**先全部 `EXTDEF`、
  后全部 `COMDEF`**，与声明顺序无关；`FIXUPP` 引用公共符号用外部目标（16 位偏移 `0x56`，
  `SEG` 为 `0x56` + `LOC=2`）。
- **链接器**：解析 `COMDEF` 后登记为「未定义 + 公共 + size/align」，
  不在读取时分配。同一名字多个公共声明取最大 `size` 与最严 `align`；
  真实定义（`PUBDEF`）优先，公共被忽略。所有输入读完后、
  布局前把仍为公共的符号分配到专用 BSS 输出节 `.common`（paragraph 对齐，
  追加在输入节之后），按各自对齐依次占位；节内偏移即符号值，
  超过 64 KiB 报 `LK027`。未引用的公共照常分配。
- **取值与限制**：无组或多个组时，公共符号的 16 位偏移以 `.common` 节为 frame，
  `SEG` 取得 `.common` 的段号；唯一组时由 D12 并入该组。
  跨段近引用仍报 `LK026`。`.COM` 因多出 `.common` 节不满足单节约束，
  报 `LK028`。不做 far common（data type `0x62`，
  报 `LK025`）、库与 32 位 OMF。
- **验证**：writer 单元核对 `COMDEF` 字节与外部索引顺序；
  linker 单元覆盖合并、真实定义优先、未引用分配与 `.COM` 约束；
  e2e 覆盖公共引用与 `nasm -f obj` 产物互操作。

### D12 批次 6：唯一组时公共符号并入组（2026-12-11 增补）

- **触发**：D11 把公共符号放在独立 `.common` 节，DOS 程序必须先 `SEG` 装载该段，不能在 `mov ax, dgroup` 之后直接用 16 位偏移访问公共变量；这与常见 small 模型（`common` 位于 DGROUP）不符。
- **决策**：布局前分配公共符号时，若镜像**恰好只有一个组**（典型为 `dgroup`），把 `.common` 追加为该组最后一个成员；无组或多个组时保持 D11 的独立 `.common` 行为。
- **实现取向**：`omf_alloc_commons` 创建 `.common` 后调用 `link_group_add_sec` 把它加入唯一组；随后 D10 的块重排把 `.common` 放在组块末尾。不改 FIXUPP：公共符号引用仍是外部目标 + `FRAME=5`（target），回填时目标在组内，D9 的 frame=target 规则自动取组基址，16 位偏移 = `.common.rva + 节内偏移 - 组基址`，`SEG` = `组基址 / 16`。
- **兼容性**：不含 `common` 的输入字节零变化；无组或多组的含 `common` 输入字节也不变；只有“唯一组 + `common`”输入的段序与回填值改变，属预期。`.COM` 仍在分配之后做单节检查，因此唯一组 + `common` 照旧报 `LK028`。
- **限制**：多个组时无法判定公共符号应归哪个组，保持独立 `.common`；不按组名硬编码 `dgroup`；不做 far common、库与 32 位 OMF。
- **验证**：`test_link_omf` 覆盖唯一组（组员数、组基址、16 位偏移与 `SEG` 回填、MZ 表项）与多组（`.common` 不并入）；e2e 夹具 `omf16_group_common.asm` 断言 `mov ax, dgroup` 之后 `mov dx, buf` 为组内偏移、`SEG buf` 等于组段值。

### D13 批次 7：`LIDATA` 读写（2026-12-11 增补）

- **触发**：`-f omf` 对 `times N db x` 这类重复数据逐字节写 `LEDATA`，目标文件体积随重复次数线性增长；同时 MASM 等 DOS 工具产出的 OMF 会使用 `LIDATA(0xA2)`，链接器此前直接报 `LK025` 无法读取。
- **范围**：writer 对足够长的重复串写 `LIDATA(0xA2)`；linker 读取 `LIDATA(0xA2)`（含嵌套块与多顶层块），并让紧随的 `FIXUPP` 按展开后的偏移定位。32 位形式 `A3` 仍报 `LK025`。
- **writer 取向**：外层仍是 1 KiB 分块：先把重定位字段值写入块内临时字节，再在不含重定位字段（2 字节）的区域识别重复串。周期取 1–4 字节中展开长度最长者；展开长度至少 8 字节且为周期的整数倍。一个重复串写一条 `LIDATA`：`Repeat Count = 展开长度 / 周期`、`Block Count = 0`（字面块）、字面 `count = 周期` 后跟周期字节。重定位字段所在位置不进入重复串；`FIXUPP` 仍紧跟在包含该字段的 `LEDATA` 之后。其余字节与记录顺序保持 `LEDATA`。
- **linker 取向**：`LIDATA` 体为段索引 + 16 位偏移 + 一个或多个 iterated data block。每个块是 `Repeat Count(2) + Block Count(2)`；`Block Count == 0` 时后跟 `count(1) + count` 字节字面数据，整体按 `Repeat Count` 重复；`Block Count != 0` 时后跟该数量的嵌套块，整体再按 `Repeat Count` 重复。展开结果写入段偏移处；`Repeat Count == 0`、字面 `count == 0`、截断、嵌套超过 32 层、展开超过 16 位段长（`0xFFFF`）或目标为 BSS 报 `LK024`。`last`（最近数据记录）以展开后的起点与长度登记，`FIXUPP` 的 `data_off` 相对展开后的数据定位。
- **兼容性**：不含 `LIDATA` 的输入字节零变化；writer 只在重复串达到阈值时改变记录类型，链接后的内存映像不变。NASM 3.02 `-f obj` 对 `db N dup(x)` 仍只写 `LEDATA`，writer 的 `LIDATA` 依 OMF 规范，不以 NASM 形态为准。
- **限制**：不写 `Block Count != 0` 的嵌套块（只读）、不做 32 位 `A3`、库（D14 另行支持）与 32 位 OMF。
- **验证**：writer 单元断言单字节/双周期 `LIDATA` 字节与重定位旁路；linker 单元覆盖平铺、嵌套、多顶层块、紧随 `FIXUPP` 与错误码；e2e 用 `times` 夹具断言 `0xA2` 与链接后镜像。

### D14 批次 8：Microsoft Library 归档读取（2026-12-11 增补）

- **触发**：D1 明确不产 `.LIB`，链接器也没有库容器读取，
  DOS 程序的公共例程只能把全部 `.obj` 逐个写到命令行；
  真实工具链用 `tlink main.obj,app.exe,,lib1.lib` 按需拉取模块。本批次补上“读库并只拉需要的成员”，仍不产库。
- **范围**：只读 Microsoft Library（`!<arch>` 归档）容器；
  库成员只接受 16 位 OMF。不写 `.LIB`、不读 COFF/ELF/Mach-O 库、
  不做整库强制拉取（`-u`/whole-archive）与 32 位 OMF 成员。
- **容器解析**：头 `!<arch>\n`；每个成员是 60 字节归档头（名 16、
  日期 12、uid 6、gid 6、权限 8、十进制大小 10、
  `` `\n`` 结束）+ 数据，数据按偶数填充。成员名 `/` 是链接成员：
  第一个为大端（符号项数、成员头偏移数组、符号名），第二个为小端（成员数、
  成员头偏移数组、符号数、16 位1 基成员索引、符号名）；`//` 是长名表；
  `/<十进制偏移>` 指向长名表。普通短名去掉尾部空格，
  容忍一个尾 `/`（GNU 风格）。成员偏移指向成员头起点（llvm-lib 实测）。
- **字典**：优先第二链接成员，缺失时回退第一链接成员；
  两者都没有报 `LK029`。成员偏移不指向任何已见成员头、
  长名偏移越界、成员数据越过文件尾、
  头终止符或大小字段非法均报 `LK029`。同一符号在字典中重复时取首次出现。
- **按需拉取**：先读命令行上的 `.obj`，再按 `-l` 顺序反复扫描各库符号表，
  直到一整轮没有新成员被拉取：只有镜像中已登记为“未定义且非 common”的符号才触发拉取；
  同一成员只拉一次。成员首字节不是 `THEADR(0x80)` 报 `LK030`；
  成员解析复用 `link_omf_load_mem`，重复定义沿用 `LK004`。
  被拉成员引入的新未定义符号在同一轮后续库中继续解析。
  解析结束后仍未定义的符号仍在重定位应用/入口检查报 `LK005`/`LK010`。
- **CLI**：OMF 分支此前对 `-l` 报 `LK009`，本批次放开；
  `-l <name>` 的参数含路径分隔符或以 `.lib` 结尾时按路径打开，
  否则依次尝试 `<name>.lib`、`<name>`（先 `-L` 目录，后当前目录）。
  找不到或读不了报 `LK029`。COFF/ELF/Mach-O 分支的 `-l` 语义不变（DLL/共享库）。
- **诊断**：新增 `LK029`（静态库打不开或不是合法 Microsoft Library：
  归档头、成员头、字典或长名表损坏）、`LK030`（库成员不是 16 位 OMF）；
  `LK005` 文案改为包含“静态库”。
- **兼容性**：不带 `-l` 的 OMF 链接字节零变化；
  带 `-l` 的新路径只在命令行显式给出库时启用；`.COM`/MZ 的布局与回填逻辑不变。
- **限制**：不产 `.LIB`；不做库内 COFF/32 位 OMF 成员；
  不按 `-u` 强制拉取未引用成员；符号匹配沿用精确匹配（不折叠大小写）；
  不做成员级选择性 COMDEF 合并（成员一旦拉取按整模块语义处理）。
- **验证**：单元手工构造库覆盖第一/第二链接成员、长名成员、迭代拉取、
  未引用成员不拉取、重复定义与损坏字典/非 OMF 成员错误码；
  e2e 用 Python 把 `tatum -f omf` 产物打包为 `.lib`，
  断言 `-l` 链接的 MZ 与直接传多个 `.obj` 逐字节相同、未引用成员不进入镜像。

## 3. 被否决的方案

| 方案 | 理由 |
| --- | --- |
| 16 位 COFF | 用户明确选择 OMF；DOS 工具链与 OMF 语义更匹配 |
| 自造 T16 格式 | 失去与 DOS 目标文件的兼容性，违背选择 OMF 的初衷 |
| 只做 `SEG` 不做组 frame | 组内非首段的 16 位偏移会错，DOS 程序按 DGROUP 装载 DS 时必然错 |
| 自动重排节以满足组连续 | 首批先用 `LK027` 明确拒绝，避免改节序与符号索引；D10 已按“块重排 + 全量索引映射”落地 |
| 首批就做 GRPDEF/LIDATA/COMDEF/32 位 | 范围过大，先把单段偏移/PC 相对闭环跑通 |
| 用 `-f bin` 冒充对象格式 | 没有重定位与符号，无法多模块链接 |
| 读到 `COMDEF` 就立即分配公共区 | 无法取多个声明的最大 size/对齐，也无法让后到的真实定义替换，故 D11 改为布局前统一分配 |
| 把公共并入既有 `.bss` | `.bss` 可能不存在，且用户的 `.bss` 不一定在 DGROUP；隐式并入会改既有节语义 |
| 运行时用 DOSBox 断言 | 引入外部依赖且 CI 不可控；结构 Golden 已能锁定字节 |
| writer 只写 `LEDATA`、仅让 linker 读 `LIDATA` | 用户选定“读写”；`LIDATA` 可压缩重复数据并覆盖 MASM 产物，NASM 不产 `LIDATA` 不构成写入限制 |
| writer 对任意重复串嵌套编码 | 嵌套只增加解码复杂度与错误面；平铺字面块已能表达 1–4 字节周期，嵌套读取足够互操作 |
| 把库成员全部预加载再合并 | 会让未引用模块的符号与数据进入镜像，改变链接结果与体积；D14 只按未定义符号拉取 |
| 用 `-u`/整库拉取作为首批语义 | 增加 CLI 契约面且不是 DOS 链接的默认行为；需要时再单独立项 |
| 解析库内 COFF 成员 | 与 16 位 OMF 链接无意义，且会把格式判定扩散到库层；D14 只接受 OMF 成员并报 `LK030` |

## 4. 后果与复审

- **正面**：`tatum` 具备 16 位可重定位对象输出，
  `tatum-link` 能产 MZ/COM；
  `SEG` 修正与 MZ 重定位表让多段程序可自行装载段寄存器；
  组使 DOS 程序能用 `mov ax, dgroup` 一次装载 DS/ES；符号与段模型与 32/64 位共用。
- **负面**：组自动重排会改变含组输入的最终段序（D10）；公共符号在唯一组时并入该组（D12），
  无组或多组时仍在独立 `.common` 节、需要 `seg` 自行装载，
  `.COM` 无法包含公共；writer 的 `LIDATA` 与 NASM 形态不同（D13）；
  链接器只能读 16 位 OMF 成员的 Microsoft Library，
  不能产库（D14）；无 32 位 OMF；COM 只支持单段且不能含段基址修正。
- **复审触发**：需要 far common、多个组的公共归属策略、
  产出 `.LIB`、`-u`/整库拉取、`LIDATA` 的 32 位形式或嵌套写入、
  32 位 OMF、overlay，或 DOS 运行时自动回归。
