---
id: TC-174
title: 操作数即地址的三条指令（umonitor、movdir64b、enqcmd/enqcmds）
status: Confirmed
level: L2
phase: P20
owner: funnyddq
created: 2026-11-30
adr: ADR-0126
---

# TC-174 操作数即地址的三条指令

## 状态

Confirmed（2026-11-30，用户在下一批选项卡片上选定「umonitor /
movdir64b / enqcmd(s)（推荐）」）

## 目标

补 `umonitor`（3 行）、`movdir64b`（3 行）、`enqcmd`（3 行）与
`enqcmds`（3 行）共 12 条数据行，使寄存器操作数的宽度与地址尺寸
按 SDM 配对：64 位模式下 `r32` 发 `0x67`、`r64` 不发，16/32 位模式
按默认地址尺寸切换。为此给传统 SSE 编码规格增加 `A16/A32/A64`
限定符、给类型词表增加 `m512`、给汇编器与反汇编器补 `ia` 处理，
并新增第 65 个扩展键 `enqcmd`。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-02 生成物、INV-03 数据驱动、
  INV-04 行序、INV-06 诊断带位置、INV-07 CLI 契约）
- 设计章节：`docs/design-insn-tables.md`（编码规格、类型词、`ia`）、
  `docs/syntax-v0.1.md` §9.3（扩展键）、§9.7（地址尺寸）
- ADR：ADR-0126（Accepted）；ADR-0124（本批范围来源）、ADR-0125
  （掩码容量）、ADR-0023（地址尺寸由地址寄存器决定）
- 上游计划项：`docs/plan/roadmap.md` §12「P20 补码」

## 变更级别与理由

