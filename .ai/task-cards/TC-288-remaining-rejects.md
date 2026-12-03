---
card_id: TC-288
title: 剩余 reject 收口（XOP 长形式/VEX-256/标量三操作数/32 位系统）
level: L1
status: Confirmed
owner: funnyddq
created: 2026-12-03
confirmed: 2026-12-03
related_adr: -（复用既有编码种类；SSE 形式新增 `N64` 旗标）
related_task: 形式级缺口审计（TC-283）§10 剩余 reject
related_inv: INV-01, INV-03, INV-04
---

# TC-288 剩余 reject 收口

## 目标

形式审计剩余 187 条 reject 中，除 NASM 宽松与已定非目标外的真实缺口：

1. XOP 长形式 `vphaddbd/bq/bw/dq/ubd/ubq/ubw/udq/uwd/uwq/wd/wq`、
   `vphsubbw/dq/wd` 的省略源单操作数形式（15 行）。
2. `vdpps ymm`、`vmovntdqa ymm/zmm`、`vinsertf32x4/i32x4 ymm`、
   `vextractf32x4/i32x4 ymm`。
3. 标量 `vmovss/sd/sh` 的两操作数内存形式被省略源展开遮挡；
   `vcmpsh`、`vrcpsh`、`vrsqrtsh` 的三操作数/省略源形式。
4. `pextrw m16,xmm,imm8` 的 SSE4.1 存储形式。
5. `invept/invvpid/vmread/vmwrite` 的 32 位形式（SSE 形式新增
   `N64` 模式旗标）。

## 分类结论（不做的部分）

- NASM 宽松别名（审计 §4.2 口径）：`bswap ax`、`extractps/
  pextrb/w/d` 的 r64、`movd mm,r64`、`movmskps/pd`/`vpmovmskb`
  的 r64、`pextrw/pinsrb/w` 的 8/16/64 位 GPR、`pop cs`、
  `vpbroadcastb/w` 的 reg8/16/64、`vpextr*/vpinsr*` 的 GPR 宽度。
- 32 位模式接受 B64/EVEX 指令：AMX `tmm` 族与 `vpinsrq` 由 NASM
  放行，本仓继续报 `AS234`（B64 语义）。
- 非目标（既有决定）：`mwait/mwaitx/tpause/umwait` 显式寄存器、
  隐式 `xmm0` 别名。
- 后续独立卡：`rdmsr/urdmsr/uwrmsr` 的 imm32 形式（需 VEX map7）
  与 APX `push/pop reg64,reg64` 的 ND 形式。

## 设计方案

### 1. 改动点与文件

- `tools/insns.dat`：
  - 15 行 XOP 单操作数（同操作码，紧跟两操作数行）。
  - `vdpps ymm,ymm,ymm/m256,imm8`（`VEX.NDS.L1.66.0F3A:40/r+ib`）。
  - `vmovntdqa ymm,ymm/m256`（`VEX.66.0F38:2A/r`，avx2）；
    `vmovntdqa zmm,zmm/m512`（`EVEX.66.0F38:2A/r.TFV`，avx512f）。
  - `vinsertf32x4/i32x4 ymm,ymm,xmm/m128,imm8`
    （`EVEX.L1.NDS.66.0F3A:18/38/r+ib.T16`）。
  - `vextractf32x4/i32x4 xmm/m128,ymm,imm8`
    （`EVEX.L1.66.0F3A:19/39/s+ib.T16`）。
  - `vmovss/sd/sh`：3 操作数 NDS 行加 `NOOPT`；新增两操作数
    `xmm,xmm` 的 `NDD` 行（VEX 用于 ss/sd，EVEX 用于 ss/sd/sh）。
  - `vcmpsh k,xmm/m16,imm8`（`EVEX.NDD.LIG.F3.0F3A:C2/r+ib.T2`），
    既有 4 操作数行加 `NOOPT`。
  - `vrcpsh/vrsqrtsh xmm,xmm,xmm/m16`
    （`EVEX.NDS.LIG.66.M6:4D/4F/r.T2`）。
  - `pextrw m16,xmm,imm8`（`SSE.66.0F3A:15/r+ib`，sse41）。
  - `invept/invvpid r32,m128`、`vmread r32/m32,r32`、
    `vmwrite r32,r32/m32`，全部带 `SSE.N64.`。
- `tools/gen_insn_tables.py`：`FLAGS` 增 `N64`，VEX/XOP/SSE 分支
  从旗标置 `n64`（C 匹配层已支持 `f->n64`）。
