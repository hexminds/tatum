---
id: TC-172
title: 系统新指令小族（8 个助记符）
status: Confirmed
level: L2
phase: P20
owner: funnyddq
created: 2026-11-30
adr: ADR-0124
---

# TC-172 系统新指令小族

## 状态

Confirmed（2026-11-30T15:20:00+08:00，用户在选项卡片上选定
「系统新指令小族（推荐）」）

## 目标

按 ADR-0124 补 `rdpid`/`cldemote`/`movdiri`/`ptwrite`/`senduipi`/
`umwait`/`tpause`/`lkgs` 的 13 个形式，使汇编字节与 NASM 3.02 逐字节
相同、反汇编可往返；同时新增 7 个 CPUID 粒度的扩展键。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01/03/04/06/07）、
  `docs/syntax-v0.1.md` §9.3（`cpu` 与 `[isa]` 键）
- 设计章节：`docs/design-insn-tables.md` §3（数据行）、§4（特征键）、
  `docs/05-high-level-design.md` §4（编码种类）
- ADR：ADR-0124（Accepted）
- 上游计划项：`docs/plan/roadmap.md` P20

## 变更级别与理由

L2：新增助记符与 `cpu` 可用的扩展键属于语言可见行为
（`change-control.md` §1），须有 Accepted ADR。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/cpus.dat`：`[isa]` 末尾追加 7 键（D2）。
   - `tools/insns.dat`：系统族段加 13 行（D1）。
   - `tools/xref_access.dat`：加 `cldemote a`、`movdiri w -`、`lkgs r`。
   - `src/lang_cpu_tables.h`、`src/lang_insn_tables.h`：重新生成。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：18 条用例。
   - `tests/unit/test_lang_asm.c`：逐字节正例、扩展寄存器、`0x67`、
     负例与 `lang_is_mnemonic`。
   - `tests/unit/test_lang_disasm.c`：17 条整段往返。
   - `docs/syntax-v0.1.md` §9.3：补 7 个键及 CPUID 位。
2. **取向**：纯数据行 + 特征键；复用现有 `SSE` 编码种类、`/s`、
   `W`、`F2`/`F3`/`66` 前缀与 `m`/`m16`/`m32`/`m64` 类型词。
   生成器与编码器零改动，反汇编随唯一源自动获得解码。
3. **兼容性与影响面**：只新增形式，不改既有助记符与字节；
   `lang_cpu_tables.h` 是生成物，需重生成并跑 `gen_cpu_tables.py
   --check`；`[isa]` 位序只追加不改既有位。审计报告候选减少。
4. **被否决的方案**：见 ADR-0124 §3，主要有「每助记符一键」（掩码
   溢出）、「本批扩掩码」（无关基础设施）、「挂到 fsgsbase」
   （CPUID 位不同）、「同批做 umonitor/movdir64b/enqcmd」（需地址
   尺寸能力）。
5. **验证方式**：字节取自 ADR-0124 §1 的 NASM 3.02 实测（并与
   iced-x86 的 `RDPID_R64`/`LKGS_R32M16`/`MOVDIRI_*` 编码名核对）；
   矩阵 18 条、单测逐字节、反汇编往返；审计报告 `--check` 复现。

## 允许改动的文件（白名单）

- `tools/cpus.dat`、`tools/insns.dat`、`tools/xref_access.dat`
- `src/lang_cpu_tables.h`、`src/lang_insn_tables.h`（仅重新生成）
- `tests/compare_nasm/nasm_syntax_matrix.py`、`tests/unit/test_lang_asm.c`、
  `tests/unit/test_lang_disasm.c`
- `docs/syntax-v0.1.md`、`docs/comparison/nasm-insn-coverage-audit-2026-11.md`、
  `docs/development-status.md`、`docs/development-log.md`、
  `docs/plan/roadmap.md`、`docs/adr/README.md`、`.ai/sessions/`

## 明确禁止

- 不得手改 `src/lang_*_tables.h`；只能跑生成器。
- 不得改既有数据行、编码器、生成器逻辑与诊断文案。
- 不得为通过用例放宽匹配或更新 Golden。
- 通用禁止项见 `AGENTS.md` §8。

## 测试计划（先于实现填写）

1. 矩阵先红（当前全部 `AS121`）：`rdpid eax/rax/r8`、
   `cldemote [eax]/[rax]`、`movdiri` 四种、
   `ptwrite eax/rax`、`senduipi rax/r8`、`umwait eax`、`tpause eax`、
   `lkgs eax/ax/word [rax]/[eax]`，共 18 条。
2. 单测：
   - `rdpid eax` = `F3 0F C7 F8`、`rdpid r8` = `F3 41 0F C7 F8`；
   - `cldemote [rax]` = `0F 1C 00`、`cldemote [eax]` = `67 0F 1C 00`；
   - `movdiri [rax], eax` = `0F 38 F9 00`、`[rax], rax` = `48 0F 38 F9 00`、
     `[rax], r8` = `4C 0F 38 F9 00`；
   - `ptwrite eax` = `F3 0F AE E0`、`ptwrite rax` = `F3 48 0F AE E0`；
   - `senduipi rax` = `F3 0F C7 F0`；
   - `umwait eax` = `F2 0F AE F0`、`tpause eax` = `66 0F AE F0`；
   - `lkgs eax` = `F2 0F 00 F0`、`lkgs word [rax]` = `F2 0F 00 30`、
     `lkgs [eax]` = `67 F2 0F 00 30`；
   - 负例：`senduipi eax`、`umwait rax`、`tpause rax`、
     `lkgs dword [rax]`、`lkgs qword [rax]`、`cpu 8086` + `rdpid eax`；
   - `lang_is_mnemonic("RDPID")` 等。
3. 反汇编：上列 17 条整段往返（含 `lkgs ax`，解码为 `lkgs eax`
   后字节不变）。

## 验收

- [ ] 红阶段：先写测试并看到失败（记录命令 + 失败数）
- [ ] 绿阶段：实现后相关测试全绿（记录命令 + 通过数）
- [ ] 按 `AGENTS.md` §2.2「指令数据行/编码表」行执行完整验证
- [ ] 生成物已重新生成并通过 `check_insn_tables.py` 与
      `gen_cpu_tables.py --check`
- [ ] 受控文档已升版且本卡只做一轮 `+0.1`
- [ ] 提交信息含 `feat(lang)` 与 TC-172/ADR-0124 锚点
- [ ] 无新增编译警告

## 需要同步的文档

- [ ] `docs/syntax-v0.1.md` §9.3（7 个键）
- [ ] `docs/adr/README.md`（ADR-0124 索引行）
- [ ] `docs/plan/roadmap.md` P20（第七批）
- [ ] `docs/development-status.md`（关键数字实测）
- [ ] `docs/development-log.md`（编年条目）
- [ ] `.ai/sessions/SESSION-20261130-05.md`

## 实际改动 / 偏离项（完成后填写）

- **改动清单**：`cpus.dat` +7 键；`insns.dat` +13 行；`xref_access.dat`
  +3 条；重生成 `lang_cpu_tables.h`（64 features）与
  `lang_insn_tables.h`（1237 助记符 / 2509 形式）；矩阵 +18 条；
  `test_lang_asm` +61 checks（9183→9244）；`test_lang_disasm` +55
  checks（1734→1789）；文档见下。
- **红阶段**：`test_lang_asm` 28 处失败、`test_lang_disasm` 1 处失败
  （9224/1735 checks）；矩阵 `--filter sys-` 18 条、逐字节相同 0、
  不符 18。
- **绿阶段**：`test_lang_asm` 9244/9244、`test_lang_disasm` 1789/1789；
  矩阵 306 条、不符 0；`nasm_diff` mismatch 0；`iced_check` mismatch 0；
  宏矩阵 186 条、不符 0；审计 `--check` 通过（973/305/599）；
  Debug/Release CTest 各 284/284；构建零 warning。
- **升版**：`docs/adr/README.md` 1.45→1.46、`development-log.md`
  0.250→0.251、`development-status.md` 2.68→2.69、`roadmap.md`
  0.109→0.110、`syntax-v0.1.md` 1.18→1.19、审计报告 0.7→0.8。
- **偏离项**：
  1. `umonitor` / `movdir64b` / `enqcmd(s)` 从原选项描述的范围移出：
     r32 地址操作数需发 `0x67`，`movdir64b`/`enqcmd(s)` 还要求目的
     寄存器宽度与地址尺寸配对；现有类型词无法表达，硬加会让反汇编
     文本语义错误。ADR-0124 §1/§3 已登记，留待下一批。
  2. `[isa]` 恰好填满 64/64；掩码扩容未纳入本批，作为下一批的前置项
     写进 ADR 负面后果与交接记录。
  3. `rdpid` 行序改为 r64 在前（与 iced 的 `RDPID_R64` 一致），
     `lkgs` 保持 r32 在前（iced `LKGS_R32M16`）；NASM 的 16/32 位
     拼写作为别名行保留。
