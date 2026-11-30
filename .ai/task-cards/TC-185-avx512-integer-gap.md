---
id: TC-185
title: AVX-512 整数补口（VNNI、VBMI2、BITALG/VPOPCNTDQ、DQ 位逻辑与 vpermw）
status: Confirmed
level: L2
phase: P20
owner: funnyddq
created: 2026-11-30
adr: ADR-0129
---

# TC-185 AVX-512 整数补口

## 状态

Confirmed（2026-11-30，用户在方案确认卡片上选定「确认并开始实现」）

## 目标

补 29 个助记符、37 条数据行，覆盖 AVX-512 整数侧五组缺口：

- DQ 位逻辑：`vpandq`、`vpandnq`、`vporq`、`vpxorq`（各 2 行，含
  `m64bcst` 广播，`avx512f`）；
- 字置换：`vpermw`（1 行，`avx512bw`）；
- VBMI2 压缩/展开：`vpcompressb/w`、`vpexpandb/w`（各 1 行，
  `avx512vbmi2`）；
- BITALG/VPOPCNTDQ：`vpopcntb/w`（`avx512bitalg`）、`vpopcntd/q`
  （`avx512vpopcntdq`）；
- VNNI：`vpdpbusd`、`vpdpbusds`、`vpdpwssd`、`vpdpwssds`（各 2 行，
  含 `m32bcst`，`avx512vnni`）；
- VBMI2 双寄存器移位：`vpshldw/d/q`、`vpshrdw/d/q`（立即数形式）与
  `vpshldvw/d/q`、`vpshrdvw/d/q`（向量形式），各 1 行，
  `avx512vbmi2`。

为此给 EVEX 元组增加 `T1`、把 `mem_analyze()` 的「不压缩」哨兵从 1
改为 0、新增 4 个扩展键并挂到 `icelake`/`sapphirerapids`/`zen4`。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-02 生成物、INV-03 数据驱动、
  INV-04 行序、INV-06 诊断带位置）
- 设计章节：`docs/design-insn-tables.md`（EVEX 规格、元组、`/s`、
  类型词）、`docs/syntax-v0.1.md` §9.3（扩展键）
- ADR：ADR-0129（本批，Proposed）、ADR-0115（审计口径）、ADR-0124
  （分批方式）、ADR-0125（掩码容量）
- 上游计划项：`docs/plan/roadmap.md` §12「P20 补码」

## 变更级别与理由

L2：新增语言可见的指令与 4 个扩展键，改变生成物内容（数据表、CPU
表）；按 `change-control.md` §1 须有 Accepted ADR。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：AVX-512 段按族追加 37 行（ADR-0129 D1）。
   - `tools/gen_insn_tables.py`：`ENC_EVEX_RE` 元组分支加入 `T1`，
     更新头部元组说明。
   - `tools/cpus.dat`：`[isa]` 末尾追加 4 个键；`icelake`、
     `sapphirerapids`、`zen4` 三行末尾追加这 4 个键。
   - `tools/xref_access.dat`：29 条访存分类（ADR-0129 D4）。
   - `src/lang_asm.c`：`mem_analyze()` 的 `disp8_scale` 语义改为
     「0 = 不压缩」；6 处非元组调用点的实参 1 → 0；EVEX 调用点直接传
     `n`（含 0 与 `T1` 的 1）。
   - `src/lang_cpu_tables.h`、`src/lang_insn_tables.h`：重新生成。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：约 24 条 `same`。
   - `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`：
     逐字节、失败路径与反汇编渲染/往返用例。
   - 文档：ADR-0129 与索引、`design-insn-tables.md`（元组与批次记录）、
     `syntax-v0.1.md` §9.3、审计报告、`development-status.md`、
     `development-log.md`、roadmap、本卡、交接记录。
2. **取向**：全部行为由数据行驱动，不在 C 代码里特判助记符；机制改动
   只有 `T1` 与压缩哨兵两处，且对既有行语义等价；型号行只追加键，
   不改父链与位序。
3. **兼容性与影响面**：既有 2521 个形式的字节零变化；新增行只增长
   生成表；`[isa]` 在末尾追加 4 键，前 65 位位序不变，掩码 128 位
   足够；3 个型号行的能力集变大（只增不减）；不改诊断码、不改 CLI。
4. **被否决的方案与理由**：见 ADR-0129 §3——助记符特判、VEX+EVEX
   双登记、`T4` 冒充、拆 `m128/m256/m512` 行、`T1` 专用分支、只加键
   不加型号、照抄 NASM 的 `vpexpandb` 存储形式。
5. **验证方式**：NASM 3.02 与 iced-x86 实测字节（ADR-0129 §1 表）；
   矩阵约 24 条逐字节相同；单测覆盖寄存器/`disp8 × N`/广播/掩码/
   128-256-512 三档与失败路径；反汇编整段往返；审计重跑后 29 个
   助记符的模板候选转成功且 `--check` 复现；Debug/Release CTest
   全绿、构建零 warning。

## 实际改动

| 文件 | 改动 | 关联 |
| --- | --- | --- |
| `tools/insns.dat` | 末尾追加 D9 段 37 行（29 助记符，五族） | ADR-0129 D1 |
| `tools/gen_insn_tables.py` | `ENC_EVEX_RE` 元组分支加入 `T1`，更新元组说明 | D3 |
| `tools/cpus.dat` | `[isa]` 追加 4 键（65→69）；`icelake`/`sapphirerapids`/`zen4` 追加 | D2 |
| `tools/xref_access.dat` | 追加 29 条访存分类 | D4 |
| `src/lang_asm.c` | `mem_analyze()` 哨兵 1→0、6 处调用点改 0、EVEX 传 `n` | D3 |
| `src/lang_insn_tables.h` / `src/lang_cpu_tables.h` | 重新生成（2521→2558 形式、1241→1270 助记符、65→69 键） | INV-02 |
| `tests/unit/test_lang_asm.c` | 新增五族逐字节用例、`T1/T2` 位移、广播、门控负例；9327→9416 | D6 |
| `tests/unit/test_lang_disasm.c` | 13 条 DecCase + 33 行整段往返；1969→2150 | D5/D6 |
| `tests/compare_nasm/nasm_syntax_matrix.py` | 新增 35 条，全部 `same`；325→360 | D6 |
| `docs/comparison/nasm-insn-coverage-audit-2026-11.md` | 重跑：侧成功 977→1006、候选 301→272，`--check` 复现 | D6 |
| `docs/syntax-v0.1.md` / `docs/design-insn-tables.md` | 4 个扩展键；`T1` 与批次记录；版本 1.22 / 0.61 | D2/D3 |
| `docs/development-status.md` / `development-log.md` / `roadmap.md` | 状态、编年与 P20 第九批 | 流程 |

## 偏离项

- 设计方案写「8 处非元组 `mem_analyze` 调用」，实际为 **6 处**；实现按
  实际 6 处修改，ADR-0129 与卡内文字已同步为 6（ADR 版本 1.0→1.1）。
- `test_lang_disasm` 的广播渲染带元素尺寸前缀（`qword`/`dword`），与
  既有 EVEX 广播渲染一致；用例按实际文本断言，未改渲染规则。
- 其余与方案一致，无范围变化。
