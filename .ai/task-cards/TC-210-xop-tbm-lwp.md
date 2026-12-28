---
id: TC-210
title: P20 第三十二批：XOP 编码种类地基与 TBM/LWP 指令族
status: Done
level: L2
phase: P20
owner: funnyddq
created: 2026-12-01
completed: 2026-12-01
adr: ADR-0153
---

# TC-210 XOP 编码种类地基与 TBM/LWP 指令族

## 状态

Confirmed（2026-12-01 用户确认「按方案开工」；ADR-0153 已置 Accepted，可以写实现代码）

## 目标

1. 新增编码种类 `kind=11`（XOP，`0x8F` + map 8/9/10），打通生成器、编码器、反汇编器三处。
2. 补 11 个助记符 / 22 个形式：
   - TBM 9 个：`blcfill`、`blci`、`blcic`、`blcmsk`、`blcs`、`blsfill`、`blsic`、`t1mskc`、`tzmsk`，各 `r32,r32/m32` 与 `r64,r64/m64` 两行，`XOP.NDD[.W].NP.M9:<opc>/<reg>`，能力键 `tbm`。
   - LWP 2 个：`llwpcb`（`/0`）、`slwpcb`（`/1`），各 `r32` 与 `r64` 两行，`XOP[.W].NP.M9:12/<reg>`，能力键 `lwp`。
3. 新增能力键 `tbm`、`lwp`；型号 `bulldozer`/`piledriver`/`steamroller`/`excavator` 追加这两个键。
4. 反汇编：识别 `8F` 的 XOP 形态并渲染；`pop r/m` 路径字节与文本零变化。
5. `xref_access.dat` 追加 9 条 `- r`（TBM 源可访存；LWP 纯寄存器不登记）。

不做 XOP 向量族（`vfrcz*`/`vphadd*`/`vphsub*`/`vprot*`/`vpsha*`/`vpshl*`）、TBM `bextr`、`/is4` 四操作数形式；不做 KeyLocker/AMX。

## 依据

- 规范条款：`docs/charter.md` §5（INV-01～INV-04、INV-08）
- 设计章节：`docs/design-insn-tables.md`（三层边界、编码种类、生成器规格语法）
- ADR：ADR-0153（本批）、ADR-0043（新 kind 先例）、ADR-0053、ADR-0054、ADR-0065 D3、ADR-0125、ADR-0143（`{vex}` 语义边界）
- 上游计划项：`docs/plan/roadmap.md` §12 P20

## 变更级别与理由

L2：新增语言可见助记符、两种能力键与一个编码种类，改变生成物与反汇编行为；按 `change-control.md` §1 须有 Accepted ADR。既有字节、CLI 契约与诊断码不变。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/gen_insn_tables.py`：`MAP` 增加 `M8=8`/`M9=9`/`M10=10`；新增 `ENC_XOP_RE` 与解析分支（`kind = 11`，flags 仅允许 `NDS/NDD/NDS3/W/L0/L1`，`/r` 与 `/N` 两种 rm 记号）；生成头文件的 kind 注释补 11。
   - `tools/cpus.dat`：`[isa]` 末尾追加 `tbm`、`lwp`（`ortho`，`-` 父级，`min_bits=32`）；四个 F15h 型号追加 `tbm,lwp`。
   - `tools/insns.dat`：文件末尾新小节追加 22 行（同助记符两行相邻）。
   - `tools/xref_access.dat`：追加 9 条 `- r`。
   - `src/lang_insn_tables.h`、`src/lang_cpu_tables.h`：只跑生成器，不手改。
   - `src/lang_asm.c`：新增 `emit_xop_prefix()`；`emit_vex_modrm()` 增加 `xop` 参数（唯一调用点在 `emit_insn_form` 尾部）；`emit_insn_form` 的 kind 分派让 `kind == 11` 走同一路径并传 `xop = true`；无操作数分支同步支持 11（本批无数据行，仅为一致性）。
   - `src/lang_disasm.c`：`Ctx` 增加 `xop` 标志；新增 `parse_xop()`；`lang_disasm_one` 在 `0x8F` 后尝试 XOP（第二字节低 5 位 8/9/10），失败回退 `pop`；`kind_class(11) = 1`；`render_form` 的 `case 11` 复用 `render_kind0`；第二趟「66 当宽度」跳过 `kind == 11`；`BUCKET_MAPS` 7 → 11。
   - `tests/check_insn_tables.py`：`_ENC_FIRST` 增加 `XOP`（否则数据行被误判成操作数字段）。
   - `tests/unit/test_lang_asm.c`：TBM/LWP 正例与负例（见测试计划）。
   - `tests/unit/test_lang_disasm.c`：DecCase 与整段往返。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc210-*` 条目。
   - 文档：ADR-0153 与 `docs/adr/README.md`、`docs/syntax-v0.1.md`、`docs/design-insn-tables.md`、`docs/plan/roadmap.md`、`docs/development-status.md`、`docs/development-log.md`、审计报告（重新生成）、本卡、交接记录。
