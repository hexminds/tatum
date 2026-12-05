---
card_id: TC-142
title: tatum / tatum-dbg 终端配色与可配置主题
level: L2
status: Completed
owner: funnyddq
created: 2026-11-27
related_adr: [ADR-0103]
related_task: []
related_inv: [INV-05, INV-07]
---

# TC-142 tatum / tatum-dbg 终端配色与可配置主题

> **已实施（2026-11-27）：ADR-0103 已 `Accepted`，本卡 `Completed`；
> 实施结论与三处偏离见文末「实际改动 / 偏离项」与 ADR-0103 §6。**
> 立项时按卡内红→绿顺序实施，白名单之外的文件未改。
>
> 范围（2026-11-27 用户确认）：`tatum-dbg` 与 `tatum` 批处理**都**上色；
> 默认 `auto`；17 个角色；主题文件独立于 `tatum.jsonc`。因为批处理共用，
> 文件命名由草案的 `tatum-dbg.jsonc` 改为两个二进制共享的
> **`tatum-theme.jsonc`**（仍是独立文件，不动 `tatum.jsonc` 的 schema）。

## 目标

改完后：

- 在支持 ANSI 的终端里：
  - `tatum-dbg` 的提示符、命令表、`A` 回显、`D` 转储、`U` 反汇编、
    `O/B/W` 回显与诊断带颜色；
  - `tatum` 的**诊断**（stderr）与 **`--disasm` 行**（stdout）带颜色。
- 管道、重定向、`NO_COLOR`、`TERM=dumb`、无 VT 的 Windows 控制台：
  两者输出与今天**逐字节相同**（`auto` 默认关闭）。
- `tatum-theme.jsonc`（当前目录；`--theme` 指定、`--no-theme` 跳过）
  可覆盖任意角色的 SGR 参数；未知角色、非法样式、重复键在启动时报错
  并退出 2。
- `--show-colors` 打印**生效**配色表（JSONC，可当配置模板）。
- **不**给数据类输出上色：`-o` 产物、`-l` 清单、`-E` 展开文本、
  `--emit-asm`、`--dump-tokens`、`-M` 依赖、`--show-config` 一律纯文本。

## 依据

- 约束：`docs/01-charter.md` INV-05（零第三方运行时依赖）、INV-07
  （CLI 契约）、`docs/08-security-privacy.md` §5（T-07 终端注入）。
- 既有决策：
  - ADR-0052 D1：`tatum-dbg` 独立二进制、独立选项表；D6：提示符只在
    stdin/stdout 都是终端时出现。
  - ADR-0053 D8：`U` 与 `tatum --disasm` 共用同一套行渲染，版式只此一处。
  - ADR-0066：反汇编吞吐有实测基线，`--disasm` 快路径不得退化。
- 既有实现：`src/dbg.c`、`src/disasm_cmd.c`（`disasm_sink` /
  `lang_disasm_print_row`）、`src/diag.c`（`default_sink`）、
  `src/cli.c`（配置合并与 `--disasm` 分派）、`src/config.c`（JSONC 规则）、
  `src/compat.h`（`tatum_isatty`）、`src/lang_disasm.{c,h}`、
  `tests/unit_tests.py` / `tests/unit_tests_dbg.py`。

## 变更级别与理由

**L2**。理由：两个可执行文件的 CLI 契约各新增 4 个选项；新增
`tatum-theme.jsonc` 配置契约；`tatum` 的诊断与 `--disasm` 输出从「纯文本」
变成「可选带 SGR」，需要明确开关、降级、每流判定与管道口径；新增 3 个
诊断码。不改汇编语义、不改 `include/tatum/tatum.h`、不改 `tatum.jsonc`
的 schema、不改任何产物字节。

## 设计方案（五要素）

