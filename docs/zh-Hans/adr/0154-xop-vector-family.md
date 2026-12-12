---
title: P20 第三十三批：XOP 向量族（VFRCZ/VPHADD/VPHSUB/VPROT/VPSHA/VPSHL）
adr_id: ADR-0154
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0154 P20 第三十三批：XOP 向量族（VFRCZ/VPHADD/VPHSUB/VPROT/VPSHA/VPSHL）

- **状态**：Accepted（2026-12-01 用户确认「按方案开工」）
- **日期**：2026-12-01
- **影响范围**：`tools/cpus.dat`（1 个扩展键与 4 个型号）、`tools/insns.dat`（47 个形式）、`tools/xref_access.dat`（31 条）、`src/lang_cpu_tables.h` 与 `src/lang_insn_tables.h`（重新生成）、`tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、`tests/compare_nasm/nasm_syntax_matrix.py`、`docs/syntax-v0.1.md`、`docs/design-insn-tables.md`、`docs/plan/roadmap.md`、`docs/development-status.md`、`docs/development-log.md`、`docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）、`.ai/sessions/`
- **相关**：ADR-0153（XOP 编码种类地基与 TBM/LWP）、ADR-0074 D3（NASM 可省略操作数简写）、ADR-0065 D3（访存分类）、ADR-0044（能力键按 CPUID 位）、ADR-0115 D5（候选补码须独立 ADR/TC）

## 1. 背景与问题

ADR-0153 已打通 `kind=11`（XOP）的生成器规格、编码器前缀与反汇编判别，并补了 TBM/LWP 11 个助记符。P19 覆盖审计里剩下 31 个只能由 XOP 编码的向量助记符仍报 `AS121: unsupported instruction`：

- `vfrczps`/`vfrczpd`/`vfrczss`/`vfrczsd`（4）
- `vphaddbw`/`vphaddbd`/`vphaddbq`/`vphaddwd`/`vphaddwq`/`vphadddq`/`vphaddubw`/`vphaddubd`/`vphaddubq`/`vphadduwd`/`vphadduwq`/`vphaddudq`（12）
- `vphsubbw`/`vphsubwd`/`vphsubdq`（3）
- `vprotb`/`vprotw`/`vprotd`/`vprotq`（4）
- `vpshab`/`vpshaw`/`vpshad`/`vpshaq`（4）
- `vpshlb`/`vpshlw`/`vpshld`/`vpshlq`（4）

它们与 TBM/LWP 共用同一个 `0x8F` 前缀，但需要三种 VEX 式操作数角色（rm / rmv / rvm）与 `+ib` 立即数；这也是 ADR-0153 §6 复审触发条件 2 预留的批次。

## 2. 上游依据与实测字节

**编码事实**（NASM 3.02 `x86/insns.dat`，逐字摘录关键列）：

