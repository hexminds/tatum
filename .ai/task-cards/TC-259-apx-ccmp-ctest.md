---
card_id: TC-259
title: APX 条件比较/测试 ccmp/ctest（map4 SCC）
level: L2
status: Done
owner: funnyddq
created: 2026-12-02
confirmed: 2026-12-02
related_adr: [ADR-0196, ADR-0170, ADR-0172, ADR-0174, ADR-0175, ADR-0176, ADR-0054]
related_task: [P21 APX]
related_inv: [INV-01, INV-02, INV-03, INV-04, INV-08]
---

# TC-259 APX 条件比较/测试 `ccmp`/`ctest`（map4 SCC）

## 状态

Proposed（2026-12-02 用户要求「继续开发」并选定 APX 条件族；等用户确认
本卡与 ADR-0196 后开工）。

**2026-12-02 更新**：用户已确认按本方案实现，并授权本批独立提交。
**2026-12-02 完成**：实现、测试与文档同步完成，见末节「实际改动 / 偏离项」。

## 目标

为 APX 的 `ccmp<cc>`（条件比较）与 `ctest<cc>`（条件测试）补齐
8/16/32/64 位 GPR 形式，覆盖：

- `ccmp rm,reg`（`38`/`39`）、`ccmp reg,rm`（`3A`/`3B`）；
- `ccmp rm,sbyte`（`83 /7 ib,s`，16/32/64）；
- `ccmp rm,imm`（`80 /7 ib`、`81 /7 iz`）；
- `ctest rm,reg`（`84`/`85`）、`ctest rm,imm`（`F6 /0 ib`、`F7 /0 iz`）；
- `{dfv=...}` 与常量 spec4 两种 DFV 写法；
- 反汇编识别 SCC 布局并输出可重编文本。

属新增指令族与语言可见语法 → L2，需要 `Accepted` 的 ADR-0196。

## 依据

- XED `apx-evex-enc.txt:66-69`、`apx-evex-dec.txt:46-70`：
  byte3 = `0b000 d ssss`（d=ND，ssss=SCC），DFV 在 P1 的
  VEXDEST3/210（位序 OF,SF,ZF,CF）。
- XED `apx-f-isa.xed.txt` 的 `CCMPB`/`CTESTNZ` 模式串为 `MAP4`。
- NASM 3.02 `x86/insns.dat:963-970`、`x86/insns.pl` 的 scc 表、
  `travis/test/apx-ccmpscc.asm` 的期望字节。
- 既有 crosscheck `intelxed-crosscheck-2026-12.md` §3.1 第 5 条把
  CCMP/CTEST 误记为 map7；实测 XED/NASM 均为 map4，本卡一并更正。

实测字节（`bits 64`，NASM 3.02 `-f bin`）：

| 源码 | 字节 |
| --- | --- |
| `ccmpnz {dfv=} rax, rbx` | `62 F4 84 05 39 D8` |
| `ccmpnz {dfv=cf} rax, rbx` | `62 F4 8C 05 39 D8` |
| `ccmpnz {dfv=of,sf,cf,zf} rax, rbx` | `62 F4 FC 05 39 D8` |
| `ccmpe {dfv=zf} [rbx], rax` | `62 F4 94 04 39 03` |
| `ccmpb {dfv=} byte [rbx], al` | `62 F4 04 02 38 03` |
| `ccmpg {dfv=} r16, r31` | `62 6C 84 0F 39 F8` |
| `ccmpg {dfv=} r16, [r31]` | `62 CC 84 0F 3B 07` |
| `ccmpg {dfv=} word [rbx], 0x1234` | `62 F4 05 0F 81 3B 34 12` |
| `ccmpg {dfv=} dword [rbx], 0x7f` | `62 F4 04 0F 83 3B 7F` |
| `ccmpl {dfv=of,cf} rax, 0x1234` | `62 F4 CC 0C 81 F8 34 12 00 00` |
| `ctestnz {dfv=} rax, rbx` | `62 F4 84 05 85 D8` |
| `ctestnz {dfv=cf} [rbx], al` | `62 F4 0C 05 84 03` |
| `ctestz {dfv=} rax, 0x1234` | `62 F4 84 04 F7 C0 34 12 00 00` |
| `ctestl {dfv=} byte [rbx], 0x7f` | `62 F4 04 0C F6 03 7F` |
| `ctestl {dfv=} word [rbx], 0x1234` | `62 F4 05 0C F7 03 34 12` |

