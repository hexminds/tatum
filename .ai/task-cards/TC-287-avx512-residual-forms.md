---
card_id: TC-287
title: 补 AVX-512 残余形式（变量移位/SM4/vcmpph/宽度前缀）
level: L1
status: Confirmed
owner: funnyddq
created: 2026-12-03
confirmed: 2026-12-03
related_adr: -（复用既有 EVEX 编码与 `vzx`/`m32`/`T16` 机制）
related_task: 形式级缺口审计（TC-283）承接
related_inv: INV-01, INV-03, INV-04
---

# TC-287 补 AVX-512 残余形式

## 目标

形式级审计的 AVX-512 残余候选：

1. `vpslld`/`vpsrld`/`vpsrad` 缺 EVEX 变量移位形式
   （`zmm,zmm,xmm/m128`，计数源固定 128 位）。
2. `vsm4key4`/`vsm4rnds4` 缺 zmm 的 EVEX 形式。
3. `vcmpph` 缺 NASM 的省略源写法 `k, rm, imm8`（`AS109`）。
4. `vldmxcsr`/`vstmxcsr` 的 `m` 类型不接受显式 `dword`（`AS120`）。

## 依据

- 审计报告 §4.1 / §6。
- NASM 3.02 `x86/insns.dat`：
  - `VPSLLD zmmreg|mask|z,zmmreg*,xmmrm128 [rvm:m128: evex.nds.512.66.0f.w0 f2 /r]`
    （`VPSRLD` D2、`VPSRAD` E2；q 版 W1 已由既有行覆盖）。
  - `VSM4KEY4 zmmreg,zmmreg,zmmrm512 [rvm: evex.nds.512.f3.0f38.w0 da /r]`；
    `VSM4RNDS4` 同形、pp=F2。
  - `VCMPPH kreg|mask,xmmreg*,xmmrm128|b16,imm8`（zmm 同）。
  - `VLDMXCSR mem32` / `VSTMXCSR mem32`。
- 实测 NASM 与 iced-x86：`vcmpph k1, [rax], 1` =
  `62 F3 74 08 C2 08 01` = `vcmpltph k1, xmm1, [rax]`——省略中位源时
  `vvvv` 取**目的寄存器号**；目的为 k1 时即 xmm1。
- 实测 tatum：`vpsllq/vpsrlq/vpsraq zmm0,zmm1,xmm2` 已与 NASM 相同；
  本卡只补 d 族缺的 3 行。

## 设计方案

### 1. 改动点与文件

- `tools/insns.dat`：
  - `vpslld`/`vpsrld`/`vpsrad` 各加
    `vzx,vzx,xmm/m128 EVEX.NDS.66.0F:<F2|D2|E2>/r.T16 avx512f`，
    放在既有立即数 EVEX 行之后。
  - `vsm4key4`/`vsm4rnds4` 各加
    `vzx,vzx,vzx/mvzx EVEX.NDS.<F3|F2>.0F38:DA/r.TFV sm4`，
    放在既有 VEX 行之后。
  - `vcmpph` 加两行省略源形式：
    `vcmpph k,vzx/mvzx,imm8 EVEX.NDD.NP.0F3A:C2/r+ib.TFV avx512fp16`
    与 `m16bcst`/`T2` 广播行。
  - `vldmxcsr`/`vstmxcsr` 的 `m` 改为 `m32`。
- `src/lang_asm_encode.c`：EVEX 的 `vvvv` 来源校验（第 1750–1761 行）
  放行 `role == NDD` 且目的为掩码寄存器的情况——NASM 的省略源
  写法正是把目的 k 的编号写进 `vvvv`，编码器需要允许该值。
- `tests/unit_tests.py`：新增 `test_tc287_avx512_residual`。
- `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc287-*`。
- `docs/comparison/insn-form-gap-audit-2026-12.md`：§9 复核补记。
- `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`。

### 2. 取向

- 变量移位与 SM4 全走数据行；行序让无装饰符 xmm/ymm 继续命中
  更短的 VEX 行，zmm 落到 EVEX。
- `vcmpph` 的三操作数行用 `NDD`：`vvvv = op0`，ModRM.rm = op1，
  imm8 尾随，恰好复现 NASM 的省略源字节；广播行用 `m16bcst`/`T2`。
- `vldmxcsr`/`vstmxcsr` 用 `m32`（宽度前缀可省略），既接受
  `[rax]` 也接受 `dword [rax]`。
- `vpslld` 等计数源固定 `xmm/m128`，元组 `T16`，与既有
  `vpsllw/vpsrlw/vpsraw` 及 q 族一致。

