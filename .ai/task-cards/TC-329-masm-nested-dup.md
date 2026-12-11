---
card_id: TC-329
title: MASM 嵌套 DUP（`n DUP(m DUP(...))`）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-11
confirmed: 2026-12-11
related_adr: [ADR-0231, ADR-0217]
related_inv: [INV-01, INV-06]
---

# TC-329 MASM 嵌套 DUP（ADR-0231 B4 之一）

## 目标

让 `--syntax masm` 接受任意层嵌套的 `DUP`：

```asm
buf  DB 2 DUP(3 DUP(4))      ; 6 × 04
tab  DB 2 DUP(1, 2 DUP(2))   ; 01 02 02 01 02 02
wide DW 2 DUP(2 DUP(0))      ; 8 字节 0
```

语义按 MASM 6.11 的文本展开理解：**外层重复 × 内层列表**，内层列表
本身可以再含 `n DUP(...)`。`LENGTH`/`SIZE` 仍取**最外层**计数。

## 依据

- ADR-0231 D2 把 B4 的范围定为「`STRUCT/STRUC/UNION/RECORD/TYPEDEF/
  MASK/WIDTH`、`DF/DT/DO/DY/DZ`、浮点字面量、嵌套 `DUP`、`COMM`」。
  本卡只做其中的嵌套 `DUP`，其余另卡（TC-330 起），B4 的批次边界不变。
- 实测（2026-12-11，`temp/b4probe/`）：`DB 2 DUP(3 DUP(4))` 报
  `AS282 nested DUP is not supported`；单层 `DB 3 DUP(1,2)` 已正确
  （ADR-0217 D3）。

## 变更级别与理由

L2：`--syntax masm` 的语言可见行为变化（此前显式拒绝的源开始被接受），
需 `Accepted` ADR（ADR-0231）与 `Confirmed` 任务卡。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/lang_asm_directive.c`：把 `masm_dup()` 从「单层、逐项求值后按
  外层计数循环发射」改为「递归发射」——新增 `masm_dup_inner()`（识别
  `n DUP(...)` 并解析计数）、`masm_item_size()`/`masm_list_size()`（第一趟
  只算长度）、`masm_item_emit()`/`masm_list_emit()`（第二趟写字节）。
- `tests/unit/test_lang_asm.c`：把原来的负例 `DB 2 DUP(1 DUP(2))` 换成
  正例（六条）与两条新的负例（空列表、尾部多余记号）。

### 2. 取向

- **递归而非展开缓冲**：DUP 的计数是布局期常量，第一趟只需要长度、
  第二趟才写字节。递归函数直接按「列表 → 项 → 子列表」下降，不需要
  先展开成中间数组，也不必为嵌套层数预留内存。
- **两趟分离**：`masm_list_size()` 只在第一趟调用，`masm_list_emit()`
  只在第二趟调用；表达式求值仍然只发生在第二趟（与既有实现一致）。
- **层数上限 32**：MASM 不规定深度，这里只为拦住病态源（每层至少 4 个
  记号）。超限报 `AS282 DUP nesting too deep`。
- **计数只取最外层**：`asm86_data()` 的 `length_out` 仍只接最外层计数，
  `LENGTH`/`SIZE` 语义不变。

### 3. 兼容性与影响面

- 单层 `DUP` 的字节输出逐字节不变（`test_lang_asm` 既有用例全部保留）。
- `AS282 nested DUP is not supported` 这条诊断不再出现；负例改为空列表
  与尾部多余记号，仍走 `AS282`。
- NASM 方言不受影响：`masm_dup()` 只在 `a->masm` 分支被调用。

### 4. 被否决的方案与理由

- **先展开成记号数组再发射**：需要额外的中间表示与容量管理，且展开后
  的位置信息（行列）会退化，诊断指向错位；递归实现直接复用原始记号。
- **保留单层快路径、只为嵌套加一条慢路径**：两条路径要各自维护
  `?`/字符串/表达式的求值与 `.DATA?` 的初始化检查，重复逻辑更容易分叉。

### 5. 验证方式

- `test_lang_asm`（`masm` 选项）：`2 DUP(3 DUP(4))`、`2 DUP(1,2 DUP(2))`、
  `DW 2 DUP(2 DUP(0))`、`2 DUP(2 DUP('AB'))`、`2 DUP(2 DUP(1), 3)`、
  `0 DUP(2 DUP(1))`（零字节）、`.DATA?` 下 `2 DUP(2 DUP(?))`；
  负例 `2 DUP()`、`2 DUP(1) 2`。期望字节按手工展开推导。
- 端到端：`temp/b4probe/n1.asm` 用 `tatum --syntax masm -f bin` 逐字节核对。
- 全量 Debug/Release ctest 与五项门禁。

## 白名单

- `src/lang_asm_directive.c`、`tests/unit/test_lang_asm.c`
- `docs/syntax-v0.1.md`、`docs/development-status.md`、
  `docs/development-log.md`
- `.ai/sessions/`、本卡

## 明确禁止

- 不得改 NASM 方言的 `n DUP(...)` 行为（`a->masm` 之外的分支零改动）。
- 不得放宽 `.DATA?` 只允许未初始化数据的判据。
- 通用禁止项见 `AGENTS.md` §8。

## 风险

- **大计数 × 深层嵌套的体积**：`1024 DUP(1024 DUP(1))` 第一趟只累加长度，
  第二趟才写 1 MiB 字节——与单层实现同量级，不额外恶化。
- **`AS282` 文案变化**：删除 `nested DUP is not supported` 后，若外部脚本
  按该文案匹配会失配；仓库内无此类匹配（`grep` 已确认）。

## DoD

- [x] 先写失败测试并记录命令与现象
- [x] 嵌套 `DUP` 全部实现并有正负用例
- [x] 单层 `DUP` 与 NASM 方言零回归
- [x] 全量 Debug/Release ctest 与五项门禁通过
- [x] 文档、状态、交接同步完成
- [x] 未提交改动等待授权

## 实际改动 / 偏离项

- `src/lang_asm_directive.c`：`masm_dup()` 重写为递归四函数
  （`masm_dup_inner`/`masm_item_size`/`masm_list_size`/`masm_item_emit`/
  `masm_list_emit`，其中 `masm_dup` 保留为顶层入口）；新增
  `MASM_DUP_MAX_DEPTH 32`。
- `tests/unit/test_lang_asm.c`：+7 正例（含零计数与 `.DATA?`）、−1 旧负例、
  +2 新负例；`test_lang_asm` 14737 → **14753**。
- **偏离**：`masm_dup_inner()` 的设计稿里带 `dir` 参数（本想用于诊断文案），
  实现时发现用不到，删掉以免 `C4100` 未引用参数警告。
- **偏离**：设计稿里 `AS282 unsupported MASM data initializer` 的分支在
  实现后几乎不可达（`DUP` 后面必须紧跟 `(` 才会被识别），负例改用
  `2 DUP(1) 2`（尾部多余记号）覆盖该分支。
