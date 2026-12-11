---
card_id: TC-330
title: MASM DF/DT/DO/DY/DZ 宽度与浮点字面量
level: L2
status: Completed
owner: funnyddq
created: 2026-12-11
confirmed: 2026-12-11
completed: 2026-12-11
related_adr: [ADR-0231]
related_inv: [INV-08]
---

# TC-330 MASM DF/DT/DO/DY/DZ 宽度与浮点字面量（ADR-0231 B4 之一）

## 目标

让 `--syntax masm` 接受五条宽数据伪指令，并把浮点字面量按 IEEE 位模式写出：

```asm
fptr DF 0          ; 6 × 00
fval DF 1          ; 01 00 00 00 00 00
tval DT 1          ; 01 00 00 00 00 00 00 00 00 00
oval DO 1          ; 01 + 15 × 00（16 字节）
r4   DD 1.5        ; 00 00 C0 3F
r8   DQ 1.5        ; 00 00 00 00 00 00 F8 3F
r10  DT 1.5        ; 00 00 00 00 00 00 00 C0 FF 3F（x87 80 位）
```

现状（2026-12-11 实测）：`DF`/`DT`/`DO`/`DY`/`DZ` 被 `masm_reject_word` 统一报
`AS282`；`DD 1.5` 报 `PA006`（NASM 方言已支持）。

## 依据

- ADR-0231 D2 把 B4 的范围定为「`STRUCT/STRUC/UNION/RECORD/TYPEDEF/
  MASK/WIDTH`、`DF/DT/DO/DY/DZ`、浮点字面量、嵌套 `DUP`、`COMM`」。
  本卡只做其中的 `DF/DT/DO/DY/DZ` + 浮点字面量；`STRUCT/UNION/RECORD/
  TYPEDEF/COMM` 另卡（TC-331），B4 的批次边界不变。
- SESSION-20261211-17「B4 拆卡」决定：TC-329（嵌套 `DUP`）之后接
  「`DF`–`DZ` + 浮点字面量」。

## 变更级别与理由