```text
VFRCZPD   xmmreg,xmmrm128*   [rm:  xop.m9.w0.l0.p0 81 /r]   AMD,SSE5
VFRCZPD   ymmreg,ymmrm256*   [rm:  xop.m9.w0.l1.p0 81 /r]   AMD,SSE5
VFRCZPS   xmmreg,xmmrm128*   [rm:  xop.m9.w0.l0.p0 80 /r]   AMD,SSE5
VFRCZPS   ymmreg,ymmrm256*   [rm:  xop.m9.w0.l1.p0 80 /r]   AMD,SSE5
VFRCZSD   xmmreg,xmmrm64*    [rm:  xop.m9.w0.l0.p0 83 /r]   AMD,SSE5
VFRCZSS   xmmreg,xmmrm32*    [rm:  xop.m9.w0.l0.p0 82 /r]   AMD,SSE5
VPHADDBD  xmmreg,xmmrm128*   [rm:  xop.m9.w0.l0.p0 c2 /r]   AMD,SSE5
...
VPHADDUWQ xmmreg,xmmrm128*   [rm:  xop.m9.w0.l0.p0 d7 /r]   AMD,SSE5
VPHSUBBW  xmmreg,xmmrm128*   [rm:  xop.m9.w0.l0.p0 e1 /r]   AMD,SSE5
VPHSUBDQ  xmmreg,xmmrm128*   [rm:  xop.m9.w0.l0.p0 e3 /r]   AMD,SSE5
VPHSUBWD  xmmreg,xmmrm128*   [rm:  xop.m9.w0.l0.p0 e2 /r]   AMD,SSE5
VPROTB    xmmreg,xmmrm128*,xmmreg   [rmv: xop.m9.w0.nds.l0.p0 90 /r]  AMD,SSE5
VPROTB    xmmreg,xmmreg*,xmmrm128   [rvm: xop.m9.w1.nds.l0.p0 90 /r]  AMD,SSE5
VPROTB    xmmreg,xmmrm128*,imm8     [rmi: xop.m8.w0.l0.p0 c0 /r ib]  AMD,SSE5
VPROTD    ... 92 /r ... c2 /r ib ...
VPROTQ    ... 93 /r ... c3 /r ib ...
VPROTW    ... 91 /r ... c1 /r ib ...
VPSHAB    xmmreg,xmmrm128*,xmmreg   [rmv: xop.m9.w0.nds.l0.p0 98 /r]  AMD,SSE5
VPSHAB    xmmreg,xmmreg*,xmmrm128   [rvm: xop.m9.w1.nds.l0.p0 98 /r]  AMD,SSE5
VPSHAD/VPSHAQ/VPSHAW    ... 9a/9b/99 ...
VPSHLB    xmmreg,xmmrm128*,xmmreg   [rmv: xop.m9.w0.nds.l0.p0 94 /r]  AMD,SSE5
VPSHLB    xmmreg,xmmreg*,xmmrm128   [rvm: xop.m9.w1.nds.l0.p0 94 /r]  AMD,SSE5
VPSHLD/VPSHLQ/VPSHLW    ... 96/97/95 ...
```

**操作码归属**（map 9，全部 L0/W=0，pp=NP）：

| 族 | W=0（第二源在 rm，计数在 vvvv） | W=1（第二源在 vvvv，计数在 rm） | map 8 立即数 |
| --- | --- | --- | --- |
| `vfrczps`/`vfrczpd`/`vfrczss`/`vfrczsd` | 80/81/82/83（无 vvvv，rm 即源） | — | — |
| `vphaddbw/bd/bq/wd/wq/dq` | C1/C2/C3/C6/C7/CB | — | — |
| `vphaddubw/ubd/ubq/uwd/uwq/udq` | D1/D2/D3/D6/D7/DB | — | — |
| `vphsubbw/wd/dq` | E1/E2/E3 | — | — |
| `vprotb/w/d/q` | 90/91/92/93（rmv） | 90/91/92/93（rvm） | C0/C1/C2/C3 + ib |
| `vpshab/w/d/q` | 98/99/9A/9B（rmv） | 98/99/9A/9B（rvm） | 无 |
| `vpshlb/w/d/q` | 94/95/96/97（rmv） | 94/95/96/97（rvm） | 无 |

**NASM 3.02 实测**（`bits 64`、`-f bin`；`67` 是 `[eax]` 的地址尺寸前缀）：

