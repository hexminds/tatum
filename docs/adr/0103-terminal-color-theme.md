---
title: 为 tatum 与 tatum-dbg 增加终端配色与可配置主题
adr_id: ADR-0103
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-28
source_of_truth: false
---

# ADR-0103 为 tatum 与 tatum-dbg 增加终端配色与可配置主题

- **状态**：Accepted（2026-11-27，用户确认四项范围：独立主题文件、
  默认 `auto`、17 个角色、`tatum` 批处理同步上色）
- **日期**：2026-11-27
- **影响范围**：`src/theme.{c,h}`（新增）；`src/dbg.c`、`src/cli.c`、
  `src/diag.{c,h}`、`src/disasm_cmd.{c,h}`、`src/lang_disasm.{c,h}`、
  `src/lang_asm.{c,h}`、`src/CMakeLists.txt`、`src/diag_codes.def`；
  新配置文件契约 `tatum-theme.jsonc`；`tatum` 与 `tatum-dbg` 各新增 4 个
  CLI 选项；`docs/reference/tatum-dbg.md`、`docs/keywords.md` §7、
  `docs/guide-user-manual.md` 第 2 章、`docs/09-operations.md` §3、
  `docs/diagnostics.md`、`README.md`；`tests/`
- **相关**：ADR-0052 D1/D6（独立二进制与提示符判定）、ADR-0053 D8
  （`U` 与 `--disasm` 共用渲染）、ADR-0066（反汇编吞吐基线）、
  INV-05（零第三方运行时依赖）、INV-07（CLI 契约）、
  `docs/08-security-privacy.md` §5（T-07 终端注入）、
  任务卡 `.ai/task-cards/TC-142-dbg-color-theme.md`

## 1. 背景与问题

`tatum-dbg` 是逐行试探编码的交互工具，`tatum` 的诊断与 `--disasm`
也是对拍时最常盯的输出。当前两者都是纯文本：助记符、寄存器、立即数、
标签、注释与诊断级别没有视觉区分，长会话里定位成本高。

需求是「在支持的环境下提供彩色文本，支持命令、寄存器、立即数、关键字
等染色，并可用配置文件定制方案」。它同时带来四个必须回答的问题：

1. **能力判定**：Windows conhost、Windows Terminal、Linux/macOS 终端、
   管道与重定向的支持面不同；颜色不能污染日志与下游工具。
2. **范围**：颜色只加在 `tatum-dbg`，还是批处理也加；哪些输出算「给人
   看的」，哪些算「给机器看的」。
3. **配置归属**：`tatum.jsonc` 是 `tatum` 的公开配置契约（扁平键、
   `--show-config` 输出），主题配置放在哪里才不会扩大既有契约。
4. **与既有架构的关系**：`U` 与 `--disasm` 必须共用版式（ADR-0053 D8），
   `--disasm` 还有实测吞吐基线（ADR-0066）；着色不能另起第二套渲染。

## 2. 决策

### D1 范围：两个二进制都上色，但只给「人读」的输出

- `tatum-dbg`：提示符、`?` 命令表、`A` 回显、`D` 转储、`U` 反汇编、
  `O/B/W` 回显、诊断。
- `tatum`：**诊断**（stderr）与 **`--disasm` 行**（stdout）。
- **不给数据类输出上色**：`-o` 产物、`-l` 清单（含 `-l -`）、`-E`
  展开文本、`--emit-asm`、`--dump-tokens`、`-M` 依赖、`--show-config`
  一律纯文本。这些输出会被下游工具或文件消费，SGR 是污染。
- `tatum --help` 保持纯文本：为帮助文本写一套解析只为着色，收益不足。

### D2 独立主题文件，两个二进制共享

- 默认路径 `./tatum-theme.jsonc`，与 `tatum.jsonc` **互不相干**。
- `--theme <file>` 指定、`--no-theme` 跳过；两者互斥（复用 `CL006`）。
- 不用 `--config`：`tatum` 的 `--config` 已属于 `tatum.jsonc`，
  `tatum-dbg` 也用 `--theme` 保持两个二进制一致。
- 主题文件是扁平 JSONC，规则沿用 `tatum.jsonc`：`//`、`/* */`、尾逗号、
  可选 UTF-8 BOM、不支持 `\u` 转义。顶层键只有 `color` 与 17 个角色名，
  未出现的角色用内置默认值。

