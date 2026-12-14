---
title: 补齐 VPCLMULQDQ 的 EVEX 128/256 位形式
adr_id: ADR-0194
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0194 补齐 VPCLMULQDQ 的 EVEX 128/256 位形式

- **状态**：Accepted（2026-12-02 用户要求「继续开发」；
  范围 = 本 ADR 与 TC-257）
- **日期**：2026-12-02
- **影响范围（确认后）**：`tools/insns.dat`、`src/lang_insn_tables.h`（重新生成）、
  `tests/`、`docs/`；只把一条 EVEX 数据行的操作数从 `zmm` 改为 `vzx`，
  不改编码规格、能力键与 `pclmulqdq` 的 VEX 行
- **相关**：ADR-0121（PCLMULQDQ 别名族）、
  TC-135（EVEX 512 位 `vpclmulqdq` 首次登记）、
  ADR-0074（NASM 方言）、ADR-0026 §6（表查先于手写分派）

## 1. 背景与问题

`vpclmulqdq` 当前登记两条形式：

```
vpclmulqdq  vx,vx,vx/mvx,imm8        VEX.NDS.66.0F3A:44/r+ib            avx
vpclmulqdq  zmm,zmm,zmm/m512,imm8    EVEX.NDS.NM.66.0F3A:44/r+ib.TFV   vpclmulqdq+avx512f
```

EVEX 行写死了 `zmm`，注释说明是为「避免 128/256 位首匹配落到本行」。
结果是 EVEX 的 128/256 位形式不可编码：

| 源码（`bits 64`） | NASM 3.02 | 改动前 tatum |
| --- | --- | --- |
| `vpclmulqdq xmm0, xmm1, xmm2, 3` | `C4 E3 71 44 C2 03`（VEX） | 同 NASM（VEX） |
| `{evex} vpclmulqdq xmm0, xmm1, xmm2, 3` | `62 F3 75 08 44 C2 03` | **拒收** |
| `{evex} vpclmulqdq ymm0, ymm1, ymm2, 3` | `62 F3 75 28 44 C2 03` | **拒收** |
| `vpclmulqdq zmm0, zmm1, zmm2, 3` | `62 F3 75 48 44 C2 03` | 同 NASM |

SDM 的 `VPCLMULQDQ` EVEX 形式覆盖 128/256/512 位；
128/256 位需要 `AVX512VL`，512 位只需 `AVX512F`。
同族的 VAES 已用一条 `vzx,vzx,vzx/mvzx` 的 EVEX 行覆盖三种宽度，
靠「VEX 行在前」保证默认 128/256 走 VEX，
靠 `{evex}` 装饰符选 EVEX；`vpclmulqdq` 的建模与之不一致。

## 2. 决策

**D1 — 把 EVEX 行的操作数改为 `vzx,vzx,vzx/mvzx,imm8`。
** 编码规格保持 `EVEX.NDS.NM.66.0F3A:44/r+ib.TFV`，
能力键保持 `vpclmulqdq+avx512f`。
128/256 位的 `AVX512VL` 门控由 `lang_asm.c` 既有的 EVEX
宽度检查自动追加（`f->kind == 6 && !f->lig&& form_ll(...) < 2`），不在数据行重复声明。

**D2 — 行序不变：VEX 行在前。** 无装饰符的 `xmm`/`ymm` 输入继续首匹配 VEX 行，
字节与长度都不变；`{evex}` 装饰符把匹配限定到 EVEX 行，
得到 128/256 位 EVEX。`zmm` 只能匹配 EVEX 行，行为不变。

**D3 — 反汇编可解码，但不新增往返承诺。
** 重新生成表后 EVEX 128/256 位自动可解码；反汇编文本与 VEX 版相同，
重编会按默认选择落回 VEX。这属于 `design-disassembler.md`
§8 已登记的「同一文本对应两种编码、只认默认 cpu 会选中的那条」边界，
测试用 `no_rt` 只验解码。若要让反汇编输出 `{evex}` 以保住字节往返，
需要单独评估对所有 EVEX 短形式文本与 Golden 的影响。
矩阵新增 `tc257-*` 锁定 `{evex}` 三种宽度与内存形式的逐字节一致。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 另加一条 `vx,vx,vx/mvx` 的 EVEX 行 | 与 VAES 的建模不一致，且同一助记符下多一条同签名行会触发生成器的歧义校验；一条 `vzx` 行已覆盖三种宽度。 |
| 维持 zmm-only，把 EVEX 128/256 判为超范围 | NASM 与 SDM 都支持，`{evex}` 是合法编码；同族的 VAES 已支持，保留即为已知缺口。 |
| 把 EVEX 行放到 VEX 行之前，默认 128/256 也发 EVEX | 会改变既有字节与指令长度，破坏 NASM 默认选择与全部既有 Golden；不是「补齐」而是「换编码」。 |
| 给 EVEX 行直接加 `avx512vl` 能力键 | 会让 zmm 形式也错误地要求 VL；VL 只适用于 128/256，必须由宽度检查动态追加。 |
| 让反汇编为 EVEX 128/256 输出 `{evex}` | 会改变所有 EVEX 短形式的解码文本与大量 Golden，属独立的文本表达力 ADR；本批目标只是补汇编接受面，`no_rt` 已如实记录边界。 |

## 4. 后果

**正面**

- `{evex} vpclmulqdq` 的 128/256 位与 NASM 逐字节一致；
- 与 VAES 的 EVEX 建模统一，数据行少、无需新增 C 代码分支；
- 默认 VEX 字节不变，既有源码与 Golden 不受影响；
- 别名 `vpclmulhqhqdq` 等经基础指令分派后同样获得 EVEX 128/256 形式。

**负面**

- 语言可见行为增加（只增加接受面，不删旧写法）；
- 反汇编能识别 EVEX 128/256，
  但文本与 VEX 相同，重编不会回到 EVEX；既有解码输出不变。

## 5. 复审触发条件

- SDM 对 `VPCLMULQDQ` 的 EVEX 宽度或 VL 要求修订；
- VAES/VPCLMULQDQ 的 EVEX 建模分叉；
- `{evex}` 装饰符的匹配规则改变。

## 6. 依据

- 现状：`tools/insns.dat` 的 `vpclmulqdq` 三条行（SSE/VEX/EVEX）
  与相邻注释；VAES 的 `vzx` EVEX 行作为同构先例。
- 取证：NASM 3.02 `-f bin`（`%TEMP%/tc257_probe/*.asm`，不入库），字节
  见 §1。
- 验证位置：`tests/unit/test_lang_asm.c` 的 TC-045 段、
  `tests/unit/test_lang_disasm.c` 的 EVEX 解码与往返、
  `tests/compare_nasm/nasm_syntax_matrix.py` 的 `tc257-*`。