2. **取向**
   - 前缀：XOP 三字节前缀复用 VEX 的字段语义（R/X/B 取反、W、vvvv 取反、L、pp），只把 `C4`/`C5` 换成 `8F` 且 map 固定写 8/9/10；不新增 `InsnForm` 字段。
   - 匹配：XOP 形式按现有 `(class, map, opc)` 桶查找；`kind=11` 归 VEX 类，map 9/10 不与 VEX 的 1/2/3 冲突。
   - 反汇编：`8F` 的低 5 位判别写在 `parse_xop()` 内，先读后判、失败回退；渲染完全复用 `render_kind0()`。
   - 门控：`tbm`/`lwp` 两个键按 CPUID 位独立，不建 `xop` 键（前缀不是 ISA 名）。
3. **兼容性与影响面**
   - 既有 `insns.dat` 行序、字节、助记符、能力键与诊断码不变；只在末尾追加。
   - `pop r/m` 的编码与反汇编：`8F` + `/0` + mod≠3 或 mod=3 的 rm 0～7 低 5 位恒 0～7，不进 XOP 分支；用既有 pop 用例守住。
   - 反汇编索引表从 4×7×256 扩到 4×11×256 个槽（约 +16 KB），不影响产物字节。
   - 审计计数预期变化：两侧成功 1176 → 1187、候选 102 → 91、未定 599 不变（以 `--check` 实测为准）。
   - 新键会让 `[isa]` 81 → 83；`cpu all` 与既有预设行为不变（除四个新增型号能力）。
4. **被否决的方案与理由**：见 ADR-0153 §4——复用 kind 0 + 标志（`{vex}` 误判）、用 SSE 承载、单一 `xop` 键、空门控、混入向量族/`bextr`、加 16 位形式、禁止 `bits 16`。
5. **验证方式**
   - 期望字节来源：NASM 3.02 实测（ADR-0153 §2 表）；TBM 与 LWP 另用 iced-x86 1.22 反解核对。
   - 单测：每个助记符至少一个正例；TBM 覆盖 `eax`/`rax`/内存/`r8` 扩展/`bits 16` 与 `bits 32` 代表形；LWP 覆盖 `eax`/`rax`/`r8d`。负例：`blcfill ax, bx`、`blcfill eax, ah`、`llwpcb [eax]`、`cpu sse2`（缺 `tbm`）、`cpu sse2`（缺 `lwp`）。`bits 32` 的 `r64` 不作断言（共享匹配层既有缺口，见偏离项）。
   - 反汇编：`8F E9 78 01 CB`、`8F E9 F8 01 CB`、`8F E9 78 01 0B`、`8F C9 78 01 C8`、`8F E9 38 01 C8`、`8F E9 78 12 C0`、`8F E9 F8 12 C8`、`8F C9 78 12 C0` 的 DecCase 与往返；`8F C0`（`pop ax`）保持原文本。
   - 矩阵：`tc210-*` 全 `same`。
   - 生成物：`gen_insn_tables.py` + `gen_cpu_tables.py` + `check_insn_tables.py`。
   - 审计：重新生成并 `--check` 逐字节一致。
   - 全量：Debug/Release 构建与 CTest；文档门禁。

## 允许改动的文件（白名单）

