---
card_id: TC-252
title: P20 批次：指令覆盖审计剩余 10 条候选定性
level: L1
status: Confirmed
owner: funnyddq
created: 2026-12-02
related_adr: [ADR-0115, ADR-0074]
related_task: [P20 收口]
related_inv: [INV-01]
---

# TC-252 指令覆盖审计剩余 10 条候选定性

## 状态

Confirmed（2026-12-02 用户在选项卡片上选定「P20 候选定性（推荐）」）。

## 目标

对 [`nasm-insn-coverage-audit-2026-11.md`](../../docs/comparison/nasm-insn-coverage-audit-2026-11.md)
的 10 条候选（NASM 接受、tatum 拒绝）逐条复核，按 ADR-0115 D3/D5
给出「有意偏离 / 超范围」判定与依据；把结论用 NASM 对拍矩阵的
`gap:` 标签锁定，并在 ADR-0074 §4.2 的偏离表逐条登记。

**不改 `insns.dat` / `regs.dat` / `src/` / 生成物**：本批不补任何编码，
也不改变现有接受面与字节。

## 依据

- 判据：ADR-0115 D1–D5（候选只表示「NASM 接受而 tatum 拒绝」，不是缺陷判定）。
- 登记位置：ADR-0074 §4.2（nasm 方言的明确未做项，逐条登记）。
- 既有口径：裸内存必须显式宽度（`AS119`，`syntax-v0.1.md` §9.7 与
  `design-insn-tables.md`）；`movabs` 只收 `r64,imm64`；`lea` 源操作数
  必须是内存（`AS103`）。
- 审计报告是冻结快照（`comparison/README.md` §2 规则 5），不按本批结论改写。

## 候选与实测（2026-12-02，`bits 64`，NASM 3.02 / `tatum --syntax nasm`）

| 源码 | NASM 字节 | tatum 诊断 | 定性 |
| --- | --- | --- | --- |
| `bswap ax` | `86 C4`（`xchg al, ah` 等价编码） | `AS105` | 有意偏离：SDM 的 16 位 BSWAP 结果未定义；不做 16 位等价编码择优 |
| `cvtsi2sd xmm0, [eax]` | `67 F2 0F 2A 00`（缺省 dword） | `AS119` | 有意偏离：裸内存必须显式宽度 |
| `cvtsi2ss xmm0, [eax]` | `67 F3 0F 2A 00`（缺省 dword） | `AS119` | 同上 |
| `fiadd [eax]` | `67 DA 00`（缺省 dword） | `AS119` | 同上 |
| `ficom [eax]` | `67 DA 10`（缺省 dword） | `AS119` | 同上 |
| `jmpe ax` | `66 0F 00 F0` | `AS121` | 超范围：JMPE 是 IA64 指令，x86 目标不含它 |
| `lea eax, 1` | `8D 04 25 01 00 00 00`（立即数当地址表达式） | `AS103` | 有意偏离：`lea` 源操作数按语法必须是内存 |
| `movabs eax, 1` | `B8 01 00 00 00`（当 `mov` 别名） | `AS105` | 有意偏离：`movabs` 只保留 Intel 的 64 位形式 |
| `vcvtsi2sd xmm0, [eax]` | `67 C5 FB 2A 00`（缺省 dword） | `AS119` | 有意偏离：裸内存必须显式宽度 |
| `vcvtsi2ss xmm0, [eax]` | `67 C5 FA 2A 00`（缺省 dword） | `AS119` | 同上 |

结论：**10 条全部不是缺陷**，无一需要补编码；`bswap ax` 的 NASM 输出
本身就不是 16 位 BSWAP 编码，而是 `xchg al, ah` 的等价替换。

## 变更级别与理由

