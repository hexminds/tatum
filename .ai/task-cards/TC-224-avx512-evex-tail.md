---
card_id: TC-224
title: P20 第四十一批：AVX-512 EVEX 尾差（6 行扩宽 + 4 行新增）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-01
related_adr: [ADR-0164]
related_task: [P20 §12]
related_inv: [INV-01, INV-03, INV-04]
---

# TC-224 AVX-512 EVEX 尾差

## 状态

Confirmed（2026-12-01 用户经选项卡片选定「AVX-512 EVEX 尾差」；ADR-0164 已置
Accepted，可以写实现代码）

## 目标

收口 P20 审计尾部的真实架构缺口：

1. `vmovdqa32/64`、`vmovdqu8/16/32/64` 六个 EVEX 载入行放开**寄存器源**；
2. `vpalignr` 补 **EVEX** 形态（xmm/ymm/zmm + `{k}{z}`）；
3. `vpsllq`/`vpsrlq`/`vpsraq` 补 **EVEX 可变计数**形态（计数源 `xmm/m128`）。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01、INV-03、INV-04）
- 设计章节：`docs/design-insn-tables.md`（EVEX、`NDS`、`TFV`、`T16`、`vzx/mvzx`）
- ADR：ADR-0164（本批，**须 Accepted**）；ADR-0115（审计）、ADR-0002（行序首匹配）、
  ADR-0065 D3（访存分类）
- 上游计划项：`docs/plan/roadmap.md` §12 P20
- 取证：NASM 3.02 `-f bin` 实测 16 条；`ndisasm -b 64` 往返；
  SDM Vol.2 编码表与元组表；iced-x86 1.22 不作判据

## 变更级别与理由

L2：改变既有助记符的可接受操作数形态（语言可见行为），并新增 4 个形式。
既有字节、公共 API、CLI 契约与诊断码不变。按 `change-control.md` §1 必须有
Accepted 的 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：
     - 六个 EVEX 载入行的源操作数 `mvzx` → `vzx/mvzx`；
     - `vpalignr` 在两条 VEX 行后追加 EVEX 行；
     - `vpsllq`/`vpsrlq`/`vpsraq` 在各自 imm8 行后追加 `vzx,vzx,xmm/m128`
       的 `EVEX.NDS.W` 行（`.T16`）。
   - `tools/xref_access.dat`：`vpsraq - r -` → `- r r`。
   - `src/lang_insn_tables.h`：只跑 `python tools/gen_insn_tables.py`。
   - `tests/unit/test_lang_asm.c`：16 条正例 + 负例；修正既有
     「移位量仅 imm8」注释（计数源可为 `xmm/m128`，zmm 计数仍拒绝）。
   - `tests/unit/test_lang_disasm.c`：新形态 DecCase 与整段往返。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc224-*`。
   - 文档：本 ADR、ADR 索引、`design-insn-tables.md`、`plan/roadmap.md`、
     `development-status.md`、`development-log.md`、审计报告、本卡、交接。
2. **取向**
   - 全部复用既有 EVEX + `NDS` + `TFV`/`T16` 路径，不新增编码种类、角色、
     类型词、能力键或诊断码。
   - 可变计数行放在 imm8 行之后：默认 xmm/ymm 三操作数仍先命中 VEX 行，
     既有字节不变。
   - `vpsraq xmm0, xmm1` 的两操作数简写依赖既有 NASM 方言「省略中位」规则
     （`lang_asm.c` 的 `ol->n + 1` 分支），不改代码。
3. **兼容性与影响面**
   - 纯增量加放开：既有内存形态与 VEX 形态字节、诊断码、CLI 契约不变。
   - 生成物：形式 3499→**3503**、助记符 1692、能力键 97、类型词 91 不变；
     `insns.dat` 4256→**4260** 行。
   - 审计：候选 47→**44**、两侧成功 1231→**1234**（三条候选消失）。
4. **被否决的方案与理由**：见 ADR-0164 §4——另加 `vzx,vzx` 行、
   放开存储行、计数写成 `vzx/mvzx`/`.TFV`、加广播、顺带 APX/别名/数据声明、
   跟随 NASM 怪例。
5. **验证方式**
   - 期望字节来源：ADR-0164 §2（NASM 3.02 实测 + `ndisasm` + SDM）。
   - 正例：16 条（含三种宽度、`{k}{z}`、`disp8×16`/`disp8×64`、两操作数简写）。
   - 负例：`vpsllq zmm0, zmm1, zmm2`、`vpalignr zmm0, zmm1, ymm2, 1`、
     `vmovdqa32 zmm0, xmm1`、`cpu avx2` 缺 `avx512f`/`avx512bw`。
   - 反汇编：每个新形态至少一条 DecCase 与整段往返。
   - 矩阵：`tc224-*` 全 `same`。
   - 生成物：`gen_insn_tables.py` + `tests/check_insn_tables.py`。
   - 审计：重新生成 + `--check`，记录实测计数。
   - 全量：Debug/Release `--clean-first` 构建与 CTest；文档门禁。

## 允许改动的文件（白名单）

- `docs/adr/0164-avx512-evex-tail.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-224-avx512-evex-tail.md`
- `tools/insns.dat`
- `tools/xref_access.dat`
- `src/lang_insn_tables.h`（仅重新生成）
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/design-insn-tables.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）
- `.ai/sessions/`（本批交接记录）

## 明确禁止

- 不得手改 `src/lang_insn_tables.h`；只能跑生成器。
- 不得改动既有 VEX/EVEX 行的字节、行序优先级或诊断码。
- 不得把可变计数写成 `vzx/mvzx`/`.TFV`，或加广播/`{sae}`。
- 不得顺带实现 APX、`movsxb` 类别名、`do/dy/dz`、`o16/o32` 或 NASM 怪例。
- 不得更新 Golden、放宽判据、删用例或跳过测试来绕过失败。

## 测试计划

### 红阶段（先失败）

- 现二进制：`vmovdqu8 xmm0, xmm1` 报 `AS103`；`vpalignr zmm0, zmm1, zmm2, 1`
  报 `AS108`；`vpsraq zmm0, zmm1, xmm3` 报 `AS096`。
- 矩阵 `tc224-*` 在 tatum 侧失败。

### 绿阶段

- 改数据 10 行 + 1 条 xref，重新生成头文件，`python tests/check_insn_tables.py`
  通过；补单测/DecCase/矩阵。

### 验证

- 单测：`test_lang_asm`、`test_lang_disasm` 全绿；记录新增用例数。
- 矩阵：`tc224-*` 全 `same`；全量矩阵无新增不符。
- 审计：重新生成报告并 `--check`，记录候选/成功数实测值。
- 全量：Debug/Release `--clean-first` 构建 + CTest；文档门禁
  （`check_docs.py`、`gen_test_docs.py --check`、`doc_version.py --check`）。

## DoD

- [x] ADR-0164 置 Accepted；本卡置 Confirmed 后再写实现。
- [x] 10 行数据与 1 条 xref 落地，生成器 `--check` 通过。
- [x] 红阶段失败证据与绿阶段全量结果记录在交接。
- [x] 单测、矩阵、审计、双配置 CTest、文档门禁全部通过。
- [x] 关键数字按实测刷新；交接记录写卡号 TC-224。

## 需要同步的文档

- [x] `docs/adr/0164-avx512-evex-tail.md`（0.1，Accepted）
- [x] `docs/adr/README.md`（1.89→1.90）
- [x] `docs/design-insn-tables.md`（无需改动：本批不新增机制、类型词或角色）
- [x] `docs/plan/roadmap.md`（0.149→0.150）
- [x] `docs/development-status.md`（2.123→2.124）
- [x] `docs/development-log.md`（0.305→0.306）
- [x] `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（0.2→0.3，重新生成）