## 变更级别与理由

L2：新增助记符、表面语法（`{dfv=...}`）与编码族，改变语言可见行为；
需 ADR-0196。编码字节与既有形式不变。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `tools/insns.dat`：新增 `ccmp` 15 行、`ctest` 8 行，全部
  `EVEX.SCC.LIG.NM.NOOPT.<pp>.M4:...`，特征 `apx`。
- `tools/gen_insn_tables.py`：
  - 新增 `SCC` 编码标志校验（只允许 map4，与 `NFOK`、NDS/NDD 互斥）；
  - 新增 `InsnForm.scc` 字段与生成初始化；
  - 新增 `gprm16/gprm32/gprm64` 类型词（寄存器或内存、共享宽度）。
- `src/lang_insn_tables.h/.c`：由生成器重生成，不手改。
- `src/lang_asm.c`：
  - `Asm` 增加 `enc_scc`（-1=无）、`enc_dfv`、`enc_dfv_set`、
    `enc_mn`；每句开头清零；
  - 新增 `ccmp_alias_parse()`：29 个助记符（含裸名）→ 基础助记符 +
    SCC 值；接入 `lang_is_mnemonic()` 与 `dispatch_insn()` 的别名分支；
  - `split_operands()` 花括号深度；`parse_operands()` 摘取
    `{dfv=...}`（允许无逗号）并保留首个操作数剩余部分；
  - 常量 spec4 摘取与 0..15 校验；缺 DFV / 非首位置 / 非 SCC 助记符
    的诊断；
  - `emit_evex_modrm()` 增加 `scc/dfv` 参数，按 SCC 布局发前缀；
  - `enc_insn_db()` 的 `f->scc` 过滤与 `enc_mn` 诊断名。
- `src/lang_disasm.c`：
  - `Ctx` 增加 `dfv/scc/scc_ok`；`parse_evex()` 记录；
  - `render_kind6()` 增加 SCC 分支、16 项规范后缀表、DFV 文本；
  - `/1` 立即数不识别（保持 `db`）。
- `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`：
  正例、负例、往返。
- `tests/compare_nasm/nasm_syntax_matrix.py`、`tests/compare_nasm/iced_check.py`：
  新增 `tc259-*` 用例与 EXPECT 标签。
- `tests/golden/cases/apx_ccmp.tasm`、`tests/golden/expected/apx_ccmp.{hex,lst}`、
  `tests/golden/CMakeLists.txt`、`tests/test-cases.cmake`、
  `docs/test-cases.md`（生成）。
- 文档：ADR-0196、`docs/adr/README.md`、`docs/design-insn-tables.md`、
  `docs/design-disassembler.md`、`docs/syntax-v0.1.md`、
  `docs/comparison/intelxed-crosscheck-2026-12.md`、
  `docs/07-traceability.md`、`docs/development-status.md`、
  `docs/development-log.md`、`docs/diagnostics.md`（生成）、本卡、
  `.ai/sessions/`。

### 2. 取向

- **数据驱动**：编码 opcode/pp/ext 在 `insns.dat`；条件后缀只在
  助记符别名表里映射为 SCC 值；不改 `InsnForm` 之外的匹配模型。
- **2 操作数模型**：DFV 是编码字段，解析后从操作数表摘出；数据行
  与形式匹配保持 `rm,reg` / `reg,rm` / `rm,imm`。这样 `/r`、`/s`、
  `/N` 的 ModRM 角色不变。
- **前缀**：SCC 分支只替换 P1/P2 三个字节；P0、opcode、ModRM、
  尾随立即数复用现有路径。P1 = `W|04|(dfv<<3)|pp`，
  P2 = `scc & 0x0F`。
