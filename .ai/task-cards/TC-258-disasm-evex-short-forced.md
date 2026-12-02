---
card_id: TC-258
title: 反汇编对 EVEX 128/256 位强制形式输出 {evex}
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-02
related_adr: [ADR-0195, ADR-0053, ADR-0174, ADR-0194]
related_task: [P12 反汇编器]
related_inv: [INV-01, INV-03, INV-04, INV-08]
---

# TC-258 反汇编对 EVEX 128/256 位强制形式输出 `{evex}`

## 状态

Confirmed（2026-12-02 用户要求「继续开发」，授权本批 ADR-0195 +
TC-258 的执行范围）。

## 目标

让反汇编对「EVEX 编码、128/256 位、无装饰符、且同助记符存在签名兼容
VEX 形式」的指令在文本前输出 `{evex} `，使这些字节经「解码 → 重编」
回到相同字节；消除 TC-257 登记在 `design-disassembler.md` §8 的文本
表达力边界。

属语言可见行为（反汇编文本格式）变更 → L2，需要 ADR（本批为
ADR-0195）。

## 依据

- 反汇编往返判据：ADR-0053、`docs/design-disassembler.md` §1。
- 实测（2026-12-02）：

  | 字节（`bits 64`） | 现行文本 | 重编 |
  | --- | --- | --- |
  | `62 F1 6C 08 58 CB` | `vaddps xmm1, xmm2, xmm3` | `C5 E8 58 CB` |
  | `62 F3 75 08 44 C2 03` | `vpclmulqdq xmm0, xmm1, xmm2, 0x3` | `C4 E3 71 44 C2 03` |
  | `62 F1 6E 08 58 CB` | `vaddss xmm1, xmm2, xmm3` | `C5 EA 58 CB` |

  加 `{evex}` 后三组均逐字节还原。
- `vcmpps k0, xmm1, xmm2, 0` 与 `ymm16+` 默认已只能选 EVEX，不应加
  装饰符（已用现有二进制验证默认编码为 `62 …`）。
- 数据表同一助记符的 VEX 行在 EVEX 行之前，汇编器首匹配落 VEX
  （`lang_asm.c` 的 8872–8876 注释即此口径）。

## 变更级别与理由