1. **改动点与文件**：
   - 新增 `src/theme.{c,h}`（放入 `tatum_core`）：角色表、默认值、扁平
     JSONC 主题解析、SGR 输出、显示级文本分类器、配色模式与终端能力判定
     （Windows VT 在本文件内局部引入 `windows.h`）；
   - `src/diag.{c,h}`：把 `default_sink` 的四个格式分支抽成
     `diag_render_default(FILE*, style, enabled, ...)`，纯文本路径逐字节
     不变；`tatum` 的 CLI sink 调同一函数带样式；
   - `src/cli.c`：新增 4 个选项、加载主题、按流判定颜色、给 `tatum`
     安装带样式的诊断 sink、把主题传给 `--disasm`；
   - `src/disasm_cmd.{c,h}`：`disasm_run_file` 增加主题参数；`disasm_sink`
     给 `error/warning/note` 与码着色；逐行输出按开关选 `print_row`
     快路径或分段着色路径；
   - `src/lang_disasm.{c,h}`：新增 `lang_disasm_format_row()`，把一行拆成
     「地址 / 字节 / 文本 / `; rip-rel`」四段（`print_row` 不动），供着色；
   - `src/lang_asm.{c,h}`：导出 `lang_is_register()` 与
     `lang_is_mnemonic()` 两个只读判定，复用 `REGS` 与 `insns.dat`，
     不另建名字表；
   - `src/dbg.c`：加载主题、判定颜色、把 8 个输出点改为按角色输出；
   - `src/CMakeLists.txt`：`theme.c` 加进 `tatum_core`；
   - `src/diag_codes.def`：新增 `DB009`（dbg 主题配置错误，error）、
     `DB010`（dbg 彩色降级，warning）、`CL024`（tatum 彩色降级，warning）；
   - `tests/`：新增 `test_theme`（C），扩展 `test_lang_disasm`、
     `unit_tests.py`、`unit_tests_dbg.py`；
   - 文档：`docs/reference/tatum-dbg.md`、`docs/keywords.md` §7、
     `docs/guide-user-manual.md` 第 2 章、`docs/09-operations.md` §3、
     `docs/diagnostics.md`（重新生成）、`README.md`。

2. **取向**：
   - 颜色只加在**输出层**，不进入汇编/反汇编数据结构；关闭时所有写路径
     与现状完全一致（`theme_begin/end` 在 disabled 时是空操作）。
   - 主题是「角色 → SGR 参数字符串」的定长表（17 个角色，每项 ≤ 31 字节），
     默认值编译进二进制；配置文件只覆盖给出的键。
   - 两个二进制共用同一份 `theme.c` 与同一个 `tatum-theme.jsonc`；
     `tatum-dbg` 不再另立主题实现。
   - 判定是**显示级**的，不调用会产诊断的真词法器；寄存器/助记符判定
     复用汇编器已有的表，只有「关键字/语句首 token/注释形态」是显示规则。
   - `--disasm` 的快路径：颜色关闭（含所有管道/测试）仍走
     `lang_disasm_print_row`，不产生额外分配；颜色开启才走分段渲染。
   - `tatum` 的诊断样式通过 `TatumOptions.diag_sink` 已有的扩展点注入，
     不改公共头，也不引入全局主题。

3. **兼容性与影响面**：
   - 默认 `auto`：两个二进制在管道/重定向/`NO_COLOR`/`TERM=dumb`/无 VT
     的 Windows 控制台都输出与今天逐字节相同的内容。现有
     `unit_tests.py`（397 条）与 `unit_tests_dbg.py`（489 行）以管道运行，
     默认路径零变化。
   - `--disasm` 吞吐基线（`tools/bench_disasm.py`，管道）不变；着色只在
     终端或显式 `always` 时启用。
   - `tatum` 的 `--help` 文本会增加 4 个选项（既有 help 断言同步）；
     `tatum.jsonc` 的键、`--show-config` 输出、诊断文本格式、退出码不变。
   - 新选项都是新增；`--color` 取非法值复用 `CL001`，`--theme` 与
     `--no-theme` 互斥复用 `CL006`。
   - 新增诊断码需同步 `docs/diagnostics.md` 与覆盖率门禁；
     `tatum` 的主题文件错误复用 `CL012`（打不开）/`CL013`（内容非法），
     `tatum-dbg` 用 `DB009`。

4. **被否决的方案与理由**：
   - 复用 `tatum.jsonc`：它是 `tatum` 的公开配置契约，加入主题键会让
     `tatum` 的 schema 与 `--show-config` golden 一起变化，且主题写错会
     连带批处理启动失败。
   - 两个二进制各一份主题文件/解析器：主题会漂移，用户要维护两份。
   - 恒开 ANSI：重定向到日志/CI 会带控制字符；`NO_COLOR` 用户无法关闭。
   - 引第三方着色/行编辑库：违反 INV-05。
   - 用真词法器重扫源行：半行/非法行会重复上报诊断，改变诊断计数。
   - `U`/`--disasm` 在调用方自建版式：违反 ADR-0053 D8，两处列宽必然漂移。
   - 给 `-E`/`-l`/`--emit-asm` 等数据输出上色：会污染下游工具与文件。
   - raw mode 实时给输入上色：破坏管道、Ctrl-C、IME 与 Windows 控制台。
   - 查询终端背景色（OSC 11）自动调色：要读终端响应、加超时、污染管道。

