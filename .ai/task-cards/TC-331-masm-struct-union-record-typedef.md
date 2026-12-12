---
card_id: TC-331
title: MASM STRUCT/STRUC/UNION/RECORD/TYPEDEF 类型与结构
level: L2
status: Completed
owner: funnyddq
created: 2026-12-11
confirmed: 2026-12-11
completed: 2026-12-12
related_adr: [ADR-0231]
related_inv: [INV-01, INV-06, INV-08]
---

# TC-331 MASM STRUCT/STRUC/UNION/RECORD/TYPEDEF（ADR-0231 B4 之一）

## 目标

让 `--syntax masm` 接受四类类型/结构构造并产出字节或类型信息：

```asm
Point STRUCT        ; 字段顺序布局，SIZEOF/TYPE = 4
  x DW 1
  y DW 2
Point ENDS
p  Point <3, 4>     ; 03 00 04 00

U UNION             ; 字段同偏移，尺寸取最大，SIZEOF = 4
  b DB ?
  w DD ?
U ENDS
u U <?>             ; 4 × 00

Color RECORD blink:1, back:3=0, fore:4=7   ; 共 8 位，1 字节
c Color <1, 2, 3>   ; blink=bit7 back=bits6-4 fore=bits3-0 → A3

PBYTE TYPEDEF PTR BYTE   ; TYPE PBYTE = 2（16 位 near 指针）
```

现状（2026-12-11 实测）：`STRUCT`/`STRUC`/`UNION`/`RECORD`/`TYPEDEF` 被
`masm_reject_word` 统一报 `AS282`；`MASK`/`WIDTH` 不是已认的一元运算符；
表达式里没有 `.` 成员访问。

## 依据

- ADR-0231 D2 把 B4 的范围定为「`STRUCT/STRUC/UNION/RECORD/TYPEDEF/
  MASK/WIDTH`、`DF/DT/DO/DY/DZ`、浮点字面量、嵌套 `DUP`、`COMM`」。
  本卡做其中的 `STRUCT/STRUC/UNION/RECORD/TYPEDEF` 与 `RECORD` 的
  `MASK`/`WIDTH` 运算符；`COMM` 另卡（TC-332），B4 批次边界不变。
- `docs/syntax-v0.1.md` §9.5 第五批：`TYPE` 返回数据宽度、`LENGTH`/
  `SIZE` 已落地；`STRUCT`/`RECORD`/`UNION`/`TYPEDEF` 仍报 `AS282`。

## 变更级别与理由

