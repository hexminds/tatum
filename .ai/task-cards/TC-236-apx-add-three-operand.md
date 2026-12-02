---
card_id: TC-236
title: APX 批次二：add 的三操作数 ND 形式（role=4/5 与 NOOPT）
level: L2
status: Completed
owner: funnyddq
created: 2026-12-02
related_adr: [ADR-0175]
related_task: [P21 §2]
related_inv: [INV-01, INV-02, INV-03, INV-04]
---

# TC-236 APX 批次二：`add` 的三操作数 ND 形式（role=4/5 与 `NOOPT`）

## 状态

Proposed（2026-12-02T09:20:00+08:00 起草）
Confirmed（2026-12-02T09:23:00+08:00 用户经选项卡片选「确认，开工」，ADR-0175
同时置 Accepted）
Completed（2026-12-02T09:23:00+08:00 红→绿、四判据与文档收口完成；ADR-0175
按实测修订 D5/D6；2026-12-02T09:37:00+08:00 经用户授权提交 `84b83da` 并推送
origin/master）

## 目标

按 ADR-0175 D1–D7 落地 APX 三操作数 ND：`add` 的 8 条 EVEX map4 形式
（4 宽度 × NDD3/NDM 两种位置分配），配套 role=4/5、编码器与反汇编的索引表、
`NOOPT` 行标志（守 ADR-0074 D3 的可省略操作数规则），并保证 `add rax, rbx`
仍走传统编码 `48 01 d8`。

## 依据

- 设计章节：`docs/adr/0175-apx-add-three-operand-nd.md` §2（实测字节表）、
  §3 D1–D8、§4（否决方案）
- 上游：S-02 NASM 3.02 `-f bin` 实测（`temp/probe_apx_nd.py`，19 例）；
  S-11 MASM 14.52 的 `add rax,rbx,1` 与 `add rax,rbx,rcx` 字节作第二旁证
- 前置实现：ADR-0174（`NFOK`/`SEL`/`{evex}`/`{nf}`）、ADR-0074 D3（可省略
  操作数）、ADR-0170（map4）、ADR-0054（取证层级）

## 变更级别与理由

**L2**：新增编码种类（三操作数 ND）、扩 role 词汇表（4/5）、收窄既有语言
规则（可省略操作数的触发条件）、反汇编新增三操作数渲染。按
`docs/process/change-control.md` §1 需 ADR，ADR-0175 已起草。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `tools/gen_insn_tables.py`
  - `ROLE` 增 `"NDD3": 4`、`"NDM": 5`；`FLAGS` 增 `NOOPT`。
  - `Form` 增 `noopt` 字段与 `.noopt = 1` 初始化；`InsnForm` 生成物模板同步。
  - 校验：role 4/5 要求 3 操作数、禁 `/s`、禁 `+ib`；role 4 的 `op1` 必须是
    寄存器类型、`op2` 必须 r/m 可用；role 5 反之；两者都要求 `map == M4`。
  - `evexb` 推导扩到 role 4/5（仍限 `map == M4`）。
  - **漏标兜底**：`role != 0` 且 3 操作数且 `op0` 是 GPR 类型但没写 `NOOPT`
    时 `fail()`（ADR-0175 §7）。
- `tools/insns.dat`：`add` 的两操作数 EVEX 8 行之后追加三操作数 8 行
  （见 §2 形状表），必须与 `add` 其余形式相邻。
- `src/lang_insn_tables.h`：重生成，不手改（INV-02）。
- `src/lang_asm.c`
  - role → `reg_idx/rm_idx/vvvv_idx` 的静态表（D2），替换现有条件链；
    role 4：`reg=1、rm=last、vvvv=0`；role 5：`reg=last、rm=last-1、vvvv=0`。
  - `reg_field` 取 `ops[reg_idx]`（不再固定 `ops[0]`）。
  - `vvvv` 源类型校验（`AS214`）的 role 集合扩到 4/5，`vsrc` 取 `op0`。
  - 可省略操作数规则（ADR-0074 D3 段）加 `&& !f->noopt`。
- `src/lang_disasm.c`：`render_kind6()` 的索引同样按表；三操作数逐位渲染。
- `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`。
- `docs/`：ADR-0175 置 Accepted（按实施修订）、ADR 索引、指令表设计记录、
  语法规范 APX 段、状态计数、编年、本卡、交接。

