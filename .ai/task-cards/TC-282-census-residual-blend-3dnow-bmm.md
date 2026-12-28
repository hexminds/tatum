---
card_id: TC-282
title: 补齐普查残余的 VEX blend/is4、3DNow、x87 与 AVX512BMM
level: L1
status: Done
owner: funnyddq
created: 2026-12-03
completed: 2026-12-03
confirmed: 2026-12-03
related_adr: -（复用 ADR-0197 的 VEX `/is4` 与既有 3DNOW/X87/FIXED/EVEX 规格）
related_task: 指令覆盖普查 2026-12 残余（TC-273…TC-282）
related_inv: INV-01, INV-03, INV-04
---

# TC-282 补齐普查残余的 VEX blend/is4、3DNow、x87 与 AVX512BMM

## 目标

让普查收口后仍为 `AS121`、且未被任何 ADR 定为非目标的 11 个助记符
与 NASM 3.02 逐字节相同：

```
vpblendd  vblendvps  vblendvpd  vpblendvb  vpblendw
pfrcpv    pfrsqrtv
ffreep    salc
vbmacor16x16x16  vbmacxor16x16x16
```

## 依据

- 普查报告 §4、§4.2、§11：[`insn-coverage-census-2026-12.md`](../../docs/comparison/insn-coverage-census-2026-12.md)。
- 运行时取证（`temp/probes/tc282_*.asm`，NASM 3.02 `x86/insns.dat`）：
  - `VPBLENDD`：`vex.nds.{128,256}.66.0f3a.w0 02 /r ib`，AVX2。
  - `VBLENDVPS/PD`：`...4a/4b /r /is4`，128/256 均 AVX。
  - `VPBLENDVB`：`...4c /r /is4`（xmm=AVX，ymm=AVX2）；
    `VPBLENDW`：`...0e /r ib`（xmm=AVX，ymm=AVX2）。
  - `PFRCPV`：`0f 0f /r 86`；`PFRSQRTV`：`0f 0f /r 87`，PENT,3DNOW。
  - `FFREEP`：`df c0+r`（fpureg）与 `df c1`（void），286,UNDOC。
  - `SALC`：`d6`，8086,UNDOC,NOLONG。
  - `VBMACOR16X16X16`：`evex.{256,512}.np.map6.w0 80 /r`；
    `VBMACXOR16X16X16`：同 `w1`，AVX512BMM。
- 既有基础设施：VEX `/is4`（ADR-0197）、`3DNOW`/`X87 +st`/`FIXED`
  n64 与 EVEX map6（`insns.dat` 3803-3808、4109）。

## 设计方案

### 1. 改动点与文件

- `tools/insns.dat`：新增 16 行。
  - `vpblendd` 1 行（`vx,vx,vx/mvx,imm8`，AVX2）。
  - `vblendvps` 1 行、`vblendvpd` 1 行（`vx,vx,vx/mvx,vx`，VEX IS4，AVX）。
  - `vpblendvb` 2 行、`vpblendw` 2 行：xmm 行挂 `avx`、ymm 行挂 `avx2`。
  - `pfrcpv` / `pfrsqrtv` 各 1 行（`3DNOW.86/r`、`3DNOW.87/r`，`amd3dnow`）。
  - `ffreep` 2 行：`void FIXED.DFC1` 与 `st X87.DF:C0+st`，`i286`。
  - `salc` 1 行：`void FIXED.n64.D6`，不挂能力键。
  - `vbmacor16x16x16` 2 行、`vbmacxor16x16x16` 2 行
    （`ymm,ymm,ymm/m256` 与 `zmm,zmm,zmm/m512`，EVEX map6，`avx512bmm`）。
- `tools/xref_access.dat`：10 条访存分类（6 个 blend 助记符 `- - r -`、
  2 个 3DNow `- r`、2 个 BMM `- - r`）。
- `src/lang_insn_tables.h`、`tools/nasm_unimplemented.dat`、
  `src/lang_asm_reserved.h`：重新生成。
