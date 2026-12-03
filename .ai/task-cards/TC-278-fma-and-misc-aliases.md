---
card_id: TC-278
title: 补齐 FMA 置换别名与杂项别名
level: L1
status: Confirmed
owner: funnyddq
created: 2026-12-02
confirmed: 2026-12-02
related_adr: ADR-0167（源码层别名）
related_task: 指令覆盖普查 2026-12（TC-273…TC-279）
related_inv: INV-03, INV-04
---

# TC-278 补齐 FMA 置换别名与杂项别名

## 目标

补齐 80 个 FMA 置换/无数字别名与 17 个杂项别名，使用户从 NASM
迁来的源码不必改名。底层编码已存在，本卡不新增编码种类。

## 依据

- 普查报告 §4：FMA 置换/别名 80、别名/杂项 17。
- 现状：tatum 已支持 `vfmadd132/213/231*`，但 NASM 的
  `vfmadd123/312/321*` 与无数字 `vfmaddps` 等未登记。
- 别名机制：TC-227 / ADR-0167（`lang_asm_internal.h` 的源码层别名表）。

> **勘误（2026-12-03）**：本卡「设计方案」有三处事实判断与 NASM 不符，实施时已按逐字节实测更正，详见文末偏离项：
> 1. `vldqqu` 的基础名是 `vlddqu`（`F2 0F F0`），不是 `vmovdqu`。
> 2. 无数字 `vfmaddps` 等 16 个是 AMD FMA4（4 操作数、VEX map3 + `/is4`），不是 `132/213/231` 的别名；本卡未实现，需另立 L2 ADR。
> 3. `123/312/321` 是纯改名（`123→213`、`312→132`、`321→231`），操作数顺序不重排。
>
> 原因：起草时从普查报告的分类名推断映射，未回查 NASM `x86/insns.dat`。后续别名/映射类卡按 [`docs/process/task-card.md`](../../docs/process/task-card.md) 的新规则执行。

## 设计方案

### 1. 改动点与文件

- `src/lang_asm_internal.h`：别名表新增条目。
  - FMA：`vfmadd/fmsub/vfnmadd/vfnmsub/vfmaddsub/vfmsubadd` 的
    `123/312/321` 置换名与无数字名，按 NASM 的操作数重排规则映射到
    `132/213/231` 的既有行。
  - 杂项：`brkpt`→`int3`、`int01`/`int03`、`nop2`、
    `ud2a`/`ud2b`、`vldqqu`→`vmovdqu`、`vmovqqa`→`vmovdqa`、
    `vmovqqu`→`vmovdqu`、`vmovntqq`→`vmovntdq`。
- `tools/insns.dat`：`ud0`/`ud1` 是独立编码（0F FF / 0F B9），
  以数据行加入；其余别名不改表。
- `tests/test-cases.cmake`、`docs/test-cases.md`：别名等价用例。
- `docs/design-insn-tables.md` 或 `docs/syntax-v0.1.md`：别名规则说明。

### 2. 取向

- 别名在**源码层**解析成既有形式的操作数序列，然后走同一条编码路径；
  不复制编码行，避免两份字节定义（INV-01/INV-03）。
- 置换别名必须按 NASM 的 `insns.dat` 操作数顺序重排，不能只改名字。
- 别名匹配放在基础形式之后，避免抢占用户显式写的 `132/213/231`。
- `ud0/ud1` 按真编码处理，不走别名。

### 3. 兼容性与影响面

- 只新增名字/两条真编码；既有形式的字节与首匹配不变。
- 若用户同时写基础名与别名，行为一致；不改变诊断。
- 不引入 `cpus.dat` 新键（FMA 门控沿用既有 `fma`）。

### 4. 被否决的方案

- **每个别名复制一份编码行**：两份定义易漂移，违反单一事实源。
- **运行期字符串替换**：会破坏宏/标签命名空间。
- **只加无数字名、不加 123/312/321**：普查里 60 条仍在。

### 5. 验证方式

- 每个基础族至少 2 个别名用例，断言与对应基础形式**逐字节相同**。
- `nasm_diff.py` 对 `vfmadd123ps`、`vfmadd312pd`、`vfmaddps` 等对拍。
- 标签/宏命名空间回归：`vfmadd123ps:` 作为标签仍可用。
- 完整 Debug/Release ctest。

## 允许改动的文件

- `src/lang_asm_internal.h`
- `tools/insns.dat`（仅 `ud0`/`ud1`）
- `tests/test-cases.cmake`、`docs/test-cases.md`、`tests/` 下用例
- `docs/design-insn-tables.md` 或 `docs/syntax-v0.1.md`（别名规则）

## 明确禁止

- 复制编码行或改基础形式字节。
- 在别名层做 NASM 之外的重排。
- 借机改 FMA 门控或诊断。

## 验收

- 普查中本卡 97 条转为 `same`（`ud0/ud1` 为真编码）。
- 别名与基础形式字节一致；完整 Debug/Release ctest 通过。

## 实际改动 / 偏离项

### 实际改动

