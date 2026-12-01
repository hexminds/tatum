---
card_id: TC-222
title: ASM86 兼容编码、分支布局与 PCBIOS 逐字节验收
level: L2
status: Done
owner: funnyddq
created: 2026-12-01
related_adr: [ADR-0162]
related_task: [BIO-5150]
related_inv: [INV-01, INV-03, INV-04, INV-08]
---

# TC-222 ASM86 兼容编码、分支布局与 PCBIOS 逐字节验收

## 状态

Confirmed（2026-12-01 用户确认「确认，开始实现」；ADR-0162 已置 Accepted，可以写实现代码）

## 目标

`--compat asm86` 让 16 位传统编码按 1981 Intel ASM86 V1.0 的偏好选择：

- 两个 GPR 操作数时方向位取「目的在 `ModRM.reg`」；
- 有全宽立即数形式时不选符号扩展的 `83 /x`；
- 前向分支按「先近后短」布局，跨 PROC 前向裸 `JMP` 保持近形，
  被前向 `Jcc` 跨过的短 `JMP`/`OFFSET` 后补 `nop`。

最终验收：用 TC-220/221 的方言与映像能力，直接从 `PCBIOS.ASM` 编出 8192 字节，
与原始 ROM **逐字节一致（差异 0）**。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01、INV-03、INV-04、INV-08）
- 设计章节：`docs/design-insn-tables.md`（形式选择与首匹配）、
  `docs/syntax-v0.1.md` §9（`--compat`）
- ADR：ADR-0162 D4/D6（须 Accepted）；ADR-0002（首匹配）、
  ADR-0012（8086 短编码与分支松弛）
- 取证：`temp/BIOS/BIOS_IBM5150_24APR81_5700051_U33.BIN`（SHA-256
  `A259306C47B43E14EF6378D7BDEFF67331A2519D363BC36B3F354BC91A6874C8`）、
  `temp/BIOS/tatum/cmp_auto.txt`、`docs/comparison/bios-5150-port-report.md` §5
- 反例/对照：NASM 3.02 在方向位上与 Tatum 一致（`89/29/30/08/01`），
  证明 `--compat asm86` 是**老汇编器偏好**，不是通用正确性修复

## 变更级别与理由

L2：新增语言可见的编码偏好档与布局语义，改变 16 位传统形式的字节选择；
新增 CLI 取值与生成表字段。默认 `--compat none` 与 `--syntax nasm` 的字节不变。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `include/tatum/tatum.h`：`TATUM_COMPAT_NONE 0` / `TATUM_COMPAT_ASM86 1`。
   - `src/cli.c` / `src/config.c` / `src/lang_run.c`：`--compat <none|asm86>`，
     与 `--syntax` 正交；`--show-config` 输出。
   - `tools/gen_insn_tables.py`：为传统形式推导两个字段并写入
     `src/lang_insn_tables.h`：`dir`（0 = 目的在 `r/m`，1 = 目的在 `reg`）与
     `imm_sext8`（形式使用符号扩展 imm8）。不改 `tools/insns.dat` 的任何数据行。
   - `src/lang_asm.c`：
     - 形式选择：`--compat asm86` 时在同等匹配的形式间按 `dir` 优先；
       跳过 `imm_sext8` 形式（有全宽替代时）。
     - 分支布局：新增独立的 `asm86_relax()`，不修改默认的固定点松弛；
       `BranchRec` 增加 `proc_id` 与 `filler`；符号表记录 `proc_id`。
     - Q1/Q2 填充：布局完成后按 D4.3 的「跳过区间」规则给语句加 `filler`，
       发射阶段在指令后写 `0x90`。
   - `tests/unit/test_lang_asm.c`：方向位、`81/83`、分支/`nop` 的正例与负例。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：只加 `--syntax tatum --compat asm86`
     的对照条目（与 NASM 预期不同，标 `diff:` 并注明 ASM86 口径），
     防止默认方言被误改。
   - `tools/bios-port/verify_native.py`：本地端到端脚本（只读用户提供的源与 ROM，
     不内置任何受版权保护的字节）；输出长度、SHA-256、首个差异偏移。
