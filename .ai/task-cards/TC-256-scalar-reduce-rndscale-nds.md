---
card_id: TC-256
title: 标量 `vreduce*`/`vrndscale*` 改为三操作数 NDS，并收口标量 `vgetmant*`/`vgetexpsh` 的省略中位
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-02
related_adr: [ADR-0193, ADR-0192, ADR-0140, ADR-0131, ADR-0074]
related_task: [P8 AVX-512]
related_inv: [INV-01, INV-03, INV-04]
---

# TC-256 标量 `vreduce*`/`vrndscale*` 改为三操作数 NDS，并收口标量 `vgetmant*`/`vgetexpsh` 的省略中位

## 状态

Confirmed（2026-12-02 用户要求「继续开发」，授权本批 ADR-0193 +
TC-256 的执行范围）。

## 目标

1. 把 `vreducess/sd`、`vrndscaless/sd`、`vreducesh`/`vrndscalesh` 从
   三操作数（vvvv 保留）改为 SDM/NASM 的四操作数 NDS（目的、源 1、
   源 2/内存、imm8）；默认方言的旧写法改为拒收，NASM 方言的
   「目的兼中位」简写保留并与 NASM 同字节。
2. 给已是三操作数 NDS 的 `vgetmantss/sd/sh` 与 `vgetexpsh` 补 `NOOPT`，
   关闭 NASM 方言中 NASM 自己并不接受的省略中位展开。

属语言可见行为变更（改旧字节 + 调整接受面）→ L2，需要 ADR
（本批为 ADR-0193）。

## 依据

- SDM：六条归约/舍入标量的操作数表为 `xmm1, xmm2, xmm3/m32|m64|m16,
  imm8`，编码含 NDS；元组 `T4`/`T8`/`T2`。
- NASM 3.02：四操作数写法给出 ADR-0193 §2 的字节；三操作数简写对
  归约/舍入合法（vvvv=目的），对 `vgetmant*`/`vgetexpsh` 拒绝。
- 改动前 tatum：四操作数报 `AS081`；简写对归约/舍入把 vvvv 固定为 0，
  对 `vgetmant*`/`vgetexpsh` 静默补成目的。

## 变更级别与理由

L2：改语言可见行为（旧写法从接受变拒收、旧字节不再由该写法产生），
属 `change-control.md` §1 的「语言可见行为」；ADR-0193 已 Accepted。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `tools/insns.dat`：
  - `vreducess`/`vreducesd`/`vrndscaless`/`vrndscalesd` 四行改为
    `xmm,xmm,xmm/m32|m64,imm8` 并加 `NDS`；
  - `vreducesh`/`vrndscalesh` 两行改为 `xmm,xmm,xmm/m16,imm8` 并加 `NDS`；
  - `vgetmantss`/`vgetmantsd`/`vgetmantsh` 三行与 `vgetexpsh` 一行加
    `NOOPT`；
  - 同步第 2671–2678 行与 FP16 相关注释。
- `tools/xref_access.dat`：六条归约/舍入的 `- r -` 改为 `- - r -`。
- `src/lang_insn_tables.h`：由 `tools/gen_insn_tables.py` 重新生成，不手改。
- `tests/unit/test_lang_asm.c`：TC-048 段更新 `vreducesd`/`vrndscaless`/
  `vrndscalesd` 为四操作数正例并补 `vreducess`，补三操作数负例；TC-197
  段更新 `vreducesh`/`vrndscalesh`；同步注释。
- `tests/unit/test_lang_disasm.c`：更新 `vreducesh`/`vrndscalesh` 解码
  期望；补归约/舍入四操作数解码（含旧字节 vvvv=0 重解）与整段往返。
- `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc256-*`（四操作数与
  简写 `same`、`vgetmant*`/`vgetexpsh` 简写 `nasm_err`）。
- `docs/adr/0193-scalar-reduce-rndscale-nds.md`、`docs/adr/README.md`。
- `docs/syntax-v0.1.md` §9.7、`docs/design-insn-tables.md`、
  `docs/development-status.md`、`docs/development-log.md`、
  `docs/comparison/nasm-gap-analysis-2026-11.md`。
- 本卡、`.ai/sessions/` 交接与 INDEX。

### 2. 取向

- **六条归约/舍入改成与 `vgetexpss/sd` 同构的 EVEX NDS**：复用既有
  NDS 发射路径，不新增编码种类、类型词或 C 代码分支。
- **不标 `NOOPT`**：NASM 对归约/舍入提供「目的兼中位」简写，展开后用
  目的作 vvvv，与 NASM 逐字节一致；标 `NOOPT` 反而制造新差异。
- **`vgetmant*`/`vgetexpsh` 标 `NOOPT`**：NASM 不接受简写，tatum 不应
  自行补成目的源。
- **xref 位置随操作数表移动**：第二操作数是纯寄存器源，第三才是可访存
  位置，写 `- - r -`。
