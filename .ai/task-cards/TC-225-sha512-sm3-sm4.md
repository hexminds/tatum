---
card_id: TC-225
title: P20 第四十二批：SHA512 / SM3 / SM4 指令族
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-01
related_adr: [ADR-0165]
related_task: [P20 §12]
related_inv: [INV-01, INV-03, INV-04]
---

# TC-225 SHA512 / SM3 / SM4 指令族

## 状态

Confirmed（2026-12-01 用户经选项卡片选定「SHA512/SM3/SM4 指令族」；
ADR-0165 已置 Accepted，可以写实现代码）

## 目标

补 8 个真实 ISA 缺口（P20 审计中 1 条候选、7 条未定）：

1. Intel SHA512：`vsha512msg1`/`vsha512msg2`/`vsha512rnds2`（VEX.256，
   混合操作数宽度）；
2. Intel SM3：`vsm3msg1`/`vsm3msg2`/`vsm3rnds2`（VEX.128）；
3. Intel SM4：`vsm4key4`/`vsm4rnds4`（VEX.128/VEX.256，第三操作数可访存）。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01、INV-03、INV-04）
- 设计章节：`docs/design-insn-tables.md`（VEX、`NDS`、固定宽度类型词）、
  `docs/syntax-v0.1.md` §9（指令覆盖）
- ADR：ADR-0165（本批，**须 Accepted**）；ADR-0115（审计）、ADR-0002（行序首匹配）、
  ADR-0065 D3（访存分类）
- 上游计划项：`docs/plan/roadmap.md` §12 P20
- 取证：NASM 3.02 `-f bin` 实测 16 条；SDM Vol.2 编码表；NASM 的两处宽松
  行为（`vsm4key4 zmm`、`vsm3rnds2` 立即数截断）记录在 ADR-0165 §2

## 变更级别与理由

L2：新增 8 个助记符的语言可见行为与 3 个能力键。既有字节、公共 API、CLI
契约、诊断格式与生成物契约不变。按 `change-control.md` §1 必须有 Accepted
的 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：末尾追加 8 行（SHA512 用 `ymm,xmm`/`ymm,ymm`/
     `ymm,ymm,xmm`；SM3 用 `xmm,xmm,xmm`；SM4 用 `vx,vx,vx/mvx`）。
   - `tools/cpus.dat`：`[isa]` 末尾追加 `sha512`/`sm3`/`sm4` 三键
     （父级 `avx`、`ext`、`min_bits 64`），不挂型号。
   - `tools/xref_access.dat`：追加 `vsm4key4 - r r`、`vsm4rnds4 - r r`。
   - `src/lang_insn_tables.h`、`src/lang_cpu_tables.h`：只跑生成器。
   - `tests/unit/test_lang_asm.c`：16 条正例 + 负例（内存源、宽度、zmm、
     imm8 值域、能力键）。
   - `tests/unit/test_lang_disasm.c`：新形态 DecCase 与整段往返。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc225-*`。
   - 文档：本 ADR、ADR 索引、`syntax-v0.1.md`、`design-insn-tables.md`、
     `plan/roadmap.md`、`development-status.md`、`development-log.md`、
     审计报告、本卡、交接。
2. **取向**
   - 全部复用既有 VEX、`NDS` 与固定宽度类型词路径，不新增编码种类、角色、
     类型词或诊断码。
   - SHA512 混合宽度靠固定 `ymm`/`xmm`；SM3 固定 `xmm`；SM4 用 `vx` 共享
     宽度覆盖 xmm/ymm 与内存。
   - 三键只追加到 `[isa]` 末尾，位序不影响既有掩码。
3. **兼容性与影响面**
   - 纯增量：既有助记符、字节、诊断码与 CLI 契约不变。
   - 生成物：形式 3503→**3511**、助记符 1692→**1700**、能力键 97→**100**；
     类型词 91 不变；`insns.dat` 4260→**4272** 行。
   - 审计：候选 44→**43**、两侧成功 1234→**1235**、未定 599 不变。
4. **被否决的方案与理由**：见 ADR-0165 §4——新增混合宽度类型词、把 SHA512
   写成 `vx` 族、把 SM3 写成 `vx`、给 SHA512/SM3 开内存源、SM4 拆两行、
   跟随 NASM 的 zmm 与立即数截断、把三键挂到无证据型号。
5. **验证方式**
   - 期望字节来源：ADR-0165 §2（NASM 3.02 实测 + SDM）。
   - 正例：16 条（含 xmm/ymm、内存源、`disp8`、高位寄存器、imm8 边界）。
   - 负例：`vsha512msg1 ymm0, [rax]`、`vsm3msg1 xmm0, xmm1, [rax]`、
     `vsm3msg1 ymm0, ymm1, ymm2`、`vsha512msg2 xmm0, xmm1`、
     `vsm4key4 zmm0, zmm1, zmm2`、`vsm3rnds2 xmm0, xmm1, xmm2, 0x100`、
     `cpu avx2` 缺键。
   - 反汇编：每个新形态至少一条 DecCase 与整段往返。
   - 矩阵：`tc225-*` 全 `same`。
   - 生成物：`gen_insn_tables.py` + `gen_cpu_tables.py` +
     `tests/check_insn_tables.py`。
   - 审计：重新生成 + `--check`，记录实测计数。
   - 全量：Debug/Release `--clean-first` 构建与 CTest；文档门禁。

## 允许改动的文件（白名单）

- `docs/adr/0165-sha512-sm3-sm4.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-225-sha512-sm3-sm4.md`
- `tools/cpus.dat`
- `tools/insns.dat`
- `tools/xref_access.dat`
- `src/lang_insn_tables.h`（仅重新生成）
- `src/lang_cpu_tables.h`（仅重新生成）
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/syntax-v0.1.md`
- `docs/design-insn-tables.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）
- `.ai/nasm-bugs.md`（BUG-047：NASM 的 SM4 zmm 与 SM3 立即数截断）
- `.ai/sessions/`（本批交接记录）

## 明确禁止

- 不得手改 `src/lang_insn_tables.h` 或 `src/lang_cpu_tables.h`；只能跑生成器。
- 不得改动既有 VEX 行的字节、行序优先级或诊断码。
- 不得给 SHA512/SM3 开内存源，或接受 SM3 的 ymm 形态。
- 不得跟随 NASM 接受 `vsm4key4 zmm` 或截断 imm8。
- 不得把三键挂到任何 CPU 型号。
- 不得更新 Golden、放宽判据、删用例或跳过测试来绕过失败。

## 测试计划

### 红阶段（先失败）

- 现二进制：8 个助记符全部报 `AS121: unsupported instruction`。
- 矩阵 `tc225-*` 在 tatum 侧失败。

### 绿阶段

- 改数据 8 行 + 3 键 + 2 条 xref，重新生成两个头文件，
  `python tests/check_insn_tables.py` 通过；补单测/DecCase/矩阵。

### 验证

- 单测：`test_lang_asm`、`test_lang_disasm` 全绿；记录新增用例数。
- 矩阵：`tc225-*` 全 `same`；全量矩阵无新增不符。
- 审计：重新生成报告并 `--check`，记录候选/成功数实测值。
- 全量：Debug/Release `--clean-first` 构建 + CTest；文档门禁
  （`check_docs.py`、`gen_test_docs.py --check`、`doc_version.py --check`）。

## DoD

- [x] ADR-0165 置 Accepted；本卡置 Confirmed 后再写实现。
- [x] 8 行数据、3 个能力键与 2 条 xref 落地，生成器 `--check` 通过。
- [x] 红阶段失败证据与绿阶段全量结果记录在交接。
- [x] 单测、矩阵、审计、双配置 CTest、文档门禁全部通过。
- [x] 关键数字按实测刷新；交接记录写卡号 TC-225。

## 需要同步的文档

- [x] `docs/adr/0165-sha512-sm3-sm4.md`（0.1，Accepted）
- [x] `docs/adr/README.md`（1.90→1.91）
- [x] `docs/syntax-v0.1.md`（1.48→1.49：ISA 键清单与指令覆盖）
- [x] `docs/design-insn-tables.md`（0.93→0.94：本批数据形态记录）
- [x] `docs/plan/roadmap.md`（0.150→0.151）
- [x] `docs/development-status.md`（2.124→2.125）
- [x] `docs/development-log.md`（0.306→0.307）
- [x] `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（0.3→0.4，重新生成）