L2：改变反汇编输出文本（语言可见行为），不改汇编器、编码字节、诊断
码与生成物；ADR-0195 已 Accepted。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/lang_disasm.c`：在 `render_kind6()` 的助记符输出前增加
  `{evex} ` 分支；新增两个静态辅助函数——逐操作数描述符兼容判定与
  「同 def 存在签名兼容 VEX 形式」扫描。不改 `parse_*`、索引与其他
  kind 的渲染。
- `tests/unit/test_lang_disasm.c`：TC-257 的 3 条 `no_rt` 改回往返；
  为典型 VEX 双胞胎补往返用例（`vaddps` xmm/ymm、`vaddss`、
  `vpclmulqdq` xmm/ymm、EVEX 存储形式）；保留 k 目标与高寄存器的
  「不加装饰符」用例；更新受影响的既有解码期望文本。
- `docs/adr/0195-disasm-evex-short-forced.md`、`docs/adr/README.md`：
  新 ADR 与索引。
- `docs/design-disassembler.md` §7.2 / §8.1：写清判定条件，删除
  EVEX 128/256 的边界条目与 cpu 门控条目。
- `docs/development-status.md`、`docs/development-log.md`：里程碑与
  运行数字。
- 本卡、`.ai/sessions/` 交接。

> 偏离预案：`docs/syntax-v0.1.md` §9.7 是「本期限制」清单，`{evex}` 的
> 源码语义已在 §9 的指令条目里，反汇编输出规则以 `design-disassembler.md`
> 为单一事实源；本批不改 syntax，避免重复事实源。

### 2. 取向

- **条件**：kind 6 非 APX map4、`aaa/z/b` 全 0、`LL ∈ {0,1}`、全操作数
  寄存器编号 ≤ 15、同 def 存在签名兼容 kind 0 形式。
- **签名兼容**：按 `INSN_OP_DESCS` 保守比较——类型族相同、向量/GPR
  宽度可容纳、固定寄存器码相同、内存位置要求 VEX 描述符允许内存。
  过度写 `{evex}` 安全（字节仍正确），漏写会破坏往返。
- **不改生成器与生成表**：`InsnDef.first_form/n_forms` 已能枚举同
  助记符形式，扫描成本是个位数。
- **复用既有 `{evex}` 语法**：汇编器已支持，无需新增接受面。

### 3. 兼容性与影响面

- 不变：汇编器行为、编码字节、数据表、生成表、诊断码、CLI 契约；
- 变化：若干净 EVEX 128/256 解码文本新增 `{evex}`，`--disasm`、
  `tatum-dbg` 的 `U` 与 `test_lang_disasm` 的期望文本；
- VEX / SSE / 512 位、带掩码/广播/舍入、k 目标、高寄存器文本不变。

### 4. 被否决的方案与理由

- **所有 EVEX 短形式一律 `{evex}`**：k 目标与 `xmm16+` 本来只能 EVEX，
  纯噪音。
- **助记符级判断有无 VEX 行**：会把 EVEX-only 形状标上，输出失真。
- **生成器预计算字段**：需改生成器与生成物，收益只是省一次小扫描。
- **改汇编器默认选 EVEX**：改变默认字节与长度，破坏 NASM 一致性与
  Golden。

### 5. 验证方式

- 单测：新增/转正的往返用例（期望字节来自 SDM / NASM 3.02 实测）；
  既有 `DecCase` 全量往返应继续通过。
- 黑盒：`tatum --disasm` 对 `62 F1 6C 08 58 CB` 等样本输出 `{evex}`
  且重编逐字节相同。
- 矩阵：`python tests/compare_nasm/nasm_syntax_matrix.py --filter tc257`
  与全量不符 0（汇编侧不变，用于确认无漂移）。
- 门禁：`check_insn_tables.py`（生成物未变）、`check_docs.py`、
  `gen_test_docs.py --check`、`gen_diag_codes.py --check`、
  `doc_version.py --check`、`git diff --check`。
- 构建测试：Debug/Release 全量 CTest。

## 允许改动的文件（白名单）

- `src/lang_disasm.c`
- `tests/unit/test_lang_disasm.c`
- `docs/adr/0195-disasm-evex-short-forced.md`、`docs/adr/README.md`
- `docs/design-disassembler.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/task-cards/TC-258-*.md`、`.ai/sessions/`

## 明确禁止

- 不得改 `tools/insns.dat`、`src/lang_insn_tables.h` 或重新生成表。
- 不得改 `src/lang_asm.c`、诊断码、CLI 选项与退出码。
- 不得为过测试放宽/删除既有往返用例或标 `no_rt`。
- 不得手改生成物；不得自行提交。
- 通用禁止项见 `AGENTS.md` §8。

## 验收

- [x] EVEX 128/256 无装饰符形式解码文本带 `{evex}` 并可往返
- [x] k 目标、高寄存器、带装饰符、512 位文本不变
- [x] TC-257 的 3 条 `no_rt` 改回往返并通过
- [x] 全量 `test_lang_disasm` 通过（期望文本同步更新）
- [x] 矩阵全量不符 0
- [x] Debug/Release 全量 CTest 通过，无新增 warning
- [x] design-disassembler / status / log / ADR 索引口径一致，
      受控文档各只升一轮
- [ ] 提交信息含 type 前缀与编号锚点（等用户授权后提交）

## 实际改动 / 偏离项（完成后填写）

- 实际改动与白名单一致：`src/lang_disasm.c` 增加 `{evex}` 判定与两个
  静态辅助函数（扫描 `InsnDef.first_form/n_forms` 里的前置 VEX 行），
  无操作数 EVEX 短形式同口径；`test_lang_disasm.c` 转正 3 条 `no_rt`、
  新增 6 条（4 条往返 + 2 条「不加装饰符」反例）；新建 ADR-0195、更新
  索引、`design-disassembler.md` §7.2/§8.1、status 与 log。
- 设计偏离一：判定条件在实施时补上「VEX 行必须排在本 EVEX 行之前」。
  数据行序就是汇编器首匹配次序（INV-04）；`vpdpbssd` 等 EVEX 行在前的
  助记符默认已选 EVEX，写 `{evex}` 只是噪音。ADR-0195 D1 与
  `design-disassembler.md` §7.2 已先改为此口径再落代码。
- 设计偏离二：`docs/syntax-v0.1.md` 未改（原计划提一句反汇编输出）。
  §9.7 是「本期限制」清单，`{evex}` 的源码语义已在 §9 指令条目、反汇编
  输出规则以 `design-disassembler.md` 为单一事实源；本卡设计方案与白
  名单已同步移除该项。
- 验证：`test_lang_disasm` 10726→**10771**；`test_lang_asm` 仍
  **14060**；矩阵 **1806**（不符 0）；Debug/Release 各 **284/284**；
  `check_docs.py`（264 docs / 5315 refs / 195 ADRs）、
  `gen_test_docs.py --check`（285 用例）、`gen_diag_codes.py --check`
  （511 码 / 894/894）、`doc_version.py --check`（4 份文档）与
  `git diff --check` 全绿。