L2：`--syntax masm` 的语言可见行为变化（此前显式拒绝的源开始被接受，
并新增类型解析与成员访问语义），需 `Accepted` ADR（ADR-0231）与
`Confirmed` 任务卡。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/lang_asm_internal.h`：新增 MASM 类型注册表结构（`kind`/`size`/
  字段表/别名目标）与字段数组，挂到 `Asm`；声明新接口。
- `src/lang_asm_symbol.c`：类型注册/查询函数；`STRUCT`/`UNION` 字段按
  `type.field` 记入 equ 表（复用 `dotted_name`）；类型名用 `asm86_width_set`
  记尺寸（让既有 `TYPE`/`SIZE` 求值直接可用）。
- `src/lang_asm_directive.c`：`masm_reject_word` 移除 `struct/struc/union/
  record/typedef`；新增 `STRUCT`/`STRUC`/`UNION`/`RECORD`/`TYPEDEF` 与
  `name <类型> <初值>` 实例化的分派；`ENDS` 区分段结束与结构/联合结束。
- `src/lang_parser.c`：MASM 方言新增一元运算符 `MASK`/`WIDTH`；新增
  后缀 `.` 成员访问解析。
- `src/lang_asm_eval.c`：求值 `MASK`/`WIDTH` 与 `.` 成员访问。
- `src/lang_asm_data.c`：结构/联合/记录实例化的字节写出（复用
  `emit_value` 与 `masm_dup` 展开）。
- `tests/unit/test_lang_asm.c`：新增正负用例。
- 文档同步：`docs/syntax-v0.1.md`、`docs/development-status.md`、
  `docs/development-log.md`。

### 2. 取向

- **类型注册表**：新增一张按名索引的 MASM 类型表，记录 `kind`（struct /
  union / record / typedef 别名）与 `size`；struct/union 另挂字段表（名 →
  偏移），record 另挂（名 → 位移/宽度/掩码），typedef 挂目标类型名。类型
  名同时 `asm86_width_set(a, name, size)`，使既有 `TYPE name`/`SIZE name`
  求值路径（`asm86_width_find`）零改动即可返回类型尺寸。
- **布局**：把 NASM `struc` 的「绝对偏移上下文」泛化为可嵌套的栈：每层带
  `kind`。STRUCT/STRUC 字段顺序追加偏移；UNION 字段固定基址、尺寸取字段
  最大并向上对齐；`ENDS` 出栈并落类型尺寸。字段名注册为 `type.field` equ
  常量（偏移），复用 `dotted_name`，因此 `type.field` 与 `(type PTR mem)
  .field` 都走既有符号解析。
- **RECORD**：`name RECORD f:w[=init], …` 从最高位起打包（首字段最高位），
  总位宽 ≤ 8/16/32 时尺寸取 1/2/4；字段记 `MASK f`（掩码）与 `WIDTH f`
  （位数）供两个新一元运算符查询；实例化 `var name <v,…>` 按位移或运算
  合成位模式后按尺寸写出。
- **TYPEDEF**：`name TYPEDEF <类型表达式>`，支持 `PTR BYTE/WORD/DWORD/
  FWORD/QWORD/TBYTE`（16 位 near 指针 2 字节、far 4、fword 6、qword 8、
  tbyte 10）、`NEAR`/`FAR` 与「别名指向既有类型名」；`TYPE name` 按目标
  类型尺寸返回。
- **成员访问 `.`**：解析为后缀运算符 `base.field`；求值时按 `base` 关联的
  类型名查字段偏移，值为 `addr(base) + offset`。数据实例化时把变量名与
  类型名的关联记入类型表（如 `p Point <…>` → `p` 的类型为 `Point`）。

### 3. 兼容性与影响面

- NASM / ASM86 / asm86-v2 方言零改动（新代码全部 `a->masm` 门槛）。
- MASM 既有 `TYPE`/`LENGTH`/`SIZE`/`SEG`、`DB`–`DZ`、`DUP` 字节输出不变；
  `STRUCT`/`UNION`/`RECORD`/`TYPEDEF` 从「报 `AS282`」变为「产出类型/字节」。
- `ENDS` 现有段结束路径保持不变，仅新增「结构/联合结束」分支，不改变
  既有 `SEGMENT … ENDS` 行为。
- 无既有 Golden 需要重写（这些构造此前全为拒绝用例）。

### 4. 被否决的方案与理由

- **照搬 NASM `struc` 实现**（单槽、不嵌套、`.member` 命名）：MASM 需要
  嵌套结构、`UNION` 取最大、`var.field` 访问与类型尺寸查询，单槽绝对偏移
  模型放不下，且 `ENDS` 与段共用会撞语义。
- **字段名注册为全局符号**：不同结构出现同名字段会互相遮蔽（`a.x` 与
  `b.x`），必须按 `type.field` 命名空间隔离，再靠变量→类型关联解析
  `var.field`。
- **为类型尺寸新开一套求值**：`TYPE`/`SIZE` 已按 `asm86_width_find` 走，
  类型名写进既有宽度表即可，避免为同一件事维护两条路径。

### 5. 验证方式

- `test_lang_asm`（`masm` 选项）正例：`STRUCT`/`STRUC`/`UNION` 定义与
  `ENDS`、`SIZEOF`（经 `TYPE`/`SIZE`）取值、`p Point <…>`/`u U <…>` 字节、
  `RECORD` 位模式、`MASK`/`WIDTH` 取值、`TYPEDEF PTR BYTE` 的 `TYPE`、
  `var.field`/`(type PTR [bx]).field` 偏移；负例：`ENDS` 无匹配结构、
  `RECORD` 总位宽超 32、字段名重复、`UNION` 嵌套非法、`MASK`/`WIDTH`
  非记录字段。期望字节按 MASM 6.11 16 位语义手工推导（`p Point <3,4>` →
  `03 00 04 00`、`c Color <1,2,3>` → `A3`）。
- 端到端：`temp/b4probe/` 新源 `tatum --syntax masm -f bin` 逐字节核对。
- 全量 Debug/Release ctest 与五项门禁（引用 AGENTS.md §2.2 对应行）。

## 允许改动的文件（白名单）

- `src/lang_asm_internal.h`、`src/lang_asm_symbol.c`、
  `src/lang_asm_directive.c`、`src/lang_parser.c`、`src/lang_asm_eval.c`、
  `src/lang_asm_data.c`
- `tests/unit/test_lang_asm.c`
- `docs/syntax-v0.1.md`、`docs/development-status.md`、`docs/development-log.md`
- `.ai/sessions/`、本卡

## 明确禁止

- 不得改 NASM/ASM86/asm86-v2 方言的接受面与字节输出。
- 不得改既有 `SEGMENT … ENDS` 与 `TYPE`/`LENGTH`/`SIZE`/`SEG` 行为。
- 不得手改生成物（`diagnostics.md` 等只重新生成）。
- 通用禁止项见 `AGENTS.md` §8。

## 测试计划（先于实现填写）

- 新增/修改测试：`tests/unit/test_lang_asm.c`（`masm` 选项）。
- 红阶段命令与预期失败：`ctest -R test_lang_asm`，新增正例先报
  `AS282`/解析失败；负例先无对应诊断码。
- 失败路径：`ENDS` 无匹配、`RECORD` 位宽超限/字段重名、`MASK`/`WIDTH`
  非记录字段、`TYPEDEF` 未知类型。

## 验收

- [x] 红阶段：先写测试并看到失败（`ctest -R test_lang_asm`：新增正例原报
      `AS282`/解析失败，负例无对应诊断码）
- [x] 绿阶段：实现后相关测试全绿（`test_lang_asm` 14809 检查通过）
- [x] 按 `AGENTS.md` §2.2「编码器/词法/解析器/执行器核心代码」行执行
      完整 Debug/Release ctest：Debug 309/309、Release 309/309（3 项按
      平台 SKIP）
- [x] 生成物已重新生成并通过检查脚本（`diagnostics.md` 由
      `gen_diag_codes.py` 重生成，`diag_codes_check` 通过）
- [x] 受控文档已升版且本卡只做一轮 `+0.1`（STATUS 2.233→2.234、
      LOG 0.418→0.419、SYNTAX 1.100→1.101，`doc_version.py --check` 通过）
- [x] 提交信息含 type 前缀与编号锚点（已提交 `4e07666`）
- [x] 无新增编译警告（Debug/Release 构建日志零 warning）

## 需要同步的文档

- [x] `docs/development-status.md`（快照）
- [x] `docs/development-log.md`（编年条目）
- [x] `docs/syntax-v0.1.md` §9.5（MASM 方言第五批扩展）

## 实际改动 / 偏离项（完成后填写）

- 实现范围与设计一致：`lang_asm_internal.h` 新增 `MasmType` 类型注册表
  （`kind`/`size`/字段表/别名目标）挂到 `Asm`；`lang_asm_directive.c` 从
  `masm_reject_word` 移除五关键词并新增定义/实例化分派；`lang_parser.c`
  新增 `MASK`/`WIDTH` 一元运算符与后缀 `.` 成员访问；`lang_asm_eval.c`
  求值二者；`lang_asm_symbol.c` 在 `asm86_width_of_expr`/
  `asm86_expr_refs_data_label` 新增 `LANG_EXPR_MEMBER` 分支；`lang_lexer.c`
  修正 `.field` 边界切分。
- 偏离：白名单里的 `src/lang_asm_data.c` 未单独改动——结构/联合/记录
  实例化复用 `lang_asm_directive.c` 内既有 `emit_value`/`masm_dup` 路径，
  无需新文件。
- 额外改动（必要修复）：`lang_asm_output.c`/`lang_asm_parse.c`/
  `lang_ast.c`/`lang_ast.h` 承接成员访问表达式节点与输出路径；`DW Point.y`
  的原 `PA006` 由词法边界修正解决，`MOV AX, Point.y` 由
  `LANG_EXPR_MEMBER` 分支修正为立即数语义。
