---
title: 勘误 Key Locker 宽形式的范围陈述（已实现，不再列为非目标）
adr_id: ADR-0207
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: false
---

# ADR-0207 勘误 Key Locker 宽形式的范围陈述

- **状态**：Accepted（2026-12-10 用户选择「修正文档不一致」）
- **日期**：2026-12-10
- **影响范围**：`docs/01-charter.md` §3、`docs/adr/0202-system-vendor-scope.md`
  D2 与复审触发、`docs/design-insn-tables.md` 的 2026-12-03 记录、
  `docs/adr/README.md` 索引、`tests/compare_nasm/nasm_syntax_matrix.py`
  （只读复核，不改 Key Locker 用例）
- **相关**：ADR-0158（Key Locker 实现）、ADR-0202（系统/厂商扩展范围）、
  TC-216、TC-277、TC-293

## 1. 背景与问题

ADR-0202（2026-12-03）的 D2 把「Key Locker 宽形式」列为非目标，理由写作
「窄形式已有；宽形式依赖新宽度类型词」。但 ADR-0158（2026-12-01，TC-216）
已经补齐了这条依赖：

- `tools/insns.dat` 第 3496–3499 行有 `aesencwide128kl m384`、
  `aesdecwide128kl m384`、`aesencwide256kl m512`、
  `aesdecwide256kl m512` 四行，能力键为 `kl+aeskle+widekl`；
- `tools/insns.dat` 第 3492 行起的窄形式使用同一批 `m384`/`m512` 类型词；
- `tools/cpus.dat` 第 137 行定义 `widekl`，并挂在 `tigerlake`/`alderlake`/
  `raptorlake` 三个型号预设上；
- 语法矩阵 `tc216-aesencwide128kl`、`tc216-aesdecwide128kl`、
  `tc216-aesencwide256kl`、`tc216-aesdecwide256kl`、`tc216-bits32-wide`
  逐字节等于 NASM 3.02。

实测（2026-12-10，NASM 3.02 与本仓 Release 构建）：

```
bits 64
aesencwide128kl [rax]
aesdecwide256kl [rbx]
```

两侧均 `rc=0`，字节均为
`F3 0F 38 D8 00 F3 0F 38 D8 1B`。

也就是说，ADR-0202 的 D2 行与复审触发 ② 建立在过时前提上；`01-charter.md`
§3 第 7 条与 `design-insn-tables.md` 的 TC-277 记录又转抄了这条陈述，
形成「规范说非目标、实现与测试已支持」的直接矛盾（违反 INV-01）。

## 2. 决策

### D1 宽形式属于已支持范围

`aesencwide128kl`、`aesdecwide128kl`、`aesencwide256kl`、
`aesdecwide256kl` 是已实现能力，不属非目标。从 `01-charter.md` §3 与
`design-insn-tables.md` 的非目标清单中删除「Key Locker 宽形式」，其余
非目标项保持不变。

### D2 ADR-0202 加勘误注记，不重写原文

ADR-0202 的 D2 表行与 §4 复审触发 ② 各加一条「由 ADR-0207 勘误」
注记，保留原决策的历史文本。ADR-0202 的其余决策（21 个支持助记符、
9 个能力键、`invpcid` 的放宽、`vmgexit` 单编码）不受影响。

### D3 不改实现与能力键

本轮不触碰 `tools/insns.dat`、`tools/cpus.dat`、生成表、编码器或
诊断码；`kl`/`aeskle`/`widekl` 三个能力键与型号预设维持现状。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 保持现状，把宽形式继续写成非目标 | 与 ADR-0158 的实现、`tc216-*` 矩阵和实际字节直接冲突，违反 INV-01；用户已要求修正 |
| 删除宽形式的实现，让文档成真 | 实现已通过逐字节对拍并由 `widekl` 键门控，删除会让已验证能力倒退，且不是用户的请求 |
| 在 ADR-0202 里原地改写 D2 行 | Accepted ADR 的实质决策改变应新开 ADR 留痕，原地改写会让后续读者看不到「曾经这样判断」的事实 |
| 把宽形式拆成「实验性支持」再登记 | 不存在实验旗标或行为差异；宽形式与窄形式同批实现、同批评测，单独降级只会制造虚假分层 |

## 4. 后果

**正面**

- 宪章、ADR、设计记录与实现、测试重新一致，INV-01 恢复。
- 后来者不会再因为「非目标」标签而误以为这四条助记符不可用。

**负面**

- 多出一条针对旧决策的勘误 ADR，索引与 ADR-0202 需要同时维护注记。
- 若将来 Key Locker 语原因硬件事项调整，ADR-0158 与 ADR-0207 需一起复审。

## 5. 复审触发条件

满足任一条件时重新评估本决策：

- `widekl` 能力键的 CPUID 映射被 SDM 修订，或型号预设需要拆分；
- Key Locker 宽形式出现新的编码变体（例如不同 `ModRM.reg` 扩展的语义变化）；
- 窄形式与宽形式的能力键门控被要求分离。

## 6. 依据

- `docs/adr/0158-keylocker.md` §1/§2（`m384`、`widekl` 与四条宽形式）
- `tools/insns.dat` 第 3487–3499 行；`tools/cpus.dat` 第 137、212–214 行
- `tests/compare_nasm/nasm_syntax_matrix.py` 的 `tc216-*` 用例
- 2026-12-10 实测字节：两侧 `F3 0F 38 D8 00` 与 `F3 0F 38 D8 1B`
- `docs/01-charter.md` §3 第 7 条；`docs/adr/0202-system-vendor-scope.md` D2
