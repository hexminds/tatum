---
title: P20 第三十二批：XOP 编码种类地基与 TBM/LWP 指令族
adr_id: ADR-0153
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0153 P20 第三十二批：XOP 编码种类地基与 TBM/LWP 指令族

- **状态**：Accepted（2026-12-01 用户确认「按方案开工」）
- **日期**：2026-12-01
- **影响范围**：`tools/gen_insn_tables.py`（新编码种类）、`tools/cpus.dat`（2 个扩展键与 4 个型号）、`tools/insns.dat`（22 个形式）、`tools/xref_access.dat`（9 条）、`src/lang_insn_tables.h` 与 `src/lang_cpu_tables.h`（重新生成）、`src/lang_asm.c`、`src/lang_disasm.c`、`tests/check_insn_tables.py`、`tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、`tests/compare_nasm/nasm_syntax_matrix.py`、`docs/syntax-v0.1.md`、`docs/design-insn-tables.md`、`docs/plan/roadmap.md`、`docs/development-status.md`、`docs/development-log.md`、`docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）、`.ai/sessions/`
- **相关**：ADR-0043（新增编码种类 kind=10 的先例）、ADR-0053（VEX/EVEX 解码）、ADR-0054（编码事实的取证层级）、ADR-0065 D3（访存分类）、ADR-0125（`CpuFeat` 扩到 128 位）、ADR-0133（map 5/6 值扩展的先例）、ADR-0115 D5（候选补码须独立 ADR/TC）

## 1. 背景与问题

P19 覆盖审计的 102 条候选里，有一组只能由 **AMD XOP 前缀**编码的指令：TBM 位操作 9 个助记符（`blcfill`/`blci`/`blcic`/`blcmsk`/`blcs`/`blsfill`/`blsic`/`t1mskc`/`tzmsk`）与 LWP 的 `llwpcb`/`slwpcb`。当前 `bits 64` 下它们在 tatum 侧全部报 `AS121: unsupported instruction`。

编码层缺的是**前缀本身**。XOP 与 VEX 的前缀结构相同，但首字节是 `0x8F`、map 字段取 8/9/10：

```
8F  R̄X̄B̄.mmmmm | W.vvvv.L.pp
```

`0x8F` 在 tatum 里目前只有 `pop r/m16`（`GPR` 的 `/0`）一个身份。两者不冲突：合法 `pop` 的 ModRM.reg 恒为 0，因此第二字节低 5 位恒在 0～7；XOP 的 map 取 8/9/10，第二字节低 5 位必 ≥ 8。判据与 AMD APM 的「XOP 用 8、9、10 三个 map」一致。

NASM 3.02 把这一族登记为 `xop.m9.w#` / `xop.m10.w#`（见 §2），本批按 NASM 实测字节取判据；XOP 向量族（`vfrcz*`、`vphadd*`、`vprot*` 等）需要 `+ib` 与更多操作数角色，留到下一批，不混入。

## 2. 上游依据与实测字节

**编码事实**（AMD APM Vol 3 的 XOP 前缀与 TBM/LWP 篇章、NASM 3.02 源码 `x86/insns.dat`）：

| 指令 | NASM 规格 | 形式 |
| --- | --- | --- |
| `blcfill` | `xop.ndd.lz.m9.w# 01 /1` | `r32,r32/m32`、`r64,r64/m64`（W 位） |
| `blsfill` | `xop.ndd.lz.m9.w# 01 /2` | 同上 |
| `blcs` | `xop.ndd.lz.m9.w# 01 /3` | 同上 |
| `tzmsk` | `xop.ndd.lz.m9.w# 01 /4` | 同上 |
| `blcic` | `xop.ndd.lz.m9.w# 01 /5` | 同上 |
| `blsic` | `xop.ndd.lz.m9.w# 01 /6` | 同上 |
| `t1mskc` | `xop.ndd.lz.m9.w# 01 /7` | 同上 |
| `blcmsk` | `xop.ndd.lz.m9.w# 02 /1` | 同上 |
| `blci` | `xop.ndd.lz.m9.w# 02 /6` | 同上 |
| `llwpcb` | `xop.m9.w0/w1.l0.p0 12 /0` | `r32`、`r64`（寄存器，无内存） |
| `slwpcb` | `xop.m9.w0/w1.l0.p0 12 /1` | 同上 |

