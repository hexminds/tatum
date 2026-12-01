---
id: TC-216
title: P20 第三十七批：Intel Key Locker（kl/aeskle/widekl）
status: Complete
level: L2
phase: P20
owner: funnyddq
created: 2026-12-01
adr: ADR-0158
---

# TC-216 Intel Key Locker（kl/aeskle/widekl）

## 状态

Complete（2026-12-01 用户确认「按方案开工」；ADR-0158 Accepted；实现与全量验证已完成，提交待单独授权）

## 目标

1. 补 Key Locker 的 11 个助记符 / 11 个形式，挂三个新能力键：
   - `encodekey128` / `encodekey256`：`r32,r32`；
   - `loadiwkey`：`xmm,xmm`；
   - `aesenc128kl` / `aesdec128kl`：`xmm,m384`；
   - `aesenc256kl` / `aesdec256kl`：`xmm,m512`；
   - `aesencwide128kl` / `aesdecwide128kl`：`m384`，扩展号 `/0` `/1`；
   - `aesencwide256kl` / `aesdecwide256kl`：`m512`，扩展号 `/2` `/3`。
2. 新增类型词 `m384`（48 字节，`F_MEM_ONLY | F_NOSHARE`）。
3. 新增能力键 `kl` / `aeskle` / `widekl`，并挂 `tigerlake` / `alderlake` / `raptorlake`。
4. 登记 8 条访存分类，刷新矩阵、单测、文档与关键数字。

不做 AMX、`CR4.KL` 运行时状态、KeySource 与 `sapphirerapids` 型号归属（见 ADR-0158 §6）。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01～INV-04、INV-08）
- 设计章节：`docs/design-insn-tables.md`（编码种类、类型词、能力键）、`docs/insns.dat` 头部规格
- ADR：ADR-0158（本批）、ADR-0001、ADR-0002、ADR-0044、ADR-0065 D3、ADR-0144、ADR-0157
- 上游计划项：`docs/plan/roadmap.md` §12 P20
- 取证：NASM 3.02 `-f bin` 实测（ADR-0158 §2）；iced-x86 1.22 反解复核
  （`Code` 4283～4293，内存尺寸 384/512）；SDM Vol.2A 的 CPUID 与模式列

## 变更级别与理由

L2：新增 11 个语言可见形式、3 个能力键与 1 个类型词，改变生成物与能力闭包；
按 `change-control.md` §1 必须有 Accepted 的 ADR。既有指令字节、公共 API、
CLI 契约、诊断码与寄存器类均不变。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/gen_insn_tables.py`：`TYPE_WORDS` 末尾追加 `m384`（`K_VPATH`、
     `F_MEM_ONLY | F_NOSHARE`、`mem_w=48`、`E_MEM/E_VEC_ANY/H_DWQ`）；其余零改动。
   - `tools/insns.dat`：追加 ADR-0158 D3 的 11 行（放在 AES-NI 组之后）；
     头部类型词表补 `m384`，能力键说明补 `kl/aeskle/widekl` 的取值来源。
   - `tools/cpus.dat`：`[isa]` 末尾追加 `kl`、`aeskle`（父 `kl`）、`widekl`（父 `aeskle`）；
     `tigerlake`、`alderlake`、`raptorlake` 的 isa 列表追加 `kl,aeskle,widekl`。
   - `tools/xref_access.dat`：追加 D4 的 8 行。
   - `src/lang_insn_tables.h`、`src/lang_cpu_tables.h`：只跑生成器，不手改。
   - 测试：`tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
     `tests/compare_nasm/nasm_syntax_matrix.py`。
   - 文档：`docs/adr/0158-keylocker.md`、`docs/adr/README.md`、
     `docs/design-insn-tables.md`（追加本批小节）、`docs/plan/roadmap.md`、
     `docs/development-status.md`、`docs/development-log.md`、审计报告、本卡、交接记录。
2. **取向**
   - 全部复用既有 `SSE`（`F3 0F 38`）编码路径：`/r` 的 `reg=op0`、`rm=op1`，
     `/N` 的 `ModRM.reg=N`；不新增编码种类，不改 `lang_asm.c` / `lang_disasm.c`。
   - 能力按**行**挂组合键：`kl`、`kl+aeskle`、`kl+aeskle+widekl`；
     型号闭包由 `aeskle→kl`、`widekl→aeskle` 保证。
   - `m384` 只解决 48 字节句柄的匹配与诊断；反汇编不输出宽度前缀，与 `m512` 一致。
   - `DC` 的寄存器/内存二义由既有候选循环与 `form_rm_ok` 消解，不加特判。
3. **兼容性与影响面**
   - 只追加数据行与词汇条目；既有助记符、形式、字节、诊断码、寄存器类不变。
   - `TYPE_WORDS` 追加在末尾，既有枚举值与生成索引不位移。
   - 新增 3 个 ISA 键，能力掩码 84→87（仍在 128 位上限内）；既有型号闭包不变。
   - 生成物：助记符 1647→1658、形式 3448→3459、类型词 88→89、能力键 84→87、
     `insns.dat` 行数以实测为准（预计 +15）。
   - 审计计数预期变化（候选 60→49、两侧都成功 1218→1229、未定 599 不变），
     以重新生成的实测为准。
4. **被否决的方案与理由**：见 ADR-0158 §4——只加两个键、单键加代码特判、
   复用 `m`/`m512`、虚构显式 `xmm0`、新编码种类、照 NASM 放宽宽度、按 NASM 挂型号、
   顺带挂 `sapphirerapids`、本批做 AMX。