- **反汇编**：按 `f->scc` 识别，后缀由 byte3 的 4 位 SCC 反查；
  规范名 `o,no,c,nc,z,nz,na,a,s,ns,t,f,l,nl,ng,g`；DFV 按
  `cf,zf,sf,of` 输出，0 写 `{dfv=}`。
- **兼容取舍**：`{dfv=pf}` 拒绝（NASM 错映射到 CF）；`ctest` `/1`
  不解码；常量 spec4 支持，宏/符号表达式按常量表达式求值。
- **文档更正**：crosscheck 的 map7 说法改为 map4，并注明 map7 仍是
  MSR 立即数族的留白。

### 3. 兼容性与影响面

- 不变：既有助记符、编码字节、Golden、CLI、诊断码语义（只新增）；
- 变化：生成表新增字段/类型词；`--disasm` 对 SCC 字节输出新文本；
  `tatum-dbg` 反汇编、`--dump-tokens`/`-l` 若含新语法会新增文本；
- 新增诊断 AS271/AS272/AS273，需生成并同步 `docs/diagnostics.md`；
- 数据表 +23 行，生成物与检查脚本需重跑；
- `ctest` `/1` 字节保持未知，登记在 `design-disassembler.md`。

### 4. 被否决的方案与理由

- **按 16 个条件展开数据行**：368（含别名 644）行，条件只是拼写；
  别名表更小且与 `jcc`/`cmp` 一致。
- **按 crosscheck 旧记录做 map7**：XED/NASM 均为 map4；map7 是
  MSR 立即数族，按错映射会产出非法字节。
- **DFV 作为第 3 个普通操作数**：需要新增「非尾随 4 位立即数」
  操作数种类并打乱 `/r`/`/s` 角色；收益只是少一层摘取。
- **DFV 省略默认 0**：NASM 要求 spec4；默认标志值不应隐式。
- **只用 `m*,gpr*` 或 `r*,gpr*`**：`ccmp reg,reg` 的 NASM 字节是
  `38`（rm=第一个），必须让 rm 可收寄存器；拆两行会增加歧义。
- **手写编码器**：违反 INV-03。
- **本批并入 `cfcmovcc`/APX `cmovcc`/APX `setcc`**：编码族不同，
  改动面过大，分批复审。

### 5. 验证方式

- 单测（期望字节来自上表 / NASM 3.02 / XED）：
  - 正例：4 宽度 × 全部 23 种形状的代表；DFV 0/1/2/15；
    `t/f` 与裸名；别名（`b/c/nae`、`z/e`、`nz/ne` 等）；EGPR
    （r16/r31、`[r31]`）；常量 spec4。
  - 负例：缺 DFV、DFV 非首位、`{dfv=pf}`、`ccmp` 带 `{nf}`/`{k}`/
    `{z}`/`{1toN}`、`add` 带 `{dfv=}`、`bits 32`、`ccmpp`、
    操作数宽度不匹配、`ctest` 三操作数。
  - 反汇编：全部形状的解码文本 + 重编逐字节相同；`{dfv=}` 与
    非零 DFV 文本；SCC 全 16 值；`/1` 与截断字节保持 `db`。
- 矩阵：`nasm_diff_8086`/`nasm_syntax_matrix.py` 新增 `tc259-*`；
  `iced_check_8086` 新增对应标签；全量不符 0。
- 生成与门禁：`python tools/gen_insn_tables.py` + `--check`、
  `check_insn_tables.py`、`gen_test_docs.py --check`、
  `gen_diag_codes.py --check`、`check_docs.py`、`doc_version.py --check`、
  `git diff --check`。
- 构建测试：Debug/Release 全量 CTest 通过，无新增 warning。

## 允许改动的文件（白名单）

