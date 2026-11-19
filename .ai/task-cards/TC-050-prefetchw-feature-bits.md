---
card_id: TC-050
title: PREFETCHW / PREFETCHWT1 拆出独立特征位（含 knl 型号行）
level: L2
status: Done
owner: funnyddq
created: 2026-11-19
related_adr: [ADR-0044]
related_task: [P8]
related_inv: [INV-01, INV-02]
---

# TC-050 PREFETCHW / PREFETCHWT1 拆出独立特征位

> **L2**：新增 `[isa]` 键改变生成的 CPU 掩码，且**收紧语言可见行为**
> （`cpu sse` 下不再接受 `prefetchw`）。ADR-0044 已 Accepted（用户
> 2026-11-19 选「修 prefetchw 门控」），本卡已落地。

## 目标

`0F 0D /0//1//2` 三条同编码族指令各挂各的来源，不再共用 `sse`：

| 指令 | 编码 | 现 `feat` | 目标 `feat` | 能力位 |
| --- | --- | --- | --- | --- |
| `prefetch` | `0F 0D /0` | `amd3dnow` | 不变 | 3DNow! 的 PREFETCH |
| `prefetchw` | `0F 0D /1` | `sse` | **`prefetchw`** | `CPUID.80000001H:ECX[8]` |
| `prefetchwt1` | `0F 0D /2` | `sse` | **`prefetchwt1`** | `CPUID.(EAX=7,ECX=0):ECX[0]` |

## 不变式

1. 新键**只能追加到 `[isa]` 段末**（位序即声明顺序，插入会改写已生成掩码）。
2. `prefetchw` 写 `ortho` + `parent -` + `min_bits 32`；`prefetchwt1` 写
   `ortho` + `parent avx512f` + `min_bits 64`（KNL 有 AVX-512F）。
3. **不加任何「缺键回退父级」的特例**（ADR-0044 D5）；要放宽就改型号行。
4. `prefetch` 的 `amd3dnow` 归属**不动**——它本来就是对的。
5. 收紧是故意的：`cpu sse` + `prefetchw` 从此报能力缺口，不得在后续批次
   以「回归」为由改回去。

## 改动清单

- `tools/cpus.dat`：`[isa]` 追加 `prefetchw`、`prefetchwt1`；型号行补键
  （AMD `k6-2`…`zen4` 共 14 行；Intel `broadwell` 及之后 12 行）；新增 `knl`
  型号行（`max_bits 64`，`isa` 见 ADR-0044 D3）。
- `tools/insns.dat`：2107–2108 两行 `feat` 改成各自的键。
- `src/lang_cpu_tables.h`：生成器重出（`python tools/gen_cpu_tables.py`）。
- `tests/unit/test_lang_asm.c`：正例（`cpu k6-2` / `cpu broadwell` 编
  `prefetchw`；`cpu knl` 编 `prefetchwt1`）+ 负例（`cpu sse`、
  `cpu haswell` 拒绝 `prefetchw`；`cpu icelake` 拒绝 `prefetchwt1`）。
- 文档：`syntax-v0.1.md` §9.3（isa 键与型号计数）、§9.7（三条来源说明替换
  原「不对称解释」）、`development-status.md`（遗留表该条转「收口」）、
  `development-log.md`。

## 验证

- `python tools/gen_cpu_tables.py` 重新生成后 `check_insn_tables.py` 与
  `check_doc_cpu_names.py` 全绿（含新增键与 `knl` 的文档计数）。
- 字节不变：三条指令的编码路径不涉及改动，用 NASM 3.02 抽验
  `prefetchw [rax]` / `prefetchwt1 [rax]` 逐字节一致。
- Debug/Release 全量 ctest 各 239/239（新增用例数后相应上调）。
- 五道门禁全绿。

## 不做

- 不改 `prefetch` 的归属，不引入 `prefetchnta` 一族的门控调整。
- 不为「型号级特性位排除」建机制（KNL 的缺失特性靠不列键表达）。
- 不补其它 KNL 专有指令（`vpermil2ps` 等 AVX-512ER/PF 之外的条目）。
