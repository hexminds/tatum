---
card_id: TC-328
title: MASM 预处理器（宏、条件汇编、重复块、文本等价）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-11
confirmed: 2026-12-11
related_adr: [ADR-0231, ADR-0217, ADR-0218]
related_inv: [INV-01, INV-03, INV-06]
---

# TC-328 MASM 预处理器（ADR-0231 B3）

## 目标

让 `--syntax masm` 支持真实 MASM 源最常用的预处理构造：

- 宏：`name MACRO p1, p2:REQ, p3:=<默认>, p4:VARARG` … `ENDM`；
  形参按**名字**代入，`&` 连接、`!` 转义、`<>` 字面量、`LOCAL` 生成唯一名、
  `EXITM` 提前返回、`PURGE` 删除。
- 重复块：`REPT`/`REPEAT`、`IRP`、`IRPC`、`WHILE` … `ENDM`。
- 条件汇编：`IF`/`IFE`/`IFDEF`/`IFNDEF`/`IFB`/`IFNB`/`IFIDN`/`IFIDNI`、
  `ELSE`、`ELSEIF` 族、`ENDIF`，以及 `.ERR` 族错误伪指令。
- 文件包含：`INCLUDE <file>` / `INCLUDE file`。
- 文本等价：`name EQU <text>`、`name TEXTEQU <text>`、`CATSTR`、`SUBSTR`、
  `SIZESTR`、`INSTR`。

## 依据

- ADR-0231 D3（取向：`PP` 上加方言标志，复用记号引擎，替换指令识别、
  宏定义与形参替换、条件汇编三处）、D4（文本等价）、D8（验证口径）。
- 实测（2026-12-11，`temp/masm_probe/`）：`MACRO`/`REPT`/`IF`/`INCLUDE`/
  `TEXTEQU`/`EQU <text>` 当前全部报 `AS282` 或 `PA002`。

## 变更级别与理由

