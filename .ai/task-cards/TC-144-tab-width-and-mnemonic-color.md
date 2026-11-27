---
card_id: TC-144
title: Tab 制表位宽度可配置与助记符默认配色修订
level: L2
status: Completed
owner: funnyddq
created: 2026-11-27
related_adr: [ADR-0103]
related_task: [TC-142, TC-143]
related_inv: [INV-05]
---

# TC-144 Tab 制表位宽度可配置与助记符默认配色修订

> 2026-11-27 真终端试用回执两条问题，用户当次指令即批准范围：
> ①「Tab 只固定前进一格」→ 制表位宽度写进主题文件；
> ②「汇编指令如 `mov eax` 没有染色」→ 助记符默认值改掉。
> 决策记入 ADR-0103 §7（D9/D10）。

## 目标

- `tatum-dbg` 的 Tab **推进到下一个制表位**：宽度默认 4，可由主题文件
  `"tab": N`（1..16）覆盖。按显示列计算（宽字符 2 列），落进缓冲区的是
  空格——汇编器的制表符只是空白。
- `mnemonic` 的默认样式由 `1`（仅加粗）改为 `1;94`（加粗亮蓝），
  使 `mov` 这类助记符在默认终端上有可观察的颜色。
- 不新增角色、CLI 选项与诊断码；越界/写成字符串/重复键复用
  `CL013`（`tatum` 侧不涉及）与 `DB009`。

## 依据

- ADR-0103 §7（D9 默认配色修订、D10 主题键 `tab`）。
- ADR-0104 D2（键模型：`LE_KEY_TAB` 由编辑器核心处理，平台层不解释）。
- `src/theme.c` 的 `tapply`/`tapply_int`：扁平 JSONC 值域的唯一出口。
- 用户回执：`mov eax, 1` 的实测字节流是 `ESC[1m` + `ESC[36m` + `ESC[35m`，
  `mov` 只有亮度变化、没有色相变化。

## 变更级别与理由

**L2**。理由：主题文件语法从「只有字符串值」扩为「字符串 + 一个整数键」，
是配置契约变更；默认配色是用户可见契约。不改产物字节、不新增诊断码、
不动 `tatum` 的任何选项。

## 影响文件

- `src/theme.h` / `src/theme.c`：`tab_width`/`tab_from_file` 字段、
  `THEME_TAB_DEFAULT`/`THEME_TAB_MAX`、数值值分支 `tapply_int()`、
  `theme_print()` 多一行、`mnemonic` 默认值。
- `src/lineedit.h` / `src/lineedit.c`：`LeState.tab_width`、`le_set_tab_width()`、
  `LE_KEY_TAB` 的制表位展开。
- `src/dbg.c`：`le_init()` 之后把 `theme.tab_width` 灌进编辑器。
- `tests/unit/test_theme.c`、`tests/unit/test_lineedit.c`、
  `tests/unit_tests.py`、`tests/unit_tests_dbg.py`。
- `docs/adr/0103-terminal-color-theme.md` §7、`docs/reference/tatum-dbg.md`。

## 验收标准

- [x] 主题文件 `"tab": N` 接受 1..16，缺省 4；`0`/`17`/`"8"`/重复 都报错
      （`DB009` 带 `文件:行号`），错误信息能区分「越界」与「该用数字」
- [x] `--show-colors` 输出含 `"tab": N`，输出可被 `--theme` 原样重读
- [x] Tab 在行首落 N 个空格、行中补到下一个制表位、宽字符后按列算
- [x] 撞插入上限时停止并置「截断」（与其它插入一致）
- [x] `mnemonic` 默认 `1;94`；`keyword` 仍 `1;34`、`register` 仍 `36`、
      `immediate` 仍 `35`
- [x] `test_theme` 158 项、`test_lineedit` 110 项、
      `unit_tests.py` 414、`unit_tests_dbg.py` 46 全绿
- [x] 七道门禁全绿；不新增诊断码（仍 495）、CTest 仍 282
- [x] 文档与 ADR 索引同步

## 实际改动 / 偏离项

1. **Tab 语义定为「下一个制表位」而非「固定 N 个空格」**：用户说的是
   「指定 Tab 的空格数」，两种读法都成立；选了制表位语义，因为它是编辑器
   惯例，且行首 Tab 恰好落满 N 格、连续 Tab 能对齐。`docs/reference/tatum-dbg.md`
   §9 的键表按这个语义写。
2. **制表位按显示列算，不按字节或码点**：`中` 占 2 列，其后 Tab 补 2 格而不是
   3 格。`le_apply()` 里直接调 `le_text_width()`，不引入第二份宽度表。
3. **`tab` 是主题文件里唯一的数值键**：没有做成 `"tab": "4"` 字符串，因为
   「字符串里塞数字」迟早会有人写 `"tab": "4px"`；数值分支只在值以数字开头
   时才走，角色键拿到数字会报「expects a quoted string」。
4. **没有动 `bytes`/`punct` 的默认空样式**：用户只报了助记符，其余角色
   保持原设计；要整体改配色走 `tatum-theme.jsonc`。
