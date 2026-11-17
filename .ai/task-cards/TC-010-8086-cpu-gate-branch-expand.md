---
card_id: TC-010
title: cpu 8086 的 0F 门控与长条件分支展开
level: L2
status: Proposed
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0012]
related_task: [G3, G6]
related_inv: [INV-01, INV-06]
---

# TC-010 `cpu 8086` 的 `0F` 门控与长条件分支展开

> **状态说明**：本卡为 `Proposed`（2026-11-18）。改动会让既有输入
> 从「照编」变成报错、让 `cpu 8086` 下的长条件分支字节变化，属
> `change-control.md` §1 的「语言可见行为」+「编码器核心代码」，
> 按 L2 走。先有 ADR-0012，卡与 ADR 一并确认后再动代码。

## 目标

`cpu 8086` 下不再产出 8086 上不存在的字节，同时保证「跨过 127 字节的
条件分支」仍然可写。三条可判定标准：

1. **`0F` 映射整体门控**：`cpu 8086` 下任何 `map == 1` 的形式都不可选，
   报 `'<mn>' requires 80286 or later (0F-prefixed opcodes do not exist
   on the 8086)`。现状实测（`bits 16` + `cpu 8086`）：

   | 写法 | tatum 现产物 | NASM `cpu 8086` |
   | --- | --- | --- |
   | `movzx ax, al` | `0F B6 C0` | 报 `no instruction for this cpu level` |
   | `lgdt [bx]` | `0F 01 17` | 同上 |
   | `cpuid` | `0F A2` | 同上 |
   | `xadd [bx], ax` | `0F C1 07` | 同上 |
   | `setz al` | `0F 94 C0` | 同上 |

2. **长条件分支展开**：`cpu` 不支持 `i386` 时，`jcc` 目标超出 rel8
   改发 `7x 03 E9 <rel16>`（5 字节，与 NASM 一致）；`cpu 386` 及以上
   仍发 `0F 8x`（现状，字节不变）。

   | 条件 | 目标位移 | 现产物 | 目标产物 |
   | --- | --- | --- | --- |
   | `cpu 8086` / `cpu 286` | 超出 rel8 | `0F 84 <rel16>`（386 编码） | `74 03 E9 <rel16>` |
   | `cpu 8086` / `cpu 286` | 在 rel8 内 | `74 <rel8>` | 不变 |
   | `cpu 386`+ / 默认 | 超出 rel8 | `0F 84 <rel16>` | 不变 |
   | `bits 64` / 默认 | 任意 | 近形式 | 不变 |

3. **`0F` 数据行的能力标注补齐**：42 条 feature 为 `-` 的 `0F` 行按
   引入层级标注，使 `cpu 286`/`cpu 386` 目标也能精确门控（G6 的正题
   之一，本卡只做「8086 侧必须」的这批）。

不改变的（逐条要有断言）：

| 写法 | 字节 | 说明 |
| --- | --- | --- |
| `bits 16` 默认 cpu 的 `je far` | `0F 84 xx xx` | cpu 支持 i386，不展开 |
| `bits 64` 全部既有断言 | 不变 | 不进展开分支 |
| `cpu 286` 的 `smsw ax` / `lgdt [bx]` | `0F 01 …` | 286 有 `0F`，只挡 386 专有形式 |
| `cpu 8086` 的 `jmp far_l`（长） | `E9 xx xx` | `jmp rel16` 是 8086 原生 |
| `cpu 8086` 的 `loop` 越界 | 报 `branch target out of range` | 只有 rel8 形式，不展开 |

## 依据

- SDM Vol.2：`0F` 双字节操作码自 80286 引入；`Jcc rel16`（`0F 8x`）
  自 386 引入，8086/286 只有 `Jcc rel8`（`7x`）。
- NASM 3.02 实测（2026-11-18）：`cpu 8086` 下 `movzx`/`lgdt` 报
  `no instruction for this cpu level`；`je` 超 rel8 展开为
  `75 03 E9 C8 00`（`org 0x7C00`，目标 +200）。