被否决的是「复用 `tatum.jsonc`」：那会给 `tatum` 的公开 schema 与
`--show-config` golden 引入主题键，且主题写错会让批处理启动失败；
主题是跨两个二进制的展示配置，独立文件是更小的契约面。

### D3 默认 `auto`，每流独立判定

两个二进制都新增 `--color <auto|always|never>`（默认 `auto`）与
`--show-colors`。优先级：

```text
--color 显式值 > 主题文件 "color" > NO_COLOR（非空即关闭）
             > CLICOLOR_FORCE（非空且 != "0" 强制开）
             > TERM=dumb > isatty + VT 能力
```

- `auto`：对 stdout 与 stderr **分别**判定；管道、重定向、`NO_COLOR`、
  `TERM=dumb`、无 VT 的 Windows 控制台都关闭。
- `always`：非 TTY 也输出 SGR（供测试/重定向）；若流是 Windows 控制台
  但 VT 启用失败，退回单色并报 `DB010`（dbg）/ `CL024`（tatum）。
- `never`：不输出 SGR，也不尝试启用 VT。
- Windows 用 `SetConsoleMode` 加 `ENABLE_VIRTUAL_TERMINAL_PROCESSING`；
  `windows.h` 只在 `theme.c` 的 `.c` 内局部引入，不进任何头文件。
- 关闭时输出与今天逐字节相同；现有 golden 与管道测试不受影响。

### D4 17 个固定角色，SGR 参数由主题覆盖

角色是固定枚举，名字即配置键：`prompt`、`address`、`bytes`、`ascii`、
`mnemonic`、`register`、`immediate`、`keyword`、`label`、`string`、
`comment`、`punct`、`command`、`error`、`warning`、`note`、`code`。
（ADR-0110 追加第 18 个 `hint`——粘贴排队行的行首 `1/3`，默认 `90`；追加在
枚举末尾，既有角色的数值与已写好的主题文件都不受影响。）
默认值以加粗、青、品红、绿、灰为主（深/浅背景都可读）；地址与字节默认
低干扰，`bytes`/`punct` 默认不着色。

主题值是 SGR 参数字符串（如 `1;32`、`38;5;214`），只接受 `[0-9;]`、
长度 1–31、首尾不为 `;`、不出现 `;;`；空字符串表示该角色不着色。
任何其它字符（尤其 `ESC`）都拒收，避免配置注入控制字符（T-07 同类风险）。

### D5 共享渲染模块，批处理快路径不动

- 新增 `src/theme.{c,h}`，放进 `tatum_core`：角色表/默认值、扁平 JSONC
  解析、SGR 输出、显示级文本分类器、配色模式与 VT 判定。
- `tatum`：`diag.c` 把 `default_sink` 的四个格式分支抽成
  `diag_render_default()`；`cli.c` 通过已有的 `TatumOptions.diag_sink`
  注入带样式的 sink，默认 sink 用同一函数、主题为空。**诊断格式只此一处**，
  `--color=never` 的字节由现有 golden 固定。不改 `include/tatum/tatum.h`。
- `tatum-dbg`：`dbg.c` 只包输出层，`Dbg` 持有主题与两个流的开关。
- `U` / `--disasm`：新增 `lang_disasm_format_row()` 把一行拆成
  「地址 / 字节 / 文本 / `; rip-rel`」四段；`print_row` 保留原快速实现。
  颜色关闭（含所有管道与基准）仍走 `print_row`，不增加分配；颜色开启才
  用四段渲染。两者拼接结果由一致性测试钉死（含长 `db` 行、rip-rel 行）。

### D6 显示级分类器，不调用真词法器

分类器只处理单行文本（源码回显或 `ins->text`），直接写流、不建 AST、
不报诊断。它识别注释/字符串/数字/标识符/标点；标识符按「后随 `:`
且非寄存器 → 标签、`lang_is_register()` → 寄存器、语句首的
`lang_is_mnemonic()` → 助记符、显示关键字表 → 关键字、其余 → 标签」。
寄存器与助记符判定复用 `REGS` 与 `insns.dat` 的只读接口，不另建名字表。

被否决的是「用真词法器重扫」：半行/非法行会重复产生诊断，改变诊断计数，
且把展示逻辑耦合到语义层。分类错了只影响颜色，不影响字节。

### D7 不做实时输入高亮（**已被 ADR-0104 取代**）