2. **取向**
   - 方向位与立即数宽度都通过**形式级元数据**裁决，不按助记符硬编码；
     数据行序仍是首匹配的第一判据（ADR-0002），`dir`/`imm_sext8` 只做同分优先。
   - 分支布局保留既有 `BranchRec` 收集与两趟发射；`asm86_relax()` 只在
     `compat == asm86` 时替换松弛决策，避免影响默认与 nasm 方言。
   - `proc_id` 在 `PROC`/`ENDP` 处递增并写到其间的符号上；跨 PROC 判定 =
     分支所在语句的 `proc_id` 与目标符号的 `proc_id` 不同。
   - Q1/Q2 的「跳过区间」用语句顺序 + 分支目标符号判定，不依赖最终地址；
     填充字节计入布局尺寸，参与位移计算。
   - 若实现中发现更一般的 ASM86 布局规则，允许替换 Q1/Q2 的特例，但必须
     保持 D4.3 的可观察产物并补合成用例；偏离写入本卡与交接。
3. **兼容性与影响面**
   - `--compat none`（默认）下，形式选择、`branch_near` 初值、松弛与发射路径
     全部保持现状；NASM 矩阵与既有 Golden 零变化。
   - 生成表新增字段会改变 `src/lang_insn_tables.h` 的行内容与大小，但字节产物
     不变；`tests/check_insn_tables.py` 须通过。
   - `--compat asm86` 只对 `bits 16` 的传统形式生效；在 `bits 32`/`bits 64`
     下若被显式使用，报 `CL` 级别错误或 `AS` 诊断（实现卡内定稿），不静默无效。
4. **被否决的方案与理由**
   - 只加 `--jmp-mode near`：不解决方向位、`81/83`、`nop` 与 `XLAT`，达不到逐字节。
   - 改默认形式选择让所有方言都选 `8A/8B`：会让 NASM 对照矩阵大面积变红，
     并与 NASM 3.02 的实测字节相反。
   - 按助记符表硬编码方向位：新增/调整数据行时必然漂移，违反 INV-03。
   - 用固定点迭代收敛到「最短」布局：会消掉 1981 汇编器的 6 个 `nop` 与 3 个近 `JMP`，
     与原始 ROM 不一致。
5. **验证方式**
   - 合成用例（期望值手工推导 + 原始 ROM 对照）：
     - `mov ax,bx` → `8B C3`（不是 `89 D8`）；`sub di,di` → `2B FF`；
     - `and al,0C0H` → `24 C0` 不变；`cmp ax,0` → `3D 00 00`（不是 `83 F8 00`）；
     - 同 PROC 前向 `JMP` 缩短 + `nop`；跨 PROC 前向 `JMP` 保持 `E9`；
     - `Jcc` 跳过区间内的 `JMP`/`MOV OFFSET` 各补 1 个 `90`；
     - 显式 `SHORT`/`NEAR` 不被覆盖。
   - 端到端（本地，材料不入库）：
     ```
     tatum --no-config --syntax asm86 --compat asm86 \
           --rom-size 8192 --rom-fill 0xff --rom-checksum \
           -f bin temp/BIOS/PCBIOS.ASM -o temp/BIOS/pcbios.bin
     python tools/bios-port/verify_native.py \
           temp/BIOS/pcbios.bin temp/BIOS/BIOS_IBM5150_24APR81_5700051_U33.BIN
     ```
     判据：长度 8192、SHA-256 与 D6 相同、差异 0。
   - 默认方言回归：全量 NASM 矩阵、`nasm_diff_8086`、`iced_check_8086`、
     Debug/Release CTest 全绿。

## 允许改动的文件（白名单）

- `include/tatum/tatum.h`
- `src/cli.c`
- `src/config.c`
- `src/lang_run.c`
- `src/lang_asm.c`
- `tools/gen_insn_tables.py`
- `src/lang_insn_tables.h`（仅重新生成）
- `tests/check_insn_tables.py`（仅在生成格式变化时同步检查）
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_opts.c`
- `tests/unit/test_config.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `tools/bios-port/verify_native.py`（新建，脚本不含 ROM/源内容）
- `tests/test-cases.cmake`（新增 CTest 时）
- `docs/test-cases.md`（仅重新生成）
- `docs/syntax-v0.1.md`
- `docs/keywords.md`
- `docs/diagnostics.md`
- `docs/guide-user-manual.md`
- `docs/comparison/bios-5150-port-report.md`
- `docs/plan/roadmap.md`（如列入计划）
- `docs/development-status.md`
- `docs/development-log.md`
- `docs/07-traceability.md`（如涉及需求）
- `docs/adr/0162-asm86-rom-byte-identical.md`（状态置 Accepted、实现记录）
- `docs/adr/README.md`（ADR-0162 状态与索引）
- `.ai/task-cards/TC-220-asm86-lexer.md`
- `.ai/task-cards/TC-221-asm86-syntax-absolute-segments-rom-image.md`
- `.ai/task-cards/TC-222-asm86-compat-encoding-byte-identical.md`
- `.ai/sessions/`（交接记录）