- `docs/adr/0012-8086-completeness.md` 决策 D2、D3。
- ADR-0010（186 专有形式的门控先例：`cpu 8086` 报 `requires 80186`）。
- 现状实测（入库对拍矩阵 `tests/compare_nasm/nasm_diff.py`，
  `bits 16` + `cpu 8086`，提交 `91b9e3e` 之后）：`nasm_err` 2 条
  （`movzx`/`lgdt`），`len` 中 24 条是 `jcc` 的 `0F 8x`。

## 变更级别与理由

**L2**：改 `src/lang_asm.c` 的编码器核心（形式选择 + 分支松弛 + 发射）
与指令数据行的能力标注，属 `change-control.md` §1「语言可见行为」
（新诊断、新字节）。

**不做的事**：不做 `bits 32`；不做 286/386 的全量能力分层（只标本卡
列出的 42 条 + 13 条 `FIXED` 行）；不改 `insns.dat` 的编码串。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `src/lang_asm.c`
     - `enc_insn_db`：在模式限定检查之后加通用门控——
       `if (f->map == 1 && !cpu_has(a, CPU_FEAT_I286)) { feat_blocked =
       CPU_FEAT_I286; continue; }`，并把「全形式落空」时的诊断换成
       专用文案（`requires 80286 or later (0F-prefixed opcodes do not
       exist on the 8086)`），仅当 `feat_blocked == CPU_FEAT_I286` 时用。
     - `relax_step`：`branch_near[]` 由「0 短 / 1 近」扩为
       「0 短 / 1 近 / 2 展开」。位移超出 rel8 时按
       `cpu_has(&a, CPU_FEAT_I386)` 选 1 或 2。
     - `emit_br_form`：`mode == 2` 时写 `短操作码` + `03` + `E9` +
       `rel16`（位移基准 = 指令起点 + 5），`b->len` 同期为 5；
       `rec->size` 由 `b->len` 得到，松弛自动收敛。
     - elf64 的 extern 分支：`cpu` 不支持 i386 时报
       `extern branch requires 386 or later`（8086 目标无重定位分支）。
   - `tools/insns.dat`：42 条 `0F` 行的 feature 列按引入层级补标：

     | 助记符（行数） | 标注 |
     | --- | --- |
     | `movsx`(5)、`movzx`(5)、`xadd`(2)、`cmpxchg`(2)、`bt`/`bts`/`btr`/`btc`(8)、`bsf`/`bsr`(2)、`imul gprW,gprmW`(1)、`$setcc`(1) | `i386` |
     | `bswap`(2) | `i486` |
     | `cpuid`(1)、`invd`(1)、`wbinvd`(1) | `i486` |
     | `rdtsc`(1)、`rdmsr`(1)、`wrmsr`(1) | `i586` |
     | `rdpmc`(1)、`sysenter`(1)、`sysexit`(1)、`$cmovcc`(1) | `i686` |
     | `syscall`(1)、`swapgs`(1) | `x86-64` |
     | `clts`(1)、`ud2`(1) | `i286` / `i386` |

     共 42 行；`FIXED` 形式的 `0F` 字节（`cpuid`/`rdtsc`/`rdpmc`/
     `rdmsr`/`wrmsr`/`syscall`/`swapgs`/`ud2`/`invd`/`wbinvd`/`clts`/
     `sysenter`/`sysexit`）同表标注——它们是 `FIXED` 规格，通用 `map`
     门控抓不到，只能靠 feature。
   - `tests/unit/test_lang_asm.c`：门控矩阵与展开矩阵（见测试计划）。
   - 新 Golden `lang_8086_branch`（`bits 16` + `cpu 8086` + `org`
     + 跨 200 字节的条件分支，含 `je` 展开与 `jmp` 不变）。
   - 生成物：`python tools/gen_insn_tables.py`、`gen_cpu_tables.py`
     重新生成；`tests/test-cases.cmake` 登记；`docs/test-cases.md` 重生成。
   - 文档：`syntax-v0.1.md` §9.6（8086 的分支形态与展开规则）、§9.7
     （`cpu 8086` 的能力边界）、`design-insn-tables.md` §5（门控与
     松弛三态）、`roadmap.md` §8（G6 前置完成）、`development-status.md`、
     `development-log.md`、`docs/03-requirements.md`（实现时登记 FR）。