5. **验证方式**：
   - 红阶段：先加 `--color=always` 的 Python 断言（确切 SGR）与
     `test_theme` 解析断言，未实现时失败；记录失败数。
   - 绿阶段：`unit_python` / `unit_dbg` 全绿；两个二进制的默认管道输出
     与改动前逐字节相同（改动前二进制生成 golden 并固定）；
     `--color=never` 全输出无 `ESC`；`--show-colors` 可被自身解析器重读。
   - 版式：`lang_disasm_format_row` 与 `print_row` 对语料逐字节一致
     （含 > 8 字节行、`db` 退化行、`; rip-rel` 行）。
   - 性能：`tools/bench_disasm.py` 在颜色关闭（管道）下与基线同档；
     不为着色改 `print_row`。
   - 证据级：Windows Terminal + conhost、Linux xterm 各人工跑一遍；
     模拟 VT 不可用，确认 `auto` 降级、`always` 报 `DB010`/`CL024`。

## 设计细节

### D1 范围与不做

| 做 | 不做 |
| --- | --- |
| `tatum-dbg` 的交互输出 | `tatum` 的产物/清单/展开文本/依赖/配置转储 |
| `tatum` 的诊断（stderr） | `tatum --help`（保持纯文本，避免为帮助文本写解析） |
| `tatum --disasm` 的 stdout 行 | 反汇编汇总行（`ds_summary`）暂不着色 |
| 17 个固定角色 + 默认值 | 主题预设 / 256 色专用语法 / 背景探测 |
| 每流独立判定（stdout / stderr） | 实时输入高亮（终端 echo 不经过程序） |
| 扁平 JSONC 覆盖 | 嵌套配置、include、环境变量插值 |

## D2 能力判定与开关

两个二进制都新增（沿用 `opts.c`「长选项必须带参数」，不引入可选参数）：

```text
--color <auto|always|never>   配色模式（默认 auto）
--theme <file>                读取指定主题文件
--no-theme                    不读取默认主题文件
--show-colors                 打印生效配色（JSONC）并退出 0
```

`tatum` 原有 `--config` 仍只指 `tatum.jsonc`，与 `--theme` 正交。
配置文件的 `"color"` 也可给模式；优先级：

```text
--color 显式值 > 主题文件 "color" > NO_COLOR（非空即关闭）
             > CLICOLOR_FORCE（非空且 != "0" 强制开）
             > TERM=dumb > isatty + VT 能力
```

- `always`：非 TTY 也输出 SGR（供测试/重定向）；若流是 Windows 控制台
  但 VT 启用失败，则退回单色并报 `DB010`（dbg）/ `CL024`（tatum）。
- `never`：完全不输出 SGR，也不尝试启用 VT。
- `auto`：对 **stdout 与 stderr 分别**判定；任一条件不满足即该流关闭。
- Windows：`theme.c` 内局部 `#define WIN32_LEAN_AND_MEAN` + `<windows.h>`，
  用 `GetConsoleMode`/`SetConsoleMode` 加
  `ENABLE_VIRTUAL_TERMINAL_PROCESSING`（0x0004）；失败只影响该流。
  不把 `windows.h` 放进任何 `.h`。
- `NO_COLOR` 按 no-color.org：变量存在且非空即关闭（空串视为未设置）。
- 关闭时 `theme_begin/end` 不写任何字节，保证管道输出恒等。

### D3 角色与默认配色

角色是固定枚举（`TatumRole`），名字即配置键；默认值：

