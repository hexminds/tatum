---
card_id: TC-255
title: 标量 `vgetexpss`/`vgetexpsd` 改为 SDM 的三操作数 NDS
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-02
related_adr: [ADR-0192, ADR-0146, ADR-0048]
related_task: [P8 AVX-512]
related_inv: [INV-01, INV-03, INV-04]
---

# TC-255 标量 `vgetexpss`/`vgetexpsd` 改为三操作数 NDS

## 状态

Confirmed（2026-12-02 用户要求「继续开发」，授权本批 ADR-0192 +
TC-255 的执行范围）。

## 目标

把 `vgetexpss`/`vgetexpsd` 从两操作数（vvvv 保留）改为 SDM/NASM 的
三操作数 NDS：`vgetexpss xmm1, xmm2, xmm3/m32`。旧两操作数写法改为
拒收。属语言可见行为变更（改旧字节 + 拒绝既有写法）→ L2，需要 ADR
（本批为 ADR-0192）。

## 依据

- SDM：两条指令的操作数表为 `xmm1, xmm2, xmm3/m32|m64`，编码含
  `NDS`，元组 `T4`/`T8`。
- NASM 3.02：三操作数写法给出 §改动前实测 的字节；两操作数写法拒绝。
- iced-x86：旧字节 `62 F2 7D 08 43 C1` 解成 `vgetexpss xmm0, xmm0,
  xmm1`，证明旧口径并非「无第三操作数」，而是 vvvv=0 的静默错源。
- 同族 `vgetexpsh` 已按三操作数 NDS 登记（ADR-0146），本批与其对齐。

## 改动前实测（`bits 64`）

| 源码 | 改动前 tatum | NASM 3.02 |
| --- | --- | --- |
| `vgetexpss xmm0, xmm1, xmm2` | `AS081`（expects 2） | `62 F2 75 08 43 C2` |
| `vgetexpss xmm0, xmm1, dword [rax]` | `AS081`（expects 2） | `62 F2 75 08 43 00` |
| `vgetexpsd xmm3, xmm4, xmm5` | `AS081`（expects 2） | `62 F2 DD 08 43 DD` |
| `vgetexpsd xmm3, xmm4, qword [rax]` | `AS081`（expects 2） | `62 F2 DD 08 43 18` |
| `vgetexpss xmm0, xmm1` | `62 F2 7D 08 43 C1` | 拒绝 |
| `vgetexpsd xmm0, xmm1` | `62 F2 FD 08 43 C1` | 拒绝 |

## 变更级别与理由

L2：改语言可见行为（既有两操作数写法从接受变拒收，既有字节不再由
该写法产生），属 `change-control.md` §1 的「语言可见行为」；
ADR-0192 已 Accepted。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `tools/insns.dat`：两行改为 `xmm,xmm,xmm/m32` 与 `xmm,xmm,xmm/m64`，
  编码规格加 `NDS` 与 `NOOPT`（后者关闭 NASM 的省略中位操作数展开，
  NASM 对这两条明确拒收两操作数）；能力键、元组、SAE 不变。
- `tools/xref_access.dat`：两条 `- r` 改为 `- - r`。
- `src/lang_insn_tables.h`：由 `tests/gen_insn_tables.py` 重新生成，
  不手改。
- `tests/unit/test_lang_asm.c`：反转两操作数正例/三操作数负例，改为
  四条三操作数正例（寄存器与内存各两条）＋两条两操作数负例；同步
  TC-048 段落注释。
- `tests/unit/test_lang_disasm.c`：补四条三操作数解码与一条旧字节
  （`62 F2 7D 08 43 C1` → `vgetexpss xmm0, xmm0, xmm1`）往返用例。
- `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc255-*` 六条
  （三操作数与内存形式 `same`、两操作数 `nasm_err`）。
- `docs/adr/0192-vgetexp-scalar-nds.md`、`docs/adr/README.md`。
- `docs/syntax-v0.1.md` §9.7、`docs/design-insn-tables.md`、
  `docs/development-status.md`、`docs/development-log.md`、
  `docs/comparison/nasm-gap-analysis-2026-11.md` §7。
- 本卡、`.ai/sessions/` 交接与 INDEX。

### 2. 取向

- **两条数据行改成与 `vgetexpsh` 同构的三操作数 NDS**：复用既有
  EVEX NDS 发射路径，不新增编码种类、类型词或 C 代码分支；标 `NOOPT`
  让 NASM 方言的省略中位展开不适用。
- **不保留两操作数兼容别名**：旧写法的字节语义是 vvvv=xmm0，保留它
  等于把静默错码固化成合同。
- **xref 位置随操作数表移动**：第 2 个操作数（vvvv 源）是纯寄存器，
  第 3 个才是可访存位置，故写 `- - r`。
