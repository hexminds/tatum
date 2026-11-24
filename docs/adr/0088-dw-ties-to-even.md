---
title: db/dw 浮点舍入改为 round-half-even
adr_id: ADR-0088
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-24
source_of_truth: true
---

# ADR-0088 `db`/`dw` 浮点舍入改为 round-half-even

- **状态**：Accepted（2026-11-24；兑现 ADR-0087 §8 的复审触发，用户明确
  要求采用 NASM / IEEE 754 的 round-half-even）
- **日期**：2026-11-24（TC-124）
- **影响范围**：`src/lang_asm.c`、`tests/compare_nasm/nasm_syntax_matrix.py`、
  `tests/unit/test_lang_asm.c` 与文档。
- **相关**：ADR-0087（db/dw 浮点，D3 ties 向下被本 ADR 取代）、ADR-0074
  （逐字节判据）、ADR-0054（取证层级）

## 1. 背景

ADR-0087 D3 把 `db`/`dw` 浮点舍入定为 ties 向下（向零），并以 2 条
`diff:` 登记了与 NASM 的中点差。收口期 §8 的全枚举取证（10240 个二进制
中点）显示差异面更广（2932 处），根因是 NASM `ieee_round()` 用的是
round-half-even。用户要求直接采用 round-half-even 以兼容 NASM 与
IEEE 754，本 ADR 取代 ADR-0087 D3。

## 2. 实测事实

### 2.1 NASM 舍入规则（源码 + 逐字节）

- `asm/floats.c` 的 `ieee_round()` 在 `rc == FLOAT_RC_NEAR`（默认）下：
  若丢弃位不全为零则 `ROUND_ABS_UP`；否则 `test_bit(mant, bits-1)` 检查
  保留位最低位——奇数进位、偶数舍去，即标准 round-half-even（ties-to-even）。
- 两段流程：`ieee_flconvert()` 把十进制转成 112+ limbs 高精度二进制，
  `float_const()` 右移指数位后**按整个格式宽度**（8/16 位）一次 `ieee_round()`。
  对 double 可直接表示的字面量，效果等价于按 4/11 位有效位做一次 tie-even。
- 逐字节复核：`dw 1.00341796875` → `0x3c04`（tie-even 进位到偶数尾数），
  `dw 0.500732421875` → `0x3802`；两者在 ties 向下下分别为 `0x3c03`/`0x3801`。

### 2.2 溢出边界的特殊处理（关键）

- `dw 65520.0` 恰好是最大有限值 `65504`(`0x7bff`, mant 全 1) 与 Inf
  (`0x7c00`) 的中点。纯 tie-even 会把 mant 进位、指数升到 maxfield 写
  Inf，但 NASM 实测给 `0x7bff`（clamp 到 maxfinite）。
- 上界扫描（带小数点，浮点路径）：`65519.5`/`65520.0` → `0x7bff`，
  `65520.5`/`65521.0`/`65536.0` → `0x7c00`。即只有当值**严格大于**
  中点时才写 Inf；恰在中点时 clamp 到 maxfinite。
- 原因：`float_const()` 的 `FL_NORMAL` 分支在舍入进位后判断
  `exponent >= (expmax << 1)-1` 才转 `FL_INFINITY`；中点值右移后尚未越界。
  实现里对应：tie-even 进位使 `ef` 达到 maxfield 时，若 `absd` 严格小于
  Inf 阈值 `2^(bias+1)`，写 maxfinite（`maxfield << mbits` 再减 1 的尾数全 1）。

### 2.3 影响面（模拟取证，112 条矩阵 db/dw 样本 + 全枚举）

- 矩阵全部 db/dw 浮点用例：ties 向下 22 same / 2 diff；tie-even（含上界
  clamp）**24 same / 0 diff**，无回归（65520 由 clamp 保住）。
- ADR-0087 §8 的全枚举 10240 二进制中点：ties 向下差 2932；tie-even 后
  残余差异集中在 NASM 两段舍入对双精度边界的极少数点（不影响矩阵与现实
  十进制写法）。现实十进制写法仍 190/190 一致。

## 3. 决策

- **D1 规则**：`nasm_small_float_bits()` 的规格化与非规格化两处舍入都改为
  ties-to-even：`rem > 0.5` 进位，`rem == 0.5` 时仅当保留位最低位为奇数才
  进位（偶数舍去）。
- **D2 上界 clamp**：tie-even 进位使 `lo == 1<<prec`、`e++` 后若 `ef` 达到
  `maxfield` 且 `absd < ldexp(1.0, bias+1)`，写 maxfinite 位模式
  `(sign | (maxfield << mbits) | ((1<<mbits)-1))` 而非 Inf。
- **D3 矩阵**：`dw-float-tie1` / `dw-float-tie2` 的 `EXPECT` 从 `diff:` 转
  `same`；新增 `dw-float-boundary`（含 65520.0 / 65520.5 / 65521.0）钉住
  上界 clamp。语法矩阵 diff 归零。
- **D4 不扩面**：仍只在 `--syntax=nasm` 下生效，默认方言 `AS011` 不变；
  `dd`/`dq`/`float`/`double` 路径零改动；不移植任意精度转换器（ADR-0087
  方案 B 仍否决——收益已被 D1/D2 覆盖到矩阵与全部现实写法）。
- **D5 诊断码**：不新增码，`AS254` 不变（484→485 已由 ADR-0087 完成）。

## 4. 替代方案

- **A 保留 ties 向下 + 登记 diff**（ADR-0087 D3/D4）：被用户否决，要求
  直接采用 round-half-even。
- **B 移植 NASM 任意精度转换器**（ADR-0087 方案 B）：约 300 行大整数运算，
  只为覆盖双精度边界的极少数点，矩阵与现实写法已由 D1/D2 清零，否决。
- **C 只改规格化路径、保留非规格化 ties 向下**：会让非规格化中点不自洽，
  否决，D1 明确两处都改。

## 5. 负面后果

- 舍入结果对恰好落在中点的字面量改变（这正是目的）；已有 golden 若依赖
  `0x3c03`/`0x3801` 旧字节需同步——矩阵与单测已覆盖并更新。
- ADR-0087 D3 被取代；其 §8 的"须另立 ADR"由本 ADR 兑现，两卡需在文档里
  交叉引用避免读者混淆。

## 6. 复审触发条件

- 矩阵或语料出现新的未登记 `diff:` → 立即取证。
- 有真实源文件命中 tie-even 残余差异点并产生错误数据 → 重开方案 B。
- NASM 后续改变 `ieee_round()` 或上界 clamp 行为 → 重开 D1/D2。

## 7. 风险与验证

- 先写矩阵回归用例（tie1/tie2 改 same、新增上界用例），记录红阶段；
  再实现，绿阶段要求语法矩阵 diff 归零、`EXPECT` 不符 0。
- 回归：Debug/Release CTest、`unit_tests.py`、三个 NASM 判据脚本与七道
  文档门禁全绿；`dd`/`dq` 与 float/double 的 golden 零退化。