`ndd` 表示目的进 `vvvv`；`lz` 即 L=0；`w#` 为 32/64 两种形式。TBM 没有 16 位形式——NASM 实测 `blcfill ax, bx` 报 `invalid combination of opcode and operands`。

**NASM 3.02 实测**（`bits 64`、`-f bin`，本批逐字节判据的唯一来源）：

| 源码 | 字节 |
| --- | --- |
| `blcfill eax, ebx` | `8F E9 78 01 CB` |
| `blcfill rax, rbx` | `8F E9 F8 01 CB` |
| `blcfill eax, [rbx]` | `8F E9 78 01 0B` |
| `blcfill rax, [rbx]` | `8F E9 F8 01 0B` |
| `blci eax, ebx` | `8F E9 78 02 F3` |
| `blcic eax, ebx` | `8F E9 78 01 EB` |
| `blcmsk eax, ebx` | `8F E9 78 02 CB` |
| `blcs eax, ebx` | `8F E9 78 01 DB` |
| `blsfill eax, ebx` | `8F E9 78 01 D3` |
| `blsic eax, ebx` | `8F E9 78 01 F3` |
| `t1mskc eax, ebx` | `8F E9 78 01 FB` |
| `tzmsk eax, ebx` | `8F E9 78 01 E3` |
| `blcfill eax, r8d` | `8F C9 78 01 C8`（B̄=0） |
| `blcfill r8d, eax` | `8F E9 38 01 C8`（vvvv=r8d） |
| `llwpcb eax` | `8F E9 78 12 C0` |
| `llwpcb rax` | `8F E9 F8 12 C0` |
| `llwpcb r8d` | `8F C9 78 12 C0` |
| `slwpcb eax` | `8F E9 78 12 C8` |
| `slwpcb rax` | `8F E9 F8 12 C8` |
| `slwpcb r8d` | `8F C9 78 12 C8` |

模式与负例实测：

| 源码 | NASM 结果 |
| --- | --- |
| `bits 16` + `blcfill eax, ebx` | 接受，字节同 `8F E9 78 01 CB` |
| `bits 32` + `blcfill eax, ebx` | 接受，字节同 64 位 |
| `bits 32` + `blcfill eax, [ebx]` | 接受，`8F E9 78 01 0B` |
| `bits 32` + `blcfill rax, rbx` | 拒绝（`instruction not supported in 32-bit mode`） |
| `bits 64` + `llwpcb [eax]` | 拒绝（无双操作数/内存形式） |
| `bits 64` + `blcfill ax, bx` | 拒绝（无 16 位形式） |

**第三方复核**：iced-x86 1.22.0 能解出本表全部 TBM 与 LWP 字节（`blcfill` 的 32/64 位寄存器形与内存形、各 `/N` 变体、`llwpcb`/`slwpcb` 的 `eax`/`rax`/`r8d` 均逐条对上），与 NASM 3.02 的输出一致。

**扩展要求**（CPUID `8000_0001H:ECX`）：

| 键 | 位 | 说明 |
| --- | --- | --- |
| `tbm` | bit 21 | TBM；AMD Family 15h（Bulldozer 起） |
| `lwp` | bit 15 | Lightweight Profiling；同为 Family 15h |

NASM 对这些助记符的门控标注不可信（TBM 行只标 `OBSOLETE,TBM,SM`，LWP 行完全没有 CPU 级别），按项目的既有口径（ADR-0044 一类）以 CPUID 位建键。

## 3. 决策