| 角色 | 默认 SGR | 用途 |
| --- | --- | --- |
| `prompt` | `1;32` | dbg 命令提示符 `- ` 与 `A` 模式地址提示 |
| `address` | `90` | `A`/`D`/`U`/`--disasm` 的地址列 |
| `bytes` | 空 | 十六进制字节列（默认不着色） |
| `ascii` | `90` | `D` 的 ASCII 列 |
| `mnemonic` | `1` | 指令助记符（含 `rep`/`lock` 前缀） |
| `register` | `36` | 寄存器（含 `k1`/`zmm0`/`cr0`/`st0`） |
| `immediate` | `35` | 数字字面量、`{1to16}` 的计数 |
| `keyword` | `1;34` | `bits`/`org`/`section`/`global`/宽度词/数据伪指令/`#` 元前缀 |
| `label` | `33` | 标签定义与引用、`.local` |
| `string` | `32` | `'...'` / `"..."` |
| `comment` | `2` | `//`、`/* */`、`U`/`--disasm` 行尾 `; rip-rel` |
| `punct` | 空 | 标点与运算符（默认不着色） |
| `command` | `1;36` | dbg 命令表的命令字母、`O/B/W` 回显里的命令词 |
| `error` | `1;31` | 诊断 `error` 标签 |
| `warning` | `1;33` | 诊断 `warning` 标签 |
| `note` | `1;36` | 诊断 `note` 标签 |
| `code` | `2` | 诊断码 `[AS165]` |

说明：

- 默认值优先保证深色与浅色背景都可读：主色只用加粗、青、品红、绿、灰；
  地址/字节默认低干扰。16 色在个别主题上仍可能对比不足，由用户覆盖。
- 空字符串合法，表示该角色不着色。
- SGR 只接受 `[0-9;]`、长度 1–31、首尾不为 `;`、不出现 `;;`；任何其它
  字符（尤其 `ESC`）报错，杜绝配置注入控制字符（T-07 同类风险）。

### D4 主题文件

默认路径 `./tatum-theme.jsonc`，**两个二进制共用**，与 `tatum.jsonc`
互不相干。格式是扁平 JSONC，规则沿用 `tatum.jsonc`：`//`、`/* */`、
尾逗号、可选 UTF-8 BOM、不支持 `\u` 转义。顶层键只有 `color` 与
17 个角色名：

```jsonc
{
  // auto | always | never
  "color": "auto",

  "prompt": "1;32",
  "register": "36;1",
  "immediate": "38;5;214",   // 也接受 256 色 SGR
  "comment": "90",
  "bytes": ""                // 显式不着色
}
```

- 只写要覆盖的键；未出现的角色用内置默认值。
- 未知键、重复键、非字符串值、非法 `color`、非法 SGR：
  - `tatum`：`CL013`（文件:行号），退出 2；
  - `tatum-dbg`：`DB009`（文件:行号），退出 2。
- `--theme` 指向的文件不存在：`tatum` 用 `CL012`，dbg 用 `DB009`；
  默认文件不存在则静默用默认值。`--no-theme` 与 `--theme` 互斥（`CL006`）。
- 解析器放在 `theme.c`，是 `config.c` 的**扁平子集**（不含数组/嵌套/
  数字/布尔）。被否决的「共用 `config.c`」见上；若将来出现第三个 JSONC
  消费者，再抽公共 scanner（复审触发条件之一）。

### D5 渲染架构

`src/theme.h`（`tatum_core`）：

```c
typedef enum {
    TATUM_ROLE_PROMPT, TATUM_ROLE_ADDRESS, TATUM_ROLE_BYTES,
    TATUM_ROLE_ASCII, TATUM_ROLE_MNEMONIC, TATUM_ROLE_REGISTER,
    TATUM_ROLE_IMMEDIATE, TATUM_ROLE_KEYWORD, TATUM_ROLE_LABEL,
    TATUM_ROLE_STRING, TATUM_ROLE_COMMENT, TATUM_ROLE_PUNCT,
    TATUM_ROLE_COMMAND, TATUM_ROLE_ERROR, TATUM_ROLE_WARNING,
    TATUM_ROLE_NOTE, TATUM_ROLE_CODE, TATUM_ROLE_COUNT
} TatumRole;

typedef enum {
    TATUM_COLOR_AUTO, TATUM_COLOR_ALWAYS, TATUM_COLOR_NEVER
} TatumColorMode;

typedef enum { TATUM_TEXT_SOURCE, TATUM_TEXT_DISASM } TatumTextMode;

typedef struct {
    char style[TATUM_ROLE_COUNT][32]; /* SGR 参数，空串 = 不着色 */
    TatumColorMode mode;
} TatumTheme;
```

