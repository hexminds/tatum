---
card_id: TC-235
title: APX 首批：add 的 EVEX 两操作数形式与 {evex}/{nf} 装饰符
level: L2
status: Completed
owner: funnyddq
created: 2026-12-02
related_adr: [ADR-0174]
related_task: [P21 §1]
related_inv: [INV-01, INV-02, INV-03, INV-04]
---

# TC-235 APX 首批：`add` 的 EVEX 两操作数形式与 `{evex}`/`{nf}` 装饰符

## 状态

Proposed（2026-12-02T08:12:00+08:00 用户经选项卡片选定「add 全形式」后起草）
Confirmed（2026-12-02T08:23:00+08:00 用户确认「按方案开工」，ADR-0174 同时置
Accepted）
Completed（2026-12-02T08:52:00+08:00 红→绿、四判据与文档收口完成；ADR-0174 依
实施结果修订为 0.2；2026-12-02T08:58:00+08:00 经用户授权提交 `1559b49` 并推送
origin/master）

## 目标

按 ADR-0174 D1–D6 落地第一批 APX 整数提升：`add` 的 EVEX map4 两操作数全形状
（8/16/32/64 位 × 寄存器/内存/立即数），配套 `{evex}` 与 `{nf}` 两个装饰符、
`NFOK` 行标志、以及 `EVEX.b` 由 role 推导（撤 `B1`）。反汇编侧要把
`{evex}`/`{nf}` 渲染回去，保证逐字节往返。

## 依据

- 设计章节：`docs/adr/0174-apx-integer-nf-add.md` §2（实测字节表）、§3 D1–D6
- 规范条款：XED `datafiles/apx-f/apx-evex-dec.txt` 的 `EVAPX()`
  （`MASK[0-1]==0`、`MASK[2]==NF`）、`apx-fields.txt` 的 `NF` 字段定义
- 前置实现：ADR-0143（`{vex}` 语句头前缀识别）、ADR-0170（map4 与 `NM`）、
  ADR-0172（EGPR 名字与门控）
- 取证：NASM 3.02 `-f bin` 实测，探针 `temp/probe_apx_add.py`
- 取证层级：ADR-0054 §9

## 变更级别与理由

**L2**：新增编码种类（`add` 的 EVEX map4 形式，此前该助记符只有传统与 REX
路径）、新增语言可见装饰符（`{evex}`/`{nf}`）、新增诊断码、反汇编输出格式
变化。按 `docs/process/change-control.md` §1 需 ADR，ADR-0174 已起草。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `tools/insns.dat`：在 `$group arith` 展开块之后、`test` 之前插入 12 行
  `add` EVEX 行（见 §2 形状表）。这批行必须与 `add` 的传统行**相邻**
  （生成器校验「同一助记符的形式必须相邻」），且排在传统行之后。
- `tools/gen_insn_tables.py`：
  - `FLAGS` 增 `NFOK`；`ENC_EVEX_RE` 无需改（`M4` 已存在）。
  - `InsnForm` 增 `nfok` 字段与 `.nfok` 初始化输出；`B1` 标志的处理改为
    「不写 `evexb`」——`evexb` 由 `role == NDD` 推导（见 §3）。
  - 校验：`NFOK` 只允许出现在 EVEX 形式；`NFOK` 与 `NM` 可共存。
- `src/lang_insn_tables.h`：重新生成，**不手改**（INV-02）。
- `src/lang_asm.c`：
  - 语句头装饰符识别处（现处理 `{vex}` 的分支）扩到 `{evex}`/`{nf}`/
    `{rex2}`（`{rex2}` 本批只识别并报「未实现」以外的自然拒绝，或直接归入
    批次三；实施时二选一并写进卡末偏离项）。
  - 形式过滤：`{evex}` 只允许 `kind == EVEX` 的形式命中；`{nf}` 只允许
    `nfok` 为真的形式命中，命中后把 `nf` 置真。
  - 前缀生成：`emit_evex_prefix()` 增加 `nf` 入参，`aaa = nf ? 4 : 0`；
    `evexb` 改为由 `role` 推导（`role == NDD` → b=1）。
  - 诊断：`{nf}` 落在不带 `NFOK` 的形式上 → 新码 `AS265`（文案见 §4）。
