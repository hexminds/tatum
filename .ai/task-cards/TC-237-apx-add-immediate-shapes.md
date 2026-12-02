---
card_id: TC-237
title: APX 批次三：add 的立即数形状（EVEX map4 的 ibs/iz）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-02
related_adr: [ADR-0176]
related_task: [P21 §2]
related_inv: [INV-01, INV-02, INV-03, INV-04]
---

# TC-237 APX 批次三：`add` 的立即数形状（EVEX map4 的 `ibs`/`iz`）

## 状态

Proposed（2026-12-02 起草；同日用户经选项卡片选「确认，开工」，ADR-0176
同时置 Accepted；裸内存宽度口径确认为「要求显式宽度」）

## 目标

按 ADR-0176 D1–D6 落地 APX `add` 的立即数形状：两操作数 `{evex}`/`{nf}`
的 7 行（`80 /0+ib`、`83 /0+ibs`、`81 /0+iz`）与三操作数 ND 的 7 行
（role=2、`NOOPT`），并让 EVEX 尾随立即数支持 `ibs`/`iz` 的选择、发射与
反汇编宽度；同时保证 `add rax, 1` 仍走传统编码、`add rax, rbx` 仍走传统
两操作数编码。

## 依据

- 设计章节：`docs/adr/0176-apx-add-immediate-shapes.md` §2（实测字节表）、
  §3 D1–D6、§4（否决方案）
- 上游：S-02 NASM 3.02 `-f bin` 实测（`temp/probe_apx_imm.py` 与
  `temp/probe_apx_imm2.py`，40+ 例）
- 前置实现：ADR-0175（role 2、`NOOPT`、三操作数 ND）、ADR-0174（`SEL`/
  `NFOK`/`{evex}`/`{nf}`）、ADR-0074 D3、ADR-0025 D2/D3、ADR-0054 D8

## 变更级别与理由

**L2**：新增编码种类（EVEX 尾随 `ibs`/`iz`）、新增 4 个类型词、改匹配期
选择与反汇编宽度、新增语言可见形式（`{evex}` 立即数与三操作数立即数）。
按 `docs/process/change-control.md` §1 需 ADR，ADR-0176 已起草。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `tools/gen_insn_tables.py`
  - `TYPE_WORDS` 增 `r8/m8!`、`r16/m16!`、`r32/m32!`、`r64/m64!`
    （宽度固定 + `F_MEM_REQ`，服务「寄存器或内存、内存必须显式宽度」）。
  - `ENC_EVEX_RE` 的立即数后缀扩到 `+ib`/`+ib2`/`+ibs`/`+iz`；EVEX 分支
    为 `+ibs`/`+iz` 设 `ib=1` 与 `imm = IMM_CODES[...]`（`+ib` 保持
    `imm=0`）。
  - 校验：`+ibs`/`+iz` 只允许 kind 6、末位操作数必须是 `imm`、rm 侧是
    `/0`；其余 kind 4 的 `ibs`/`iz` 行为不变。
  - `imm_short_flag()` 从 kind 4 扩到 kind 6（peer 要求同 kind 且
    `imm == ibs`、操作数类型兼容），让 `81/iz` 行能被反汇编标 `strict`。
  - `InsnForm.imm` 的生成物注释补 kind 6。
- `tools/insns.dat`：`add` 的 APX 三操作数 8 行之后追加 14 行（§3 形状表），
  必须与 `add` 其余形式相邻且 `83` 行在 `81` 行之前。