输出原语：

```c
void theme_begin(FILE *out, const TatumTheme *t, TatumRole r, bool enabled);
void theme_end(FILE *out, const TatumTheme *t, TatumRole r, bool enabled);
void theme_text(FILE *out, const TatumTheme *t, bool enabled,
                TatumTextMode mode, const char *text);
void theme_diag_tag(FILE *out, const TatumTheme *t, bool enabled,
                    int level, const char *code);
```

- `begin/end` 在 `enabled == false` 或该角色样式为空时是空操作；
  `end` 只在确实写过 `begin` 时补 `ESC[0m`。
- 不嵌套角色：文本分类器内部逐段 `begin→fputs→end`。
- `tatum`：`cli.c` 在 `TatumOptions.diag_sink` 上安装一个带样式的 sink，
  `user` 指向 `{ const TatumTheme *, bool enabled }`；sink 调
  `diag_render_default(...)`。`diag.c` 的默认 sink 用同一函数、主题为空，
  因此**格式只此一处**，`--color=never` 的逐字节输出由现有 golden 固定。
- `tatum-dbg`：`dbg.c` 的 `Dbg` 增加 `TatumTheme theme; bool color_out,
  color_err;`；`dbg_sink` 用 `color_err`，其余输出用 `color_out`。
- `U` / `--disasm` 的版式：新增

  ```c
  typedef struct {
      SBuf line;
      size_t addr_off, addr_len;
      size_t bytes_off, bytes_len;
      size_t text_off, text_len;
      size_t suffix_off, suffix_len;
  } LangDisasmRow;

  void lang_disasm_format_row(LangDisasmRow *row, int digits, uint64_t addr,
                              const unsigned char *bytes, int len,
                              const LangDisasmInsn *ins);
  ```

  `print_row` 保留原快速实现（批量、颜色关闭）；着色路径用
  `format_row` 的四段分别套角色。一致性测试要求两者拼接结果逐字节
  相同（含长 `db` 行、`; rip-rel` 后缀）。

### D6 显示级文本分类器

输入是**单行**文本（`A` 回显的源码、`U`/`--disasm` 的 `ins->text`），
输出是「段 + 角色」，不建 AST、不报诊断、不分配内存（直接写流）。规则：

1. 空白原样输出；`//` 到行尾、`/* ... */` 到闭合 → `comment`。
2. `'...'` / `"..."`（含转义）→ `string`。
3. 数字：`0x`/`0b`/`0o` 前缀、十进制、带 `.`/指数的浮点、`1to16`
   这类「数字+字母」整体 → `immediate`。
4. 标识符（`[A-Za-z_][A-Za-z0-9_]*`，以及 `.name` 形态的局部标签）：
   - 后随 `:` 且不是寄存器 → `label`（`es:`/`fs:` 先按寄存器命中）；
   - `lang_is_register()` → `register`；
   - `lang_is_mnemonic()` 且在**语句首 token**（或 `rep`/`lock`/`repne`
     之后）→ `mnemonic`；
   - 命中显示关键字表 → `keyword`；
   - 其余 → `label`（引用）。
5. `#` 元前缀与其后的标识符 → `keyword`。
6. 其余标点/运算符 → `punct`。
7. `;` 在源码模式是**语句分隔符**（`punct`），其后重置「语句首」；
   在反汇编模式是注释起点（到行尾 `comment`），因为 `U`/`--disasm` 的
   `; rip-rel` 是注释。用 `TatumTextMode` 区分。
8. 显示关键字表只列结构性词：`bits`/`org`/`section`/`global`/`extern`/
   `cpu`/`align`/`use16/32/64`、`db/dw/dd/dq/dt/do/dy/dz`、
   `resb/resw/resd/resq/rest/reso/resy/resz`、
   `byte/word/dword/qword/tword/oword/yword/zword`、
   `rel/abs/far/near/short/strict/default`。表在 `theme.c` 内，注释标明
   「显示级，不参与语义；语言新增伪指令时同步」，并由 Python 用例覆盖
   代表性行。

**已知取舍**：这是近似分类，不是词法器的第二份实现。分类错了只影响颜色，
不影响字节与诊断。

### D7 「命令染色」的边界

终端把用户键入的字符直接 echo 到屏幕，程序拿不到「正在输入的半行」，
因此**不做实时输入高亮**。本卡所谓命令染色指：

