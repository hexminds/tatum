---
card_id: TC-122
title: NASM -f bin 下接受无类型 global/extern
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-24
related_adr: [ADR-0086, ADR-0074, ADR-0033]
related_task: [TC-121]
related_inv: [INV-01]
---

# TC-122 NASM `-f bin` 下接受无类型 `global`/`extern`

## 目标

消掉 `nasm_syntax_matrix` 的 `gap:rel-address`：在 `--syntax=nasm -f bin`
下接受无类型的 `global`/`extern` 声明，判据是与 NASM 3.02 逐字节相同。
带类型形式仍拒收，tatum 默认方言与对象格式路径不变。

## 依据

- 事实与源码取证：ADR-0086 §2（NASM 3.02 逐字节样本与 `bin_deflabel()`）。
- 决策与理由：ADR-0086 D1–D7。
- 防漂移：`tests/compare_nasm/nasm_syntax_matrix.py` 删除 `rel-address` 的
  `gap`，新增单符号/多符号/未定义/空参数/`extern` 正例与带类型反例。

## 变更级别与理由

L1/L2 边界：改动集中在 `asm_global_extern()` 一个函数加一个新诊断码，
不碰编码表、符号表与对象格式 writer；因新增诊断码与跨测试/文档，按 L2
走完整流程。

## 设计方案（编码前必填）

1. **改动点与文件**：`src/lang_asm.c` 的 `asm_global_extern()` 增加 bin +
   nasm 分支；`src/diag_codes.def` 加 `AS253`；矩阵与
   `tests/unit/test_lang_asm.c` 加用例；文档同步并升版。
2. **取向**：在既有 `!lang_fmt_is_obj()` 关口内先判方言：默认方言仍报
   `AS155`；nasm 方言扫操作数记号，`:` 后还有记号报 `AS253`，`..name`
   （第三字符非 `@`）也报 `AS253`，其余当作无操作、不登记声明、不产字节。
   对象格式分支完全不走这条新路径。
3. **兼容性与影响面**：`rel-address` 由 `gap` 转 `same`；`global-type`
   仍 `nasm_err`（tatum 换成 `AS253` 拒收）；诊断码 483 → 484，覆盖表
   重生成；默认方言的 `AS155` 反例需单测钉住。
4. **被否决的方案与理由**：两方言都放宽会推翻 ADR-0074 D3（ADR-0086 A）；
   不校验语法会静默吞掉 NASM 拒绝的带类型形式（B）；顺带补对象格式的
   带类型声明属另一缺口（C）；往 bin 符号表登记是多余状态（D）。
5. **验证方式**：NASM 3.02 `-f bin` 逐字节样本（ADR-0086 §2.2）；矩阵
   `global*` 全 `same` / `nasm_err`；单测钉住方言隔离与报错位置。

## 允许改动的文件（白名单）

- `src/lang_asm.c` / `src/diag_codes.def` / `src/diag_codes_table.h`（生成物）
- `tests/compare_nasm/nasm_syntax_matrix.py` / `tests/unit/test_lang_asm.c`
- `docs/adr/0086-bin-global-untyped.md` / `docs/adr/0074-nasm-syntax-mode.md` /
  `docs/adr/README.md` / `docs/syntax-v0.1.md` / `docs/diagnostics.md`（生成物）
- `docs/plan/roadmap.md` / `docs/development-status.md` / `docs/development-log.md` /
  `.ai/sessions/`
- `.ai/task-cards/TC-122-bin-global-untyped.md`

## 明确禁止

- 不改对象格式（elf*/win*/macho*）的 `global`/`extern` 语义。
- 不改 tatum 默认方言的 `AS155`。
- 不改 `insns.dat`、CLI 与 `tests/corpus/libjpeg-turbo-simd/`。
- 不手改生成物。

## 测试计划（先于实现填写）

- 新增/修改的测试：矩阵 `rel-address` 转 `same`，新增 7 条 `global*`；
  `tests/unit/test_lang_asm.c` 新增 `TestBinGlobal` 段落。
- 红阶段命令与预期失败：`python tests/compare_nasm/nasm_syntax_matrix.py
  --tatum build/bin/Debug/tatum.exe --filter global --verbose` → 正例
  `tatum_err`（`AS155`）。
- 失败路径：带类型（function/data/global/带长度）、`..name`、tatum 方言。

## 验收

- [ ] 红阶段：先写测试并看到失败（记录命令 + 失败数）
- [ ] 绿阶段：实现后相关测试全绿（记录命令 + 通过数）
- [ ] 按 `AGENTS.md` §2.2 对应行执行完整验证（双配置 CTest、
      `unit_tests.py`、七道文档门禁）
- [ ] 生成物已重新生成并通过检查脚本
- [ ] 受控文档已升版且本卡只做一轮 `+0.1`
- [ ] 提交信息含 type 前缀与编号锚点
- [ ] 无新增编译警告

## 需要同步的文档

- [ ] `docs/development-status.md`、`docs/development-log.md`
- [ ] `docs/adr/README.md`、`docs/plan/roadmap.md`、`docs/syntax-v0.1.md` §9.5
- [ ] ADR-0074 §4.2

## 实际改动 / 偏离项（完成后填写）

- 按方案落地：`asm_global_extern()` 的 bin + nasm 分支，裸符号名无操作、
  不产字节；`AS253` 新码由脚本重生成 `diag_codes_table.h` 与
  `docs/diagnostics.md`（484 码 / 769 调用点）。
- 偏离项：NASM 在符号定义处才对带类型 `global` 报错，tatum 在声明处即拒；
  「声明类型但不定义符号」的源登记为 gap（ADR-0086 D3），无静默错字节。
- 红阶段：`python tests/compare_nasm/nasm_syntax_matrix.py --tatum
  build/bin/Debug/tatum.exe --filter global --verbose` → 8 条中 **5 条
  `tatum_err`**（`AS155`）。
- 绿阶段：同一命令 0 不符；全量矩阵 **108 条 86 same / 0 diff / 2 gap**，
  `rel-address` 转 `same`；`test_lang_asm` **8877 checks**（+15）。
- 构建中命中已知 `LNK1235`，按 `env-build.md` 的定点修复删除
  `build/src/Debug/tatum_core.lib` 与该 `.dir/Debug/*.obj` 后恢复。
- 文档：ADR-0086（新）、ADR-0084/0074 §4.2、ADR 索引、`syntax-v0.1.md`
  §9.5、roadmap、status、log 同步并升版。
- 未解决：对象格式的 `global sym:function` 仍是独立缺口（ADR-0086 D5）。