- `docs/adr/0153-xop-encoding-and-tbm-lwp.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-210-xop-tbm-lwp.md`
- `tools/gen_insn_tables.py`
- `tools/cpus.dat`
- `tools/insns.dat`
- `tools/xref_access.dat`
- `src/lang_insn_tables.h`（仅重新生成）
- `src/lang_cpu_tables.h`（仅重新生成）
- `src/lang_asm.c`
- `src/lang_disasm.c`
- `tests/check_insn_tables.py`
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/syntax-v0.1.md`
- `docs/design-insn-tables.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）
- `.ai/sessions/SESSION-20261201-15.md`

## 明确禁止

- 不得手改 `src/lang_insn_tables.h` 或 `src/lang_cpu_tables.h`；只能跑生成器。
- 不得复用 `kind=0` 承载 XOP，也不得让 `{vex}` 强制前缀接受 XOP 形式。
- 不得新增 `xop` 能力键（本批只建 `tbm`/`lwp`）。
- 不得改动既有 `pop` 行、既有 VEX/EVEX 行、既有能力键或诊断码。
- 不得补 XOP 向量族、TBM `bextr`、`/is4` 四操作数形式、KeyLocker、AMX。
- 不得为 TBM 增加 `r16/m16` 形式（NASM 拒绝）。
- 不得更新 Golden 或放宽判据来绕过失败。

## 测试计划

### 红阶段（先失败）

- `test_lang_asm`：22 个代表形 + 边界正例，预期 `AS121`；负例预期不变（拒绝）。
- `test_lang_disasm`：DecCase 与往返预期解码失败。
- 矩阵：`tc210-*` 预期 tatum 侧拒绝。

### 绿阶段

- 加数据行、xref、能力键与型号；重新生成两张表。
- 实现生成器、编码器、反汇编器改动。
- `python tests/check_insn_tables.py` 通过。

### 验证

- 单测、矩阵、反汇编往返全绿；`pop` 既有用例零变化。
- 审计重新生成 + `--check`；记录实测计数。
- Debug/Release `--clean-first` 各 0 warning/0 error，CTest 全绿；文档门禁全绿。

## DoD

- [x] ADR-0153 Accepted、本卡 Confirmed（2026-12-01 用户确认「按方案开工」）
- [x] 红阶段失败证据留存（`test_lang_asm` 23 条、`test_lang_disasm` 23 条、矩阵 `tc210-*` 21 条不符）
- [x] 22 行数据 + 9 条 xref + 2 个键（`[isa]` 81 → 83）
- [x] 单测/矩阵/反汇编/审计全绿
- [x] `pop` 路径回归零变化（`8F 00`/`66 8F 00` 文本不变）
- [x] 文档与数字同步（`development-status.md` 统一取数）
- [x] 交接记录已写；提交待单独授权

## 实际改动 / 偏离项

- 实际改动与方案一致：`kind=11`、22 行数据、`tbm`/`lwp` 两键、`emit_xop_prefix()`、`parse_xop()`、`BUCKET_MAPS` 7→11、`kind_class(11)=1`、`render_kind0` 复用、第二趟跳过 11、`_ENC_FIRST` 加 `XOP`。
- 偏离 1（已回写方案）：TBM 的操作数类型是 `r32,r32/m32`（目的恒为寄存器），初稿误写成 `r32/m32`；ADR §2/§3 与本卡目标已修正。生成器的 `NDD` 校验要求目的为纯寄存器类型，按现写法一次通过。
- 偏离 2（事实订正）：初稿称 iced-x86 1.22 不认 LWP，实测能解出 `llwpcb`/`slwpcb` 全部样本；ADR §2/§5 已改为三方一致，复审触发条件删除该条。
- 已收口（TC-211 / BUG-043）：VEX/XOP 共用的匹配层原先不按模式拒绝 `r64`——`bits 32` 的 `blcfill rax, rbx`（以及既有 `andn rax, rbx, rcx`）会被接受并编出 REX.W 形式，NASM 拒绝。该缺口由 TC-211 在 `dispatch_insn` 的统一入口补 `AS185` 门控修复（仅 `kind=0/6/11`），并补 `bits 32` 负例。
- 实测计数：`test_lang_asm` 12032、`test_lang_disasm` 6676、矩阵 1091（1067 `same`）、审计 1187 / 91 / 599、Debug/Release 各 284/284。
