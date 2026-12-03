---
card_id: TC-280
title: 实现 AMD FMA4 无数字助记符（VEX /is4）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-03
confirmed: 2026-12-03
related_adr: ADR-0197
related_task: 指令覆盖普查 2026-12（TC-273…TC-280）
related_inv: INV-01, INV-03, INV-04
---

# TC-280 实现 AMD FMA4 无数字助记符

## 目标

让 20 个 AMD FMA4 无数字助记符从 `AS121` 转为与 NASM 逐字节相同：

```
vfmaddps/pd/ss/sd      vfmsubps/pd/ss/sd
vfnmaddps/pd/ss/sd     vfnmsubps/pd/ss/sd
vfmaddsubps/pd         vfmsubaddps/pd
```

## 依据

- ADR-0197（Accepted）：新增 VEX `/is4`，W 选内存位置，三操作数用 NDD。
- NASM 3.02 `x86/insns.dat:2521-2597`。
- 现有 XOP `/is4` 已具备编码器/反汇编器基础设施（ADR-0156）。

## 设计方案

### 1. 改动点与文件

- `tools/gen_insn_tables.py`：放开 `IS4` 给 VEX，允许与 `NDS` 或 `NDD`
  组合；校验无 `/s`、无 `+ib`、is4 操作数为 `vx`/`xmm`、rm 操作数
  可访存。
- `tools/insns.dat`：20 个助记符 × 4 种形式（四/三操作数 × 内存
  第 3/第 4 位置），打包族用 `$group` 压缩，标量族逐条写；全部挂
  `fma4`。
- `tools/cpus.dat`：`[isa]` 新增 `fma4`；只加到 `bulldozer`/
  `piledriver`/`steamroller`/`excavator`。
- `tools/xref_access.dat`：四操作数 `- - r r`，三操作数 `- r r`。
- `src/lang_asm_encode.c`、`src/lang_disasm_render.c`：仅改注释，
  既有 is4 逻辑已覆盖三/四操作数。