**D1 新增编码种类 `kind=11`（XOP）**。生成器新增 `XOP.[NDS|NDD|NDS3|W|L0|L1].<pp>.<map>:<opc>(/r|/N)` 规格；map 记号复用 `M` 前缀并新增 `M8`/`M9`/`M10`，编译进现有的 `InsnForm.map`（5 位字段本来就装得下 8/9/10）。不新增结构体字段。选新 kind 而不是复用 `kind=0` 的理由见 §4：`{vex}` 强制前缀（ADR-0143）按 `kind==0` 扫描，复用会把 XOP 误认成 VEX。

**D2 数据 11 个助记符 / 22 个形式**：

```text
blcfill  r32,r32/m32  XOP.NDD.NP.M9:01/1    tbm
blcfill  r64,r64/m64  XOP.NDD.W.NP.M9:01/1  tbm
...
llwpcb   r32          XOP.NP.M9:12/0        lwp
llwpcb   r64          XOP.W.NP.M9:12/0      lwp
slwpcb   r32          XOP.NP.M9:12/1        lwp
slwpcb   r64          XOP.W.NP.M9:12/1      lwp
```

TBM 的 9 个助记符各 2 行（`r32,r32/m32`、`r64,r64/m64`），目的恒为寄存器、源可访存；行序无既有形式冲突，放在 `insns.dat` 末尾新小节。`lz` 即 `L0`，`p0` 即 `NP`。

**D3 发射走 VEX 的 ModRM 路径，只换前缀**。新增 `emit_xop_prefix()`（3 字节：`8F`、`R̄X̄B̄|map`、`W|v̄vvv|L|pp`），`emit_vex_modrm()` 增加一个 `xop` 参数决定调用哪一个；XOP 的 R/X/B 与 VEX 同义取反，复用既有的 `emit_modrm` 与 `mem_analyze`。XOP 不额外发 REX。

**D4 反汇编按「第二字节低 5 位 ≥ 8」识别**。`0x8F` 后读第二字节：低 5 位为 8/9/10 时按 XOP 解析（3 字节前缀 + 操作码），否则回退到既有的 `pop r/m` 路径。XOP 形式归入现有 VEX 索引类（`kind_class(11) == 1`），桶仍按 `(class, map, opc)` 分开；`BUCKET_MAPS` 由 7 扩到 11。渲染复用 `render_kind0()`（XOP 的 vvvv/ModRM/L/pp 语义与 VEX 相同），第二趟「66 当宽度」的跳过条件补上 `kind == 11`。

**D5 门控用两个新键，不用单一 `xop` 键**。`tbm` 与 `lwp` 各挂 CPUID 位；型号预设 `bulldozer`/`piledriver`/`steamroller`/`excavator` 追加 `tbm,lwp`（Family 15h 具备，Zen 起移除）。本批不建 `xop` 键——XOP 是编码前缀，不是 ISA 名；下一批的 XOP 向量族再按 CPUID bit 11 建键。

**D6 访存分类**：TBM 的目的恒为寄存器、源可访存，记 `- r`；`llwpcb`/`slwpcb` 只有寄存器操作数，按 xref 规则不必登记。

**D7 本批不做**：XOP 向量族（`vfrcz*`/`vphadd*`/`vphsub*`/`vprot*`/`vpsha*`/`vpshl*`，需 `+ib` 与 rmv/rvm 角色）、TBM 的 `bextr`（`xop.m10` + `id` 立即数，且与既有 BMI1 `bextr` 同名）、`/is4` 四操作数形式（`vpcmov`/`vpmac*`/`vpperm`）。它们各自另开卡。

## 4. 被否决的方案