2. **取向（为什么这样切）**
   - **用 `map == 1` 做通用门控**：`0F` 是 80286 引入的**整段操作码
     空间**，用「映射级」规则表达比逐行 feature 更贴近事实，且不会漏
     行（42 条 `0F` 行 + 13 条 `FIXED` 行之外，未来新增的 `0F` 行自动
     受控）。`FIXED` 行因为编码串里没有 `map` 字段，只能靠 feature。
   - **展开而不报错**：见 ADR-0012 D3（合法性 + NASM 既定做法 +
     实模式代码常见形态）。
   - **松弛用三态而非布尔**：`branch_near[]` 现在只有两种状态，展开是
     第三种布局（5 字节）。加一个取值比新增一套并行数组简单，且
     `relax_step` 与 `emit_br_form` 共用同一数组，不会出现两处不同步。
   - **`cpu_has(i386)` 作为展开判据而不是数据行 feature**：`jcc` 的
     rel8 与 rel16 是**同一数据行**的两种形态（`BR.jcc:8x:7x`），
     feature 是整行属性，标 `i386` 会把 rel8 也一起挡掉。
   - **`FIXED` 行只补 feature、不改编码串**：`FIXED` 规格没有模式/能力
     字段可挂，feature 是唯一入口；补标注顺带让 `cpu 286`/`cpu 386`
     目标更准确。

3. **兼容性与影响面**
   - `bits 16` + 默认 cpu：**字节零变化**（有 i386，不展开）。
   - `bits 16` + `cpu 8086`：`0F` 指令由「照编」变报错；长条件分支
     由 `0F 8x` 变 `7x 03 E9 rel16`（5 字节，比原来 +1）。
   - `bits 16` + `cpu 286`：386 专有 `0F` 指令报错、`0F 00/01` 族仍
     可用；长条件分支展开。
   - `bits 64`：不变（默认 cpu 含 i386；`0F` 行 feature 补标不影响
     64 位目标，因为它们本来就要求更高层级）。
   - 受影响既有断言：`bits 16` + `cpu 8086` 的 `jcc` 用例（若有）、
     `cpu 8086` 下「成功编出 `movzx`」的用例（若有，属反面断言，需
     改成失败）。实测现有单元测试无此类用例，需新增。

4. **被否决的方案与理由**
   - **(A) 长条件分支报错**：见 ADR-0012 §3(B)。
   - **(B) 给 `jcc` 行加 `i386`**：会把 rel8 也挡掉（ADR-0012 §3(C)）。
   - **(C) 只逐行标 feature、不做 `map` 门控**：42 行 + 13 行都要标，
     漏一行就漏一条（ADR-0012 §3(D)）。
   - **(D) 展开成 `jcc 短 + jmp near` 的两条独立数据行**：数据层无法
     表达「同一条源码语句产出两条指令」，布局与位移都要在编码器里算。
   - **(E) `cpu 8086` 下把 `0F` 一律当「未知助记符」报**：诊断会退化成
     `unsupported instruction 'setz'`，掩盖真正原因（能力不够）。

5. **验证方式**
   - 期望值来源：SDM + NASM 3.02 逐字节；展开形态由 NASM
     `org 0x7C00` + 200 字节间隔实测（`75 03 E9 C8 00`），再用
     iced-x86 1.22.0 按 16 位反汇编确认两条指令与源码语义一致。
   - 红阶段：先写门控矩阵与展开矩阵，跑 `test_lang_asm` 应得
     「该报错却成功」与「字节差」两类失败。
   - 绿阶段：全绿；`nasm_diff_8086` 重跑，把 `movzx`/`lgdt` 两条从
     `nasm_err` 改成 `both_err`、24 条 `jcc` 从 `len` 改成 `same`；
     矩阵里 `nasm_err` 归零、`len` 只剩 `jmp short` 一类。
   - Golden：`lang_8086_branch`；`gen_test_docs.py --check` 通过。
   - 完整 Debug/Release ctest；四道文档门禁；`check_insn_tables.py`。

## 允许改动的文件（白名单）