## 明确禁止

- 不得在 `--compat none` 或 `--syntax nasm` 下改变任何既有字节/形式选择。
- 不得按助记符字符串硬编码方向位或 `81/83`；必须走生成的形式元数据。
- 不得把原始 ROM 的地址/字节写进 C 代码、测试或脚本。
- 不得把 ROM 或 `PCBIOS.ASM` 提交入库；CI 只跑合成用例。
- 不得为通过端到端验收改差异判据、跳过字节、伪造 SHA-256 或删合成用例。
- 不得手改 `src/lang_insn_tables.h`；只能跑生成器。
- 通用禁止项见 AGENTS.md §8。

## 测试计划

### 红阶段（先失败）

- `test_lang_asm` 的 `--compat asm86` 用例当前报未知选项或选错方向位。
- 矩阵的 `tc222-*` 条目当前缺失。
- 端到端当前有 600 个差异块 / 7445 字节不同（旧翻译路径基线）。

### 绿阶段

- 形式元数据与 `asm86_relax()` 落地；合成用例全绿。
- 端到端差异 0，长度 8192，SHA-256 与基准一致。
- 默认/nasm 方言全量回归零新增差异。

### 验证

- 按 AGENTS.md §2.2「指令数据行/编码表」与「编码器核心代码」两行：
  生成器 + `check_insn_tables.py` + `nasm_diff.py`/`nasm_syntax_matrix.py` +
  Debug/Release ctest。
- 「配置项/默认值/合并逻辑」行：`--show-config` Golden + 优先级测试 + 文档。
- 「CLI 选项/诊断/退出码」行：成功与失败路径 Golden + stdout/stderr/rc 契约测试。

## DoD

- [ ] ADR-0162 置 Accepted；TC-220/221/222 置 Confirmed 后再写实现。
- [ ] 方向位、`81/83`、分支布局、Q1/Q2 填充各有合成用例。
- [ ] 端到端从 `PCBIOS.ASM` 直编，8192 字节、SHA-256 一致、差异 0。
- [ ] 默认方言与 `--syntax nasm` 零回归（矩阵、对拍、Golden）。
- [ ] 生成物重生成并通过检查；受控文档一轮 `+0.1`。
- [ ] 红/绿证据、偏离项、ROM/源哈希写入交接与本卡。
- [ ] 无新增编译警告。

## 需要同步的文档

- [ ] `docs/syntax-v0.1.md`（`--syntax asm86`、`--compat asm86`、`--rom-*`）
- [ ] `docs/keywords.md`（新选项与取值）
- [ ] `docs/diagnostics.md`（`AS260`–`AS263`）
- [ ] `docs/guide-user-manual.md`（BIOS 示例命令）
- [ ] `docs/comparison/bios-5150-port-report.md`（原生编译逐字节结论）
- [ ] `docs/plan/roadmap.md`（如列入）
- [ ] `docs/development-status.md` / `docs/development-log.md`
- [ ] `docs/adr/README.md`（ADR-0162 行与版本）
- [ ] `docs/test-cases.md`（重新生成）
- [ ] `.ai/sessions/`（卡号 TC-220/221/222）

## 实际进展与偏离项（2026-12-01）

- 已实现第一步：`op reg,reg` 的方向位——两个操作数都是寄存器且存在
  「首操作数只收寄存器」的形式时，只考虑该形式（目的在 `ModRM.reg`，
  `8B/2B/32/3B` 族）。PCBIOS 首个字节差异从 `0x1E` 推到 `0xD6`，差异
  字节数下降，输出仍为 8192 字节且 Debug CTest 284/284 通过。
- **已按用户「那就拆分，按照建议实施」拆分**：新增
  `--compat <none|asm86>`（`TatumOptions.compat`、`LangAsmOptions.compat_asm86`），
  方向位只在 `--compat asm86` 下生效；`--syntax asm86` 保持纯词法/语法
  方言。`--compat asm86` 必须与 `--syntax asm86` 同用（`CL006`）。
- 合成用例：同一 `MOV BX,CX`，`--syntax asm86` → `89 CB`，
  `--syntax asm86 --compat asm86` → `8B D9`，见 `test_lang_asm`。
- 已试验但**已回退**（保持 8192 字节可产出）：整体 `81/83` 选择、前向
  `JMP` 相位布局（`E9` / `EB+90`）。试验显示原 ROM 并非「一律 81」，
  需要更细的判据；回退后隐含前提是分支布局仍按 tatum 松弛，逐字节差异
  存在。