- `src/lang_insn_tables.h`：重新生成。
- `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
  `tests/unit_tests.py`、`tests/compare_nasm/nasm_syntax_matrix.py`。
- `docs/syntax-v0.1.md`、`docs/design-insn-tables.md`、
  `docs/development-log.md`、`.ai/sessions/`。

### 2. 取向

- 编码规格：

  ```
  VEX.NDS.IS4.66.0F3A:<op>/r        # 四操作数，W0，rm=第 3、is4=第 4
  VEX.NDS.W.IS4.66.0F3A:<op>/r      # 四操作数，W1，rm=第 4、is4=第 3
  VEX.NDD.IS4.66.0F3A:<op>/r        # 三操作数，W0，vvvv=dst
  VEX.NDD.W.IS4.66.0F3A:<op>/r      # 三操作数，W1
  ```

- 操作数表：打包 `vx,vx,vx/mvx,vx` / `vx,vx,vx,vx/mvx` /
  `vx,vx/mvx,vx` / `vx,vx,vx/mvx`；标量把 `vx` 换 `xmm`、`mvx`
  换 `m32`（ss）或 `m64`（sd）。
- 四操作数行排在前面（反汇编规范形式）；三操作数行随后，仅汇编。
- is4 字节 `reg.code << 4`，低 4 位为 0；寄存器号 > 15 报 `AS187`。
- `/is4` 同时服务后续 `vblendvps/vblendvpd/vpblendvb`。

### 3. 兼容性与影响面

- 只新增助记符/形式；既有 FMA3、XOP 字节与首匹配不变。
- 新增 `fma4` 能力键；未显式 `cpu` 时行为不变，显式 `cpu` 时
  Bulldozer 家族可用，Intel/Zen 拒绝。
- 反汇编新增 20 个助记符与 4 操作数文本；既有 XOP 输出不变。

### 4. 被否决的方案

- 只做四操作数：NASM 与普查模板都用三操作数，会继续留缺口。
- 把无数字名当 FMA3 别名：编码不同，TC-278 已证伪。
- 硬编码 C 代码：违反 INV-03。

### 5. 验证方式

- 20 个助记符 × 三/四操作数 × 128/256 × 内存第 3/第 4 × bits 16/32/64
  与 NASM 逐字节对拍。
- `nasm_syntax_matrix` 增 FMA4 用例；`test_lang_asm` 增正反例；
  `test_lang_disasm` 增往返用例；CPU 门控单侧断言。
- 普查 `probe_one` 20 条转 `same`；完整 Debug/Release ctest。

## 允许改动的文件

- `tools/gen_insn_tables.py`
- `tools/insns.dat`
- `tools/cpus.dat`
- `tools/xref_access.dat`
- `src/lang_insn_tables.h`（重新生成）
- `src/lang_asm_encode.c`、`src/lang_disasm_render.c`（仅注释/必要修正）
- `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`
- `tests/unit_tests.py`、`tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/syntax-v0.1.md`、`docs/design-insn-tables.md`
- `docs/development-log.md`、`.ai/sessions/`
- `.ai/task-cards/TC-280-fma4-nondigit-mnemonics.md`

## 明确禁止

- 改既有 FMA3/XOP 形式的字节或首匹配顺序。
- 在别名层做 FMA4 映射。
- 借机改 `fma` 门控或既有诊断文案。

## 验收

- 20 个 FMA4 助记符与 NASM 逐字节相同（含三/四操作数与两种内存位置）。
- 反汇编往返一致；`cpu bulldozer` 可用，`cpu haswell`/`cpu zen` 拒绝。
- 完整 Debug/Release ctest 通过；生成物与文档检查通过。

## 实际改动 / 偏离项

### 实际改动

- `tools/gen_insn_tables.py`：`IS4` 从仅 XOP 放开到 VEX，允许与
  `NDS` 或 `NDD` 组合；校验 3/4 操作数、不得与 `/s`/`+ib` 同用、
  is4 操作数为 `vx`/`xmm`、rm 可访存；`rm_i`/`imm_i` 按
  `len(ops)` 与 W 推导（不再写死 4 操作数）。
- `tools/insns.dat`：20 个 FMA4 助记符 × 4 形式 = 80 行；打包 6 族
  用 `$group`（`fma4addp` 等，组名不含下划线），标量 8 条逐行写；
  四操作数行在前，三操作数行在后；全部挂 `fma4`。
- `tools/cpus.dat`：`[isa]` 新增 `fma4`；`bulldozer`/`piledriver`/
  `steamroller`/`excavator` 追加 `fma4`；Zen/Intel 不加。
- `tools/xref_access.dat`：20 个助记符 × `:4`/`:3`，四操作数
  `- - r r`、三操作数 `- r r`。
- `src/lang_asm_encode.c`、`src/lang_disasm_render.c`：只改 is4 注释
  为 VEX/XOP 通用；既有 `rm_idx`/`is4_idx` 逻辑已覆盖三/四操作数，
  C 代码零功能改动。
- `src/lang_insn_tables.h`：重新生成 1760 助记符 / 3992 形式；
  `src/lang_asm_reserved.h` 与 `tools/nasm_unimplemented.dat` 重新生成
  （587→567）。
- `tests/unit/test_lang_asm.c`：FMA4 正例 13 条、门控 3 条、负例 3 条。
- `tests/unit/test_lang_disasm.c`：FMA4 往返 6 条。
- `tests/unit_tests.py`：`test_fma4_nondigit_mnemonics`（10 正例 +
  2 条 CPU 拒绝）。
- `tests/compare_nasm/nasm_syntax_matrix.py`：`tc280-*` 11 条，全 `same`。
- 文档：`syntax-v0.1.md`（1.81→1.82，补 FMA4 与 `fma4` 键）、
  `design-insn-tables.md`（0.122→0.123）、`development-status.md`
  （2.172→2.173，修正指令表数字）、`development-log.md`（0.354→0.355）。
- ADR-0197 由 Proposed 改 Accepted（0.1→0.2），索引 1.126→1.127。

### 偏离项

1. **三操作数形式是显式数据行**：NASM 用 `xmmreg*` 的「可省略源」
   语义，tatum 数据格式没有该标记，改为每条助记符多 2 行
   （NDD，W0/W1）。字节与 NASM 相同，行数从 ADR 估计的 80 行
   落到实际 80 行（20×4），未超。
2. **反汇编统一四操作数**：三操作数源码（`vvvv=dst`）解码为
   `dst, dst, src2, src3`，与 `ndisasm` 一致；重编字节不变。
3. **未新增 CTest 用例名**：新断言挂在既有 `test_lang_asm`/
   `test_lang_disasm`/`unit_tests.py`/`nasm_syntax_matrix` 下，
   `tests/test-cases.cmake` 与 `docs/test-cases.md` 无需改。
4. **ISA 键余量**：`fma4` 使键数 103→104，128 上限还剩 24 个。
5. **未提交**：本轮无 Git 授权。

### 验证

- 20 个助记符 `probe_one` 在 bits 16/32/64 全部 `same`。
- `nasm_syntax_matrix` 全量 1910 条，与 EXPECT 不符 0；`tc280-*`
  11 条全 `same`。
- `test_lang_asm` 14323 checks；`test_lang_disasm` 11109 checks；
  `unit_tests.py` 434 条通过。
- Release / Debug 全量 CTest：各 **287/287**。
- `check_insn_tables.py`、`gen_nasm_unimplemented.py --check`、
  `gen_diag_codes.py --check`、`check_docs.py`、
  `gen_test_docs.py --check`、`doc_version.py --check`、
  `git diff --check` 全部通过。