- `tools/insns.dat`（只改 feature 列）、`src/lang_insn_tables.h`（生成）
- `src/lang_asm.c`（`enc_insn_db` 门控、`relax_step`、`emit_br_form`）
- `tests/unit/test_lang_asm.c`
- `tests/golden/cases/lang_8086_branch.tasm`、
  `tests/golden/expected/lang_8086_branch.hex`
- `tests/golden/CMakeLists.txt`、`tests/test-cases.cmake`、`docs/test-cases.md`
- `docs/syntax-v0.1.md`、`docs/design-insn-tables.md`、
  `docs/plan/roadmap.md` §8、`docs/development-status.md`、
  `docs/development-log.md`、`docs/adr/README.md`、`.ai/sessions/`

## 明确禁止

- 不改任何编码串（`insns.dat` 只动 feature 列）。
- 不动 `bits 64` 的字节；不改 `bits 16` 默认 cpu 的行为。
- 不做 `bits 32`、不做 286/386 全量分层、不补 `fs`/`gs`。
- 不把 `loop`/`jcxz` 纳入展开（它们只有 rel8，越界仍报错）。
- 不提交、不推送（未获授权）。

## 测试计划（先于实现填写）

- 门控矩阵（`bits 16`，逐格断言）：
  | 写法 | `cpu 8086` | `cpu 286` | `cpu 386` | 默认 |
  | --- | --- | --- | --- | --- |
  | `movzx ax, al` | 报错 | 报错 | `0F B6 C0` | `0F B6 C0` |
  | `lgdt [bx]` | 报错 | `0F 01 17` | 同左 | 同左 |
  | `smsw ax` | 报错 | `0F 01 E0` | 同左 | 同左 |
  | `cpuid` | 报错 | 报错 | 报错（i486） | `0F A2` |
  | `setz al` | 报错 | 报错 | `0F 94 C0` | 同左 |
  | `cmovz ax, bx` | 报错 | 报错 | 报错（i686） | `0F 44 C3` |
  | `bswap ax` | 报错 | 报错 | 报错（i486） | 报错（16 位无此形式） |
- 展开矩阵（`bits 16` + `org 0x7C00`，目标 +200 / +10 两种）：
  `cpu 8086` 与 `cpu 286` 期望 `74 03 E9 <rel16>`；`cpu 386` 与默认
  期望 `0F 84 <rel16>`；rel8 内三种 cpu 都期望 `74 <rel8>`。
- `jmp` 不展开：`cpu 8086` 长 `jmp` 仍 `E9 <rel16>`。
- `loop` 越界仍报 `branch target out of range`。
- Golden：`lang_8086_branch`（`cpu 8086` + `org` + 200 字节间隔）。
- 红阶段预期：门控矩阵 7 格中 2 格「该报错却成功」、展开矩阵 4 条
  字节差。

## 验收

- [ ] 红阶段：门控与展开两套新断言在改动前失败，原因与预期一致
- [ ] 绿阶段：`test_lang_asm` 全绿
- [ ] 新 Golden 通过；`gen_test_docs.py` 重生成后 `--check` 通过
- [ ] 对拍矩阵 `nasm_diff_8086` 全绿（`nasm_err` 2 → 0，`jcc` 项从
      `len` 改 `same`）
- [ ] 完整 Debug 与 Release ctest 全通过
- [ ] `check_insn_tables.py` 通过（42 行 feature 变化后重新生成）
- [ ] 四道文档门禁通过；受控文档一轮 `+0.1`
- [ ] `bits 64` 与 `bits 16` 默认 cpu 的字节零变化（逐条断言锁死）
- [ ] ADR-0012 转 `Accepted`，索引行同步
- [ ] 提交（`feat(lang-asm): TC-010 ...`）——待授权

## 需要同步的文档

- `docs/syntax-v0.1.md` §9.6（`jcc` 两形态与展开规则、`0F` 的能力边界）、
  §9.7（`cpu 8086` 下 `0F` 一律不可用的说明）
- `docs/design-insn-tables.md` §5（松弛三态、映射级门控与行级 feature
  的分工）
- `docs/plan/roadmap.md` §8（G6 前置：8086 侧 `0F` 门控已完成）
- `docs/03-requirements.md`、`docs/07-traceability.md`（实现时登记 FR）
- `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`