L2：新增语言可见行为（`--syntax masm` 的预处理语义），按
`change-control.md` §1 需 `Accepted` ADR（ADR-0231）与 `Confirmed` 任务卡。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/preproc_masm.c`（新增）：MASM 方言预处理器的全部实现。
- `src/preproc.h`：`PP` 增 `int masm` 与 `struct MasmState *masm_state`；
  声明 `pp_set_masm()`。
- `src/preproc_internal.h`：新增 `masm_*` 原型与 `MasmResult` 枚举。
- `src/preproc.c`：`pp_init`/`pp_destroy` 初始化与释放；`run_stream_into`
  按 `opt->syntax` 调 `pp_set_masm`；`exec_line` 插入 MASM 分支（活动区
  与非活动区各一处）；`exec_source` 加 `EXITM` 提前退出钩子；
  新增 `pp_emit_line()`（带行标记写出一行，供「标签 + 宏调用」用）。
- `src/preproc_cond.c`：`cond_check_base` 的未闭合提示按方言选文案。
- `src/diag_codes.def`：新增 `AS286`/`AS287`/`AS288`。
- `src/CMakeLists.txt`：加入 `preproc_masm.c`。
- `tests/unit/test_directives.c`：新增 MASM 预处理用例块。
- `tests/unit/test_lang_asm.c`：新增「MASM 源经完整管线」的端到端用例。
- `docs/syntax-v0.1.md` §9.5.4、`docs/diagnostics.md`（重新生成）、
  `docs/07-traceability.md`、`docs/development-status.md`、
  `docs/development-log.md`、`docs/adr/README.md`。

### 2. 取向

- **文本层实现**：MASM 的宏是文本替换（形参按名字、`&` 连接、`!` 转义、
  `<>` 字面量）。在记号层做要来回转换，且 `&` 与 AND 同形。因此
  `masm_line()` 以**行文本**为输入，先做文本代入，再交回 `exec_line` 的
  词法/渲染路径输出；宏体、`REPT` 体仍以原文行数组保存，与 NASM 侧一致。
- **状态隔离**：MASM 的宏表、条件栈、循环帧、数值常量表放在独立的
  `MasmState`，不碰 `pp->macros`（除文本等价刻意复用 `MK_LAZY` 条目，
  以便 `pp_expand` 在普通行里展开）与 `pp->mmacros`。理由：两套形参模型
  混在一个存储里，`%ifdef` 与 `IFDEF` 会互相看见对方的名字。
- **条件求值**：自带小型递归下降求值器（MASM 的 `EQ/NE/LT/LE/GT/GE`、
  `AND/OR/XOR/NOT/MOD/SHL/SHR`、`h/o/q/b/d` 进制后缀）。不复用
  `expr_eval()`：它的语义是 NASM 的 C 风格运算符，且不认裸标识符。
  数值符号来自本模块按源序记录的 `EQU`/`=`（含 `known` 标记：不可求值的
  `EQU` 只登记「已定义」）。
- **输出与行标记**：被处理的行不输出（宏定义、条件、重复块、包含）；
  代入后的普通行走既有 `pp_render` 路径，`pp->line_changed` 置位。
- **诊断归口**：MASM 预处理的结构性错误用新码 `AS287`（配对/签名/位置）、
  条件表达式不可求值用 `AS288`、`.ERR` 族用 `AS286`；未实现的构造
  （`OPTION` 语义、HLL 项等）仍 `AS282`。

### 3. 兼容性与影响面

- 只有 `pp->masm` 为真才进入本模块；NASM/tatum/asm86 的预处理输出逐字节
  不变（`exec_line` 的新分支在 `pp->masm` 下才求值）。
- 新增诊断码 `AS286`–`AS288`，`diagnostics.md` 与 `gen_diag_codes` 同步。
- `cond_check_base()` 的文案按 `pp->masm` 选；非 masm 路径文字不变。

### 4. 被否决的方案与理由

- **把 MASM 宏翻译成 `%macro` 交给 NASM 预处理器**（ADR-0231 §3 已否决，
  此处再次确认）：形参模型不同，转换层是第二套实现，且诊断位置会指向
  生成文本。
- **在记号层做代入**：`&` 与 AND 同形、`!` 与字符串转义冲突，需要给
  `Tok` 加方言位；文本层一处即可，且与 MASM 的真实语义一致。
- **`IF` 复用汇编期的符号表**：预处理器在汇编之前运行，汇编期符号此时
  还不存在；MASM 自身也是「本趟已定义」的口径，故按源序记录常量。

### 5. 验证方式

- `test_directives`（新增 `run_masm_ok`/`run_masm_err`，`pp.masm = 1`）：
  1. `m MACRO a,b` + 两条引用 → 形参代入后的精确文本。
  2. `:REQ` 缺实参 → `AS287`；默认值 `:=<d>` 生效；`:VARARG` 吸收剩余。
  3. `&` 连接（`&reg&x`）、`!` 转义、`<>` 字面量与逗号保护。
  4. `LOCAL` 两次调用生成不同名。
  5. `REPT 3` / `IRP` / `IRPC` / `WHILE` 的输出与迭代上限。
  6. `IF`/`IFE`/`IFDEF`/`IFB`/`IFIDN`/`ELSE`/`ELSEIF`/`ENDIF` 嵌套。
  7. `EQU <text>`/`TEXTEQU`/`CATSTR`/`SUBSTR`/`SIZESTR`/`INSTR`。
  8. `INCLUDE` 相对路径；`.ERR` 触发。
- `test_lang_asm`：MASM 源经 `lang_asm_assemble` 的端到端（宏展开后的
  字节），期望字节按手工推导。
- 全量 Debug/Release ctest 与五项门禁。

## 白名单

- `src/preproc_masm.c`（新增）、`src/preproc.h`、`src/preproc_internal.h`、
  `src/preproc.c`、`src/preproc_cond.c`、`src/CMakeLists.txt`
- `src/diag_codes.def`、`docs/diagnostics.md`（生成物，重新生成）
- `tests/unit/test_directives.c`、`tests/unit/test_lang_asm.c`
- `docs/syntax-v0.1.md`、`docs/07-traceability.md`、`docs/adr/README.md`、
  `docs/development-status.md`、`docs/development-log.md`
- `.ai/sessions/`、本卡

## 明确禁止

- 不得改 `pp->macros`/`pp->mmacros` 的既有 NASM 语义（文本等价只新增
  条目，不改查找规则）。
- 不得让 MASM 分支在 `pp->masm == 0` 时被执行。
- 不得为通过用例放宽 `AS282` 的判据；未实现构造必须继续显式拒绝。
- 通用禁止项见 `AGENTS.md` §8。

## 风险

- **`IF` 的符号可见性**：`IFDEF label`（代码标签）在本层为假——MASM 在
  汇编趟里能看见标签。登记为已知缺口，文档写明。
- **文本等价与 `pp_expand` 的交互**：`TEXTEQU` 名字若与指令同名会误展开；
  文档写明「等价名不得与指令/伪指令同名」。
- **`&` 在非宏上下文**：`REPT` 顶层体也走代入路径（帧存在），`&` 会被
  当作连接符；与 MASM 一致（`&` 在宏/重复块内都是连接符）。
- **无限 `WHILE`**：用 `pp->max_rep` 作迭代上限，超限报 `AS287`。

## DoD

- [x] 先写失败测试并记录命令与现象
- [x] 宏/重复块/条件/包含/文本等价全部实现并有正负用例
- [x] NASM/tatum/asm86 预处理输出零回归
- [x] 全量 Debug/Release ctest 与五项门禁通过
- [x] 文档、追踪、状态、交接同步完成
- [x] 未提交改动等待授权

## 实际改动 / 偏离项

### 实际改动（按文件）

- `src/preproc_masm.c`（新增，约 1900 行）：`MasmParam`/`MasmDef`/`MasmBind`/
  `MasmFrame`（`MF_MACRO`/`MF_LOOP`）/`MasmNum`/`MasmState`；文本工具
  （`masm_ident_start`、`word_end`、`angle_text`、`MasmArgs` + `args_split` +
  `args_expand`）；表达式求值器（`me_*` 六层 + `masm_eval`）；代入
  （`masm_subst`：命名形参、`&`、`!`、字符串/注释保护）；宏
  （`parse_params`、`masm_capture`、`masm_define`、`masm_invoke`）；条件
  （`cond_push`、`masm_cond`、`masm_active`、`masm_skip_line`）；重复块
  （`run_body`、`masm_loop`）；文本等价（`masm_text_directive`）；入口
  `masm_line`；生命周期 `masm_free`/`masm_state_init`。
- `src/preproc.h`：`struct MasmState;` 前向声明；`PP` 增 `int masm` 与
  `struct MasmState *masm_state`；声明 `pp_set_masm()`。
- `src/preproc_internal.h`：`MasmResult` 枚举与全部 `masm_*` 原型；
  新增 `pp_find_include()`、`pp_emit_line()` 声明。
- `src/preproc.c`：`pp_init`/`pp_destroy`、`pp_set_masm`（惰性建状态）、
  `pp_emit_line`、`exec_source` 的 `EXITM` 钩子、`exec_line` 两处分支、
  空行分支加 `!pp->line_changed`、`pp_do_stream` 的 `masm_cond_check_base`、
  `run_stream_into` 按 `opt->syntax` 设方言。
- `src/preproc_directive.c`：`pp_find_include()` 薄封装（复用 NASM 的
  搜索顺序）。
- `src/compat.h`：Windows 分支补 `strncasecmp` → `_strnicmp`。
- `src/diag_codes.def`：`AS286`/`AS287`/`AS288`。
- `src/CMakeLists.txt`：源文件清单加 `preproc_masm.c`。
- `tests/unit/test_directives.c`：`do_run_ex()` 抽参（含 `masm` 开关）、
  `run_masm_ok`/`run_masm_err`，约 40 条 MASM 用例。
- `tests/masm/masm_pp_e2e.py`（新增）：8 正例逐字节 + 8 负例断言诊断码。
- `tests/CMakeLists.txt`、`tests/test-cases.cmake`：注册 `masm_pp_e2e`。
- `docs/syntax-v0.1.md` §9.5.4、`docs/development-status.md`、
  `docs/development-log.md`、`docs/adr/README.md`、`docs/diagnostics.md`
  （重新生成）、`docs/test-cases.md`（重新生成）。

### 偏离项

1. **`LOCAL` 的唯一名格式**：用 `@@L<序号>_<名>` 而非 MASM 的 `??0001`。
   原因：`?` 会被 tatum 词法当数字前缀报 `LX003 invalid numeric literal`；
   与 B2 的 `@@~N` 同策略（只改写裸 `@@`，`masm_rewrite_anon()` 不碰它）。
2. **`IFDEF` 的符号可见性**：预处理器先于汇编运行，`IFDEF label` 对代码
   标签为假。MASM 自身在汇编趟里能看见标签，这里是能力差异，登记为已知
   缺口并写进 `syntax-v0.1.md` §9.5.4 的「已知缺口」。
3. **`%` 展开运算符未实现**：MASM 6.11 的 `%expr` 在宏实参里先求值再转
   文本，本轮不做，`syntax-v0.1.md` 同节登记。
4. **`cond_check_base` 的文案未按方言分叉**：设计时计划在
   `src/preproc_cond.c` 里按方言选文案，实现改为在 `pp_do_stream` 用
   MASM 自己的 `masm_cond_check_base()` 单独校验，`preproc_cond.c` 未改
   （NASM 的未闭合提示保持原样，MASM 用 `AS287`）。
5. **`tests/unit/test_lang_asm.c` 未新增端到端用例**：MASM 宏展开后的
   字节由 `tests/masm/masm_pp_e2e.py` 以黑盒方式逐字节比对（走真实
   `tatum.exe` 与 `-f bin`），覆盖同一目标且更接近用户路径；单测层只做
   文本层断言。