- **反汇编靠唯一源自动跟随**：旧字节解成 `xmm0` 源并原样往返。
- **旧写法落既有 `AS081`**：不新增诊断码与文案。

### 3. 兼容性与影响面

- 只影响上述十个助记符：归约/舍入四操作数从拒收变接受、默认方言的
  旧写法从接受变拒收；`vgetmant*`/`vgetexpsh` 仅 NASM 方言的简写从
  接受变拒收；
- 旧字节流仍可解码（第三操作数渲染为 `xmm0`）并往返，不破坏既有二进制；
- 不改能力键、型号、类型词、诊断码与其他助记符的字节。

### 4. 被否决的方案与理由

- **保留旧三操作数写法兼容**：把 vvvv=0 的静默错源固化，SDM/NASM 不认。
- **归约/舍入也标 `NOOPT`**：NASM 接受该简写且字节相同，标了会拒收。
- **只改数据行、不标 `NOOPT`**：NASM 方言会静默发明简写，矩阵只能留
  隐藏差异。
- **只改接受面、数据行不动**：NDS 必须由数据行声明，否则只能硬编码，
  违反 INV-03。

### 5. 验证方式

- 单测：归约/舍入四条四操作数正例（寄存器与内存）与三操作数负例；
  `vgetmant*`/`vgetexpsh` 现有四/三操作数正例保持。期望字节来自 NASM
  3.02，见 ADR-0193 §2。
- 反汇编：归约/舍入四操作数解码 + 旧字节 `xmm0` 源重解 + 整段往返。
- 矩阵：`--filter tc256` 全部符合登记；再跑全量确认无其它条目漂移。
- 门禁：`check_insn_tables.py`、`check_docs.py`、`gen_test_docs.py
  --check`、`gen_diag_codes.py --check`、`doc_version.py --check`、
  `git diff --check`。
- 构建测试：Debug/Release 全量 CTest。

## 允许改动的文件（白名单）

- `tools/insns.dat`、`tools/xref_access.dat`
- `src/lang_insn_tables.h`（重新生成）
- `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/adr/0193-scalar-reduce-rndscale-nds.md`、`docs/adr/README.md`
- `docs/syntax-v0.1.md`、`docs/design-insn-tables.md`
- `docs/development-status.md`、`docs/development-log.md`
- `docs/comparison/nasm-gap-analysis-2026-11.md`
- `.ai/task-cards/TC-256-*.md`、`.ai/sessions/`

## 明确禁止

- 不得保留或新增旧三操作数兼容别名。
- 不得给六条归约/舍入标 `NOOPT`。
- 不得新增诊断码、能力键、类型词或编码种类。
- 不得改动其它助记符的操作数口径。
- 不得手改 `src/lang_insn_tables.h`。
- 不得改冻结快照 `docs/comparison/nasm-insn-coverage-audit-2026-11.md`。
- 通用禁止项见 `AGENTS.md` §8。

## 验收

- [x] 六条归约/舍入的四操作数写法与 NASM 逐字节相同
- [x] 默认方言的旧三操作数写法拒收，`AS081` 文案为期望 4 个操作数
- [x] NASM 方言的归约/舍入简写与 NASM 逐字节相同
- [x] `vgetmant*`/`vgetexpsh` 的简写在 NASM 方言下拒收
- [x] 旧字节按 `xmm0` 源重解并可往返
- [x] `tc256-*` 矩阵通过，全量矩阵不符 0
- [x] syntax / design / status / log / ADR 索引/comparison 口径一致
- [x] Debug/Release 全量 CTest 通过，无新增 warning
- [x] 受控文档各只升一轮
- [ ] 提交信息含 type 前缀与编号锚点（等用户授权后提交）

## 实际改动 / 偏离项（完成后填写）

- 实际改动与白名单一致：`insns.dat` 六条归约/舍入改四操作数 NDS、
  四条 getmant/getexpsh 加 `NOOPT`（同步段落注释）；`xref_access.dat`
  六条改 `- - r -`；生成表自动重出；单测改/补 8 条断言、反汇编补 7 条
  解码与整段往返；矩阵补 `tc256-*` 15 条；文档新建 ADR-0193、更新索引、
  syntax §9.7、design、status、log 与 comparison §7。
- 验证：`test_lang_asm` 14044→**14052**；`test_lang_disasm`
  10644→**10711**；矩阵 1785→**1800**（不符 0）；Debug/Release 各
  **284/284**；`check_docs.py`（262 docs / 5287 refs / 193 ADRs）、
  `gen_test_docs.py --check`（285 用例）、`gen_diag_codes.py --check`
  （511 码 / 894/894）、`doc_version.py --check`（6 份变更文档）与
  `git diff --check` 全绿。
- 偏离项：无。`NOOPT` 的取舍按 NASM 接受面分两组：归约/舍入保留简写，
  `vgetmant*`/`vgetexpsh` 关闭简写，已写进 ADR-0193 D1/D2 与卡内方案。
