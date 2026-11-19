---
title: PREFETCHW / PREFETCHWT1 改用各自的特征位，不再挂在 sse 上
adr_id: ADR-0044
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-19
source_of_truth: true
---

# ADR-0044 `prefetchw` / `prefetchwt1` 的门控从 `sse` 拆出

- **状态**：Accepted（用户 2026-11-19 选「修 prefetchw 门控」，确认按本 ADR 全量开工；卡见 TC-050）
- **日期**：2026-11-19
- **影响范围**：`tools/cpus.dat`（`[isa]` 追加键、型号行）、`tools/insns.dat`
  （2 行 `feat`）、生成的 `lang_cpu_tables.h`；语言可见行为：`cpu sse` 与
  若干既有型号将不再接受这两条指令
- **相关**：TC-050；来源是 `development-status.md`「未完成事项」的首条

## 1. 背景与问题

`0F 0D /1` 与 `/2` 两条是**互相独立的两条扩展**，与 SSE 无关：

| 指令 | 编码 | 能力位 | 实际支持的处理器 |
| --- | --- | --- | --- |
| `prefetchw` | `0F 0D /1` | `CPUID.80000001H:ECX[8]`（3DNowPrefetch） | AMD K6-2 起；Intel Broadwell 起 |
| `prefetchwt1` | `0F 0D /2` | `CPUID.(EAX=7,ECX=0):ECX[0]` | 只有 Intel Knights Landing（Xeon Phi x200） |

现状是两条都写 `feat = sse`（`tools/insns.dat` 2107–2108 行），后果有三个：

1. **能编出跑不了的码**：`cpu pentium3` / `cpu k6-2`（无 SSE）编不出，但
   `cpu sse` 这类写法会放行 `prefetchw`——而 PREFETCHW 与 SSE 毫无关系。
2. **KNL 专有指令对所有型号开放**：`prefetchwt1` 现挂在 `sse` 上，任何带 SSE
   的型号都能编，实际上只有 KNL 一条产品线支持。
3. **同组三条不对称**：TC-049 把 `prefetch`（`0F 0D /0`）按 AMD 来源门控到
   `amd3dnow`，另两条仍挂 `sse`。三条同编码族、三种来源，`syntax` §9.7 只能
   写一段「为什么不对称」的解释。

## 2. 决策

### D1 新增 `prefetchw` 键，`class = ortho`、`parent = -`、`min_bits = 32`

`prefetchw` 是正交特性：Intel 侧它在 `avx2` 之后、AMD 侧它在 `mmx` 之后，
没有一条公共父链能表达它。按 `cpus.dat` 头部规则，`ortho` 正是「不被父级
包含」的类；父级写 `-`，与 `mmx` 同形。键只能**追加到 `[isa]` 段末**（位序
即声明顺序，插入会改写已生成的掩码值）。

### D2 型号行按厂商文档补 `prefetchw`

- **AMD**：`k6-2`、`k6-3`、`athlon`、`athlon-xp`、`k8`、`k10`、`bulldozer`、
  `piledriver`、`steamroller`、`excavator`、`zen`、`zen2`、`zen3`、`zen4`
  ——K6-2 是 3DNow! 首发，PREFETCHW 同批提供。
- **Intel**：`broadwell` 起（`broadwell`、`skylake`、`kabylake`、`coffeelake`、
  `skylake-avx512`、`cascadelake`、`icelake`、`cometlake`、`tigerlake`、
  `alderlake`、`raptorlake`、`sapphirerapids`）。`haswell` 及更早**不补**。

### D3 `prefetchwt1` 单独建键，并新增 `knl` 型号行承载它

键 `prefetchwt1`（`ortho`、`parent = avx512f`、`min_bits = 64`）。因为**没有
任何已登记型号支持它**，若不同时补型号行，这条指令将变成「谁也编不出来」——
比现在更糟。故本批新增 `knl`（Intel Xeon Phi x200，2016）一行，`isa` 取
`x86-64,x87,mmx,avx2,avx512f,avx512cd,avx512er,avx512pf,prefetchw,prefetchwt1`。
（KNL 无 `avx512bw/dq/vl`，这正是它在型号表里的辨识特征。）

### D4 数据行 `feat` 改为各自的键，`prefetch` 不动

`prefetchw` → `prefetchw`、`prefetchwt1` → `prefetchwt1`。`prefetch` 保持
`amd3dnow`：它确实只随 3DNow! 提供，原先的归属是对的。改完三条各挂各的来源，
`syntax` §9.7 那段「不对称解释」改为「三条各自的来源」。

### D5 不做「缺键时回退到父级」的通用机制

不为这两条指令加任何特例回退。门控粒度就是键的粒度；要放宽就改型号行的
`isa` 列，不改匹配代码。

## 3. 备选方案与否决理由

| 备选 | 否决理由 |
| --- | --- |
| 维持 `sse`，只在文档里注明 | 现状能编出实机必 `#UD` 的码，文档注解决不了「静默错码」这个类别的问题（ADR-0041 已确立「模式/能力不符必须报错」的口径） |
| 两条都挂 `amd3dnow` | Intel Broadwell 有 PREFETCHW 而无 3DNow!，反向上 KNL 也无 3DNow!；一条父链表达不了两家的正交位 |
| 只加 `prefetchw`，`prefetchwt1` 继续挂 `sse` | 仍是错的（KNL 专有指令对所有型号开放），且留下「同一编码族三条指令两种门控粒度」的又一笔债 |
| 新增 `knl` 但只给 `prefetchwt1` 一个键、`prefetchw` 仍挂 `sse` | 半途状态：AMD 侧 K6-2 编不出 PREFETCHW 的问题没解决 |

## 4. 后果

**正面**：三条 `0F 0D` 指令的门控与厂商能力位一一对应；`cpu pentium3` 之类
不会再编出跑不了的码；`syntax` §9.7 的不对称解释可以删掉。

**负面**（必须接受的）：

1. **语言可见行为变化**：既有用户脚本若写 `cpu sse` + `prefetchw`，将开始
   报能力缺口。这是**故意的收紧**，须在 `development-status.md` 与
   `development-log.md` 里写明，不能当 bug 修回去。
2. **新增两个 `[isa]` 键** → 生成掩码的位序变化，`lang_cpu_tables.h` 全表重写
   （与每次新增键一样，diff 覆盖全体）。
3. **新增 `knl` 型号行** → `cpus.dat` 61 → 62 行，`syntax` §9.3 的型号清单与
   `check_doc_cpu_names.py` 的计数（159 names）要同步。
4. `prefetchwt1` 从此只有 `cpu knl`（或显式 `cpu prefetchwt1`）可用，其余
   型号一律报缺口——包括 `cpu icelake`。这是事实，不是遗漏。

## 5. 复审触发条件

- SDM 或 AMD APM 修改 PREFETCHW 的 CPUID 归属，或 Intel 把 PREFETCHWT1
  下放到 KNL 之外的型号（出现新的承载型号时，补型号行而不是改键）。
- `cpus.dat` 增设「型号级特性位排除」机制时（当前只能靠不列键表达缺失）。
- 若将来要求「同一键在 32/64 位分别可用」，`min_bits` 的单值语义要先扩。