| 方案 | 否决理由 |
| --- | --- |
| 复用 `kind=0` + `InsnForm.xop` 标志 | `{vex}` 强制前缀（ADR-0143）按 `kind==0` 扫形式，会把只有 XOP 的助记符误判为「有 VEX 形式」；新前缀应像 3DNow! 一样单列 kind（ADR-0043 先例） |
| 用 `SSE.` 编码种类承载 XOP | SSE 的 MAP/pp 组合发不出 `0x8F`，而且它把 pp 当强制前缀，XOP 的 pp 在第三字节 |
| 只加一条 `xop` 能力键统一门控 | TBM/LWP 各有独立 CPUID 位，`xop` 位（bit 11）不蕴含它们；单一键会让 `cpu xop` 错误放行或漏放行 |
| 不加能力键、对齐 NASM 的空门控 | 项目口径是「NASM 门控不可信，按 SDM/CPUID 定」；空门控会让 `cpu 8086` 也接受带 XOP 的指令 |
| 本批一并做 XOP 向量族 | 向量族需要 `+ib`（或 `/is4`）与 `rmv`/`rvm` 两种源位置，判据面翻倍，与「一族一卡」的批次惯例冲突 |
| 本批一并做 TBM `bextr` | NASM 把它编成 `xop.m10` + `id`，需要给 XOP 增加 32 位立即数支持，且与既有 BMI1 `bextr` 同名同助记符，混批会同时改两条判据 |
| 增加 `r16/m16` 形式 | NASM 实测拒绝 `blcfill ax, bx`；TBM 只有 32/64 位数据宽度 |
| 禁止 `bits 16` 使用 XOP | NASM 实测 `bits 16` 接受 `blcfill eax, ebx` 且字节与 64 位相同；XOP 的 W 位与模式无关，限制它只会制造差异 |

## 5. 验证与风险

- **红阶段**：新增汇编用例报 `AS121`；反汇编 DecCase 与往返失败；矩阵新条目 tatum 侧拒绝。
- **绿阶段**：22 个形式 + 9 条 xref + 2 个键与 4 个型号；`gen_insn_tables.py`、`gen_cpu_tables.py` 重新生成，`check_insn_tables.py` 通过；单测覆盖 TBM 两种宽度、内存形、REX 扩展 `r8`、LWP 寄存器形与负例（16 位宽度、内存操作数、缺 `tbm`/`lwp` 门控）；反汇编覆盖寄存器/内存/`r8` 扩展/N-DD 文本与整段往返。
- **第三方核对**：全部 22 个形式的字节用 iced-x86 1.22 反解核对，与 NASM 3.02 一致。
- **矩阵**：`nasm_syntax_matrix.py` 新增 `tc210-*`，预期全 `same`。
- **审计**：模板 `bits 64` 默认 `cpu all`，TBM/LWP 从候选转入两侧成功；预期 1187 / 91 / 599（以 `--check` 实测为准）。
- **回归**：`0x8F` 的 `pop r/m` 路径必须有既有用例守住（`pop word [rax]`、`pop r8` 等字节与反汇编不变）。
- **已知边界**：VEX 与 XOP 共用的匹配层目前**不按模式拒绝 `r64` 操作数**（`bits 32` 下的 `blcfill rax, rbx` 会被接受，NASM 拒绝；既有 VEX 形式如 `andn rax, rbx, rcx` 同样如此）。这是本批之前就存在的通用缺口，不在本批修，已记入交接记录待另案处理。
- **风险**：`BUCKET_MAPS` 由 7 扩到 11 会让反汇编索引表多 4×256×4 类，属内存常量级增长，不影响产物字节；XOP 与 `pop` 的判别只在「第二字节低 5 位 ≥ 8」时生效，`8F C0`～`8F C7` 与内存形 `pop` 全部保持原路径。

## 6. 复审触发条件

1. 修正 VEX/XOP 匹配层的 `r64` 模式判定时，同步补上 `bits 32` 的负例与本表相关回归。
2. 做 XOP 向量族时，复审 `/is4`、`rmv`/`rvm` 角色与 `+ib` 的复用方式。
3. 有人要求 TBM `bextr` 时，单独决策 `xop.m10` + `id` 与既有 BMI1 `bextr` 的共存判据。
4. 若发现真实 `0x8F` 指令与 XOP 判别冲突（例如新增的 `pop` 扩展），按字节判据重新评估低 5 位规则。