- `src/lang_disasm.c`：`parse_evex()` 之后按 `aaa` bit2 与形式 `nfok` 渲染
  `{nf}`；`ND=0 && NF=0` 的 APX 形式渲染 `{evex}`（否则重编命中传统行）。
- `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`：见 §5。
- 文档：`docs/design-insn-tables.md`（标志表加 `NFOK`、`B1` 更正）、
  `docs/syntax-v0.1.md`（装饰符清单）、`docs/keywords.md`（若诊断分级涉及）、
  `docs/development-status.md`、`docs/development-log.md`、交接记录。

### 2. 首批形状表（12 行）

| 操作数表 | 编码规格 | 备注 |
| --- | --- | --- |
| `gpr8,gprm8` | `EVEX.LIG.NFOK.NP.M4:02/r` | 8 位装载 |
| `gprm8,gpr8` | `EVEX.LIG.NFOK.NP.M4:00/s` | 8 位存储 |
| `gprW,gprmW` | `EVEX.LIG.NFOK.NP.M4:03/r` | 16/32/64 装载 |
| `gprmW,gprW` | `EVEX.LIG.NFOK.NP.M4:01/s` | 16/32/64 存储 |
| `gprm8,imm` | `EVEX.LIG.NFOK.NP.M4:80/0+ib` | |
| `gprmW,imm` | `EVEX.LIG.NFOK.NP.M4:83/0+ibs` | imm8 符号扩展 |
| `gprmW,imm` | `EVEX.LIG.NFOK.NP.M4:81/0+iz` | |

（实施时按生成器支持的写法补齐到 12 行；`W`/`pp` 由既有 `gprW` 宽度推导
负责。若 EVEX 路径不支持 `gprW` 的宽度推导，本卡退化为按 16/32/64 展开成
独立行，行数增加但不动机制——实施时把实际行数与原因写进卡末。）

### 3. 取向

- **`evexb` 由 role 推导，不新增标志**：`kind == EVEX && role == NDD` → b=1。
  撤 `B1` 后 `push2` 四条字节必须不变（`62 f4 7c 18 ff f3`），这是本卡第一道
  回归门。
- **`{nf}` 只改 `aaa` bit2，不改形式匹配顺序**：不影响 INV-04 的首匹配语义。
- **`{evex}`/`{nf}` 是过滤器不是前缀**：与 ADR-0143 的 `{vex}` 同构，命中后
  由形式自身发字节，避免「装饰符改字节」的隐式后果。
- 复用 `gprW`/`gprmW` 宽度类型词，不新增类型词。

### 4. 诊断

新增 `AS265`：`'{nf}' requires an instruction form that can suppress flags`
——落在 `adc`/`cmp`/`push2` 等不带 `NFOK` 的形式上时发；`{nf}` 与 `{k}`
并存时沿用既有 `AS213`。

### 5. 兼容性与影响面

- 合法字节：`add rax, rbx` 仍走传统行（`48 01 d8`），零变化；
  `push2`/`pop2` 族四条零变化。
- CLI 契约、配置项、Golden：不变。
- 生成物：`lang_insn_tables.h` 重生成，diff 应只含 12 行的新增与 `nfok`
  字段；`evexb` 字段值对 `push2` 四条保持 1。
- 反汇编输出格式：APX `add` 新增 `{evex}`/`{nf}` 渲染，属新增输出，不改
  既有指令的输出。

### 6. 被否决的方案与理由

- **保留 `B1` 再加 `NF`**：`add {evex} rax, rbx` 需要 `b=0`，与恒 1 冲突，
  只能再补 `B0`，两个标志表达一个位（ADR-0174 §4）。
- **NF 做成全局装饰符（不查 `NFOK`）**：`adc {evex} {nf}` 会被 tatum 编出而
  NASM 拒绝，比 NASM 宽松，违背字节判据。