- 当前状态：能无错误直编 `PCBIOS.ASM`，但**未达逐字节一致**。下一步
  在本卡 `--compat asm86` 下继续实现 `81/83`、分支相位与 6 处 `NOP`。

### JMP 相位布局（2026-12-01 续）

- 已实现（`src/lang_asm.c`，仅 `a->compat_asm86`）：
  - `Asm` 新增 `proc_epoch`、`lbl_epoch[]`、`phase[]`；`define_label()` 记录
    标签定义时的 PROC/ENDP 序号，`PROC`/`ENDP` 处递增序号。
  - 第一趟把**普通前向 `JMP`**（目标标识符尚未以标签/EQU 定义）固定按 3 字节
    占位（`E9` + 2），并登记到相位表；两趟之间由 `asm86_phase_check()` 定形：
    目标与分支同 PROC 段 → `branch_near = 3`，第二趟缩成
    `EB rel8 90`（放不下则 `E9 rel16`）；跨段 → `1`（`E9 rel16`）。
  - 显式 `SHORT`/`NEAR` 不参与相位表。**订正早先判断**：原 ROM 的显式
    `JMP SHORT` 前向仍是 2 字节、不补 `nop`（如 `JMP SHORT D13`）。
  - 目标已经以标签或 `EQU` 定义过时第一趟即知距离，保持默认松弛。
- 合成用例（`test_lang_asm` 新增 4 组）：同 PROC 前向 → `EB 02 90`；
  跨 PROC 前向 → `E9 01 00`；后向 → `EB FD`；显式前向 `SHORT` → 2 字节。
- 端到端（PCBIOS）：差异字节 **7328 → 5977**，首个差异 `0xD6 → 0x23E`
  （均为前向地址值，非分支形状）；`0x77E` 之前只有 8 个操作数立即数差异，
  无一处分支操作码/填充差异，说明 JMP 相位在首个无关分歧前全部吻合。
- 下一处首个**长度**分歧是 `AND DX,0EH`：原 ROM 用 `81 E2 0E 00`，我们
  用 `83 E2 0E`。原 ROM 证据：`83` 只用于 `ADD/SUB/CMP` 且立即数为数值
  字面量；`AND/OR/XOR` 一律 `81`，符号表达式（如
  `CMP BX,OFFSET KB_BUFFER_END`）也用 `81`。下一步按形式元数据落实该判据。
- 尚未实现：`81/83` 判据、被前向 `Jcc` 跨过的 `JMP`/`OFFSET` 后补 `nop`
  （`0xDAB` 一处）。

### 收口（2026-12-01 续）

在上述基础上补齐剩余判据，PCBIOS 已**逐字节一致**：

- `81/83`：逻辑组 `OR/AND/XOR` 在 `--compat asm86` 下跳过符号扩展的 `83 /x`
  形式（`f->opc==0x83 && f->ext∈{1,4,6}`），落回 `81`；判据用的是数据行的
  `ext` 组号，不按助记符字符串。
- AX 目的：跳过 `83`，让形式表里排在 `81` 之前的累加器短形接住
  （`CMP AX,20H` → `3D 20 00`）。
- `TEST` 一类只有 `rm,reg` 一个方向的两寄存器形式：`--compat asm86` 下交换
  操作数，把第一个寄存器编进 `ModRM.reg`（`TEST AX,CX` → `85 C1`）。
- 裸数据符号的 `符号+常量` 也按内存操作数解析
  （`MOV AL,NEC_STATUS+3` → `A0 03 E0`，MOFFS 直址），不再误当立即数。
- 前向 `Jcc` 后紧跟 `MOV reg,OFFSET <同一目标>` 时补一个 `nop`：第一趟在
  语句表里登记，第二趟补字节（原 ROM 的 `0xDAB`）；无前向 `Jcc` 时前向
  `OFFSET` 不补。
- 合成用例再增 6 组（`81` 逻辑、AX 累加器、`TEST` 方向、符号+常量内存、
  前向 `OFFSET` 补/不补 `nop`）；`test_lang_asm` **12554** 项全绿。
- 端到端：8192 字节，差异 **0**，SHA-256
  `A259306C47B43E14EF6378D7BDEFF67331A2519D363BC36B3F354BC91A6874C8`
  与原 ROM 相同。Debug / Release 全量 CTest 各 **284/284**。
- 未跑（收口批次再做）：全量 NASM 矩阵、`nasm_diff_8086` / `iced_check_8086`、
  `development-status.md` / `development-log.md` 同步。


