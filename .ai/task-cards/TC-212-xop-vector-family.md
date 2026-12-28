---
id: TC-212
title: P20 第三十三批：XOP 向量族（VFRCZ/VPHADD/VPHSUB/VPROT/VPSHA/VPSHL）
status: Done
level: L2
phase: P20
owner: funnyddq
created: 2026-12-01
completed: 2026-12-01
adr: ADR-0154
---

# TC-212 XOP 向量族

## 状态

Confirmed（2026-12-01 用户确认「按方案开工」；ADR-0154 已置 Accepted，可以写实现代码）

## 目标

1. 补 31 个助记符 / 47 个形式，全部挂新能力键 `xop`：
   - `vfrczps`/`vfrczpd`（`vx,vx/mvx`，`XOP.NP.M9:80/81`）、`vfrczss`/`vfrczsd`（`xmm,xmm/m32`、`xmm,xmm/m64`，`82/83`）。
   - `vphaddbw/bd/bq/wd/wq/dq`、`vphaddubw/ubd/ubq/uwd/uwq/udq`、`vphsubbw/wd/dq`（`xmm,xmm/m128`，map 9 `C1-C3/C6-C7/CB/D1-D3/D6-D7/DB/E1-E3`）。
   - `vprotb/w/d/q` 各 3 行：rmv（`NDS3`，W=0）、rvm（`NDS.W`）、imm8（`M8:C0-C3+ib`）。
   - `vpshab/w/d/q`、`vpshlb/w/d/q` 各 2 行：rmv（`NDS3`，W=0）与 rvm（`NDS.W`）；**无立即数形式**。
2. 新增能力键 `xop`（CPUID `8000_0001H:ECX[11]`），`[isa]` 83→84；`bulldozer`/`piledriver`/`steamroller`/`excavator` 追加。
3. 两操作数简写（`vprotb xmm0, xmm1` 等）由既有 ADR-0074 D3 规则自动生效，不改代码；字节与 NASM 一致。
4. 反汇编复用 ADR-0153 的 `kind=11` 设施；红阶段用 DecCase 证明当前解不出，绿阶段预期零代码改动。

不做 `/is4` 四操作数形式（`vpcmov`/`vpmac*`/`vpperm`）、TBM `bextr`、`vpcom*` 比较族、KeyLocker、AMX。

## 依据

- 规范条款：`docs/charter.md` §5（INV-01～INV-04、INV-08）
- 设计章节：`docs/design-insn-tables.md`（编码种类、生成器规格语法、操作数角色）
- ADR：ADR-0154（本批）、ADR-0153（kind=11 地基）、ADR-0074 D3（两操作数简写）、ADR-0065 D3（访存分类）、ADR-0044（能力键口径）
- 上游计划项：`docs/plan/roadmap.md` §12 P20

## 变更级别与理由

L2：新增 31 个语言可见助记符、一个新能力键与 4 个型号能力，改变生成物与反汇编接受面；按 `change-control.md` §1 须有 Accepted ADR。既有字节、CLI 契约与诊断码不变。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/cpus.dat`：`[isa]` 末尾追加 `xop`（`ortho`，父 `-`，`min_bits=32`）；四个 F15h 型号的 isa 列追加 `xop`。
   - `tools/insns.dat`：文件末尾 TBM/LWP 小节之后追加 47 行（同助记符连续，rmv 行在 rvm 行前，imm8 行最后）。
   - `tools/xref_access.dat`：两操作数族 19 条 `- r`，三操作数族 12 条 `- r r`。
   - `src/lang_cpu_tables.h`、`src/lang_insn_tables.h`：只跑生成器，不手改。
   - 反汇编：预期零改动；若红/绿阶段实测出现判别缺口，先回写本节方案再改 `src/lang_disasm.c`。
   - `tests/unit/test_lang_asm.c`：31 个助记符正例 + 边界与负例（见测试计划）。
   - `tests/unit/test_lang_disasm.c`：DecCase 与整段往返。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc212-*` 条目。
   - 文档：`docs/adr/README.md`、`docs/syntax-v0.1.md`、`docs/design-insn-tables.md`、`docs/plan/roadmap.md`、`docs/development-status.md`、`docs/development-log.md`、审计报告（重新生成）、本卡、交接记录。
2. **取向**
   - 编码路径完全复用 `kind=11`：`emit_xop_prefix()` + `emit_vex_modrm(..., xop=true)` + `emit_trailing_imm8()`；`vfrczps/pd` 的 L 由 `vx` 宽度推出。
   - 操作数角色：rmv 用 `NDS3`（第二操作数进 rm、第三进 vvvv）；rvm 用 `NDS` + `W`；imm8 用 role 0 + `+ib`（vvvv 保留）。
   - 门控：`xop` 键按 CPUID bit 11，挂在四个 F15h 型号；`cpu all` 由全位集自动覆盖。
   - 访存：全部只读；三操作数族用 `- r r` 同时覆盖 rmv/rvm 两种内存位置。
3. **兼容性与影响面**
   - 既有 `insns.dat` 行序、字节、助记符、能力键与诊断码不变；只在末尾追加。
   - `p/+` 与 `as` 之外无新语法；两操作数简写沿用既有规则，`{vex}` 不涉及 XOP。
   - `0x8F` 的 `pop r/m` 路径与 ADR-0153 的 TBM/LWP 判别零变化（map 8/9/10 已由 `parse_xop` 识别）。
   - 反汇编索引表容量不变（`BUCKET_MAPS` 已是 11）；本批只增加桶内形式条目。
   - 生成物：键 83→84、助记符 1594→1625、形式 3375→3422（以生成器实测为准）。
   - 审计计数预期：两侧成功 1187→1218、候选 91→60、未定 599 不变（以 `--check` 实测为准）。