| 源码 | 字节 | 源码 | 字节 |
| --- | --- | --- | --- |
| `vfrczps xmm0, xmm1` | `8F E9 78 80 C1` | `vfrczps ymm0, ymm1` | `8F E9 7C 80 C1` |
| `vfrczpd xmm0, [eax]` | `67 8F E9 78 81 00` | `vfrczss xmm0, xmm1` | `8F E9 78 82 C1` |
| `vfrczsd xmm0, xmm1` | `8F E9 78 83 C1` | `vphaddbw xmm0, xmm1` | `8F E9 78 C1 C1` |
| `vphaddbd` | `8F E9 78 C2 C1` | `vphaddbq` | `8F E9 78 C3 C1` |
| `vphaddwd` | `8F E9 78 C6 C1` | `vphaddwq` | `8F E9 78 C7 C1` |
| `vphadddq` | `8F E9 78 CB C1` | `vphaddubw` | `8F E9 78 D1 C1` |
| `vphaddubd` | `8F E9 78 D2 C1` | `vphaddubq` | `8F E9 78 D3 C1` |
| `vphadduwd` | `8F E9 78 D6 C1` | `vphadduwq` | `8F E9 78 D7 C1` |
| `vphaddudq` | `8F E9 78 DB C1` | `vphsubbw` | `8F E9 78 E1 C1` |
| `vphsubwd` | `8F E9 78 E2 C1` | `vphsubdq` | `8F E9 78 E3 C1` |
| `vprotb xmm0, xmm1` | `8F E9 70 90 C0` | `vprotb xmm0, [eax]` | `67 8F E9 F8 90 00` |
| `vprotb xmm0, xmm1, xmm2` | `8F E9 68 90 C1` | `vprotb xmm0, xmm1, [eax]` | `67 8F E9 F0 90 00` |
| `vprotb xmm0, xmm1, 5` | `8F E8 78 C0 C1 05` | `vprotw/d/q` 同理（91-93 / C1-C3） | 同形 |
| `vpshab xmm0, xmm1` | `8F E9 70 98 C0` | `vpshab xmm0, xmm1, xmm2` | `8F E9 68 98 C1` |
| `vpshaw` | `8F E9 70 99 C0` | `vpshad` | `8F E9 70 9A C0` |
| `vpshaq` | `8F E9 70 9B C0` | `vpshlb` | `8F E9 70 94 C0` |
| `vpshlw` | `8F E9 70 95 C0` | `vpshld` | `8F E9 70 96 C0` |
| `vpshlq` | `8F E9 70 97 C0` | | |

**W 位的双重身份**：`vprot`/`vpsha`/`vpshl` 的 W 位不是数据宽度，而是源顺序选择位——W=0 时第二源在 ModRM.rm、计数在 vvvv（NASM 的 `rmv`）；W=1 时第二源在 vvvv、计数在 rm（`rvm`）。上表 `8F E9 70 90 C0`（W=0，vvvv=1=xmm1，rm=0=xmm0）与 `8F E9 F8 90 00`（W=1，vvvv=0=xmm0，rm=mem）即此规则的实测证据。

**模式与负例实测**：

| 源码 | NASM 结果 |
| --- | --- |
| `bits 32` + `vfrczps xmm0, xmm1` | 接受，`8F E9 78 80 C1`（与 64 位相同） |
| `vprotb xmm0, xmm1`（两操作数简写） | 接受，`8F E9 70 90 C0` ≡ `vprotb xmm0, xmm0, xmm1` |
| `vprotb eax, ebx, ecx` | 拒绝（操作数必须是向量寄存器） |
| `vpshab xmm0, xmm1, 5` | 拒绝（该族无立即数形式） |
| `vfrczps xmm0, xmm1, xmm2` | 拒绝（该族只有两操作数） |

**第三方复核**：iced-x86 1.22.0 把上表全部 NASM 字节解回同名指令与相同操作数顺序（含 `vprotb` 的 rmv/rvm/imm8 三形、`vphadd*`、`vphsub*`、`vfrcz*` 的 xmm/ymm 两宽度）；对 AMD 手册可能存在的 `vpsha`/`vpshl` map 8 立即数猜测（`8F E8 78 C8..CB`）全部解为 `(bad)`，`CC..CF` 解为 `vpcom*`，与 NASM 拒绝一致——**该两族没有立即数形式**。

**扩展要求**（CPUID `8000_0001H:ECX`）：`xop` = bit 11；AMD Family 15h（Bulldozer/Piledriver/Steamroller/Excavator）具备，Zen 起移除。

## 3. 决策

**D1 新增能力键 `xop`**，按 CPUID bit 11 挂 `ortho`、`min_bits=32`，追加到 `[isa]` 末尾（83→84）；`bulldozer`/`piledriver`/`steamroller`/`excavator` 四个型号追加 `xop`。不复用 `tbm`/`lwp`：三者是独立 CPUID 位，互不蕴含。

**D2 数据 31 个助记符 / 47 个形式**：

