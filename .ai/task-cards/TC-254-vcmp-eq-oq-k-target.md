---
card_id: TC-254
title: `vcmpeq_oq*` 的 k 目标形式（关闭 ADR-0118 D3 接受缺口）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-02
related_adr: [ADR-0191, ADR-0118, ADR-0074]
related_task: [P21 NASM]
related_inv: [INV-01, INV-06]
---

# TC-254 `vcmpeq_oq*` 的 k 目标形式

## 状态

Confirmed（2026-12-02 用户要求「继续开发」，授权本批 ADR-0191 +
TC-254 的执行范围）。

## 目标

让 `vcmpeq_oq{ps,pd,ss,sd}` 的 k 目标形式（`vcmpeq_oqps k1, xmm0,
xmm1`）被接受并与 NASM 逐字节相同；其 VEX 形式（xmm/ymm 目标）继续
拒收，保持改动前行为。属语言可见接受面 → L2，需要 ADR（本批为
ADR-0191）。

## 依据

- 语义：该别名等价于基础 `vcmpps` 加 imm8 `0`；k 目标由基础指令的
  EVEX 形式编码，其余 45 个 token 已如此可用（ADR-0118 §1 事实 4）。
- 留白来源：ADR-0118 D3 的「`eq_oq` 整族不入表」与 ADR-0074 §4.2 的
  对应行，由 ADR-0191 D4 取代。
- 取证：NASM 3.02 接受 5 种 k 目标写法、拒绝 VEX 三操作数与两种错误
  操作数个数（`temp/tc254/*.asm`，不入库）。

## 改动前实测（`bits 64`，`--syntax nasm`）

| 源码 | 改动前 tatum | NASM 3.02 |
| --- | --- | --- |
| `vcmpeq_oqps k1, xmm0, xmm1` | `AS121` | `62 F1 7C 08 C2 C9 00` |
| `vcmpeq_oqps k1, ymm0, ymm1` | `AS121` | `62 F1 7C 28 C2 C9 00` |
| `vcmpeq_oqpd k2, zmm0, zmm1` | `AS121` | `62 F1 FD 48 C2 D1 00` |
| `vcmpeq_oqss k1, xmm0, xmm1` | `AS121` | `62 F1 7E 08 C2 C9 00` |
| `vcmpeq_oqsd k3, xmm0, xmm1` | `AS121` | `62 F1 FF 08 C2 D9 00` |
| `vcmpeq_oqps xmm0, xmm1, xmm2` | `AS121` | 拒绝 |

## 变更级别与理由