- **跟随 NASM 静默忽略 `push2 {nf}`**：登记为有意偏离，本卡报 `AS265`。
- **一次性做 `arith` 八条**：`$group` 无逐成员能力位，`adc`/`sbb`/`cmp` 不能
  带 `NFOK`，必须拆显式行，diff 不可审。

### 7. 验证方式

- 红阶段：`tc235-*` 矩阵 6 正例 + 4 负例全部确认现状为拒（§2 的 tatum 现状
  表）；单元测试先写入期望字节再跑，确认失败。
- 绿阶段：逐字节对齐 ADR-0174 §2 表；另加 `r8`/`r9`、`rsi`/`rdi` 交叉。
- 往返：`62 f4 fc 08 03 c3` ⇄ `{evex} add rax, rbx`；
  `62 f4 fc 0c 03 c3` ⇄ `{nf} add rax, rbx`；`aaa = 1/2/3` 仍退 `db`。
- 回归：`push2`/`pop2` 族四条字节不变。
- 生成物：`gen_insn_tables.py --check`、`check_insn_tables.py`、
  审计 `--check` 逐字节一致。
- 全量：Debug/Release 各 284/284、0 warning；三判据不退化；文档门禁全绿。

## 文件白名单

`tools/insns.dat`、`tools/gen_insn_tables.py`、`src/lang_insn_tables.h`（生成）、
`src/lang_asm.c`、`src/lang_disasm.c`、`tests/unit/test_lang_asm.c`、
`tests/unit/test_lang_disasm.c`、`tests/compare_nasm/nasm_syntax_matrix.py`、
`docs/design-insn-tables.md`、`docs/syntax-v0.1.md`、`docs/development-status.md`、
`docs/development-log.md`、`docs/adr/0174-apx-integer-nf-add.md`、
`.ai/sessions/`、`.ai/task-cards/TC-235-apx-add-evex-nf.md`。

## 后续（不属于本卡）

role=4/5 与三操作数 NDD（批次二）、`{rex2}` 与 EGPR 自动选择及 `add rax, r16`
截断修复（批次三）、`arith` 其余成员（批次四）——见 ADR-0174 §6。

## 实际改动 / 偏离项（完成后填写）

- 实际改动（2026-12-02T08:52）：
  - `tools/gen_insn_tables.py`：`FLAGS` 去 `B1`、加 `NFOK` 与 `SEL`；
    `Form.__init__` 与生成物模板加 `nfok`/`sel` 两个字段；`evexb` 改在构造时
    推导（`kind == 6 && role == NDD && map == M4`）；校验 `NFOK` 只能出现在
    EVEX 形式。
  - `tools/insns.dat`：`add` 从 `$group arith` 拆出（组定义去掉 `add` 成员，
    其余七个成员不变），11 行传统形式按模板逐行显式书写，其后紧贴 8 行 EVEX
    形式（4 装载 `02`/`03`、4 存储 `00`/`01` + `/s`），全部带
    `EVEX.LIG.NFOK.SEL.NM.NP.M4`（16/32/64 位另加 `66` 或 `W`）。
  - `src/lang_asm.c`：`Asm` 加 `enc_evex`/`enc_nf`；`vex_prefix_at()` 改为
    `head_prefix_at()` 返回位掩码（1=vex、2=evex、4=nf）；`asm_body()` 的前缀
    循环对两种方言都收（`{vex}` 仍限 NASM）；`extract_tail_decorator()` 支持
    助记符之后的位置（切片前移或整片摘除）；`enc_insn_db()` 加三处过滤
    （`enc_evex` 只选 `kind == 6`、`enc_nf` 只选 `nfok`、`sel` 无装饰符即跳过）
    与两条前置诊断；`mask = enc_nf ? 4 : 0`。
  - `src/lang_disasm.c`：`render_kind6()` 按 `aaa & 4 && map == 4` 判 NF、按
    `nf && !nfok` 拒解；`nomask` 与掩码渲染的位宽改 `nf ? 3 : 7`；助记符前
    渲染 `{nf} ` 或 `{evex} `。
  - `src/diag_codes.def` + 生成表 + `docs/diagnostics.md`：新增 `AS265`、
    `AS266`。
  - `tests/unit/test_lang_asm.c` +35 项、`tests/unit/test_lang_disasm.c` +41 项、
    `tests/compare_nasm/nasm_syntax_matrix.py` +12 条（8 正例 + 4 负例）。
  - 文档：`docs/adr/0174-...md`（0.1→0.2，D4/D5 与 §4/§5/§7 按实施修订）、
    `docs/adr/README.md` 索引行、`docs/design-insn-tables.md` 本批记录、
    `docs/syntax-v0.1.md` 的 APX 段与装饰符句、`development-status.md` 第 207 条
    与计数表、`development-log.md` 条目、本卡。