```text
vfrczps   vx,vx/mvx            XOP.NP.M9:80/r   xop
vfrczpd   vx,vx/mvx            XOP.NP.M9:81/r   xop
vfrczss   xmm,xmm/m32          XOP.NP.M9:82/r   xop
vfrczsd   xmm,xmm/m64          XOP.NP.M9:83/r   xop
vphaddbw  xmm,xmm/m128         XOP.NP.M9:C1/r   xop
...（12 条 vphadd*，C1/C2/C3/C6/C7/CB/D1/D2/D3/D6/D7/DB）
vphsubbw  xmm,xmm/m128         XOP.NP.M9:E1/r   xop
...（3 条 vphsub*，E1/E2/E3）
vprotb    xmm,xmm/m128,xmm     XOP.NDS3.NP.M9:90/r    xop   ; rmv，W=0
vprotb    xmm,xmm,xmm/m128     XOP.NDS.W.NP.M9:90/r   xop   ; rvm，W=1
vprotb    xmm,xmm/m128,imm8    XOP.NP.M8:C0/r+ib      xop
...（w/d/q 同理：91-93 / C1-C3）
vpshab    xmm,xmm/m128,xmm     XOP.NDS3.NP.M9:98/r    xop
vpshab    xmm,xmm,xmm/m128     XOP.NDS.W.NP.M9:98/r   xop
...（w/d/q：99/9A/9B）
vpshlb    xmm,xmm/m128,xmm     XOP.NDS3.NP.M9:94/r    xop
vpshlb    xmm,xmm,xmm/m128     XOP.NDS.W.NP.M9:94/r   xop
...（w/d/q：95/96/97）
```

- `vfrczps`/`vfrczpd` 用一行 `vx,vx/mvx` 覆盖 xmm 与 ymm（L 由操作数宽度推出），与既有 VEX `vphaddw vx,vx,vx/mvx` 同口径，不写两行。
- `vfrczss`/`vfrczsd` 的内存宽度固定 m32/m64；`vphadd*`/`vphsub*` 只有 128 位。
- `vprot` 的 rmv 行用 `NDS3`（第二操作数进 rm、第三操作数进 vvvv），rvm 行用 `NDS` + `W`；**rmv 行必须排在 rvm 行之前**，以保证寄存器-寄存器三操作数写法取 W=0，与 NASM 字节一致。
- 同助记符的形式连续声明；三行（rmv/rvm/rmi）签名互不相同，不存在歧义行。

**D3 两操作数简写自动生效，不改代码**。现有 ADR-0074 D3 的规则「`f->nops == ol->n + 1` 且 `role != 0`」对 kind 11 同样成立：`vprotb xmm0, xmm1` 会把目的复制到第二操作数，命中 rmv 行并编出 `8F E9 70 90 C0`，与 NASM 完全一致。`vprotb xmm0, [eax]` 因 rmv 行的第三操作数要求寄存器而失败，自动落到 rvm 行，编出 `67 8F E9 F8 90 00`。

**D4 反汇编无需结构改动**。ADR-0153 已提供 `parse_xop()`、`kind_class(11)=1`、`BUCKET_MAPS=11`、`render_kind0()` 与 role 3 / `+ib` 的渲染；本批只是给这些机制补数据。W 位由形式匹配过滤（`f->w != rex_w(c)` 即不匹配），因此同一 opcode 的 rmv/rvm 两行按 W 自然分流。红阶段先在 `test_lang_disasm` 建立 DecCase 证明「当前解不出」，绿阶段应零代码改动通过；若实测出现缺口，按 AGENTS §10 停下回写方案后再改 `lang_disasm.c`。

**D5 访存分类**：全部源操作数只读。两操作数族（`vfrcz*`、`vphadd*`、`vphsub*`）登记 `- r`；三操作数族（`vprot*`、`vpsha*`、`vpshl*`）登记 `- r r`——三种形式里内存可能出现在第二或第三位，`- r r` 让两个位置都按「读」记账，生成器只要求「可访存位置不得写 `-`」，非访存位置的多余字母不参与 xref。

**D6 本批不做**：`/is4` 四操作数形式（`vpcmov`/`vpmac*`/`vpperm`）、TBM `bextr`、XOP 的 `vpcom*` 比较族、KeyLocker、AMX。它们各需要独立 ADR/TC。

## 4. 被否决的方案