- dbg 命令提示符 `- ` 与 `A` 模式地址提示；
- `?` 命令表里的命令字母（`A`/`D`/`O`/`B`/`W`/`U`/`Q`/`?`）；
- `O`/`B`/`W` 执行后的回显；
- 两个二进制的诊断 `error/warning/note` 与码。

如果要求「敲命令时就变色」，必须引入 raw-mode 行编辑器（自己处理退格、
方向键、Ctrl-C、UTF-8、粘贴、管道），与本卡的收益不成比例，明确不做；
文档写明这一限制。

### D8 测试与文档

- C 单测 `test_theme`：
  - 默认表完整（17 个角色、默认值精确相等）；
  - 扁平 JSONC：注释、尾逗号、BOM、空字符串、256 色 SGR、`38;2;…`；
  - 负例：未知键、重复键、`color` 非法、SGR 含字母/`ESC`/首尾 `;`、
    超长；错误行号正确；
  - 角色名 ↔ 枚举双向映射；`theme_text` 对代表性源码/反汇编行的分段
    角色断言。
- `tests/unit_tests_dbg.py`：
  - 默认（管道）输出与改动前 golden 逐字节相同；
  - `--color=always` 对 banner、prompt、`A` 回显、`D`、`U`、`?`、诊断
    断言确切 `ESC[..m` 序列；
  - `--color=never` 时全输出无 `ESC`；
  - 主题覆盖、CLI 覆盖主题、`NO_COLOR`/`CLICOLOR_FORCE` 优先级；
  - `--show-colors` 输出可被 `--theme` 重新读入；
  - 非法主题退出码 2、消息含文件名与行号。
- `tests/unit_tests.py`（tatum）：
  - 默认管道下所有既有断言不变；
  - `--color=always` 时诊断与 `--disasm` 有确切 SGR，`-E`/`-l`/`-o`/
    `--show-config` 无 `ESC`；
  - 主题错误路径（CL012/CL013）与降级 warning（CL024）。
- `test_lang_disasm` 增加分段/整行一致性断言。
- 文档：`docs/reference/tatum-dbg.md` 新增「配色与配置」一节；
  `docs/keywords.md` §7 与 `docs/guide-user-manual.md` 第 2 章补 4 个
  tatum 选项；`docs/09-operations.md` §3 补「颜色被环境变量关掉」的排查；
  `docs/diagnostics.md` 重新生成；`README.md` 补一句。

## 允许改动的文件（白名单）

- `src/theme.c`（新增）、`src/theme.h`（新增）
- `src/dbg.c`
- `src/cli.c`、`src/diag.c`、`src/diag.h`
- `src/disasm_cmd.c`、`src/disasm_cmd.h`
- `src/lang_disasm.c`、`src/lang_disasm.h`
- `src/lang_asm.c`、`src/lang_asm.h`
- `src/CMakeLists.txt`
- `src/diag_codes.def`（仅 `DB009`/`DB010`/`CL024`）
- `tests/unit_tests.py`、`tests/unit_tests_dbg.py`
- `tests/unit/test_theme.c`（新增）、`tests/unit/test_lang_disasm.c`
- `tests/CMakeLists.txt`、`tests/test-cases.cmake`
- `docs/reference/tatum-dbg.md`、`docs/keywords.md`、
  `docs/guide-user-manual.md`、`docs/09-operations.md`、
  `docs/diagnostics.md`（生成物）
- `docs/development-status.md`、`docs/development-log.md`、
  `docs/adr/0103-*.md`、`docs/adr/README.md`
- `README.md`
- `.ai/task-cards/TC-142-dbg-color-theme.md`、`.ai/sessions/`、
  `.workbuddy/memory/`

## 明确禁止

- 不给数据类输出加 SGR：`-o` 产物、`-l` 清单（含 `-l -`）、`-E`、
  `--emit-asm`、`--dump-tokens`、`-M`、`--show-config`。
- 不改 `include/tatum/tatum.h`、`tatum.jsonc` 的 schema 与
  `--show-config` 的 JSON 结构。
- 不改汇编/反汇编的语义与产物字节；不改诊断文本（只在有样式时包裹标签）。
- 不引入第三方库（含 readline/ncurses/着色库）。
- 不做 raw mode、背景色探测、主题预设。
- 不在任何 `.h` 里引入 `windows.h`。