5. **验证方式**
   - 期望字节来源：ADR-0158 §2 的 NASM 3.02 表；iced-x86 1.22 的 `Code` 4283～4293。
   - 单测正例：两种 `encodekey` 宽度与 `r8d/r9d`、`loadiwkey` 高位寄存器、
     `aesenc/dec` 的 128/256 与 `xmm8`、`[r8+16]`、四个 `wide` 扩展号、
     `bits 32` 的 SIB、`bits 16` 的 `[bx+si]`、`cpu tigerlake/alderlake/raptorlake`。
   - 单测负例：`rax` 形式、`encodekey` 内存源、`loadiwkey` 内存源、
     `aes*kl` 寄存器源、`wide` 带显式 `xmm`、`oword`/`qword` 宽度不符（`AS235`）、
     `cpu nehalem` 缺键。
   - 反汇编：15 条 `DecCase` 与整段往返；`DC /3` vs `/0`、`D8 /0..3` 各一条。
   - 矩阵：`tc216-*` 覆盖 11 个助记符 + `bits 32/16`，全部 `same`。
   - 生成物：`gen_insn_tables.py`、`gen_cpu_tables.py` + `check_insn_tables.py`。
   - 审计：重新生成并 `--check`，记录实测计数。
   - 全量：Debug/Release `--clean-first` 构建与 CTest；文档门禁。

## 允许改动的文件（白名单）

- `docs/adr/0158-keylocker.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-216-keylocker.md`
- `tools/gen_insn_tables.py`
- `tools/insns.dat`
- `tools/cpus.dat`
- `tools/xref_access.dat`
- `src/lang_insn_tables.h`（仅重新生成）
- `src/lang_cpu_tables.h`（仅重新生成）
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/design-insn-tables.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）
- `.ai/sessions/`（本批交接记录）

## 明确禁止

- 不得手改 `src/lang_insn_tables.h` 或 `src/lang_cpu_tables.h`；只能跑生成器。
- 不得改动 `src/lang_asm.c`、`src/lang_disasm.c`、`src/lang_insn_tables.c`：
  本批按方案不需要 C 代码改动；若实现中发现必须改，先停下改方案。
- 不得改动既有 AES-NI/VAES/PCLMUL 数据行或诊断码。
- 不得给 `m384` 增加符号/重定位特判；内存寻址走既有路径。
- 不得把 `aeskle` 并入 `kl`，或因 NASM 行为放宽宽度前缀校验。
- 不得更新 Golden、放宽判据、删用例或跳过测试来绕过失败。

## 测试计划

### 红阶段（先失败）

- `test_lang_asm`：新增 18 条正例，当前全报 `AS121`（unsupported instruction）。
- `test_lang_disasm`：新增 15 条 `DecCase`，当前退化为 `db` 或长度不符。
- 矩阵：`tc216-*` 在 tatum 侧失败（`AS121`）。

### 绿阶段

- 加 11 行数据、8 行 xref、3 个键与 3 个型号行、`m384` 类型词；
  重新生成两个头文件；`python tools/check_insn_tables.py` 通过。

### 验证

- 单测：`test_lang_asm`、`test_lang_disasm` 全绿；记录新增用例数。
- 矩阵：`tc216-*` 全 `same`；全量矩阵无新增不符。
- 审计：重新生成报告并 `--check`。
- 全量：Debug/Release `--clean-first` 构建 + CTest 284/284；
  文档门禁（`check_docs.py`、`gen_test_docs.py --check`、`doc_version.py --check`）。

## 实际改动 / 偏离项

- 实际与方案一致：11 行数据、`m384`、3 个键、3 个型号行、8 条 xref、17 条 DecCase、
  18 条汇编正例 + 4 条能力正例与 10 条负例、16 条矩阵用例；`lang_asm.c` / `lang_disasm.c` 零改动。
- **偏离 1（白名单）**：`docs/syntax-v0.1.md` 追加 `kl`/`aeskle`/`widekl` 的键名说明并升版
  1.44→1.45。原因是 CTest `doc_cpu_names` 要求每个 `[isa]` 键都在语法规范中出现；属本批
  直接产生的机械同步，未改语义。
- **偏离 2（显示名）**：`kl` 的显示名取 `KeyLocker`（无空格）。`cpus.dat` 的列以空白分隔，
  `Key Locker` 会被解析成额外列；诊断文案实际为 `requires KeyLocker and AESKLE`。
- **偏离 3（负例写法）**：`m384` 的宽度负例用 `qword [rax]`，不用 `oword [rax]`。
  `oword` 不是本仓词法层的宽度关键字（会先报 `unexpected token '['`）；`qword` 与 48 字节
  不符，实测报 `AS235`（`48-byte memory operand`）。
- **偏离 4（型号）**：`sapphirerapids` 未挂键，按 ADR-0158 §6 等数据表证据，不按代号推断。
- **取证限制**：矩阵 `tc216-*` 的红阶段未单独采集（实现前未运行该脚本），绿阶段全量
  1166 条已覆盖且不符 0；红阶段证据为两个单测套件（25 条 FAIL、17/7149）。

## DoD

- [x] ADR-0158 置 Accepted；本卡置 Confirmed 后再写实现。
- [x] 11 行数据 + `m384` + 3 键 + 3 型号行 + 8 条 xref 落地，生成器 `--check` 通过。
- [x] 红阶段失败证据与绿阶段全量结果记录在交接。
- [x] 单测、矩阵、审计、双配置 CTest、文档门禁全部通过。
- [x] 关键数字按实测刷新；`development-log.md` 追加；交接记录写卡号 TC-216。