终端把键入字符直接 echo，程序拿不到正在输入的半行。要做只能在
raw mode 下自己实现行编辑（退格、方向键、Ctrl-C、UTF-8、粘贴、管道），
与收益不成比例。本决策里的「命令染色」只指提示符、`?` 命令表、
`O/B/W` 回显与诊断；文档必须写明这一限制。

> **2026-11-27 追加**：用户要求「边敲边变色」，本条的结论由
> **ADR-0104**（`tatum-dbg` 的 raw-mode 行编辑器）取代。
> ADR-0103 的其余部分（角色表、分类器、主题文件、`--color` 系列）
> 不变；ADR-0104 的实时高亮直接复用本 ADR D6 的 `theme_text()`，
> 不新增角色或配置键。上面这段保留为当时的决策记录。

### D8 新增诊断码

- `DB009`（error）：`tatum-dbg` 主题文件打不开或内容非法；
- `DB010`（warning）：`tatum-dbg` 请求彩色但终端 VT 不可用，已退回单色；
- `CL024`（warning）：`tatum` 同上。
- `tatum` 的主题文件错误复用 `CL012`（打不开）/`CL013`（内容非法），
  与 `tatum.jsonc` 的错误路径一致。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 复用 `tatum.jsonc` 承载主题 | 扩大 `tatum` 的公开 schema 与 `--show-config` golden；主题写错连带批处理失败 |
| 两个二进制各一份主题文件/解析器 | 主题与默认值必然漂移，用户要维护两份 |
| 恒开 ANSI | 重定向/CI 日志带控制字符；`NO_COLOR` 用户无法关闭 |
| 引第三方着色或行编辑库 | 违反 INV-05（零第三方运行时依赖） |
| 用真词法器重扫源行着色 | 半行/非法行重复上报诊断，改变诊断计数 |
| `U`/`--disasm` 在调用方自建版式 | 违反 ADR-0053 D8，两处列宽必然漂移 |
| 给 `-E`/`-l`/`--emit-asm` 上色 | 污染下游工具与文件；数据输出必须可管道 |
| raw mode 实时输入高亮 | 破坏管道、Ctrl-C、IME 与 Windows 控制台，收益不足 |
| 查询终端背景色（OSC 11）自动调色 | 要读终端响应、加超时、污染管道，首版不做 |

## 4. 后果

**正面**

- 交互与对拍时语义层次可见；默认行为在管道/CI 下零变化。
- 主题是纯数据，用户可换 16 色/256 色/真彩色 SGR，不需要改代码。
- 诊断与反汇编共用一套角色与样式，两个二进制的观感一致。
- `--color=always` 让颜色输出可测试、可被外部工具消费。

**负面**

- 新增一个扁平 JSONC 子集解析器（`theme.c`），与 `config.c` 的规则
  存在重复；出现第三个 JSONC 消费者时需要抽公共 scanner。
- 显示关键字表是语言结构的第二份「影子清单」，新增伪指令时要同步，
  否则只是颜色不准，不影响语义。
- 16 色默认在个别终端主题上对比度一般，需要用户覆盖。
- `--disasm` 多了一条着色渲染路径与一个分段格式函数，需要一致性测试
  长期维护。
- 新增 3 个诊断码与 4 个 CLI 选项，文档与帮助文本的维护面扩大。
- Windows 旧控制台无法启用 VT 时只能单色，不能保证「到处都有颜色」。

## 5. 复审触发条件

- Windows 上 VT 启用失败或颜色乱码被报告 ≥ 2 次；
- 显示关键字表与语言新增伪指令不同步、造成明显误色 ≥ 2 次；
- 主题解析与 `tatum.jsonc` 在同一输入上出现不一致结果；
- 用户要求主题预设、256 色/真彩色专用语法或背景自动适配；
- `--disasm` 的着色路径影响吞吐基线（`tools/bench_disasm.py` 关闭颜色
  时仍走 `print_row`，若基线变化超过噪声即复审）；
- 需要给 `-E`/`-l` 等数据输出上色（届时先改本 ADR 的 D1）。

## 6. 实施结论（2026-11-27，v0.2）

三点与设计原文的偏离，均已同步到代码与任务卡：

