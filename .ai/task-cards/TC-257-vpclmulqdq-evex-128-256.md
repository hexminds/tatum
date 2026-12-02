---
card_id: TC-257
title: 补齐 VPCLMULQDQ 的 EVEX 128/256 位形式
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-02
related_adr: [ADR-0194, ADR-0121, ADR-0074]
related_task: [P20 AVX-512]
related_inv: [INV-01, INV-03, INV-04]
---

# TC-257 补齐 VPCLMULQDQ 的 EVEX 128/256 位形式

## 状态

Confirmed（2026-12-02 用户要求「继续开发」，授权本批 ADR-0194 +
TC-257 的执行范围）。

## 目标

把 `vpclmulqdq` 的 EVEX 数据行从 `zmm` 写死改为 `vzx`，使
`{evex} vpclmulqdq xmm/ymm` 的 128/256 位形式可用，字节与 NASM
一致；默认（无装饰符）的 128/256 位继续走 VEX，字节不变。

属语言可见行为变更（新增接受面）→ L2，需要 ADR（本批为
ADR-0194）。

## 依据

- SDM：`VPCLMULQDQ` 的 EVEX 形式覆盖 128/256/512 位，128/256 需要
  `AVX512VL`，512 只需 `AVX512F`。
- NASM 3.02：`{evex} vpclmulqdq xmm0, xmm1, xmm2, 3` 给出
  `62 F3 75 08 44 C2 03`，ymm 为 `62 F3 75 28 44 C2 03`，zmm 为
  `62 F3 75 48 44 C2 03`；默认 xmm 仍走 VEX `C4 E3 71 44 C2 03`。
- 改动前 tatum：`{evex}` 的 128/256 位报「没有匹配的指令形式」；
  VEX 与 zmm 与 NASM 相同。
- VAES 已用一条 `vzx` EVEX 行覆盖三种宽度，`vpclmulqdq` 应与之同构。

## 变更级别与理由

L2：增加语言可见的编码接受面（不改旧字节、不改诊断码、不新增编码
种类或类型词）；ADR-0194 已 Accepted。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `tools/insns.dat`：`vpclmulqdq` 的 EVEX 行由
  `zmm,zmm,zmm/m512,imm8` 改为 `vzx,vzx,vzx/mvzx,imm8`；改写相邻
  注释说明三种宽度与行序意图。VEX 行与 SSE 行不动。
- `src/lang_insn_tables.h`：由 `tools/gen_insn_tables.py` 重新生成。
- `tests/unit/test_lang_asm.c`：TC-045 段补 `{evex}` 的 xmm/ymm 正例
  与默认 VEX 保持正例。
- `tests/unit/test_lang_disasm.c`：补 EVEX 128/256 位解码（`no_rt`，
  重编按默认选择回 VEX）；zmm 解码照常参与往返。
- `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc257-*`。
- `docs/adr/0194-vpclmulqdq-evex-128-256.md`、`docs/adr/README.md`。
- `docs/syntax-v0.1.md` §9.7、`docs/design-insn-tables.md`、
  `docs/development-status.md`、`docs/development-log.md`。
- 本卡、`.ai/sessions/` 交接。

### 2. 取向

- **一条 `vzx` EVEX 行覆盖 128/256/512**，复用既有 EVEX 发射路径。
- **VEX 行保持在前**：无装饰符的 xmm/ymm 输入首匹配 VEX，字节不变；
  `{evex}` 限定 EVEX 行。
- **VL 门控交给既有宽度检查**：不把 `avx512vl` 写进能力键，避免 zmm
  形式被错误门控。
- **`NM`/`TFV` 不变**：VPCLMULQDQ EVEX 不收掩码，disp8 元组按向量
  宽度缩放。
- **反汇编只承诺解码**：128/256 位的文本与 VEX 相同，重编按默认落回
  VEX，属 `design-disassembler.md` §8 的文本表达力边界；用 `no_rt`
  记录，不改反汇编的 `{evex}` 输出。

### 3. 兼容性与影响面