4. **被否决的方案与理由**：见 ADR-0154 §4——vfrcz 写两行、给 vpsha/vpshl 补不存在的立即数、三操作数族单行、rvm 行提前、xref 写 `- r -`、复用 tbm/lwp 门控、混做 `/is4`。
5. **验证方式**
   - 期望字节来源：NASM 3.02 实测（ADR-0154 §2 表）；另用 iced-x86 1.22 反解核对 31 条代表字节。
   - 单测正例：`vfrczps xmm0, xmm1`/`ymm0, ymm1`/`[eax]`、`vfrczpd`、`vfrczss`（m32）、`vfrczsd`（m64）、12 条 `vphadd*`、3 条 `vphsub*`、`vprotb/w/d/q` 的 rmv/rvm/imm8 与两操作数简写、`vpshab/w/d/q` 与 `vpshlb/w/d/q` 的 rmv/rvm。
   - 负例：`vpshab xmm0, xmm1, 5`、`vprotb eax, ebx, ecx`、`vfrczps xmm0, xmm1, xmm2`、`cpu sse2` 下 `vfrczps xmm0, xmm1`（缺 `xop`）。
   - 反汇编：`8F E9 78 80 C1`、`8F E9 7C 81 C1`、`8F E9 78 C1 C1`、`8F E9 70 90 C0`、`8F E9 E8 90 08`、`8F E8 78 C0 C1 05`、`8F E9 60 98 C1` 的 DecCase 与往返；`8F C0` 与 TBM/LWP 既有 DecCase 零变化。
   - 矩阵：`tc212-*` 全 `same`。
   - 生成物：`gen_insn_tables.py` + `gen_cpu_tables.py` + `check_insn_tables.py`。
   - 审计：重新生成并 `--check` 逐字节一致。
   - 全量：Debug/Release 构建与 CTest；文档门禁。

## 允许改动的文件（白名单）

- `docs/adr/0154-xop-vector-family.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-212-xop-vector-family.md`
- `tools/cpus.dat`
- `tools/insns.dat`
- `tools/xref_access.dat`
- `src/lang_cpu_tables.h`（仅重新生成）
- `src/lang_insn_tables.h`（仅重新生成）
- `src/lang_asm.c`（仅当实测发现两操作数简写或编码缺口，改前回写方案）
- `src/lang_disasm.c`（仅当实测发现判别缺口，改前回写方案）
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/syntax-v0.1.md`
- `docs/design-insn-tables.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）
- `.ai/sessions/SESSION-20261201-17.md`

## 明确禁止

- 不得手改 `src/lang_insn_tables.h` 或 `src/lang_cpu_tables.h`；只能跑生成器。
- 不得给 `vpsha`/`vpshl` 补立即数行，也不得给 `vfrcz*` 加三操作数或 256 位标量行。
- 不得改动既有 TBM/LWP、VEX/EVEX/SSE 数据行、能力键或诊断码。
- 不得让 `{vex}` 接受 XOP 形式。
- 不得补 `/is4`、`vpcom*`、TBM `bextr`、KeyLocker、AMX。
- 不得更新 Golden 或放宽判据来绕过失败。

## 测试计划

### 红阶段（先失败）

- `test_lang_asm`：31 个助记符代表形 + 两操作数简写，预期 `AS121`；负例预期保持拒绝。
- `test_lang_disasm`：新增 DecCase 与往返预期解码失败。
- 矩阵：`tc212-*` 预期 tatum 侧拒绝或字节不符。

### 绿阶段

- 加 47 行数据、31 条 xref、`xop` 键与 4 个型号；重新生成两张表。
- 预期反汇编零代码改动；若需要改，先回写方案。
- `python tests/check_insn_tables.py` 通过。

### 验证

- 单测、矩阵、反汇编往返全绿；`pop` 与 TBM/LWP 既有用例零变化。
- 审计重新生成 + `--check`；记录实测计数。
- Debug/Release `--clean-first` 各 0 warning/0 error，CTest 全绿；文档门禁全绿。

## DoD

- [x] ADR-0154 Accepted、本卡 Confirmed
- [x] 红阶段失败证据留存（`test_lang_asm` 46/12114、`test_lang_disasm` 19/6713、矩阵 `tc212-*` 不符）
- [x] 47 行数据 + 31 条 xref + `xop` 键（`[isa]` 83 → 84）
- [x] 单测/矩阵/反汇编/审计全绿（12160 / 6866 / 1118 条 1094 `same` / 1218-60-599）
- [x] `pop` 与 TBM/LWP 路径回归零变化
- [x] 文档与数字同步（`development-status.md` 统一取数）
- [x] 交接记录已写；提交待单独授权

## 实际改动 / 偏离项

- 实际改动：`tools/insns.dat` +47 行、`tools/cpus.dat` +1 键与 4 个型号、`tools/xref_access.dat` +31 条、两张生成表重新生成、`tests/` 三处用例、文档与审计报告。
- 编码器与反汇编零代码改动（`src/lang_asm.c`、`src/lang_disasm.c` 未动）：两操作数简写由 ADR-0074 D3 自动生效，反汇编复用 ADR-0153 的 kind=11 设施。
- 偏离 1：`test_lang_disasm` 的 imm8 DecCase 期望文本按 tatum 既有渲染写作 `0x5`，只影响测试期望。
- 新键 83→84；助记符 1594→1625；形式 3375→3422；`insns.dat` 4086→4138 行；审计 1187/91/599→1218/60/599。