## 验收

- [x] ADR-0103 转 `Accepted`、本卡转 `Confirmed`（人工批准范围）
- [x] 红阶段：`--color=always` 断言与 `test_theme` 在未实现时失败，
      记录失败数（`git archive HEAD` 另建 `temp/red142/build`：旧二进制对
      4 个新选项一律 `CL011`/`DB007`；`TestColorTheme` 17 条里 15 失败、
      `unit_tests_dbg.py` 43 条里 1 通过——过的正是「默认纯文本」两条）
- [x] 绿阶段：`unit_python`（414）/ `unit_dbg`（43）全绿；两个二进制的默认
      管道输出与改动前逐字节相同（golden 与既有断言一条未改）
- [x] `--color=always` 的 SGR 序列确定；`--color=never` 无 `ESC`
- [x] `tatum --disasm` 颜色关闭时仍走 `print_row`；吞吐与基线同档
- [x] 主题覆盖、优先级、`--show-colors` 往返、非法主题退出码 2 均有断言
- [x] `lang_disasm_print_row_themed` 与 `print_row` 逐字节一致
      （`check_row_consistency()` 五例；原计划的 `format_row` 见偏离 1）
- [x] Windows Terminal 人工验证（2026-11-27 用户回执「正常变色了」）：
      17 个角色在真终端可见、`mov eax, 1` 三色可分（TC-144 修默认值后）
- [x] Linux 真终端主路径人工验证（2026-12-05 用户回执「显示正常」，
      边敲边着色正常；终端名/版本未提供）
- [ ] conhost 老终端（VT 关闭）与 Linux 终端的 `auto` 降级 /
      `always` 报 `DB010`/`CL024` 未实测，只有代码路径
- [x] Debug/Release CTest（各 281）、`unit_tests.py`、三判据、七道门禁全绿
- [x] 受控文档、状态、编年与 ADR 索引同步；诊断码覆盖率仍 100%（817/817）

## 确认记录

2026-11-27 用户确认，设计固化为 ADR-0103（Accepted）：

1. 主题文件独立于 `tatum.jsonc`，两个二进制共用 `tatum-theme.jsonc`；
2. 默认 `auto`；
3. 17 个角色；
4. `tatum` 批处理同步上色（诊断 + `--disasm`）；
5. 选项用 `--theme`/`--no-theme`（不用 `--config`），`--show-colors` 保留；
6. `tatum --help` 保持纯文本，只给诊断与 `--disasm` 上色。

---

## 实际改动 / 偏离项

### 实际改动（按文件）

| 文件 | 改动 |
| --- | --- |
| `src/theme.h`（新增） | `TatumRole`（17 + `COUNT`）、`TatumColorMode`、`TatumTextMode`、`THEME_STYLE_MAX=32`、`TatumTheme`、`ThemeError`/`ThemeStatus`，以及 `theme_*` 全部原型（含 `theme_resolve_mode` / `theme_stream_enabled` / `theme_print` / `theme_text`） |
| `src/theme.c`（新增，约 770 行） | 角色名与默认值表、`sgr_valid()`、扁平 JSONC 解析（`tapply`/`tstring` + 拒绝路径）、`theme_load_file`（整流读入、按需翻倍）、`theme_print`（可回读）、`theme_resolve_mode`、`vt_status()`/`theme_stream_enabled()`（`windows.h` 只在本 `.c` 内）、SGR 原语、显示关键词表与 `theme_text()` |
| `src/diag.{c,h}` | 新增 `diag_render_default(out, theme, enabled, level, code, file, line, col, message)`；`default_sink` 以 `theme=NULL, enabled=0` 转调，格式只此一处 |
| `src/cli.c` | 4 个选项 + usage、`CliDiagCtx`/`cli_diag_sink`、主题加载（`CL012`/`CL013`）、`--show-colors`、`theme_resolve_mode` + 双流 `theme_stream_enabled`（失败发 `CL024`）、`--disasm` 传主题与两个 `color_*` |
| `src/dbg.c` | `Dbg` 增 `theme`/`color_out`/`color_err`；`dbg_sink` 上色（`user` 为空时退纯文本，覆盖 `Dbg` 建立前的启动错误）；`print_span`/`cmd_dump`/`cmd_unassemble`、两个提示符、`?` 命令表、`O/B/W` 回显、横幅全部走角色；4 个选项 + `DB007`/`DB009`/`DB010` |
| `src/lang_asm.{c,h}` | 导出 `lang_is_register()` / `lang_is_mnemonic()`（复用 `REGS` 与 `insns.dat`，不建第二份表） |
| `src/lang_disasm.{c,h}` | 新增 `lang_disasm_print_row_themed()`（流式，长尾 256 字节分块）；`print_row` **一字未改** |
| `src/disasm_cmd.{c,h}` | `disasm_run_file` 增主题与两个 `color_*`；`DisasmSinkCtx` 走 `diag_user`；行输出按开关二选一 |
| `src/CMakeLists.txt` | `theme.c` 进 `tatum_core` |
| `src/diag_codes.def` | `CL024`（warning）、`DB009`（error）、`DB010`（warning）；码表 492→495、调用点 805→817 |
| `tests/unit/test_theme.c`（新增） | 16 个函数 / 132 项：默认表、名字往返、JSONC 接受与拒绝、`theme_print` 往返、分类器、关闭路径 |
| `tests/unit/test_lang_disasm.c` | 新增 `render_row_themed()` + `check_row_consistency()` 与 5 例；1602→1622 |
| `tests/unit/CMakeLists.txt`、`tests/test-cases.cmake` | 注册 `test_theme`（CTest 280→281，用例说明 281 条） |
| `tests/unit_tests.py` | `TestColorTheme` 17 条；`run_tatum` 默认注入 `--no-theme`（调用方给了 `--theme*` 时不注入），397→414 |
| `tests/unit_tests_dbg.py` | 13 条新用例 + `run_env()` + `run()` 注入 `--no-theme`，30→43 |