- `src/lang_insn_tables.h`：重生成，不手改（INV-02）。
- `src/lang_asm.c`
  - `match_gpr_desc()` 的内存分支：宽度缺失且类型带 `OPF_MEM_REQ` 时返回
    `MATCH_NEED_SIZE`（此前该标志只在 `match_vpath_desc()` 生效）。
  - `insn_imm_selectable()`：`f->ib` 分支只处理 `f->imm == 0` 的 SSE 尾随
    imm8；`ibs`/`iz` 走既有 `f->imm` 逻辑（`ibs` 用
    `imm8_ext_fits(v, imm_target_width(a, gw))` 择优）；kind 6 的 `iz`
    在 `strict` 校验时按「16 位操作数 2 字节、其余 4 字节」判，让
    `strict word 0x7f` 能选回 16 位的 `81` 行。
  - `emit_trailing_imm()`：按 `f->imm` 分派——`ibs` 写 1 字节并在越界时报
    `AS023`；`iz` 按 `gw == 2 ? 2 : 4` 写、按 16/32 位判值域，64 位操作数
    仍要求 `(int32_t)v == v`（`AS200`）；其余保持既有 imm8 语义。
- `src/lang_disasm.c`
  - `render_kind6()`：尾随立即数宽度按 `f->imm` 取（`ibs` → 1，
    `iz` → `pp == 66 ? 2 : 4`，其余 → 1），`render_imm()` 用该宽度。
  - `imm_short` 渲染路径沿用（小值输出 `strict word/dword`）。
- `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`。
- `docs/`：ADR-0176 置 Accepted、ADR 索引、指令表设计记录、语法规范 APX
  段与 §9.7 偏离清单、状态计数、编年、本卡、交接。

### 2. 形状表（14 行）

| 助记符形式 | 编码 | role | flags |
| --- | --- | --- | --- |
| `add r8/m8!,imm` | `M4:80/0+ib` | 0 | `EVEX.LIG.NFOK.SEL.NM.NP` |
| `add r16/m16!,imm` | `M4:83/0+ibs` | 0 | `…66…` |
| `add r32/m32!,imm` | `M4:83/0+ibs` | 0 | `…NP…` |
| `add r64/m64!,imm` | `M4:83/0+ibs` | 0 | `…W…` |
| `add r16/m16!,imm` | `M4:81/0+iz` | 0 | `…66…` |
| `add r32/m32!,imm` | `M4:81/0+iz` | 0 | `…NP…` |
| `add r64/m64!,imm` | `M4:81/0+iz` | 0 | `…W…` |
| `add gpr8,r8/m8,imm` | `M4:80/0+ib` | 2 | `EVEX.LIG.NDD.NFOK.NOOPT.NM.NP` |
| `add gpr16,r16/m16,imm` | `M4:83/0+ibs` | 2 | `…66…` |
| `add gpr32,r32/m32,imm` | `M4:83/0+ibs` | 2 | `…NP…` |
| `add gpr64,r64/m64,imm` | `M4:83/0+ibs` | 2 | `…W…` |
| `add gpr16,r16/m16,imm` | `M4:81/0+iz` | 2 | `…66…` |
| `add gpr32,r32/m32,imm` | `M4:81/0+iz` | 2 | `…NP…` |
| `add gpr64,r64/m64,imm` | `M4:81/0+iz` | 2 | `…W…` |

形式 3547 → **3561**；助记符 1713、能力键 103 不变；类型词 91 → **95**。

### 3. 红阶段（先证伪现状）

改任何代码前确认：`add {evex} rax, 1`、`add {nf} rax, 1`、
`add rax, rbx, 1`、`add rax, [rbx], 1`、`add al, bl, 0x12` 全部被拒；
`add rax, 1` 为 `48 83 c0 01`；`add rax, rbx` 为 `48 01 d8`。

### 4. 绿阶段与验收

- §2 的 14 条形状与 NASM 逐字节相同；`0x7f`/`0x80`/`-1`/`0xff` 的择优
  边界一致（`83` vs `81`）；`{nf}` 三种组合字节正确。
- `add rax, 1` 仍为 `48 83 c0 01`、`add rax, rbx` 仍为 `48 01 d8`
  （默认与 `--syntax=nasm` 两种方言；`NOOPT` 生效的唯一外部证据）。
- `add {evex} [rax], 1` 报 `AS119`（内存必须显式宽度）；
  `add rax, [rbx], 1` 可省略源宽度。
- 往返五例闭合（ADR-0176 §5），含 `81` 小值的 `strict word/dword`。
- 负例：`add [rax], rbx, 1` 被拒；`add ax, bx, 0x10000` 报 `AS023`；
  `add rax, rbx, 0x123456789` 报 `AS200`/`AS023`。
