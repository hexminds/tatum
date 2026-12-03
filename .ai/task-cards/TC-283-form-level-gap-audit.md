---
card_id: TC-283
title: 形式级缺口审计（NASM 每个操作数签名 vs tatum）
level: L1
status: Confirmed
owner: funnyddq
created: 2026-12-03
confirmed: 2026-12-03
related_adr: -（只读审计，不改产品代码）
related_task: 指令覆盖普查 2026-12 后的形式级复核
related_inv: INV-01, INV-05
---

# TC-283 形式级缺口审计

## 目标

助记符级普查（TC-273…TC-282）只对每个助记符取 NASM 的**第一个**
成功形式。本卡按 NASM `x86/insns.dat` 的**每个操作数签名**生成具体
源码，对 tatum 已支持的助记符逐形式做 bits 32/64 逐字节对拍，回答
「已支持助记符里还有哪些形式缺失或字节不一致」，并给出可复核的
未定桶。

## 依据

- 普查报告 §10 的口径边界：[`insn-coverage-census-2026-12.md`](../../docs/comparison/insn-coverage-census-2026-12.md)
  「某助记符可能部分形式可用；本文按至少一个形式逐字节相同记为 same」。
- 现有探测脚本：[`../../tools/probes/insn_census.py`](../../tools/probes/insn_census.py)
  （助记符级，模板命中即停）。
- 判责口径：`AGENTS.md` §2.2——字节差先用 iced-x86 按位宽解码，
  不默认 NASM 那侧对。

## 设计方案

### 1. 改动点与文件

- `tools/probes/insn_form_census.py`（新增）：解析 NASM `insns.dat`
  的每个操作数签名，生成具体源码并逐字节对拍；输出 JSON 与摘要。
- `docs/comparison/insn-form-gap-audit-2026-12.md`（新增）：审计快照，
  列判据、总数、未定桶、缺口分类与承接建议。
- `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`：
  记录本轮结论。
- 不改 `tools/insns.dat`、生成物、C 源码或测试；缺口修复另开卡。

### 2. 取向

- **按签名驱动，不做模板穷举**：NASM 每行给出助记符 + 操作数签名，
  只为 tatum 已支持的助记符生成源码，避免 1870×模板×位宽的组合爆炸。
- 操作数 token 映射为具体寄存器/内存/立即数；`rm`/`xmmrm` 类同时生成
  寄存器与内存两种变体；带 `*` 的可选源再生成省略变体。
- 无法映射的 token（`$bwdq` 宽度组、`spec4`、`ignore`、
  `reg64:reg64`、`imm:imm`、`tr` 寄存器等）计入**未定桶**，不算缺口。
- 只跑 bits 64 与 32；`bits 16` 的助记符级结论沿用现有普查。
- 生成源码在 NASM 侧失败 → 未定；tatum 侧拒收/字节不同 → 候选缺口，
  附诊断与两侧字节。
- 分支/控制流（`jmp`/`jcc`/`call`/`loop*`）与已知有意偏离
  （ADR-0074 §4.2、ADR-0202 D2）先排除，避免把布局与范围决策
  误报成形式缺口。

### 3. 兼容性与影响面

- 只新增只读脚本与报告，不进 CTest，不改产品字节、生成物或测试。
- 现有 `insn_census.py` 不动；两个脚本的助记符集合解析保持一致。

### 4. 被否决的方案

- **模板穷举**：1870 助记符 × 约 100 模板 × 3 位宽 × 2 进程，数量级
  不可接受。
- **只做签名静态比对**：无法验证前缀、宽度与字节，容易把「签名在但
  编错」漏掉。
- **在审计卡里直接补数据行**：违反卡粒度；缺口须按族另开实现卡。

### 5. 验证方式

- 先用 `--limit` 在 20 个助记符上跑通，再跑全量；脚本可重复执行。
- 摘要给出：签名总数、已测变体数、same / gap-reject / gap-diff /
  未定（按原因分桶）。
- 抽样 5 条 `gap-*` 用 NASM + iced-x86 手工复核，确认不是生成器
  构造错误。

## 允许改动的文件

- `tools/probes/insn_form_census.py`（新增）
- `docs/comparison/insn-form-gap-audit-2026-12.md`（新增）
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/sessions/`、`.ai/task-cards/TC-283-form-level-gap-audit.md`

## 明确禁止

- 不改产品代码、指令表、生成物与既有测试。
- 不把未定桶计入「已覆盖」或「缺口」。
- 不把 NASM 的行为直接当设计标准；字节差须用 iced-x86 判定。

## 验收

- 脚本可重复运行，输出 JSON 与摘要；未定桶按原因给出数量。
- 报告写明判据、总数、未定数量、缺口分类与建议承接卡。
- 抽样缺口经 NASM + iced 复核。
- 文档门禁（`check_docs`、`doc_version`、`gen_test_docs`）通过。

## 实际改动 / 偏离项

### 实际改动

| 文件 | 改动 |
| --- | --- |
| `tools/probes/insn_form_census.py`（新增） | 签名驱动探针：token 映射、寄存器/内存与可选源变体、位宽过滤、并行对拍、JSON 输出 |
| `docs/comparison/insn-form-gap-audit-2026-12.md`（新增） | 0.1 审计快照、缺口分类与承接建议 |
| `docs/development-status.md` / `docs/development-log.md` | 2.179→2.180 / 0.361→0.362 |

### 结果

4063 个签名 / 11374 个变体：same 10503、reject 337、diff 50、
NASM 拒收 156、无法映射 11。候选缺口族与承接见报告 §4/§6：
MMX（TC-284）、x87 与 XOP 可选源（TC-285）、AVX2 VEX 与
`vpmovsx*` 宽度（TC-286）、AVX-512 残余（TC-287）。

### 偏离项

1. 设计初稿把 `oword/yword/zword` 当内存宽度词；实测 tatum 的 NASM
   方言只认 `byte/word/dword/qword/tword`，改用裸内存并作为副作用
   发现记录（本卡不修）。
2. 初版未剥离 NASM 装饰符（`|mask`/`|z`/`|b32` 等），未定桶 2083；
   剥离后降到 11，并新增「EVEX 与含 64 位 GPR 的签名只跑 bits 64」
   规则，排除 NASM 在 32 位接受 64 位寄存器的宽松。
3. 增加 bits 64 基址替换（`[eax]`→`[rax]`），避免 ENQCMD/MOVDIR64B
   的 A64 形式被 `67` 前缀挡掉。
4. 未修改产品代码、测试或生成物；缺口修复留 TC-284…TC-287。