1. **`lang_disasm_format_row` 未采用**。原设计要把一行拼进 `SBuf` 并返回
   四段偏移，再让调用方分段上色——每行一次分配，且长 `db` 行还要处理
   缓冲增长。实现改为 `lang_disasm_print_row_themed()`：直接流式写四段，
   零分配；`print_row` 一行未改，仍是颜色关闭时的快路径。
   「两套版式必须逐字节一致」由 `test_lang_disasm` 的
   `check_row_consistency()` 守住（短行 / 15 字节上限 / MOFFS 尾巴 /
   300 字节分块行 / 191 字符文本五档）。
2. **`--show-colors` 不在 `tatum-dbg` 与 `tatum` 之间共享输出格式**，
   两者都直接调 `theme_print()`，因此同一份文件可被两个二进制互读。
3. **banner 归 `prompt` 角色**。ADR 原文只写「`- ` 与 `A` 模式地址提示」，
   实现把状态行里的程序名也纳入 `prompt`，让会话首行与提示符同一视觉
   层级；`?` 命令表保留 16 列定宽（关闭颜色时与旧文本逐字节相同）。

另有一处实现期修正：分类器最初在标签定义（`start:`）之后就把「语句首」
置为假，导致同一行的 `mov` 被当作标签引用。现在标签定义不消耗语句首，
与 `rep`/`lock` 前缀同口径（`start: mov ax, 1` 的 `mov` 按助记符着色）。

## 7. 增补（2026-11-27，v0.3）：助记符默认值与主题键 `tab`

**触发**：TC-143 落地后在真终端试用，用户回执两条：①「Tab 只固定前进一格」；
②「汇编指令如 `mov eax` 没有染色」。

**诊断**：② 不是分类器的问题——`theme_text` 已把 `mov` 判成 `mnemonic`，
但 `mnemonic` 的默认值是 `1`（**只加粗、不带颜色**）。多数终端把 `1` 渲染成
「同色加粗」，在默认前景色上几乎没有可观察差别，等于没上色（实测：
`mov eax, 1` 的字节流是 `ESC[1m mov ESC[0m` + `ESC[36m eax ESC[0m`，
`mov` 只多了亮度）。

**D9（默认配色修订）**：`mnemonic` 默认值由 `1` 改为 `1;94`（加粗亮蓝）。
理由：不依赖「加粗是否生效」，亮蓝与 `keyword` 的 `34` 同色系但亮度不同，
在深浅两种背景上都可读；寄存器的 `36` 青、立即数的 `35` 品红、标签的 `33`
黄都不动，一行 `mov eax, 1` 因此有四个可区分的色相。

**D10（主题键 `tab`）**：主题文件接受一个**裸整数**键 `"tab": N`（1..16，
缺省 4），作为 `tatum-dbg` 行编辑器的制表位宽度。语义是「Tab 推进到下一个
制表位」而不是「固定插 N 个空格」：按**显示列**算（宽字符 2 列），落进
缓冲区的是空格而不是 `\t`——汇编器的制表符只是空白，落空格让 `trim_line`
与列宽计算都保持单一实现。数值经 `le_set_tab_width()` 灌进 `LeState`，
编辑器核心仍不读配置文件。

**取舍**：把 `tab` 放进主题文件而不是另起配置文件，因为 `tatum-dbg` 只有
这一个配置文件（D2）；代价是主题文件的语法从「只有字符串值」扩成
「字符串 + 一个整数键」，因此解析器多了一条数值分支。旧主题文件不受影响
（缺省 4），`--show-colors` 的输出多一行 `"tab": N`，往返仍成立。
越界（`0`、`17`）、写成字符串（`"tab": "8"`）、重复出现都走既有
`CL013`/`DB009` 通道报错，**不新增诊断码**。

## 8. 依据

- `src/dbg.c`：`dbg_sink` / `print_span` / `cmd_dump` / `cmd_unassemble` /
  `cmd_loop` 是全部交互输出点。
- `src/lang_disasm.h:55` 与 `src/lang_disasm.c:2566`：`print_row` 的版式
  与 ADR-0053 D8 的共用约定。
- `src/diag.c` 的 `default_sink`、`src/disasm_cmd.c` 的 `disasm_sink`、
  `src/cli.c:1121` 的 `--disasm` 分派：诊断与反汇编的现有出口。
- `src/config.c`：扁平 JSONC 的语法规则（注释、尾逗号、BOM、无 `\u`）。
- `src/compat.h:18`：`tatum_isatty`。
- `docs/08-security-privacy.md` §5：T-07 终端转义注入风险。
- 设计细节与角色默认表：`.ai/task-cards/TC-142-dbg-color-theme.md`。