- `tests/unit_tests.py`：新增一个方法，字节金标准 + 门控/宽度负例。
- `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc282-*` 用例。
- `docs/comparison/insn-coverage-census-2026-12.md` §4.2 / §11：补本轮
  复跑数字与承接。
- `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`。

### 2. 取向

- 全部走数据表（INV-03），不新增编码种类、类型词或能力键。
- VEX blend 直接复用 ADR-0197 的 `VEX.NDS.IS4` 与 `+ib`；`/is4`
  第四操作数写 `vx`（与 FMA4 四操作数同形）。
- `vpblendvb`/`vpblendw` 的 xmm 与 ymm 拆两行，让 AVX/AVX2 门控
  与 NASM 一致；`vpblendd` 与 `vblendvps/pd` 128/256 能力相同，各一行。
- `vbmac*` 用显式 `ymm`/`zmm`（不用 `vzx`），避免接受 NASM 不存在的
  128 位形式；W 位由 `EVEX.W` 选择 `vbmacxor`。
- `ffreep` 同时给 `void`（`DF C1`，NASM 裸写法）与 `st`
  （`DF C0+st`），与既有 `ffree` 的写法保持一致。
- `salc` 用 `FIXED.n64.D6` 表达 `NOLONG`。

### 3. 兼容性与影响面

- 只新增助记符/形式，不改既有行、字节、诊断、CLI 或 Golden。
- `nasm_unimplemented.dat` / `lang_asm_reserved.h` 减少 11 个助记符；
  `insns.dat` 行数与生成表助记符/形式数增加。
- 反汇编随生成表自动获得新助记符；既有解码优先级不变。

### 4. 被否决的方案

- **`vpblendvb`/`vpblendw` 用单行 `vx`**：会让仅 AVX 的 CPU 接受
  ymm 形式（NASM 要求 AVX2），门控失真。
- **`vbmac*` 用 `vzx`**：会接受 NASM 没有的 128 位形式，属于过度接受。
- **`ffreep` 只做 `st`**：普查模板先试无操作数，裸 `ffreep` 仍会
  静默/拒绝，缺口不闭环。
- **`salc`/`ffreep` 的手写编码**：违反 INV-03。

### 5. 验证方式

- NASM 3.02 逐字节对拍（已实测）：
  `vpblendd xmm0,xmm1,xmm2,3` = `C4 E3 71 02 C2 03`；
  `vblendvps ymm0,ymm1,ymm2,ymm3` = `C4 E3 75 4A C2 30`；
  `pfrcpv mm0,mm1` = `0F 0F C1 86`；`ffreep` = `DF C1`；
  `salc` = `D6`；`vbmacor16x16x16 ymm0,ymm1,ymm2` = `62 F6 74 28 80 C2`；
  `vbmacxor16x16x16 zmm0,zmm1,zmm2` = `62 F6 F4 48 80 C2`。
- `tests/unit_tests.py` 字节金标准与 `avx2`/`avx512bmm`/`i286` 门控负例。
- `nasm_syntax_matrix.py` 的 `tc282-*` 用例全 `same`。
- `check_insn_tables.py`、生成物 `--check`、文档门禁；完整 Debug/Release
  CTest（验证矩阵「指令数据行/编码表」行）。

## 允许改动的文件

- `tools/insns.dat`
- `tools/xref_access.dat`
- `src/lang_insn_tables.h`、`tools/nasm_unimplemented.dat`、
  `src/lang_asm_reserved.h`（重新生成）
