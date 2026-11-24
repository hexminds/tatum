---
card_id: TC-124
title: db/dw 浮点舍入改为 round-half-even
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-24
related_adr: [ADR-0088, ADR-0087, ADR-0074]
related_task: [TC-123]
related_inv: [INV-01]
---

# TC-124 `db`/`dw` 浮点舍入改为 round-half-even

## 目标

把 `--syntax=nasm` 下 `db`/`dw` 浮点字面量的舍入从 ties 向下改为 NASM /
IEEE 754 的 round-half-even，使 `dw-float-tie1`/`tie2` 两条 `diff:` 转
`same`，且不引入上界回归（如 `65520.0`）。默认方言仍 `AS011`。

## 依据

- 事实与源码取证：ADR-0088 §2（NASM `ieee_round()` 的 ties-to-even 与
  `float_const()` 上界 clamp，112 条矩阵样本 + 10240 全枚举 + 上界扫描）。
- 决策与理由：ADR-0088 D1–D5。
- 防漂移：矩阵 tie1/tie2 转 `same`，新增 `dw-float-boundary` 钉上界。

## 变更级别与理由

L2：改浮点舍入分支 + 矩阵/单测断言 + 文档；不碰指令编码、对象格式、CLI
与诊断码。黄区按完整流程执行。

## 设计方案（编码前必填）

1. **改动点与文件**：`src/lang_asm.c` 的 `nasm_small_float_bits()`；
   `tests/compare_nasm/nasm_syntax_matrix.py`、`tests/unit/test_lang_asm.c`；
   文档同步升版。
2. **取向**：规格化与非规格化两处 `rem > 0.5 || (rem == 0.5 && 保留位奇)`
   进位；tie-even 进位致 `ef == maxfield` 且 `absd < 2^(bias+1)` 时写
   maxfinite（D2 clamp）。
3. **兼容性与影响面**：只在 nasm 方言；默认 `AS011`、`dd`/`dq`、float/double
   路径零改动；诊断码不变（485）。
4. **被否决的方案与理由**：保留 ties-down（用户否决，ADR-0088 A）；移植
   任意精度转换器（收益已被覆盖，B）；只改规格化路径不自洽（C）。
5. **验证方式**：矩阵 tie1/tie2 转 same、上界用例钉 clamp；全量矩阵 diff
   归零；单测逐字节断言 + 方言隔离。

## 允许改动的文件（白名单）

- `src/lang_asm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py` / `tests/unit/test_lang_asm.c`
- `docs/adr/0088-dw-ties-to-even.md` / `docs/adr/0087-db-dw-floats.md`（交叉引用）
  / `docs/adr/0074-nasm-syntax-mode.md` / `docs/adr/README.md` /
  `docs/syntax-v0.1.md` / `docs/plan/roadmap.md` / `docs/development-status.md` /
  `docs/development-log.md` / `.ai/sessions/`
- `.ai/task-cards/TC-124-dw-ties-to-even.md`

## 明确禁止

- 不改默认方言的 `AS011`。
- 不改 `dd`/`dq` / `float` / `double` 字节。
- 不改诊断码（不加新码）。
- 不手改生成物。

## 测试计划（先于实现填写）

- 红阶段：矩阵把 tie1/tie2 的 `EXPECT` 改为 `same` 并加上界用例 → 当前
  ties-down 实现应报 2 条 `bytes_diff`（tie1/tie2）。
- 绿阶段：实现后全量矩阵 diff 归零、`EXPECT` 不符 0。
- 失败路径：上界中点 65520.0 必须为 `0x7bff` 而非 `0x7c00`。

## 验收

- [x] 红阶段：改 EXPECT 后 2 条 `bytes_diff`（tie1/tie2）
- [x] 绿阶段：float filter 12 全 same；全量矩阵 117 条 95 same /
      0 diff / 2 gap
- [x] 完整验证：Debug/Release CTest 各 279/279、unit_tests.py 268/268、
      三判据 117/186/71、七道门禁全绿
- [x] 受控文档已升版（ADR-0088 0.1、ADR-0087 0.2→0.3、ADR-0074 0.9→0.10、
      ADR 索引 0.96→0.97、syntax 0.95→0.96、roadmap 0.84→0.85、
      status 1.94→1.95、log 0.182→0.183）
- [ ] 提交信息含 type 前缀与编号锚点（待用户授权）

## 需要同步的文档

- [x] `docs/development-status.md`、`docs/development-log.md`
- [x] `docs/adr/README.md`、`docs/plan/roadmap.md`、`docs/syntax-v0.1.md` §9.5
- [x] ADR-0074 §4.2、ADR-0087 §8（交叉引用本卡）

## 实际改动 / 偏离项（完成后填写）

- **取证**：NASM `ieee_round()` 默认 ties-to-even；上界扫描确认
  65520.0 → 0x7bff、65520.5 → 0x7c00。精确模型先验证 27 个 db/dw 用例
  零差异才动代码。
- **红阶段**：矩阵 tie1/tie2 的 EXPECT 改 same + 新增上界用例，当前
  ties-down 实现报 2 条 `bytes_diff`。
- **实现**：`nasm_small_float_bits()` 两处改 ties-to-even；上界中点不进位
  clamp（D2）。诊断码不变，默认方言与 dd/dq 路径零改动。
- **绿阶段**：语法矩阵 116 → **117 条 92→95 same / 2→0 diff / 2 gap**；
  `test_lang_asm` 8909 → **8918 checks**。
- **偏离项**：全枚举二进制中点里 tie-even 仍与 NASM 有极少数双精度边界
  差异（NASM 两段舍入不可单次复现），见 ADR-0088 §2.3；不影响矩阵与
  现实十进制写法，未达方案 B 移植门槛。
- **状态**：实现与文档同步完成，待用户授权提交。