## 实际改动 / 偏离项（完成后填写）

### 实际改动

- `tools/insns.dat`：末尾追加 8 行（SHA512 固定 `ymm`/`xmm`、SM3 固定 `xmm`、
  SM4 `vx,vx,vx/mvx`）；`insns.dat` 4260→**4272** 行（含 4 行注释）。
- `tools/cpus.dat`：`[isa]` 末尾追加 `sha512`/`sm3`/`sm4`（父级 `avx`、`ext`、
  `min_bits 64`），不挂型号；能力键 97→**100**。
- `tools/xref_access.dat`：追加 `vsm4key4 - r r`、`vsm4rnds4 - r r`。
- `src/lang_insn_tables.h`、`src/lang_cpu_tables.h`：仅重新生成；助记符
  1692→**1700**、形式 3503→**3511**、类型词 91 不变。
- 测试：`test_lang_asm` 12610→**12674**（16 条正例 + 1 条能力键正例 + 15 条
  负例），`test_lang_disasm` 7583→**7679**（16 条 DecCase）；矩阵新增
  `tc225-*` 16 条全 `same`。
- 审计：候选 44→**43**、两侧成功 1234→**1235**、未定 599 不变；`--check`
  复现一致。
- 文档：ADR-0165（0.1，Accepted）、ADR 索引 1.90→1.91、
  `syntax-v0.1.md` 1.48→1.49、`design-insn-tables.md` 0.93→0.94、
  `plan/roadmap.md` 0.150→0.151、`development-status.md` 2.124→2.125、
  `development-log.md` 0.306→0.307、审计报告 0.3→0.4、本卡、交接。

### 偏离项

- SHA512 三行的 pp 在初稿按 `66` 实现，红阶段与 NASM 字节比对不一致，
  iced-x86 1.22 也把 `66` 形态解成 `(bad)`；实测 SDM/NASM 均为 **F2**，
  已订正数据行与 ADR-0165 §2/§3，不影响最终口径。
- `insns.dat` 行数实测 4272（含注释），计划中的 4268 只算了数据行；
  关键数字已按实测刷新。