L2：新增语言可见的指令与诊断码，并改变生成物契约（SSE 限定符、
新类型词、新扩展键）；按 `change-control.md` §1 须有 Accepted ADR。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/gen_insn_tables.py`：`ENC_LEGACY_RE` 接受 `A16/A32/A64`；
     `ia` 允许 kind 1；`TYPE_WORDS` 末尾追加 `m512`（`F_MEM_ONLY |
     F_NOSHARE`、`mem_w=64`）；更新 `InsnForm.ia` 注释。
   - `tools/insns.dat`：头部补 SSE 地址尺寸限定符与 `m512` 说明；
     系统族段追加 12 行。
   - `tools/cpus.dat`：`[isa]` 末尾追加 `enqcmd`。
   - `tools/xref_access.dat`：追加 `movdir64b - r`、`enqcmd - r`、
     `enqcmds - r`。
   - `src/lang_asm.c`：`emit_insn_form()` 对 kind 1 的 `ia` 做模式
     校验、地址尺寸一致性校验（AS258）与纯寄存器形式的 `0x67` 发射。
   - `src/lang_disasm.c`：`render_kind1()` 入口要求 `f->ia == c->adsz`。
   - `src/diag_codes.def`：新增 `AS258`；重新生成 `docs/diagnostics.md`。
   - `src/lang_cpu_tables.h`、`src/lang_insn_tables.h`：重新生成。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：19 条 `same`。
   - `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`：
     逐字节、失败路径与反汇编渲染/往返用例。
   - 文档：ADR README、`design-insn-tables.md`、`syntax-v0.1.md`、
     `development-status.md`、`development-log.md`、审计报告、本卡、
     交接记录。
2. **取向**：数据行限定符 + 复用 `InsnForm.ia`；汇编器按 `ia` 校验
   内存地址尺寸并只为无内存操作数的形式补 `0x67`；反汇编把 `ia`
   当作形式匹配条件。不新增编码 kind、不在 C 代码里特判助记符。
3. **兼容性与影响面**：现有 12 条 SSE 行之外的所有数据行不变；
   `InsnForm` 结构体不加字段（复用 `ia`），生成头的数值序列只在新增
   行/类型词/键处增长；`[isa]` 追加在第 65 位，前 64 位不变；新增
   诊断码 AS258 使诊断文档计数 +1；既有指令字节零变化。
4. **被否决的方案与理由**：见 ADR-0126 §3——助记符特判（违反
   INV-03）、新增 kind（改动面过大）、`m` 代替 `m512`（放过 qword）、
   `zmm/m512`（强制向量寄存器）、新增 `ar16/ar32/ar64` 类型词（要扩
   类型词描述符，`ia` 已存在）、`m512` 共享宽度（4 与 64 冲突）、
   跟随 NASM 的两处缺陷（16 位 `[bx]` 编成 `[edi]`、32 位 ENQCMD 报错）。
5. **验证方式**：矩阵 19 条与 NASM 3.02 逐字节相同；单测覆盖
   `r16/r32/r64`、`0x67`、高寄存器与两条地址尺寸不一致的失败路径；
   反汇编断言 `67` 与否对应 `eax`/`rax`/`ax` 的文本并整段往返；
   审计报告重跑后四条候选转成功且 `--check` 复现；Debug/Release
   CTest 全绿、构建零 warning。

## 实际改动

- `tools/gen_insn_tables.py`：`ENC_LEGACY_RE` 接受 `A16/A32/A64` 并写入
  `ia`（kind 1/5 保留，其余清零）；`TYPE_WORDS` 末尾追加 `m512`
  （`F_MEM_ONLY|F_NOSHARE`、`mem_w=64`）；更新 `InsnForm.ia` 注释。
- `tools/insns.dat`：头部补 A 限定符与 `m512` 说明；系统族段追加 12 行
  （`umonitor` 3、`movdir64b` 3、`enqcmd` 3、`enqcmds` 3）。
- `tools/cpus.dat`：`[isa]` 追加第 65 个键 `enqcmd`（ortho、32 位起）。
- `tools/xref_access.dat`：`movdir64b - r`、`enqcmd - r`、`enqcmds - r`。
- `src/lang_asm.c`：`emit_insn_form()` 新增 kind 1 的 `ia` 处理（AS202/
  AS203 模式门控、AS258 地址尺寸一致性、纯寄存器形式的 `0x67` 与
  i386 门控）。
- `src/lang_disasm.c`：`render_kind1()` 入口要求 `f->ia == c->adsz`。
- `src/diag_codes.def`：新增 `AS258`；重新生成 `docs/diagnostics.md`
  （498 → 499 码）。
- 生成物：`src/lang_cpu_tables.h`（65 features / 62 cpus / 204 registers）
  与 `src/lang_insn_tables.h`（1241 助记符 / 2521 形式），由生成器重出。
- 测试：`test_lang_asm` 9258 → **9327**、`test_lang_disasm` 1789 →
  **1969**（18 个 DecCase + 3 段往返）；`nasm_syntax_matrix` 306 →
  **325**（19 条全 `same`、不符 0）；`nasm_diff` 306 / `iced_check` 276
  零 mismatch。
- 文档：ADR-0126、ADR README 1.48、`design-insn-tables.md` 0.60、
  `syntax-v0.1.md` 1.21、审计报告 0.9（两侧成功 977 / 候选 301 /
  未定 599，`--check` 复现）、`development-status.md` 2.71、
  `development-log.md` 0.253、roadmap 0.112、本卡与交接记录。

## 外部工具缺陷

- **BUG-033**：NASM 3.02 在 `bits 16` 把 `movdir64b eax, [bx]` 静默编成
  `[edi]`，在 `bits 32` 误拒 `enqcmd eax, [ebx]`；两处均不进入 `same`
  判据，详见 `.ai/bug-log.md`。

## 偏离项

1. **`tests/check_insn_tables.py` 未列入白名单但必须改**：TC-173 的容量
   用例把「追加的第 65~67 个键」写死为 `zzfeat64..66` 并断言落在第 64
   位；本批真实键数变为 65 后该假设失效。改为按当前 `[isa]` 键数
   （`_isa_key_count()`）动态计算追加键的位次与掩码，避免每加一个键
   就要改一次测试。`test_lang_asm` 里 TC-173 的「第 64 位无名字」断言
   随之改用第 127 位（`top`），语义仍是「未命名的位」。
2. **iced-x86 覆盖口径**：`iced_check.py` 复用 `nasm_diff.py` 的
   `bits 16` + `cpu 8086` 语料，本批三条指令在该门控下不可编，故 276
   例未增加；三条指令的 32/16/64 位字节已用 iced-x86 逐条解码核对
   （ADR-0126 §1 表），并以反汇编往返用例锁定。
3. **`m512` 不接受显式 `zword`**：语言侧目前没有 512 位宽度词，裸
   内存即可表达；与既有 `zmm/m512` 的写法一致，ADR-0126 §4 已登记为
   复审触发。