### 2. 形状表（8 行）

| 助记符形式 | 编码 | role | flags |
| --- | --- | --- | --- |
| `add gpr8,r8,r8/m8` | `M4:02/r` | 4 | `EVEX.LIG.NFOK.NOOPT.NM.NP` |
| `add gpr16,r16,r16/m16` | `M4:03/r` | 4 | `…66…` |
| `add gpr32,r32,r32/m32` | `M4:03/r` | 4 | `…NP…` |
| `add gpr64,r64,r64/m64` | `M4:03/r` | 4 | `…W…` |
| `add gpr8,m8,r8` | `M4:00/r` | 5 | `…NP…` |
| `add gpr16,m16,r16` | `M4:01/r` | 5 | `…66…` |
| `add gpr32,m32,r32` | `M4:01/r` | 5 | `…NP…` |
| `add gpr64,m64,r64` | `M4:01/r` | 5 | `…W…` |

形式 3539 → **3547**；助记符 1713、能力键 103 不变。

### 3. 红阶段（先证伪现状）

在改任何代码前确认：`add rax, rbx, rcx`、`add rax, [rbx], rcx`、
`add al, [rbx], cl`、`add {nf} rax, rbx, rcx` 四种写法当前**全部被拒**
（预期「操作数过多」类诊断），且 `add rax, rbx` 为 `48 01 d8`。

### 4. 绿阶段与验收

- 8 条形状与 NASM 逐字节相同（§2 表右列）；`{nf}` 三种组合同字节；
- `add rax, rbx` **仍为 `48 01 d8`**（`NOOPT` 生效的唯一外部证据），
  `--syntax=nasm` 下同样如此；
- 往返：`62 f4 fc 18 03 d9` ⇄ `add rax, rbx, rcx`、
  `62 f4 fc 18 01 0b` ⇄ `add rax, [rbx], rcx`、
  `62 f4 7c 1c 02 d9` ⇄ `{nf} add al, bl, cl`；
- 负例：`add [rax], rbx, rcx` 被拒（NASM 也拒）；
- BMI2 四条（`shlx`/`shrx`/`sarx`/`bzhi`）不退化（role 3 回归）；
- 四判据：矩阵 + Debug/Release CTest + 审计 `--check` + `check_insn_tables.py`，
  另加宏矩阵 186 与语料 71/71 不退化。

## 风险与偏离预案

- **`NOOPT` 兜底规则误伤向量形式**：兜底只在「`op0` 是 GPR 类型」时触发，
  AVX-512 的三操作数形式 `op0` 都是向量类型，不会命中；若实测有例外，
  退回到「显式白名单」并把例外写进 ADR。
- **索引表偏离**：若反汇编侧按表取索引后 `{k}` 掩码渲染或 VSIB 变址出现
  回归，先只改 `render_kind6()` 的 4/5 两个分支，不动 role 0–3。
- **行数变化**：若 `r8/m8` 在 role=4 的 `rm` 位置不接受显式宽度词（与首批
  `AS120` 同类），改用 `r8` 与 `m8` 拆两行，形式数 +4 并回写 ADR。
- **审计计数**：`add` 形式数从 19 涨到 27，审计报告重生成后 `--check` 必须
  逐字节一致；若候选数变化，按 ADR-0115 D5 逐条复核后再登记。

## 实际改动 / 偏离项（完成后填写）

