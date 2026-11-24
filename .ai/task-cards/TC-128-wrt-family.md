---
card_id: TC-128
title: NASM ELF wrt 远端修饰（..gotoff/..got/..plt/..sym）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-24
related_adr: [ADR-0092, ADR-0090, ADR-0074, ADR-0048, ADR-0054]
related_task: [TC-126, TC-127]
related_inv: [INV-01]
---

# TC-128 NASM ELF `wrt ..gotoff` / `..got` / `..plt` / `..sym`

## 目标

把 `wrt` 的其余四个 ELF 修饰从「一律 `AS256`」补齐为与 NASM 3.02 一致的
重定位语义：类型、符号、字段/加数逐项对齐；上下文不允许的组合显式拒收，
不退化成窄字段 + 宽重定位的坏对象。

## 依据

- 事实取证：ADR-0092 §2（`temp/wrt2/probe.py`…`probe4.py`，重定位用
  `temp/gotpc/dump_relocs.py` 解析）。
- 决策与理由：ADR-0092 D1–D7。
- 判据层级（ADR-0054）：编码与重定位以 NASM 3.02 实测为准；NASM 自身
  写坏对象的组合按 `AS256` 拒收并登记 gap；NASM 明确有缺陷的字段口径
  （ELF32 `..sym` 丢常量）不复刻，登记偏离。

## 变更级别与理由

L2：新增语言可见的 `wrt` 修饰语义与重定位类型，改对象产物；无新诊断码
（沿用 `AS256`），不改 CLI 契约。按黄区完整流程执行。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `src/lang_obj.h`：内部重定位类型加 `GOT32=3`、`GOT64=27`、
     `GOTOFF64=25`，以及 ELF32 staging 类型 `LANG_R_ELF32_PLT32`、
     `LANG_R_ELF32_GOTOFF`；ELF32 本地类型表补 3/4/9。
   - `src/lang_obj.c`：`elf32_reloc_type` 映射 staging 类型；其余 writer
     不改。
   - `src/lang_asm.c`：`nasm_wrt_check` 扩白名单；`gotpc_field` 改造成
     `wrt_field` 覆盖五种修饰；`eval_write` 对 `..got`/`..plt`/`..sym`
     做符号要求并绕过节符号改写；六个发射点传宽度/PC 标志。
   - `tests/unit_tests.py`：`TestWrtFamily`（ELF32/ELF64 各一组）。
2. **取向**：沿用 ADR-0090 的「发射点求值 → `wrt_field` 统一给类型/加数 →
   `reloc_type_supported` 唯一关口」形态；符号要求放在 `eval_write`，
   因为只有那里同时拿得到符号表与 `global` 声明；宽度由发射点传入
   （1/2/4/8），不猜。
3. **兼容性与影响面**：不带 `wrt` 的代码零变化；`..gotpc` 口径不变；
   ELF32 writer 对普通 `call` 仍映射 `PC32`，只有新的 staging 类型映射
   `PLT32`；非 ELF 格式仍在解析/检查阶段拒绝。
4. **被否决的方案与理由**：把 `..got`/`..sym` 也改写为节符号（丢掉
   「强制符号级重定位」语义）；放宽到 COFF/Mach-O（静默假兼容）；
   复刻 NASM 的 ELF32 `..sym` 丢常量缺陷（产物错误）。
5. **验证方式**：`TestWrtFamily` 断言 `.text` 字节与
   `(offset, type, symbol, addend)`；拒绝面覆盖格式、大小写、宽度、
   PC 相对、普通局部、常量；期望值来自 ADR-0092 §2.2 的 NASM 实测表。

## 白名单

- `src/lang_asm.c`
- `src/lang_obj.h`
- `src/lang_obj.c`
- `tests/unit_tests.py`
- `docs/adr/0092-wrt-family.md`（新建）
- `docs/adr/README.md`
- `docs/adr/0074-nasm-syntax-mode.md`
- `docs/syntax-v0.1.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-128-wrt-family.md`
- `.ai/sessions/SESSION-20261124-09.md`

## 验收

- [x] 红阶段：`TestWrtFamily` 在改实现前因 `AS256` 失败
- [x] 绿阶段：五种修饰的接受面/拒绝面与 ADR-0092 表一致
- [x] `..gotpc` 既有用例不回归
- [x] 完整验证：Debug/Release CTest、`unit_tests.py`、三判据与七道门禁全绿
- [x] 受控文档已升版
- [ ] 提交信息含 type 前缀与编号锚点（待用户授权）

## 需要同步的文档

- [x] `docs/adr/README.md` 索引加 ADR-0092
- [x] `docs/adr/0074-nasm-syntax-mode.md` §4.2/§4.3 移除本族缺口
- [x] `docs/syntax-v0.1.md` §9.5 的 `wrt` 说明
- [x] `docs/plan/roadmap.md` §12 P16
- [x] `docs/development-status.md` / `docs/development-log.md`

## 实际改动 / 偏离项（完成后填写）

- **实现**：六个发射点（ModRM 绝对、rip 相对、立即数、分支、moffs、
  数据伪指令）统一走 `wrt_field`；`..got`/`..plt`/`..sym` 在 `eval_write`
  要求裸符号且为 extern 或本文件 `global`；`..gotoff` 保留既有「本地
  符号落节符号」改写。`lang_obj.h`/`lang_obj.c` 补 ELF32 staging 与
  ELF64 canonical 类型映射。`reloc_type_supported` 按格式放行。
- **实现期修正**：① extern 无 `LangSymbol` 条目，最初被判成「非 extern」
  误报 `AS256`；改用 `decl_find(a->extern_decls, ...)` 判定。② rip
  相对与分支两处的 `wrt_field` 实参顺序写成 `&type,&addend,&field`，
  导致 ELF64 `..plt`/`..got` 文本字段变 −4；已改为 `&type,&field,&addend`。
  ③ `mov r64, imm64` 仍走旧 `gotpc` 32 位宽度检查，已改为
  `wrt_field(..., width 8, ...)`。
- **偏离 / gap**：
  1. ELF32 `dd sym+4 wrt ..sym`：本实现字段保留常量 4；NASM 写 0（丢
     常量，属 NASM 缺陷，按 ADR-0054 不复刻）。
  2. ELF32 `..plt`：只收裸 extern/`global`；NASM 还接受普通局部与
     `sym+4`（落节符号）。本实现统一 `AS256`，登记 gap。
  3. ELF32 `dq` 配 `..gotoff`/`..sym`：按 ADR-0048 D4 拒收（NASM 会写出
     带 32 位重定位的 8 字节坏对象），登记 gap。
  4. 节符号命名：本实现沿用既有「节符号名 = 节名」，NASM 的节符号
     `st_name` 为空串；重定位目标与加数一致，属既有对象命名差异。
- **验证**：Debug/Release CTest 280/280；`unit_tests.py` 282/282；语法
  矩阵 117（95 same / 2 gap / 0 diff）、宏矩阵 186（183 same）、语料
  71/71；`check_docs` 146 份 / 2811 引用 / 92 ADR；
  `gen_diag_codes --check` 488 码 / 799 覆盖；其余生成物与
  `doc_version --check` 全绿。