- `src/lang_asm_names.c`：`RENAME_ALIASES` 追加 60 个 FMA 置换别名与
  9 个杂项纯改名别名（`brkpt`/`int01`/`int03`/`ud2a`/`ud2b`/`vldqqu`/
  `vmovqqa`/`vmovqqu`/`vmovntqq`）。别名表实际在本文件，不在卡里写的
  `lang_asm_internal.h`；该头文件只更新了 `RenameAlias` 的说明注释。
- `tools/insns.dat`：新增 `ud0`（`FIXED.0FFF`）、`ud1`（`FIXED.0FB9`）
  与 `nop2`（`FIXED.6690`），门控 `i80186`/`i386`；2026-12-03 补
  `ud0`/`ud1`/`ud2` 的 `gprW,gprmW` 形式（`GPR.0F:FF|B9|0B/r`）。
- `src/lang_asm_internal.h` / `src/lang_asm_encode.c`：`RenameAlias` 新增
  `vec_w`；四个 VEX 旧名在分派前校验向量操作数必须为 256 位。
- `tools/xref_access.dat`：登记 `ud0:2`/`ud1:2`/`ud2:2` 为 `- a`
  （未定义指令不访存，只记地址）。
- `tests/unit/test_lang_asm.c`：新增 TC-278 块，覆盖 10 个置换/杂项
  代表例、`ud0`/`ud1`/`nop2`、5 个 AVX 旧名与标签命名空间回归；
  2026-12-03 补 6 条 ud `reg,rm` 正例与 6 条旧名 128 位负例。
- `tests/unit/test_lang_disasm.c`：`66 90` 的期望文本由 `xchg ax, ax`
  改为 `nop2`（见偏离项 5）。
- `tests/unit_tests.py`、`tests/compare_nasm/nasm_syntax_matrix.py`：
  新增 TC-278 用例；矩阵 TC-278 子集 34 条全部与 EXPECT 一致。
- `docs/syntax-v0.1.md`：新增 FMA 置换/杂项别名说明（1.79→1.80）；
  补旧名 256 位限制与 `ud` 的 `reg,rm` 形式（1.80→1.81）。
- `docs/diagnostics.md`：因新增 3 个带码调用点，重新生成（902→905）。
- 未新增独立 CTest，故 `tests/test-cases.cmake` 与 `docs/test-cases.md`
  无改动。

### 偏离项

1. **置换名映射**：NASM 实测为**纯改名、操作数不重排**——`123`→`213`、
   `312`→`132`、`321`→`231`（如 `vfmadd312ps` 与 `vfmadd132ps` 同为
   `C4 E2 71 98 C2`）。卡里「按操作数顺序重排」不成立，按实测实现。
2. **`vldqqu` 的基础名是 `vlddqu`**（`F2 0F F0`，即 VLDDQU 的 256 位
   形式），不是卡里写的 `vmovdqu`。按 NASM 字节对拍修正。
3. **无数字名属 AMD FMA4，未实现**：`vfmaddps` 等 16 个是 4 操作数、
   VEX map3 + `/is4` 编码（NASM 实测 `C4 E3 79 68 C1 20`），与
   「本卡不新增编码种类」冲突，需另立 ADR/任务卡（L2）。因此本卡验收
   由 97 条调整为 **72 条**（60 置换 + 10 杂项 + 2 条真编码）。
4. **`nop2` 需要数据行**：它没有可复用的基础助记符，只能登记为
   `FIXED.6690`；卡的白名单原写「`insns.dat` 仅 `ud0`/`ud1`」，此处
   扩展为含 `nop2`。
5. **反汇编可见变化**：登记 `nop2` 后，`66 90` 由 `xchg ax, ax`
   规范化为 `nop2`（可重编回同字节）。已同步更新
   `test_lang_disasm.c`；未改诊断。
6. **`ud0`/`ud1` 只登记无操作数形式**：NASM 还允许带 ModRM 的
   `reg,rm` 形式；普查只覆盖无操作数形式，本卡初版不扩该形状。
   **2026-12-03 已补**：`ud0`/`ud1`/`ud2` 新增 `gprW,gprmW` 行，
   `ud2a`/`ud2b` 经别名继承；16/32/64 与内存形式均与 NASM 同字节。
7. **旧名别名的宽度是宽松接受**：别名按纯改名实现，因此
   `vldqqu`/`vmovqqa`/`vmovqqu`/`vmovntqq` 也接受 128 位形式；
   NASM 的这些旧名只接受 256 位（`vldqqu` 还只接受加载）。
   **2026-12-03 已收紧**：`RenameAlias.vec_w=32`，128 位寄存器报
   `AS105`，显式窄内存（如 `dword [eax]`）报 `AS120`。

### 验证

- 用 `tools/probes/insn_census.py` 的 `probe_one` 对 72 个助记符在
  16/32/64 位逐条实测：`same` 72/72，无 `reject`/`diff`。
- `nasm_syntax_matrix.py --filter tc278`：34 条全部与 EXPECT 一致。
- `test_lang_asm`：14285 checks 通过；`test_lang_disasm`：11073 checks
  通过；`unit_tests.py`：433 条通过。
- Release / Debug 全量 ctest：各 **287/287** 通过。
- `check_insn_tables.py`、`gen_nasm_unimplemented.py --check`、
  `gen_test_docs.py --check`、`check_docs.py`、`doc_version.py --check`、
  `git diff --check` 全部通过。