- `tests/unit_tests.py`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/comparison/insn-coverage-census-2026-12.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/sessions/`、`.ai/task-cards/TC-282-*.md`

## 明确禁止

- 手改生成物。
- 改既有助记符的字节、首匹配顺序或门控。
- 借机补 MPX/RTM/Cyrix/PadLock/LWP 等 ADR-0202 D2 非目标族。
- 新增能力键或类型词（本卡不需要）。

## 测试计划（先于实现填写）

- 新增：`tests/unit_tests.py::test_tc282_blend_3dnow_x87_bmm`；
  `nasm_syntax_matrix.py` 的 `tc282-*`。
- 红阶段：先加用例，`python tests/unit_tests.py` 应报 `AS121`/字节不符。
- 失败路径：`vbmacor16x16x16 xmm0,xmm1,xmm2`（NASM 无）拒绝；
  `vpblendvb ymm...` 在 `cpu sandybridge` 下被 `avx2` 门控拒绝。

## 验收

- [ ] 红阶段：先写测试并看到失败（记录命令 + 失败数）
- [ ] 绿阶段：实现后相关测试全绿（记录命令 + 通过数）
- [ ] 按 `AGENTS.md` §2.2「指令数据行/编码表」行执行完整验证
- [ ] 生成物已重新生成并通过检查脚本
- [ ] 受控文档已升版且本卡只做一轮 `+0.1`
- [ ] 提交信息含 type 前缀与编号锚点（本轮未授权提交）

## 实际改动 / 偏离项

### 实际改动

| 文件 | 改动 |
| --- | --- |
| `tools/insns.dat` | 16 行 / 11 助记符：`vpblendd`、`vblendvps/pd`、`vpblendvb`、`vpblendw`、`pfrcpv`/`pfrsqrtv`、`ffreep`（`void`+`st`）、`salc`、`vbmacor16x16x16`/`vbmacxor16x16x16` |
| `tools/xref_access.dat` | 9 条访存分类（6 个 blend `- - r -`、2 个 3DNow `- r`、2 个 BMM `- - r`） |
| `src/lang_insn_tables.h` | 重新生成：1870 助记符 / 4145 形式 |
| `tools/nasm_unimplemented.dat`、`src/lang_asm_reserved.h` | 重新生成：470 → 459 条 |
| `tests/unit_tests.py` | 新增 `test_tc282_blend_3dnow_x87_bmm`；TC-273 的无操作数示例由 `ffreep` 换成 `erets`/`rsm`（`ffreep` 已实现） |
| `tests/compare_nasm/nasm_syntax_matrix.py` | 新增 15 条 `tc282-*`（全 `same`） |
| `tests/unit/test_lang_disasm.c` | `D6` 的反解期望由 `db 0xD6` 改为 `salc`；UNKNOWN 示例由 `D6` 改为 `82` |
| `docs/comparison/insn-coverage-census-2026-12.md` | §4.2 / §11，0.5→0.6 |
| `docs/development-status.md` / `docs/development-log.md` | 2.178→2.179 / 0.360→0.361 |

### 偏离项

1. 白名单未列 `tests/unit/test_lang_disasm.c`；`D6` 现在解码为 `salc`，
   旧用例的 `db 0xD6` 与 UNKNOWN 示例必须改，按必要偏离处理。
2. `pfrcpv`/`pfrsqrtv` 在 NASM 标 `CYRIX`；本仓无 `cyrix` 能力键，
   随同族挂 `amd3dnow`，属门控放宽（字节不受影响）。
3. `vbmac*` 初版漏 `NDS`，vvvv 落保留值导致 P1 字节为 `7C` 而非
   NASM 的 `74`；补 `NDS` 后逐字节相同。
4. 未提交：本轮无 Git 授权。

### 验证

- 普查 `--only-missing`：473→462（383 same / 72 reject / 1 diff /
  6 no_accept），本卡 11 个助记符全部 `same`。
- `nasm_syntax_matrix` 全量 2086 条，与 EXPECT 不符 0；`tc282-*` 15 条
  全 `same`。
- `unit_tests.py` 全量 446 条通过；`test_lang_asm` / `test_lang_disasm`
  随 CTest 通过。
- Release / Debug 全量 CTest：各 **287/287**。
- `check_insn_tables.py`、`gen_nasm_unimplemented.py --check`、
  `gen_diag_codes.py --check`、`check_docs.py`、`gen_test_docs.py --check`、
  `doc_version.py --check`、`git diff --check` 全部通过。