- **反汇编靠唯一源自动跟随**：不写专门渲染逻辑；旧字节解成
  `xmm0` 源并原样往返。
- **两操作数写法落既有 `AS081`**：不新增诊断码与文案。

### 3. 兼容性与影响面

- 只影响 `vgetexpss`/`vgetexpsd` 两个助记符：三操作数从拒收变接受、
  两操作数从接受变拒收；
- 旧字节流仍可解码（第三操作数渲染为 `xmm0`）并往返，不破坏既有
  二进制；
- 不改能力键、型号、类型词、诊断码与其他助记符的字节；
- `vreduce*`/`vrndscale*` 的标量口径不在本批，仍是两操作数。

### 4. 被否决的方案与理由

- **保留两操作数兼容别名**：把 vvvv=0 的静默错源固化，SDM/NASM 也不认。
- **只改接受面、数据行不动**：NDS 必须由数据行声明，否则只能硬编码，
  违反 INV-03。
- **新增一条三操作数行、旧行留在前面**：默认匹配先命中旧行，三操作数
  仍拒收，反汇编也会二义。
- **给两操作数写法加弃用警告**：无合法历史语义可迁移，只扩大可见接口。

### 5. 验证方式

- 单测：四条三操作数正例（期望字节来自 NASM 3.02，见上表）与两条
  两操作数负例；反汇编四条解码 + 一条旧字节渲染/往返。
- 矩阵：`--filter tc255` 全部符合登记；再跑全量确认无其它条目漂移。
- 门禁：`check_insn_tables.py`、`check_docs.py`、`gen_test_docs.py
  --check`、`gen_diag_codes.py --check`、`doc_version.py --check`、
  `git diff --check`。
- 构建测试：Debug/Release 全量 CTest。

## 允许改动的文件（白名单）

- `tools/insns.dat`、`tools/xref_access.dat`
- `src/lang_insn_tables.h`（重新生成）
- `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/adr/0192-vgetexp-scalar-nds.md`、`docs/adr/README.md`
- `docs/syntax-v0.1.md`、`docs/design-insn-tables.md`
- `docs/development-status.md`、`docs/development-log.md`
- `docs/comparison/nasm-gap-analysis-2026-11.md`
- `.ai/task-cards/TC-255-*.md`、`.ai/sessions/`

## 明确禁止

- 不得保留或新增两操作数兼容别名。
- 不得新增诊断码、能力键、类型词或编码种类。
- 不得改动 `vreduce*`/`vrndscale*` 或其它助记符的操作数口径。
- 不得手改 `src/lang_insn_tables.h`。
- 不得改冻结快照 `docs/comparison/nasm-insn-coverage-audit-2026-11.md`。
- 通用禁止项见 `AGENTS.md` §8。

## 验收

- [x] 四条三操作数写法与 NASM 逐字节相同
- [x] 两操作数写法拒收，`AS081` 文案为期望 3 个操作数
- [x] 旧字节 `62 F2 7D 08 43 C1` 反汇编为 `vgetexpss xmm0, xmm0, xmm1`
      并可往返
- [x] `tc255-*` 矩阵通过，全量矩阵不符 0
- [x] syntax / design / status / log / ADR 索引/comparison 口径一致
- [x] Debug/Release 全量 CTest 通过，无新增 warning
- [x] 受控文档各只升一轮
- [ ] 提交信息含 type 前缀与编号锚点（等用户授权后提交）

## 实际改动 / 偏离项（完成后填写）

- 实际改动与白名单一致：`insns.dat` 两行改三操作数并加 `NDS`/`NOOPT`
  （同时同步该段过时注释，行数 4505→4503）；`xref_access.dat` 两条改
  `- - r`；生成表自动重出；单测改 4 正 2 负并补反汇编 5 条解码/旧字节
  与整段往返；矩阵补 `tc255-*` 6 条；文档新建 ADR-0192、更新索引、
  syntax §9.7、design、status、log 与 comparison §7。
- 验证：`test_lang_asm` 14038→**14044**；`test_lang_disasm`
  10595→**10644**；矩阵 1779→**1785**（不符 0）；Debug/Release 各
  **284/284**；`check_docs.py`（261 docs / 5265 refs / 192 ADRs）、
  `gen_test_docs.py --check`（285 用例）、`gen_diag_codes.py --check`
  （511 码 / 894/894）、`doc_version.py --check`（6 份变更文档）与
  `git diff --check` 全绿。
- 偏离项：无。`NOOPT` 是按矩阵实测补上的（NASM 方言的省略中位展开
  会把两操作数静默补成三操作数，与 NASM 拒收行为冲突），已写进
  ADR-0192 D1 与卡内方案。