L2：`--syntax masm` 的语言可见行为变化（此前显式拒绝的源开始被接受），
需 `Accepted` ADR（ADR-0231）与 `Confirmed` 任务卡。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/lang_asm_data.c`：`data_width()` 增加 `df` → 6；把浮点位模式写出
  （`eval_float_bits`、`lang_wide_float_bits`）提为内部接口，供 MASM 路径复用。
- `src/lang_asm_internal.h`：声明新增的浮点写出接口。
- `src/lang_asm_directive.c`：`masm_reject_word()` 移除 `df/dt/do/dy/dz`；
  `asm86_data()` 增加浮点字面量分支；`name <伪指令>` 数据路径把
  `df/dt/do/dy/dz` 也路由到 `asm86_data`。
- `tests/unit/test_lang_asm.c`：新增正负用例。
- 文档同步：`docs/syntax-v0.1.md`、`docs/development-status.md`、
  `docs/development-log.md`。

### 2. 取向

- **宽度**：`DF`=6（fword）、`DT`=10、`DO`=16、`DY`=32、`DZ`=64，统一进
  `data_width()`；整数初值按 int64 值写入 width 字节，**正数高位补 0（零扩展）、
  负数高位补 0xFF（符号扩展）**，与 MASM 的二补码语义一致。width ≤ 8 的
  `DB/DW/DD/DQ` 走既有 `emit_value` 路径不变；width > 8 的宽整数在写字节时
  按 v 的符号位补高字节，不新建宽整数类型。
- **浮点**：`asm86_data()` 在整数求值之前用 `is_float_literal()` 拦下裸浮点
  字面量（可带一元 `+`/`-`）；`DD`/`DQ` 走 `eval_float_bits`（strtod，IEEE
  单/双精度），`DT`/`DO` 走 `lang_wide_float_bits`（任意精度，x87 80 位 /
  128 位）。语义与 NASM 方言的 `emit_data_value`/`emit_wide_data_value` 一致，
  只是把 `a->nasm` 门槛换成 `a->masm`，复用同一套位模式函数，不重复实现。
  `DB`/`DW`/`DF`/`DY`/`DZ` 无对应浮点格式，仍按整数表达式报错。
- **DF 只开 MASM**：`DF` 不进 `is_data_directive()`（那是 NASM 也走的共享
  判断），只在 MASM 的 `name <伪指令>` 与裸指令路径识别，避免 `df` 泄漏进
  NASM 方言。

### 3. 兼容性与影响面

- NASM 方言零改动：`dt/do` 的浮点/整数接受面、`AS275/AS276` 行为不变。
- MASM 既有 `DB/DW/DD/DQ` 字节输出不变；`DF/DT/DO/DY/DZ` 从「报 AS282」变为
  「产出字节」。
- `DD 1.5` 等从 `PA006` 变为产出 IEEE 位模式。

### 4. 被否决的方案与理由

- **把 `DF` 加进共享 `is_data_directive()`/`data_width()` 后无条件接受**：
  会让 NASM 方言也接受并不存在的 `df`，破坏两方言的接受面边界；改在 MASM
  路径单独识别。
- **为宽整数初值新建独立类型/路径**：现有 `emit_value` 已能按 width 写出
  int64 值的低位并高位补 0，正数即零扩展，无需新类型；避免为同一件事维护
  两条路径。

### 5. 验证方式

- `test_lang_asm`（`masm` 选项）正例：`DF 0`/`DF 1`、`DT 1`、`DO 1`、
  `DY 1`、`DZ 1`、`DD 1.5`、`DQ 1.5`、`DT 1.5`、`DO 1.5`；负例：`DF 1.5`
  （fword 无浮点）、`DB 1.5`（无 8 位浮点）、`DY 1.5`（无 256 位浮点）。
  期望字节按 IEEE-754 位模式手工推导（`DD 1.5`→`00 00 C0 3F`、
  `DQ 1.5`→`00 00 00 00 00 00 F8 3F`、`DT 1.5`→`00 00 00 00 00 00 00 C0 FF 3F`）。
- 端到端：`temp/b4probe/` 下新源 `tatum --syntax masm -f bin` 逐字节核对。
- 全量 Debug/Release ctest 与五项门禁（引用 AGENTS.md §2.2 对应行）。

## 白名单

- `src/lang_asm_data.c`、`src/lang_asm_internal.h`、`src/lang_asm_directive.c`
- `tests/unit/test_lang_asm.c`
- `docs/syntax-v0.1.md`、`docs/development-status.md`、`docs/development-log.md`
- `.ai/sessions/`、本卡

## 明确禁止

- 不得改 NASM 方言的浮点/整数接受面（`a->nasm` 分支零改动）。
- 不得让 `DF` 泄漏进 NASM 方言。
- 不得改动 `emit_value` 对 `DB/DW/DD/DQ` 的既有字节输出。
- 通用禁止项见 `AGENTS.md` §8。

## 风险

- **`DT` 负整数的符号扩展**（已确认 2026-12-11，取向 (a)）：`emit_value` 对
  width > 8 写低 8 字节后高位补 0，`DT -1` 会得 `FF×8 00 00` 而非 `FF×10`。
  本轮在宽整数写字节处按符号位补高位字节，使 `DT -1` → `FF×10`。
- **`AS282` 文案变化**：`df/dt/do/dy/dz` 移出 `masm_reject_word` 后，依赖
  旧 `AS282` 文案的外部脚本可能失配；仓库内无此类匹配（实现时 `grep` 确认）。

## DoD

- [x] 先写失败测试并记录命令与现象（`AS282` / `PA006`）
- [x] `DF/DT/DO/DY/DZ` 与浮点字面量全部实现并有正负用例
- [x] `DB/DW/DD/DQ` 与 NASM 方言零回归
- [x] 全量 Debug/Release ctest 与五项门禁通过
- [x] 文档、状态、交接同步完成
- [x] 未提交改动等待授权