## 实际改动 / 偏离项（完成后填写）

### 实际改动

- `tools/insns.dat`：6 个 EVEX move 载入行的源操作数 `mvzx`→`vzx/mvzx`；
  `vpalignr` 追加 `EVEX.NDS.66.0F3A:0F/r+ib.TFV`；`vpsllq`/`vpsrlq`/`vpsraq`
  各追加 `vzx,vzx,xmm/m128` 的 `EVEX.NDS.W.../r.T16` 行。4260 行（含注释）。
- `tools/xref_access.dat`：`vpsraq - r -` → `- r r`。
- `src/lang_insn_tables.h`：仅重新生成；助记符 1692、形式 3499→**3503**、
  能力键 97、类型词 91 不变。
- 测试：`test_lang_asm` 12566→**12610**（16 条正例 + 5 条负例；订正既有
  「移位量仅 imm8」注释）；`test_lang_disasm` 7397→**7583**（16 条 DecCase）；
  矩阵新增 `tc224-*` 16 条，全 `same`。
- 审计：候选 47→**44**、两侧成功 1231→**1234**、未定 599 不变；`--check`
  复现一致。
- 文档：ADR-0164（0.1，Accepted）、ADR 索引 1.89→1.90、
  `plan/roadmap.md` 0.149→0.150、`development-status.md` 2.123→2.124、
  `development-log.md` 0.305→0.306、审计报告 0.2→0.3、本卡、
  交接 SESSION-20261201-29。
- 候选复核结论（写入 ADR-0164 §1/§4 与交接）：AADD/AAND/AOR/AXOR 与
  push2/pop2/pushp/popp 属 APX；`movsxb`/`movzxw`/`salx` 是 NASM 别名；
  `do/dy/dz`、零操作数 `db`、`o16/o32` 是数据/前缀语法糖；`bswap ax`、
  `lea eax,1`、`jmpe`、`movabs eax,1`、`movsx ax,bx` 等是 NASM 怪例。

### 偏离项

- 无实现偏离。方案中的「两操作数简写自动生效」经实测成立：
  `vpsraq xmm0, xmm1` 编出 `62 F1 FD 08 E2 C1`，与 NASM 一致。
- `docs/design-insn-tables.md` 未改：本批全部复用既有 `NDS`/`TFV`/`T16`
  路径，没有需要写入设计层的机制变化；ADR-0164 §2/§3 已记录行形态与判读。