- 验证：红阶段 7 种写法全拒（`AS122`/`AS165`/`AS081`）；绿阶段
  `add {evex} rax, rbx` = `62 f4 fc 08 03 c3`、`{nf}` 版 = `62 f4 fc 0c 03 c3`，
  8 条形状与 NASM 逐字节一致，`push2`/`pop2` 四条与 `add rax, rbx`（`48 01 d8`）
  字节不变；往返 `62 f4 fc 08 03 c3` ⇄ `{evex} add rax, rbx`、
  `62 f4 fc 0c 03 c3` ⇄ `{nf} add rax, rbx`。`test_lang_asm` 12991→**13026**、
  `test_lang_disasm` 8099→**8140**，矩阵 1343→**1355**（1324 逐字节相同、
  1329 条 NASM 通过、不符 0）；诊断码 505→**507**、调用点 881→**883**；
  形式 3531→**3539**、助记符 1713 / 键 103 不变；`gen_insn_tables.py --check`、
  `check_insn_tables.py`、审计 `--check` 均一致；Debug/Release 各 **284/284**、
  0 warning；文档门禁全绿（242 份 / 4776 处 ID 引用 / 174 条 ADR）。
- 偏离项（均先改 ADR-0174 再落实现，ADR 已升 0.2）：
  1. **落点由「组展开块之后」改为「拆组」**。§2 的落点在实施时不可行：`$group`
     按「成员 × 模板」交错展开，EVEX 行插组前报 `forms of 'add' must be
     consecutive`、插组后报 `EVEX form ... must follow the non-EVEX form`。
     代价是 `arith` 少一个成员、`add` 传统行改为显式书写、生成物里 `add` 之后
     的形式下标整体后移（语义不变）。
  2. **行数 12 → 8**：`gprW`/`gprmW` 在 EVEX 路径不通（`gprmW` 反汇编解不出宽度、
     `rm64` 对显式 `qword` 报 `AS120`），16/32/64 必须逐档写；而立即数形状
     （`+ibs`/`+iz`）整体推迟——EVEX 路径此前没有任何 `+ib` 行，属新机制。
     故装载 4 行 + 存储 4 行，形式 3539 而非 3543。
  3. **role=4/5 未实现**：批次一没有三操作数数据行，先定义 role 会是死代码，
     移入批次二与数据行同批落地（ADR-0174 D4 已修订）。
  4. **`{rex2}` 未识别**：§1 曾列「`{rex2}` 本批只报自然拒绝或归入批次三」，
     实际归入批次三，本批不识别该装饰符（报既有 `AS165`）。
  5. **新增诊断码 `AS266`**：方案只列了 `AS265`，实施中发现 `{evex}` 也需要
     对应诊断（`lea {evex}` 两侧都拒但码不同），补一条并在矩阵登记 `nasm_err`。
  6. **文件白名单扩充**：`src/diag_codes.def`、`src/diag_codes_table.h`、
     `docs/diagnostics.md`（新增诊断码的必需同改）、`docs/adr/README.md`
     （ADR 索引）、`docs/design-insn-tables.md`、`docs/syntax-v0.1.md`
     （方案已列前两者之外的其余项；诊断码三份是方案遗漏）。