| 方案 | 否决理由 |
| --- | --- |
| `vfrczps`/`vfrczpd` 各写 xmm 与 ymm 两行 | 与既有 VEX 族的 `vx` 单行口径不一致，且同签名两行会让首匹配依赖行序；`vx` 已能由操作数宽度推出 L |
| 给 `vpsha`/`vpshl` 补 map 8 立即数行 | 硬件无此编码：NASM 3.02 拒绝、iced-x86 把 `8F E8 78 C8..CB` 解为 `(bad)`；写入只会产出非法字节 |
| 三操作数族统一用 `NDS` 一行 | W=0/W=1 两个源顺序是硬件定义的两条判据，一行无法同时表达；只留一行会让 `vprotb xmm0, [eax]` 类的内存位置编错 |
| rvm 行排在 rmv 行之前 | 寄存器-寄存器写法会先命中 W=1，产生与 NASM 不同的字节（`8F E9 E8` vs `8F E9 60`） |
| 把 `vprot`/`vpsha`/`vpshl` 的访存都登记为 `- r -` | rvm 形式的内存位在第三操作数，生成器会因「可访存位置写 `-`」拒绝；`- r r` 才能同时覆盖两种源顺序 |
| 复用 `tbm` 或 `lwp` 门控 | 三条 CPUID 位互不蕴含；复用会让 `cpu tbm` 错误放行 XOP 向量指令 |
| 同时做 `/is4` 族（vpcmov/vpmac*/vpperm） | 四操作数 /is4 需要新的 imm8 高 4 位分配，判据面翻倍，与「一族一卡」冲突 |

## 5. 验证与风险

- **红阶段**：`test_lang_asm` 对 31 个助记符的代表形报 `AS121`；`test_lang_disasm` 的 DecCase 与往返失败；矩阵 `tc212-*` 在 tatum 侧拒绝。
- **绿阶段**：47 行数据 + 31 条 xref + 1 个键与 4 个型号；`gen_insn_tables.py`、`gen_cpu_tables.py` 重新生成，`check_insn_tables.py` 通过。
- **单测**：31 个助记符各至少一个正例（字节取 §2 表）；覆盖 `vfrczps` 的 xmm/ymm、`vfrczss`/`vfrczsd` 的 m32/m64、`vphadd*` 内存形、`vprot` 的三种形式（rmv/rvm/imm8）与两操作数简写、`vpsha`/`vpshl` 的 rmv/rvm；负例：`vpshab xmm0, xmm1, 5`、`vprotb eax, ebx, ecx`、`vfrczps xmm0, xmm1, xmm2`、缺 `xop` 门控（`cpu sse2`）。
- **反汇编**：DecCase 覆盖 `8F E9 78 80 C1`、`8F E9 7C 81 C1`、`8F E9 78 C1 C1`、`8F E9 70 90 C0`、`8F E9 E8 90 08`、`8F E8 78 C0 C1 05`、`8F E9 60 98 C1` 与整段往返；`8F C0`（`pop ax`）与 TBM/LWP 既有用例保持零变化。
- **矩阵**：`nasm_syntax_matrix.py` 新增 `tc212-*`，预期全 `same`。
- **审计**：模板 `bits 64` 默认 `cpu all`，31 条从候选转入两侧成功；预期 1187/91/599 → 1218/60/599（以 `--check` 实测为准）。
- **风险**：`vprot`/`vpsha`/`vpshl` 的 W 位被复用为源顺序选择，若反汇编按数据宽度理解 W 会选错形式；由 `render_kind0` 的 `f->w` 过滤守卫，测试覆盖两种 W。
- **风险**：三操作数族与 xref 的单键多形状（`- r r`）依赖「非访存位置字母被忽略」的既有实现，红阶段先用 `check_insn_tables.py` 验证不会被拒绝。

## 6. 复审触发条件

1. 若将来实现 NASM 两操作数简写的独立语法开关或关闭 NASM 方言，复审 D3 的适用范围。
2. 做 `/is4` 族（`vpcmov`/`vpmac*`/`vpperm`）时，复审 XOP 立即数高 4 位的分配与 `vprot` map 8 行的共存。
3. 若 AMD 手册或 iced-x86 更新后确认 `vpsha`/`vpshl` 存在立即数编码，按新证据另开卡补行。
4. 若新增带 XOP 的新型号（非 Family 15h），复审 `xop` 键的型号挂载。