### 偏离项

1. **`lang_disasm_format_row()` → `lang_disasm_print_row_themed()`**。
   原设计返回带偏移的 `LangDisasmRow`（要 `SBuf`，即每行一次分配）；
   实做改为**流式打印**：地址一段、字节列（补白按列算）、文本走
   `theme_text()`、`; rip-rel` 后缀一段，长 `db` 尾巴按 256 字节分块写在
   同一对 begin/end 里。`print_row` 仍是一字未改的快路径，两者一致性由
   `check_row_consistency()` 五例（短行 / 满长 + `rip-rel` / MOFFS 长尾 /
   300 字节分块 / 191 字符文本）逐字节守住。已回写 ADR-0103 §6。
2. **`--show-colors` 两个二进制都走 `theme_print()`**，不复用
   `config.c` 的 JSON 写出器（那是 `--show-config` 的结构化输出，
   schema 不同）。`theme_print()` 的输出可被 `theme_parse_text()` 回读，
   由 C 单测与两个黑盒套件各断言一次往返。
3. **横幅的 `tatum-dbg` 用 `prompt` 角色**（设计里 `command` 只给了
   命令表与回显）。理由是横幅就是「程序名 + 参数」，与提示符同族；
   若将来要单独降干扰，加一个角色即可，不改其它角色。
4. **降级路径人工验证未做**：Linux 真终端主路径着色已于 2026-12-05
   用户回执「显示正常」（终端名/版本未提供），但 `auto` 降级与 `always`
   的 `DB010`/`CL024` 分支仍没有在 conhost / Linux 终端上人工看过。
   替代证据是 `--color=always` 的确切 SGR 断言、两个二进制
   `--show-colors` 的自检、以及 `vt_status()` 的失败分支
   （`CL024`/`DB010`）有单测。**降级项留在验收清单未勾**，
   已记入状态快照的未完成事项。
5. **白名单小出入**：卡里写 `tests/CMakeLists.txt`，实际单元测试目标清单
   在 `tests/unit/CMakeLists.txt`（顶层 `tests/CMakeLists.txt` 只
   `add_subdirectory(unit)`），改的是后者。
6. **红阶段的信号是「功能整体缺失」而非逐条断言精度**：两个黑盒套件默认
   注入 `--no-theme`，旧二进制直接 `CL011`/`DB007` 拒收，所以
   `TestColorTheme` 只 2 条绿（「默认无 ESC」与「纯文本诊断格式」），
   dbg 只 1 条绿（默认纯文本）。这符合预期，但说明红阶段不能用来
   验证断言粒度——粒度靠绿阶段的变异（临时改默认值）观察，未做。
