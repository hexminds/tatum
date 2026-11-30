---
id: TC-173
title: CpuFeat 能力掩码扩容到 128 位
status: Confirmed
level: L2
phase: P20
owner: funnyddq
created: 2026-11-30
adr: ADR-0125
---

# TC-173 CpuFeat 能力掩码扩容到 128 位

## 状态

Confirmed（2026-11-30，用户当次指令「先做 CpuFeat 掩码扩容」）

## 目标

把 `CpuFeat` 从 `uint64_t` 扩到 128 位（两个 64 位字的结构体），解除
`[isa]` 的 64 键上限；本批不新增指令、不新增真实 ISA 键，现有位序、
型号能力、诊断文案与指令字节零变化。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-02 生成物、INV-05 C11 依赖）
- 设计章节：`docs/design-insn-tables.md`（特征键与 `CpuFeat` 表示）、
  `docs/syntax-v0.1.md` §9.3（`cpu` 与 `[isa]` 键的数据来源）
- ADR：ADR-0125（Accepted）；ADR-0124（负面后果与复审触发）
- 上游计划项：`docs/plan/roadmap.md` P20

## 变更级别与理由

L2：改变生成物契约（`lang_cpu_tables.h`/`lang_insn_tables.h` 的类型与
初始化格式）并触及编码器核心代码；按 `change-control.md` §1 须有
Accepted ADR。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/gen_cpu_tables.py`：`CpuFeat` 结构体、helper、`feat_init`、
     `validate()` 上限 128、三张表改用字面量。
   - `tools/gen_insn_tables.py`：`feat_expr()` 改为字面量表达式。
   - `src/lang_asm.c`：`CpuFeat` 的判零/比较/位包含/清零共 11 处改用
     `cpu_feat_*` helper。
   - `src/lang_cpu_tables.h`、`src/lang_insn_tables.h`：重新生成。
   - `tests/check_insn_tables.py`：新增 64/128 容量用例。
   - `tests/unit/test_lang_asm.c`：128 位 helper 边界断言。
2. **取向**：两个 `uint64_t` 字的结构体 + 生成头 helper；生成表用显式
   `{{lo, hi}}` 字面量；宏 `CPU_FEAT_XXX` 展开为 `cpu_feat_bit(N)`。
   复用现有位序与 `cpu_feat_name` 的拼接逻辑，不新增数据结构层次。
3. **兼容性与影响面**：类型宽度 8→16 字节；生成物文本大幅变化但语义
   等价；现有 64 键的位序与掩码值不变，指令字节、诊断文案、CLI 契约
   不变；矩阵与审计应零差异。
4. **被否决的方案与理由**：见 ADR-0125 §3——`__int128`（非 C11）、
   数组 typedef（不可赋值）、键合并（ADR-0124 已否决）、复合字面量宏
   （静态初始化不合法/MSVC 风险）、一次扩到 256 位（过度设计）。
5. **验证方式**：生成器合成 65/66/67 号键应成功且位 64 落在 `w[1]`，
   第 129 个键应干净失败；单测断言 `cpu_feat_bit(64).w[1] == 1` 等；
   `check_insn_tables.py` 逐字节复现两个头；双配置 CTest、矩阵、审计、
   文档门禁全绿。

## 允许改动的文件（白名单）

- `tools/gen_cpu_tables.py`、`tools/gen_insn_tables.py`
- `src/lang_cpu_tables.h`、`src/lang_insn_tables.h`（仅重新生成）
- `src/lang_asm.c`
- `tests/check_insn_tables.py`、`tests/unit/test_lang_asm.c`
- `docs/adr/0125-cpu-feat-128-bit-mask.md`、`docs/adr/README.md`
- `docs/design-insn-tables.md`、`docs/syntax-v0.1.md`
- `docs/development-status.md`、`docs/development-log.md`、
  `docs/plan/roadmap.md`、`.ai/sessions/`

## 明确禁止

- 不得手改 `src/lang_*_tables.h`；只能跑生成器。
- 不得新增或重排 `tools/cpus.dat` 的 `[isa]` 键（本批只扩容）。
- 不得改既有数据行、指令字节、诊断文案与匹配逻辑。
- 不得为通过用例放宽判据或更新 Golden。
- 通用禁止项见 `AGENTS.md` §8。

## 测试计划（先于实现填写）

1. 红阶段：
   - `tests/check_insn_tables.py` 的容量用例：临时 `cpus.dat` 插入
     `zzfeat64`/`zzfeat65`/`zzfeat66` 后生成器应成功（当前以
     `too many isa keys for a 64-bit mask` 失败）；插入第 129 个键应干净失败。
   - `test_lang_asm` 的 helper 断言在实现前无法编译（`cpu_feat_bit` 等不存在）。
2. 绿阶段：
   - 生成器容量用例通过，生成头含 `cpu_feat_bit(64)` 与
     `{{0x0000000000000000ull, 0x0000000000000001ull}}`。
   - `test_lang_asm` 断言：`cpu_feat_bit(64).w[1] == 1`、
     `cpu_feat_bit(127).w[1] >> 63 == 1`、`cpu_feat_bit(64).w[0] == 0`、
     `cpu_feat_contains(cpu_feat_bit(64), cpu_feat_bit(64))`、
     `!cpu_feat_contains(cpu_feat_bit(0), cpu_feat_bit(64))`、
     `cpu_feat_eq(CPU_FEAT_I386, cpu_feat_bit(2))`、
     `cpu_feat_is_zero(cpu_feat_zero())`。
3. 回归：现有 CPU 门控用例、矩阵 306、`nasm_diff`、`iced_check`、审计
   `--check` 与扩容前逐字节一致。

## 验收

- [ ] 红阶段：先写测试并看到失败（记录命令 + 失败数）
- [ ] 绿阶段：实现后相关测试全绿（记录命令 + 通过数）
- [ ] 按 `AGENTS.md` §2.2「编码器/词法/解析器/执行器核心代码」与
      「指令数据行/编码表」两行执行完整验证
- [ ] 生成物已重新生成并通过 `check_insn_tables.py`
- [ ] 受控文档已升版且本卡只做一轮 `+0.1`
- [ ] 提交信息含 `refactor(lang)` 与 TC-173/ADR-0125 锚点（待授权）
- [ ] 无新增编译警告

## 需要同步的文档

- [ ] `docs/adr/README.md`（ADR-0125 索引行）
- [ ] `docs/design-insn-tables.md`（`CpuFeat` 表示与 128 位上限）
- [ ] `docs/syntax-v0.1.md` §9.3（能力掩码 128 位）
- [ ] `docs/development-status.md`（64/64 → 64/128）
- [ ] `docs/development-log.md`（编年条目）
- [ ] `docs/plan/roadmap.md`（P20 扩容说明）
- [ ] `.ai/sessions/SESSION-20261130-06.md`

## 实际改动 / 偏离项（完成后填写）

- **改动清单**：`CpuFeat` 改为 `uint64_t w[2]` 结构体；`gen_cpu_tables.py`
  新增 `feat_init`/`feat_mask`、helper 与 128 位校验，生成头从
  `1ull << N` 改为 `cpu_feat_bit(N)`、三张表改 `{{lo, hi}}` 字面量；
  `gen_insn_tables.py` 的 `feat_expr()` 改字面量；`lang_asm.c` 15 处改用
  helper；重生成两个头（64 features / 62 cpus / 204 registers；
  1237 助记符 / 2509 形式）。
- **红阶段**：`python tests/check_insn_tables.py` 报
  「65th-67th [isa] keys rejected: … too many isa keys for a 64-bit mask」
  与「129th [isa] key produced unexpected error: … 64-bit mask」；
  `test_lang_asm` 编译失败（C2224 `.w` 左侧非结构体、C4013
  `cpu_feat_bit`/`cpu_feat_is_zero`/`cpu_feat_zero`/`cpu_feat_contains`/
  `cpu_feat_eq` 未定义）。
- **绿阶段**：`check_insn_tables.py` 通过（both headers match, 18 invalid
  rows rejected, 12 valid rows accepted）；`test_lang_asm` 9244→**9258**
  全绿；`test_lang_disasm` 保持 1789。
- **回归**：矩阵 306 条（同 284、不符 0）；`nasm_diff` mismatch 0；
  `iced_check` 276 例 mismatch 0；审计 `--check` 逐字节复现；
  Debug/Release CTest 各 **284/284**；构建零 warning。
- **升版**：`adr/README.md` 1.46→1.47、`design-insn-tables.md`
  0.58→0.59、`syntax-v0.1.md` 1.19→1.20、`development-status.md`
  2.69→2.70、`development-log.md` 0.251→0.252、`roadmap.md`
  0.110→0.111。
- **偏离项**：`RegDef.cpu` 保持「只取该键自身一位」的原语义（不展开
  父级闭包）。初版生成器误用 `isa_mask()` 把 `fs`/`gs` 的 `i386` 展开成
  `i8086+i286+i386+i80186`，导致 `AS084` 文案与 `cr8` 的 `AS085` 文案
  变化（`test_lang_asm` 8 处失败）；改回单键位后文案与扩容前逐字一致。