- `tools/xref_access.dat`：`vcmpsh`/`pextrw` 等新增组合按需补键。
- `tests/unit_tests.py`、`tests/compare_nasm/nasm_syntax_matrix.py`。
- `docs/comparison/insn-form-gap-audit-2026-12.md` §11。
- `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`。

### 2. 取向

- 纯数据行为主；`N64` 只用于四个 32 位系统形式。
- 标量 move 的省略源遮挡用 `NOOPT` + 两操作数 `NDD` 行解决：
  `NDD` 的 `vvvv = op0` 正是 NASM 两操作数寄存器的字节，
  两操作数内存则命中既有非 NDS 行（`vvvv` 保留）。
- XOP 单操作数与 `vfrcz*` 同法：同一操作数充当 reg/rm。

### 3. 兼容性与影响面

- 只新增形式与 `NOOPT`；既有成功输入字节不变。
- 新增 `N64` 旗标仅影响显式标注的 4 行。
- 生成表助记符数不变，形式约 +35。

### 4. 被否决的方案

- **在匹配前优先尝试同操作数个数的形式再展开省略源**：会改动
  全局匹配顺序（INV-04 风险），且影响面大于本批；用 `NOOPT`
  精确关闭受影响的 3 操作数标量行。
- **给 `vpbroadcastb/w` 加 reg8/16/64 行**：SDM 只有 r32，
  NASM 的多种宽度属宽松别名，按 ADR-0123 口径不做。

### 5. 验证方式

- 新增形式逐字节对照 NASM（含 bits 16/32/64 的四个系统形式）。
- `unit_tests.py` 与矩阵 `tc288-*`。
- 生成器、`check_insn_tables.py`；完整 Debug/Release CTest；
  形式审计复跑。

## 允许改动的文件

- `tools/insns.dat`
- `tools/gen_insn_tables.py`
- `tools/xref_access.dat`
- `src/lang_insn_tables.h`（重新生成）
- `tests/unit_tests.py`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/comparison/insn-form-gap-audit-2026-12.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/sessions/`、`.ai/task-cards/TC-288-remaining-rejects.md`

## 明确禁止

- 手改生成物。
- 用 `NOOPT` 之外的方式改全局省略源展开。
- 把 NASM 宽松别名当成本项目缺口补行。

## 验收

- 上列真实缺口全部逐字节等于 NASM。
- 剩余 reject 只剩已分类的 NASM 宽松/非目标项。
- 完整 Debug/Release CTest 与文档门禁通过。

## 实际改动 / 偏离项

- `tools/insns.dat`：15 行 XOP 长形式省略源；`vdpps ymm`；
  `vmovntdqa ymm/zmm`；`vinsertf32x4/i32x4` 与
  `vextractf32x4/i32x4` 的 256 位行；`vmovss/sd/sh` 的 `NOOPT`
  与两操作数 `NDD` 行；`vcmpsh` 省略源；`vrcpsh/vrsqrtsh`
  三操作数；`pextrw m16`；4 个 `N64` 32 位系统形式。共 +35 形式。
- `tools/gen_insn_tables.py`：`FLAGS` 增 `N64`；VEX/XOP/SSE 分支
  置 `n64` 与 `noopt`；传统编码前缀正则接受 `N64`。
- `tools/xref_access.dat`：15 个 XOP 长形式改 `:2`、
  `vrcpsh/vrsqrtsh` 拆 `:2`/`:3`、`vcmpsh` 拆 `:4`/`:3`、
  新增 `pextrw:3`。
- `tests/unit/test_lang_asm.c`：`vmovss/vmovsd` 两操作数寄存器与
  `vmovsh xmm0,xmm1` 由预期失败改为成功字节。
- `tests/unit_tests.py`：新增 `test_tc288_remaining_rejects`
  （19 条字节 + 3 条拒绝）；矩阵新增 `tc288-*` 18 条。
- 偏离：`vphadd*/vphsub*` 的 XOP 单操作数与 `vfrcz*` 同法；
  `vpbroadcastb/w` 的 reg8/16/64 未补（NASM 宽松，ADR-0123 口径）。
- 新发现：NASM 3.02 的 `vmaxsh` 两操作数省略源用错操作码 0x57
  （iced 解码 `(bad)`），记入 `docs/external-tools/nasm-bugs.md` BUG-053；审计
  `diff` 判责为 NASM 侧。
- 验证：生成表 4190→4225；矩阵 2125→2143、Python 450→451；
  形式审计 same 10683→10753、reject 187→117；Release/Debug
  全量 CTest 各 287/287。