- `tools/insns.dat`、`tools/gen_insn_tables.py`
- `src/lang_insn_tables.h`、`src/lang_insn_tables.c`（重生成）
- `src/lang_asm.c`、`src/lang_disasm.c`
- `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`、`tests/compare_nasm/iced_check.py`
- `tests/golden/cases/apx_ccmp.tasm`、`tests/golden/expected/apx_ccmp.hex`、
  `tests/golden/expected/apx_ccmp.lst`、`tests/golden/CMakeLists.txt`
- `tests/test-cases.cmake`、`docs/test-cases.md`（生成）
- `docs/adr/0196-apx-ccmp-ctest-map4-scc.md`、`docs/adr/README.md`
- `docs/design-insn-tables.md`、`docs/design-disassembler.md`
- `docs/syntax-v0.1.md`、`docs/comparison/intelxed-crosscheck-2026-12.md`
- `docs/07-traceability.md`、`docs/development-status.md`、
  `docs/development-log.md`、`docs/diagnostics.md`（生成）
- `docs/keywords.md`（若助记符清单由该文档维护）
- `.ai/task-cards/TC-259-*.md`、`.ai/sessions/`

## 明确禁止

- 不得手改生成物；必须重新生成并跑 `--check`。
- 不得改既有形式的编码字节、行序或 Golden。
- 不得实现 map7 的 CCMP/CTEST（事实错误）。
- 不得为过测试放宽/删除用例、标 `gap` 掩盖本可实现的差异。
- 不得把 `{dfv=pf}` 的 NASM 错映射当标准。
- 不得自行提交；等用户授权。
- 通用禁止项见 `AGENTS.md` §8。

## 验收

- [x] 23 种形式汇编字节与 NASM 3.02 逐字节相同
- [x] `{dfv=...}` 与常量 spec4 两种写法等价
- [x] 别名、裸名、t/f 映射正确；非法后缀被拒绝
- [x] SCC 字节反汇编文本可重编回相同字节
- [x] `ctest` `/1`、截断字节保持 `db`/已知边界并有文档
- [x] crosscheck 的 map7 误记已更正
- [x] 生成物、诊断、测试用例文档同步；门禁全绿
- [x] Debug/Release 全量 CTest 通过，无新增 warning
- [ ] 受控文档各只升一轮；提交信息含 `TC-259`（等授权）

## 实际改动 / 偏离项（完成后填写）

- 已按方案实现：`insns.dat` +23 行、生成器 `SCC`/`InsnForm.scc`/
  `gprm16/32/64`、编码器 DFV 摘取与 SCC 前缀、反汇编 SCC 分支；
  crosscheck 的 map7 误记更正为 map4。
- 诊断实际新增 **4 条**（AS271–AS274），比方案多一条 AS274
  （默认标志值越界）；已生成 `docs/diagnostics.md`。
- 偏离 1：`ccmpg {dfv=} r16, [r31]` 未纳入测试。既有 APX EVEX 对
  EGPR 内存基址/变址一律报 `AS264`，本批不扩展；EGPR 寄存器形式
  （`r16`/`r31`）已覆盖，限制登记在 `syntax-v0.1.md` 与本卡。
- 偏离 2：`tests/compare_nasm/iced_check.py` 未改。该脚本只跑 8086
  传统映射并复用 `nasm_diff` 的 CASES；本机 iced-x86 不解码 APX SCC
  字节，无法作为判据。本批以 `nasm_syntax_matrix.py` 与 NASM 3.02
  逐字节对拍为主，解码往返由 `test_lang_disasm` 覆盖。
- 偏离 3：`docs/07-traceability.md` 未改。`03-requirements.md` 没有
  APX 专项 FR，既有 APX 批次（TC-230…TC-258）也均未新增 FR；
  不新造需求 ID，避免追踪表与需求表脱节。
- 测试结果：`test_lang_asm` 14060→**14202**；`test_lang_disasm`
  10771→**11073**；矩阵 1806→**1835**（29 条 `tc259-*`，18 条
  `same`、1 条 `gap:AS271`、10 条 `nasm_err`，不符 0）；新增 Golden
  `golden_apx_ccmp`/`golden_apx_ccmp_listing`；Debug/Release 全量
  CTest 各 **286/286**。