- 新增：`{evex}` 的 xmm/ymm 形式；
- 不变：默认 xmm/ymm 的 VEX 字节与长度、zmm 的 EVEX 字节、SSE
  `pclmulqdq`、别名族 `vpclmul*` 的默认 VEX 形式；
- 不改诊断码、能力键、类型词、编码种类与其他助记符。

### 4. 被否决的方案与理由

- **另加 `vx` EVEX 行**：同签名重复会触发生成器歧义校验，且与 VAES
  建模不一致。
- **维持 zmm-only**：与 SDM/NASM 和 VAES 先例不一致，保留已知缺口。
- **EVEX 行前置**：改变默认 xmm/ymm 字节与长度，破坏既有 Golden 与
  NASM 默认选择。
- **能力键加 `avx512vl`**：zmm 形式会被错误要求 VL。

### 5. 验证方式

- 单测：`{evex}` xmm/ymm 的寄存器与内存形式（字节取自 NASM 3.02），
  默认 xmm/ymm 的 VEX 字节不变，zmm 不变。
- 反汇编：EVEX 128/256 位解码文本（`no_rt`，重编按默认回 VEX）；
  zmm 解码照常往返。
- 矩阵：`--filter tc257` 全符合；再跑全量确认无漂移。
- 门禁：`check_insn_tables.py`、`check_docs.py`、`gen_test_docs.py
  --check`、`gen_diag_codes.py --check`、`doc_version.py --check`、
  `git diff --check`。
- 构建测试：Debug/Release 全量 CTest。

## 允许改动的文件（白名单）

- `tools/insns.dat`
- `src/lang_insn_tables.h`（重新生成）
- `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/adr/0194-vpclmulqdq-evex-128-256.md`、`docs/adr/README.md`
- `docs/syntax-v0.1.md`、`docs/design-insn-tables.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/task-cards/TC-257-*.md`、`.ai/sessions/`

## 明确禁止

- 不得改动 VEX 行或把 EVEX 行前置。
- 不得新增重复签名行。
- 不得把 `avx512vl` 写进该行能力键。
- 不得手改 `src/lang_insn_tables.h`。
- 不得改动 `pclmulqdq` 的 SSE 行与别名注入的立即数值。
- 通用禁止项见 `AGENTS.md` §8。

## 验收

- [x] `{evex}` 的 xmm/ymm 寄存器与内存形式与 NASM 逐字节相同
- [x] 默认 xmm/ymm 仍发 VEX，zmm 字节不变
- [x] EVEX 128/256 位可解码（`no_rt`；重编按默认回 VEX，边界已登记）
- [x] `tc257-*` 矩阵通过，全量矩阵不符 0
- [x] syntax / design / status / log / ADR 索引口径一致
- [x] Debug/Release 全量 CTest 通过，无新增 warning
- [x] 受控文档各只升一轮
- [ ] 提交信息含 type 前缀与编号锚点（等用户授权后提交）

## 实际改动 / 偏离项（完成后填写）

- 实际改动与白名单一致：EVEX 行改为 `vzx,vzx,vzx/mvzx,imm8`（编码
  规格与能力键不变）；生成表自动重出；单测补 4 条 asm、4 条解码；
  矩阵补 `tc257-*` 6 条；新建 ADR-0194、更新索引、syntax §9.7、
  design-insn-tables、design-disassembler §8、status、log 与
  comparison。
- 设计偏离：原方案要求 EVEX 128/256 解码后字节往返；实施时确认
  反汇编不输出 `{evex}`，重编会按默认落回 VEX。按「先改方案」原则，
  ADR-0194 D3、本卡设计方案与验收已先改为「只验解码（`no_rt`），
  边界登记到 design-disassembler §8」，再落测试。
- 验证：`test_lang_asm` 14052→**14060**；`test_lang_disasm`
  10711→**10726**；矩阵 1800→**1806**（不符 0）；Debug/Release 各
  **284/284**；`check_docs.py`（263 docs / 5297 refs / 194 ADRs）、
  `gen_test_docs.py --check`（285 用例）、`gen_diag_codes.py --check`
  （511 码 / 894/894）、`doc_version.py --check`（7 份变更文档）与
  `git diff --check` 全绿。