- 回归：VEX/EVEX 既有 `+ib` 行、BMI2 四条、传统 `add` 全形状不变。
- 四判据：对拍矩阵 + Debug/Release CTest + 审计 `--check` +
  `check_insn_tables.py`；另加宏矩阵与语料不退化。

## 风险与偏离预案

- **`imm` 字段共用**：若既有 EVEX `+ib` 行因 `imm != 0` 走进新分支，退回
  「为 kind 6 新增独立字段」并先改 ADR。
- **`OPF_MEM_REQ` 在 GPATH 的新行为**：若误伤既有类型词（当前只有
  `mN!` 家族带该标志且都是 VPATH），把检查限定为新增的 `rN/mN!` 四个词。
- **`imm_short_flag` 扩到 kind 6**：若把非 APX 的 EVEX 行标上 `strict`，
  限定 peer 的 `map == M4` 并回写 ADR。
- **裸内存缺省与 NASM 不一致**：属故意收紧，登记偏离，不改行为。
- **审计计数**：`add` 形式数 3547 → 3561，审计报告重生成后 `--check`
  必须逐字节一致。

## 实际改动 / 偏离项（完成后填写）

- **生成器**：`TYPE_WORDS` 末尾追加 `r8/m8!`、`r16/m16!`、`r32/m32!`、
  `r64/m64!`（`F_MEM_REQ`，宽度固定）；`ENC_EVEX_RE` 接 `+ibs`/`+iz`；
  EVEX 分支为二者设 `ib=1` 与 `imm = IMM_CODES[...]`，`+ib`/`+ib2` 保持
  `imm=0`；校验要求 kind 6、`/N`、末位 `imm`；`imm_short_flag()` 扩到
  kind 6；`InsnForm.imm` 的生成物注释补 kind 6。
- **数据行**：`add` 的 APX 三操作数 8 行之后追加 14 行（7 条两操作数
  `SEL`/`NFOK`/`NM`，7 条三操作数 role=2 + `NOOPT`）；`insns.dat` 文件头
  的 EVEX 语法与 `+ibs`/`+iz` 说明同步。形式 3547→**3561**、类型词
  91→**95**、数据行 4355→**4369**。
- **编码器**：`match_gpr_desc()` 内存宽度缺失且 `OPF_MEM_REQ` 时返回
  `MATCH_NEED_SIZE`；`insn_imm_selectable()` 的 `f->ib` 分支只留给
  `f->imm == 0`，kind 6 的 `iz` 在 `strict` 校验时按「16 位 2 字节、
  其余 4 字节」；`emit_trailing_imm()` 增 `gw` 参数，按 `imm` 分派
  `ibs`/`iz` 的宽度与值域（`AS023`/`AS200`）。
- **反汇编**：`render_kind6()` 尾随立即数宽度按 `f->imm` 取（`iz` →
  `pp == 66 ? 2 : 4`），`strict` 由既有 `imm_short` 路径输出。
- **测试**：`test_lang_asm` 13071→**13149**、`test_lang_disasm`
  8219→**8291**、语法矩阵 1370→**1393**（nasm 1361、逐字节同 1350、
  mismatch 0）；红阶段五种写法全被拒，绿阶段与 NASM 逐字节相同，
  往返六例闭合。
- **偏离项**：无实现与设计不符之处。D5 在实现前补充了 kind 6 `iz` 的
  `strict` 宽度判据（否则 `strict word 0x7f` 无法重编），已写入 ADR-0176
  D5 与 §7；GPR `81/iz` 的同类缺口按 ADR §7 登记为不修。
- **验证**：Debug/Release CTest 各 **284/284**、诊断 **885/885**、
  `gen_insn_tables.py --check` / `check_insn_tables.py` / 审计 `--check` /
  `check_docs.py` / `gen_test_docs.py --check` / `doc_version.py --check`
  全绿；宏矩阵 186（183 same）、语料 71/71 不退化。