### 3. 兼容性与影响面

- 新增形式不改变既有行的字节；`vpslld` 等 xmm/ymm 输入仍命中
  VEX 行，字节不变。
- 生成表：助记符数不变，形式 +7（预估 4183→4190）。
- `vldmxcsr`/`vstmxcsr` 由拒绝显式宽度改为接受，属语言可见
  行为修正，但只放宽、不改变既有成功输入。
- 编码器改动只影响 `role==NDD` 且目的为 k 的形式；现有 NDD 形式
  的目的均为向量/GPR，行为不变。

### 4. 被否决的方案

- **给 `vcmpph` 加固定 `xmm0` 或特判 k→xmm 号**：需要新类型词/
  解析器逻辑；`NDD` 已能精确表达「vvvv=目的寄存器号」。
- **把 `vldmxcsr` 的 `m` 保留并放开发射器对 `-2` 的处理**：会影响
  所有 VEX `m` 形式（如 `clflush` 同为 `m` 但走 kind=1），
  数据行改 `m32` 更小且语义准确。

### 5. 验证方式

- NASM 逐字节（已实测）：`vpslld zmm0,zmm1,xmm2`=
  `62 F1 75 48 F2 C2`；`vsm4key4 zmm0,zmm1,zmm2`=
  `62 F2 76 48 DA C2`；`vcmpph k1,[rax],1`=`62 F3 74 08 C2 08 01`；
  `vldmxcsr dword [rax]`=`C5 F8 AE 10`。
- `unit_tests.py`：三种宽度、SM4 zmm、`vcmpph` 省略源、显式宽度。
- `nasm_syntax_matrix.py` 的 `tc287-*` 全 `same`。
- 生成器与 `check_insn_tables.py`；完整 Debug/Release CTest。

## 允许改动的文件

- `tools/insns.dat`
- `tools/xref_access.dat`（`vcmpph` 拆 `vcmpph:4`/`vcmpph:3`）
- `src/lang_asm_encode.c`（仅第 1750–1761 行的 vvvv 来源校验）
- `tests/unit/test_lang_asm.c`（`vsm4key4/rnds4 zmm` 由预期失败改成功）
- `tests/unit_tests.py`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/comparison/insn-form-gap-audit-2026-12.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/sessions/`、`.ai/task-cards/TC-287-avx512-residual-forms.md`

## 明确禁止

- 手改生成物。
- 改既有 VEX 行、EVEX 编码或反汇编文本。
- 借机调整 `vpsllw/vpsrlw/vpsraw` 或 q 族既有行。

## 验收

- 上列 7 个新形式与 2 行宽度修正逐字节等于 NASM。
- 生成表助记符数不变；无既有 Golden 变化。
- 完整 Debug/Release CTest 与文档门禁通过。

## 实际改动 / 偏离项

- `tools/insns.dat`：`vpslld`/`vpsrld`/`vpsrad` 各加 EVEX 变量移位
  `vzx,vzx,xmm/m128`（`T16`）；`vsm4key4`/`vsm4rnds4` 各加 EVEX
  zmm 行；`vcmpph` 加 `k,vzx/mvzx,imm8` 与 `k,m16bcst,imm8`
  两行（`NDD`），既有 4 操作数行加 `NOOPT`；`vldmxcsr`/`vstmxcsr`
  的 `m` 改 `m32`。
- `src/lang_asm_encode.c`：`vvvv` 来源校验放行 `role == NDD` 且
  目的为掩码寄存器；用于复现 NASM 省略中位源时「vvvv = 目的
  寄存器号」的字节。
- `tools/xref_access.dat`：`vcmpph` 拆成 `vcmpph:4` 与 `vcmpph:3`。
- 生成表 4163→4190 形式；`tests/unit/test_lang_asm.c` 把
  `vsm4key4 zmm` 从预期失败改为两条成功字节；`tests/unit_tests.py`
  增 `test_tc287_avx512_residual_forms`（14 条字节 + 1 条拒绝），
  矩阵增 `tc287-*` 9 条，全 `same`。
- 偏离：`vpsllq/vpsrlq/vpsraq` 的 EVEX 变量行原本已存在，实测与
  NASM 相同，本批只补 d 族 3 行；审计 §4.1 的 9 行计数按实际
  缺口收敛为 3 行。
- 非目标：`vcmpph` 的 512 位 `{sae}` 省略源写法未加（审计未列，
  且需单独决定装饰符归属）。
- 验证：Release/Debug 全量 CTest 各 287/287。