L1：只新增对拍用例与文档登记，不改变语言可见行为、公共契约、生成物
或数据表；无需 ADR（`change-control.md` §1）。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc252-*` 10 条用例，
  `EXPECT` 全部登记为 `gap:` 并写明原因（防漂移：将来若接受会报错）。
- `docs/adr/0074-nasm-syntax-mode.md` §4.2：按类登记 5 行（16 位
  `bswap`、裸内存缺省宽度族、`jmpe`、`lea` 立即数、`movabs` 32 位）。
- `docs/comparison/README.md`：把审计索引行的过期数字改成当前快照
  （1268 / 10 / 599），并注明候选定性由 TC-252 承接。
- `docs/development-status.md`：把「下一步」的「16 条」校正为实测
  **10 条**并写明已定性；追加本批记录。
- `docs/development-log.md`：编年条目。
- 本卡与会话交接记录。

### 2. 取向

- **只登记、不补码**：任何「让 tatum 接受」的改动都会触碰 AS119 /
  裸内存宽度 / 汇编语法，属 L2，且与既有 FR-72 口径冲突，不在本批。
- **用矩阵锁定结论**：`gap:` 标签是防漂移机制，候选一旦被接受，
  矩阵会立刻失败并迫使同步标签。
- **登记到既有单一登记处**：ADR-0074 §4.2，不新建 ADR、不改审计快照。

### 3. 兼容性与影响面

- 不改任何接受面、字节、诊断文案、CLI 契约与生成物；
- 矩阵用例数 +10（`nasm_syntax_matrix` 仍是一个 CTest，CTest 总数不变）；
- 既有 Golden 与单测零改动。

### 4. 被否决的方案与理由

- **按 NASM 行为补齐**（16 位 `bswap`、裸内存宽度推断、`lea` 立即数、
  `movabs` 别名、IA64 `jmpe`）：改语言可见行为，违反「裸内存必须显式
  宽度」的既有口径，`jmpe` 更超出 x86 范围；需 L2 + ADR，且无收益。
- **把候选直接当缺陷修**：违反 ADR-0115 D5（候选不是缺陷判定）。
- **改写审计报告加定性列**：审计报告由脚本生成、`--check` 逐字节比对；
  手改会让 `--check` 失效，且违反归档快照冻结规则。
- **只改 status 不做测试登记**：下批无从判断候选是否仍是 gap，结论会漂移。

### 5. 验证方式

- 矩阵：`--filter tc252` 10 条全部符合 `gap:`；再跑完整矩阵，确认
  既有条目无非预期变化。
- 门禁：`python tests/check_docs.py`、`python tests/gen_test_docs.py --check`、
  `python tests/doc_version.py --check`、`git diff --check`。
- 构建测试：Debug/Release 全量 CTest（本批未改产品代码，用于确认
  测试脚本改动未引入副作用）。

## 允许改动的文件（白名单）

- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/adr/0074-nasm-syntax-mode.md`
- `docs/comparison/README.md`
- `docs/development-status.md` / `docs/development-log.md`
- `.ai/task-cards/TC-252-nasm-audit-candidates-triage.md` / `.ai/sessions/`

## 明确禁止

- 不得新增/修改 `insns.dat`、`regs.dat`、`src/`、诊断码与生成物。
- 不得为了消除候选而让 tatum 接受缺省宽度、`jmpe` 或 `movabs eax`。
- 不得手改 `docs/comparison/nasm-insn-coverage-audit-2026-11.md`。
- 通用禁止项见 `AGENTS.md` §8。

## 验收

- [x] 10 条 `tc252-*` 在矩阵中全部符合 `gap:`
- [x] ADR-0074 §4.2 有对应登记行，未新建 ADR
- [x] status 的候选数改为实测 10 条，审计索引数字同步
- [x] 未改源码、数据表、诊断与生成物
- [x] 受控文档各只升一轮 `+0.1`
- [ ] 提交信息含 type 前缀与编号锚点（等用户授权后提交）

## 实际改动 / 偏离项（完成后填写）

- 实际改动与白名单一致：`nasm_syntax_matrix.py` 新增 `tc252-*` 10 条
  （全部 `gap:`）；ADR-0074 §4.2 按类补 5 行并升 0.20；
  `comparison/README.md` 修正审计索引的过期计数并升 0.13；status
  2.154、log 0.336。未改 `insns.dat`/`regs.dat`/`src/`/诊断/生成物。
- 验证：矩阵 `--filter tc252` 10/10 符合；完整矩阵 1757→**1767**
  （NASM 通过 1703、逐字节相同 1668、不符 0）；Debug/Release 各
  **284/284**、0 warning；`check_docs.py`、`gen_test_docs.py --check`、
  `doc_version.py --check`（4 份变更文档均已升版）与
  `git diff --check` 全绿。
- 偏离项：审计快照本身未改（保持冻结）；ADR-0074 的 `last_reviewed`
  从 2026-12-01 改为 2026-12-02。