L2：改语言可见接受面（4 个别名的 k 目标形式从拒收变接受），属
`change-control.md` §1 的「语言可见行为」；ADR-0191 已 Accepted。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/lang_asm.c`：`CMP_TOK_*` 增加 `CMP_TOK_KONLY`；`CMP_PRED_TOKENS`
  增加 `{"eq_oq", 0, CMP_TOK_VEX | CMP_TOK_KONLY}`；`InsnAlias` 增加
  `bool k_only`；`cmp_alias_parse()` 填它、`pclmul_alias_parse()` 置
  `false`；别名分派处按 `k_only` 校验操作数个数与第 1 个操作数。
- `tests/unit/test_lang_asm.c`：新增 4 条 k 目标字节用例与 1 条 VEX
  目的 `AS121` 负例。
- `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc254-*`（k 目标
  `same`，VEX 目的 `nasm_err`）。
- `docs/adr/0191-vcmp-eq-oq-k-target.md`、`docs/adr/README.md`。
- `docs/adr/0074-nasm-syntax-mode.md` §4.2、`docs/adr/0118-vcmp-predicate-family.md` D3。
- `docs/syntax-v0.1.md` §9.7 谓词别名段、`docs/design-insn-tables.md`、
  `docs/development-status.md`、`docs/development-log.md`。
- 本卡、`.ai/sessions/` 交接与 INDEX。

### 2. 取向

- **用标志表达接受面，不另建表**：`eq_oq` 与其余 token 共用解析与编码
  路径，只多一个 `k_only` 位；命中后校验目的操作数类别。
- **k 目的判据复用 `OPK_KREG`**：`OP_REG && width == 0 && !mmx && !tmm
  && code <= 7`，不新写一套掩码寄存器判断。
- **操作数个数固定为 3**：NASM 对省略中位与显式立即数都拒绝，故
  `k_only` 路径不接受 2 操作数。
- **VEX 目的沿用 `AS121`**：保持改动前诊断码与文案，不新增诊断码。
- **不碰数据表**：编码仍由基础 `vcmpps` 的 EVEX 形式完成，
  `insns.dat`/生成器/反汇编零改动。

### 3. 兼容性与影响面

- 只扩大接受面（4 个名字的 k 目标形式），不改任何既有名字的字节；
- `vcmpeq_oq*` 的 VEX 形式仍 `AS121`，传统 `cmpeq_oq*` 仍不可用；
- 其余 45 个 token 的接受面与字节不变；
- tatum 方言同步获得该 k 目标形式（与其余 token 一致），属语言可见
  变更，已在 ADR-0191 §5 登记。

### 4. 被否决的方案与理由

- **只加 `CMP_TOK_VEX`**：会接受 NASM 拒绝的 VEX 写法，属静默扩大。
- **另建 4 个名字的静态表**：与解析式入口分叉，仍需 k 目的判断。
- **在 `insns.dat` 加隐含立即数 + k 目的形式**：为别名扩编码规格，
  波及全部形式与反汇编（ADR-0116/0118 同款否决）。
- **给 k-only 加方言门控**：其余 token 的 k 形式在两种方言下都可用，
  只给 `eq_oq` 加会自相矛盾。

### 5. 验证方式

- 单测：4 条 k 目标字节用例（期望值来自 NASM 3.02 实测，见上表）；
  1 条 VEX 目的负例断言 `AS121`。
- 矩阵：`--filter tc254` 全部符合登记；再跑全量，确认既有条目无非预期
  变化。k 目标期望值来自 NASM 3.02 `-f bin` 实测。
- 门禁：`check_docs.py`、`gen_test_docs.py --check`、
  `gen_diag_codes.py --check`、`doc_version.py --check`、
  `git diff --check`。
- 构建测试：Debug/Release 全量 CTest。

## 允许改动的文件（白名单）

- `src/lang_asm.c`
- `docs/diagnostics.md`（生成物：新增的 `AS121` 调用点会改调用点计数，经 `gen_diag_codes.py` 重出）
- `tests/unit/test_lang_asm.c`、`tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/adr/0191-vcmp-eq-oq-k-target.md`、`docs/adr/README.md`
- `docs/adr/0074-nasm-syntax-mode.md`、`docs/adr/0118-vcmp-predicate-family.md`
- `docs/syntax-v0.1.md`、`docs/design-insn-tables.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/task-cards/TC-254-*.md`、`.ai/sessions/`

## 明确禁止

- 不得新增/修改 `tools/insns.dat`、`tools/regs.dat`、任何生成表或编码字节。
- 不得接受 `eq_oq` 的 VEX 形式（xmm/ymm 目的），也不得新增诊断码。
- 不得改 `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（冻结快照）。
- 通用禁止项见 `AGENTS.md` §8。

## 验收

- [x] 4 个 k 目标名字与 NASM 逐字节相同
- [x] VEX 目的仍 `AS121`，传统 `cmpeq_oq*` 仍拒收
- [x] 单测与 `tc254-*` 矩阵通过，全量矩阵不符 0
- [x] syntax / design / status / log / ADR 索引口径一致
- [x] Debug/Release 全量 CTest 通过，无新增 warning
- [x] 受控文档各只升一轮
- [ ] 提交信息含 type 前缀与编号锚点（等用户授权后提交）

## 实际改动 / 偏离项（完成后填写）

- 实际改动与白名单一致：`lang_asm.c` 增加 `CMP_TOK_KONLY` 与
  `{"eq_oq", 0, CMP_TOK_VEX | CMP_TOK_KONLY}`，`InsnAlias` 增加
  `k_only`，分派处要求 3 个操作数且第 1 个为掩码寄存器（判据同
  `OPK_KREG`），否则 `AS121`；单测补 5 条 k 目标正例、1 条 VEX 目的
  负例与 `lang_is_mnemonic` 断言；矩阵补 `tc254-*` 6 条。
- 验证：`test_lang_asm` 14029→**14038**；矩阵 `--filter tc254` 6/6，
  完整矩阵 1773→**1779**（NASM 通过 1708、逐字节相同 1673、不符 0）；
  Debug/Release 各 **284/284**、0 failed；`check_docs.py`（260 docs /
  191 ADRs）、`gen_test_docs.py --check`（285 用例）、
  `gen_diag_codes.py --check`（511 码 / 894/894）、
  `doc_version.py --check`（7 份变更文档均已升版）与
  `git diff --check` 全绿。
- 偏离项：白名单新增 `docs/diagnostics.md`——新增的 `AS121` 校验调用
  点使生成文档的调用点计数 893→894，属生成物必需的重出；tatum 方言
  同步获得该 k 目标形式（与其余 45 个 token 一致），已在 ADR-0191 §5
  登记。