- 实际改动（2026-12-02T09:23）：
  - `tools/gen_insn_tables.py`：`ROLE` 增 `NDD3`=4、`NDM`=5 与
    `ROLE_APX_ND = (2, 4, 5)`；`FLAGS` 增 `NDD3`/`NDM`/`NOOPT`；`Form` 增
    `noopt` 字段与 `.noopt = 1` 初始化；role 推导链补 NDD3/NDM 两支；
    role 互斥校验从「NDS/NDD 两两」改为「五个 role 标志任取其一」；
    role 4/5 的校验（恰 3 操作数、禁 `/s`/`+ib`、reg 与 rm 各归其位、`op0`
    必须寄存器、只允许 `map M4`）；`evexb` 推导由 `role == NDD` 改为
    `role in ROLE_APX_ND`；APX 三操作数漏标 `NOOPT` 即 `fail()`。
  - `tools/insns.dat`：`add` 的两操作数 EVEX 8 行之后追加三操作数 8 行
    （NDD3：`02`/`03`；NDM：`00`/`01`；16 位 `66`、64 位 `W`），全部带
    `EVEX.LIG.<role>.NFOK.NOOPT.NM.<pp>.M4`。形式 3539→**3547**。
  - `tools/xref_access.dat`：`add` 拆成 `add:2`（`x r`）与 `add:3`（`x r r`）
    ——访存分类表按操作数个数区分，否则生成器报「has 2 operand counts」。
  - `src/lang_asm.c`：`rm_idx` 对 role 3/5 前移一格；`reg_idx` 按 role 取
    （4→1、5→last）；`reg_field` 由 `ops[0]` 改为 `ops[reg_idx]`；`vvvv`
    对 role 2/4/5 取 `op0`；`AS214` 的 vvvv 源校验覆盖 role 1–5；装饰符
    目的索引对 role 2/4/5 取 `vvvv_idx`；可省略操作数规则跳过 `f->noopt`。
  - `src/lang_disasm.c`：`render_kind6()` 的 `reg_idx`/`rm_idx`/`vvvv_idx`
    与编码器同表；`dest_idx` 对 role 2/4/5 取 `vvvv_idx`；`bcst` 判据加
    `&& !f->evexb`（ND 的 `b` 不是广播）。
  - `tests/unit/test_lang_asm.c` +45 项、`tests/unit/test_lang_disasm.c`
    +79 项、`tests/compare_nasm/nasm_syntax_matrix.py` +15 条（11 正例 +
    4 负例）。
  - 文档：ADR-0175（0.1，Proposed→Accepted，D5/D6/§5/§7 按实施修订）、
    ADR 索引行、指令表设计记录、语法规范 APX 段、状态计数与第 208 条、
    编年条目、本卡、交接。
- 验证：红阶段 `add rax, rbx, rcx` / `add rax, [rbx], rcx` / `add al, [rbx], cl`
  / `add {nf} rax, rbx, rcx` 四例全报 `AS081`；绿阶段八条形状与 `{nf}` 三种
  组合逐字节相同，`add rax, rbx` 两种方言都是 `48 01 d8`；往返
  `62 f4 fc 18 03 d9` ⇄ `add rax, rbx, rcx`、
  `62 f4 fc 18 01 0b` ⇄ `add rax, qword [rbx], rcx`、
  `62 f4 7c 1c 02 d9` ⇄ `{nf} add al, bl, cl` 闭合；`test_lang_asm` 13026→
  **13071**、`test_lang_disasm` 8140→**8219**；矩阵 1355→**1370**（1335
  逐字节相同、1340 条 NASM 通过、不符 0）；形式 3539→**3547**；Debug/Release
  各 **284/284**、0 warning；审计 1268/10/599 与 `--check` 一致；宏矩阵 186
  （183 same）、语料 71/71；`gen_insn_tables.py --check` 与
  `check_insn_tables.py` 通过。
- 偏离项（均先改 ADR-0175 再落实现）：
  1. **`NOOPT` 漏标兜底条件收窄**。方案原写「`role != 0` 且三操作数且 `op0`
     是 GPR 类型」，实测会误伤 BMI2（`bzhi`/`sarx`/`shlx` 合法依赖可省略
     规则），改为「`kind == EVEX && map == M4 && role != 0 && 操作数 ≥ 3`」。
  2. **`bcst` 判据补 `!f->evexb`**。方案只提「三操作数不渲染 `{evex}`」，
     没覆盖「ND + 内存」被当成广播：`add rax, [rbx], rcx` 一度退成 5 字节
     `db`，补判据后闭合。
  3. **`xref_access.dat` 拆档**。方案的文件白名单漏了访存分类表；`add` 同时
     有 2/3 操作数形式，生成器要求写成 `add:2` / `add:3`。
  4. **未单独立卡的能力**：`add rax, r16, rbx` = `62 e4 fc 18 03 c3` 顺带
     成立（EGPR 走 vvvv 的 bit4），属批次四的意外收获，本卡只加了一条
     探针记录，没有加测试与 ADR 条目——批次四处理 `{rex2}` 自动选择时一并
     收口。

