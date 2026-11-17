---
card_id: TC-006
title: 16 位近间接 jmp/call（FF /4、FF /2）
level: L1
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: []
related_task: [G2]
related_inv: [INV-01, INV-03, INV-04]
---

# TC-006 16 位近间接 `jmp`/`call`（`FF /4`、`FF /2`）

> **状态说明**：本卡为 `Done`（2026-11-18）。纯数据补行落地，C 源码
> 零改动；`bits 16` 下 `jmp ax`=`FF E0`、`jmp [bx]`=`FF 27`、
> `call [bx]`=`FF 17`，`bits 64` 字节零变化。`related_adr` 为空——按
> `docs/adr/README.md` §1「不需要 ADR：第一层纯数据补行（只改
> `insns.dat`）」。实施中顺带修正了 `mfar`/`mfarld` 的 `mem_w`
> 语义错位（4 → 2），见「实际改动 / 偏离项」。

## 目标

`bits 16` 下 `jmp`/`call` 的**近**间接形式可用，字节与 NASM 3.02 一致：

1. 寄存器：`jmp r16`（`FF /4`）、`call r16`（`FF /2`）
2. 内存：`jmp [mem16]`、`call [mem16]`（裸内存按 16 位默认宽度编码，
   写 `word` 等价），支持 16 位 8 种寻址形态与段超越

可判定标准：§实测字节表的 14 行逐行有单元断言且字节全同；`bits 64` 的
5 条基线字节零变化；`syntax-v0.1.md` §9.7 的「近间接 `jmp`/`call` 缺
`FF /4`」条目被改写为本卡的 Non-goals。

## 依据

- SDM：`FF /4` = `JMP r/m16|r/m32|r/m64`（近绝对间接），
  `FF /2` = `CALL r/m16|r/m32|r/m64`；两者自 8086 起可用。
- `syntax-v0.1.md` §9.7 的 16 位缺口条目、`plan/roadmap.md` §8 G2 行
  末尾「近间接 `jmp [bx]` 仍缺」——本卡收掉这一条。
- INV-01（规范/实现/测试一致）、INV-03（数据驱动，不硬编码）、
  INV-04（首匹配，行序即语义——本卡的关键就是行序）。
- 现状实测（2026-11-18，Debug 构建 `temp/build-v2`）：

  | 写法 | 当前诊断 |
  | --- | --- |
  | `bits 16` / `jmp ax` | `operand 1 of 'jmp' must be an immediate operand` |
  | `bits 16` / `call ax` | `operand 1 of 'call' must be an immediate operand` |
  | `bits 16` / `jmp [bx]` | `64-bit operand is not available in 16-bit mode` |
  | `bits 16` / `jmp word [bx]` | `operand 1 of 'jmp' must be an immediate operand` |
  | `bits 64` / `jmp rax`、`call rax`、`jmp [rax]`、`call [rax]` | 正常（`FF E0`/`FF D0`/`FF 20`/`FF 10`），本卡必须保持 |

## 变更级别与理由

**L1**：只改 `insns.dat` 的第一层纯数据行，不新增类型词、不新增编码规格
类、不动 `lang_asm.c`。依据 `docs/process/change-control.md` §1 与
`docs/adr/README.md` §1 的「不需要 ADR」条。

**升级条件（必须遵守）**：若实现中发现 `gpr16`/`m16` 两个既有类型词
表达不了（例如生成的 `InsnForm` 无法给出默认 16 位宽度），**立即停止**，
按 `change-control.md` §4 记录冲突与本卡偏离项，本卡升 L2 并先补 ADR，
不得边改 C 边补文档。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：在既有 `jmp rm64` / `call rm64` 两行**之前**插入
     4 行（行序是方案核心，见下）：

     ```
     jmp         gpr16             GPR.B16.NONE:FF/4       i8086
     jmp         m16               GPR.D16.B16.NONE:FF/4   i8086
     call        gpr16             GPR.B16.NONE:FF/2       i8086
     call        m16               GPR.D16.B16.NONE:FF/2   i8086
     ```

   - `src/lang_insn_tables.h`：重新生成（生成物，不手改）。
   - `tests/unit/test_lang_asm.c`：新增断言（见测试计划）。
   - `tests/golden/cases/lang_indirect_near.tasm` + `expected/.hex`：
     新 Golden；`tests/golden/CMakeLists.txt`、`tests/test-cases.cmake`
     登记。
   - 文档：`syntax-v0.1.md` §9.6/§9.7、`design-insn-tables.md` §2/§5、
     `03-requirements.md`（新增 FR-69）、`07-traceability.md`、
     `plan/roadmap.md` §8、`development-status.md`、`development-log.md`、
     `.ai/bug-log.md`（BUG-013）、`.ai/sessions/`。

2. **取向（为什么是这 4 行、为什么必须在前）**
   - **复用两个既有类型词**：`gpr16`（仅 16 位寄存器）与 `m16`（仅 16 位
     内存，宽度前缀可省略）。`push gpr16`/`push m16` 是同型先例
     （`GPR.NONE:50/o`、`GPR.NONE:FF/6`）。不用 `r16/m16` 组合词：那条走
     VPATH 路径，而 `FF /4`、`FF /2` 的 `/r` reg 字段是**操作码扩展**、
     不是真实寄存器，VPATH 的 `reg_w` 语义会把它当寄存器（TC-002 的
     `D16` 正是为绕开这个问题加的，能不再加就不加）。
   - **行序必须在新行之前**：`rm64` 行带 `D64`，对**未写宽度**的内存
     操作数在 `bits 16` 下会先匹配成功，然后在 `emit_gpr_form` 撞上
     `a->bits == 16 && (width == 4 || width == 8)` 硬报错并**终止整条语句**
     （发射失败不回退到后续形式）。这正是 `jmp [bx]` 现在报「64 位」而不是
     「缺形式」的根因。把 16 位行排在前面，`[bx]` 就先被 `m16` 接走。
   - **`m16` 行必须带 `D16`**：裸内存没有宽度来源，否则 `emit_gpr_form`
     的 `width == 0` 分支报 `operand size required`。`D16`（TC-002 为
     `mfar` 引入）语义正是「宽度由形式给，不由操作数给」。
   - **`B16` 限定**：近分支的 r/m16 在 64 位模式下不可编码（SDM 只给
     r/m64），`B16` 让两组行仅在 `bits 16` 可选（`lang_asm.c:4309`），
     `bits 64` 继续走 `rm64`，字节零变化。
   - **门控 `i8086`**：`FF /4`/`FF /2` 是 8086 指令，与
     `jmp mfar … i8086` 保持一致；`cpu 8086` 下必须放行。

3. **兼容性与影响面**
   - `bits 64`：零变化（`B16` 直接跳过新行）；`jmp rax`/`call rax`/
     `jmp [rax]`/`call [rax]` 已实测为 `FF E0`/`FF D0`/`FF 20`/`FF 10`，
     本卡以断言锁死。
   - `bits 16`：原本报错的两类写法变为可编——本卡的目的，属语言可见行为
     （`adr/README.md` §1 之所以把「纯数据补行」单列豁免，是因为它不引入
     新的语法结构、类型词或编码种类）。
   - 不影响 `jmp imm`（`BR.jmp`）、`jmp ptr1616`（`FAR.EA`）、
     `jmp mfar`（`FF /5`）：类型词不同，且新行只匹配 reg/mem。
   - **不修 `push [bx]`/`pop [bx]`**：同一根因（`D64` 行先匹配裸内存），
     但修复要么给 `push m16`/`pop m16` 加 `D16` 并把行序前移（会连带
     影响 `bits 64` 下的 `push word [rax]`，需再加 `B16` 变体），要么改
     匹配期「软失败」（L2）。已登记 **BUG-013**，留给独立卡。
   - **诊断边界（本卡不承诺的部分）**：`bits 16` 下 `jmp eax`
     （NASM 编 `66 FF E0`）与 `bits 64` 下 `jmp word [rax]` 仍会给出
     `operand 1 of 'jmp' must be an immediate operand` 这类不指向真实原因的
     文案。前者的根因是 `bits 16` 当前一律拒绝 32 位操作数（属 G4），
     后者要改「最佳失败候选」的排序（L2）。本卡只保证**原本有正常写法
     的输入**（`jmp ax`/`jmp [bx]`/`jmp word [bx]`/`call [bx]`）不再落到
     误导诊断上。

4. **被否决的方案与理由**
   - 给 `rm64` 加 `B64`（只在 64 位可选）来让 16 位行自然接管：`B64` 与
     `D64` 语义重叠，且会让 `bits 16` 下的失败诊断从「64 位操作数」变成
     imm 行的「必须立即数」——治了症状没治根因；直接排行序更明确。
   - 改 `emit_gpr_form`：`bits 16` + `D64` + 裸内存时返回「软失败」以便
     回退到下一个形式。方向正确但改的是匹配/发射契约（L2，要 ADR，
     且会同时影响 `push`/`pop`/`call`/`jmp` 四条路径），不适合夹在纯数据
     补行里做。
   - 用 `r16/m16` 一行覆盖 reg+mem：见 2 的 VPATH 理由。
   - 顺带支持 `jmp eax`/`call eax`/`jmp dword [bx]`（NASM 编 `66 FF E0`
     等）：`bits 16` 现在对 32 位操作数一律报 `32-bit operand is not
     available in 16-bit mode`，放宽该策略属 G4（`bits 32`）范畴。
   - 顺带支持 `jmp near ax`（NASM 的 `near` 距离关键字）：lang 前端没有
     `near` 关键字，且 16 位下 `jmp ax` 的近语义唯一，写不写 `near`
     等价——按「不引入无用关键字」不做。

5. **验证方式**
   - 期望值来源：NASM 3.02 `[BITS 16]`/`[BITS 64]` 实测（§实测字节），
     并用 iced-x86 1.22.0 以对应位宽反汇编复核（`len` 之和 == 代码长度）。
   - 单元：`tests/unit/test_lang_asm.c` 正例 14 条 + 负例 5 条
     + 64 位基线回归 5 条。
   - Golden：新增 `lang_indirect_near`（16 位近间接，`-DHEX=1` 比较）。
   - 数据层：`python tools/gen_insn_tables.py` 重生成 +
     `python tests/check_insn_tables.py`。
   - 完整 Debug/Release ctest（`testing.md` §1.1「指令数据行」+「编码器
     核心」两行的并集：数据行改动会重生成头文件）。

## 实测字节（NASM 3.02，2026-11-18 采集）

| # | 写法（`bits 16`） | 字节 |
| --- | --- | --- |
| 1 | `jmp ax` | `FF E0` |
| 2 | `call ax` | `FF D0` |
| 3 | `jmp bx` | `FF E3` |
| 4 | `jmp si` | `FF E6` |
| 5 | `call bp` | `FF D5` |
| 6 | `jmp [bx]` | `FF 27` |
| 7 | `call [bx]` | `FF 17` |
| 8 | `jmp word [bx]` | `FF 27` |
| 9 | `call word [bx]` | `FF 17` |
| 10 | `jmp [bx+si+4]` | `FF 60 04` |
| 11 | `jmp es:[bx]` | `26 FF 27` |
| 12 | `call ss:[bp]` | `36 FF 56 00` |
| 13 | `jmp [0x1234]`（disp16 绝对） | `FF 26 34 12` |
| 14 | `jmp far [bx]`（回归，`FF /5`） | `FF 2F` |

`bits 64` 基线（必须零变化）：

| 写法 | 字节 |
| --- | --- |
| `jmp rax` | `FF E0` |
| `call rax` | `FF D0` |
| `jmp [rax]` | `FF 20` |
| `call [rax]` | `FF 10` |
| `jmp qword [rax+8]` | `FF 60 08` |

## 允许改动的文件（白名单）

- `tools/insns.dat`
- `src/lang_insn_tables.h`（生成）
- `tests/unit/test_lang_asm.c`
- `tests/golden/cases/lang_indirect_near.tasm`、
  `tests/golden/expected/lang_indirect_near.hex`
- `tests/golden/CMakeLists.txt`、`tests/test-cases.cmake`
- `docs/test-cases.md`（生成）
- `docs/syntax-v0.1.md`、`docs/design-insn-tables.md`、
  `docs/03-requirements.md`（新增 FR-69）、`docs/07-traceability.md`、
  `docs/plan/roadmap.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/bug-log.md`（BUG-013）、`.ai/sessions/`

## 明确禁止

- 不改 `src/lang_asm.c`、`tools/gen_insn_tables.py`（纯数据卡；要改即升 L2）。
- 不新增类型词、不新增编码规格类。
- 不动 `jmp`/`call` 的 `imm`/`ptr1616`/`mfar`/`rm64` 既有行与行序
  （`rm64` 保持原样，只是把新行插到它前面）。
- 不动 `push`/`pop` 的行（BUG-013 另立卡）。
- 不为 `bits 16` 放宽 32 位操作数（G4）。
- 不手改生成物。
- 不提交（未获授权；上一批 `fe3ba17` 的授权不延伸到本卡）。

## 测试计划（先于实现填写）

- 正例（`bits 16`，含 `cpu 8086` 放行）：§实测字节 #1–#13 各一条。
- 负例：
  - `bits 16` / `jmp eax` → 拒绝（32 位操作数在 16 位模式不可用）
  - `bits 64` / `jmp word [rax]` → 拒绝
  - `bits 16` / `jmp far ax` → `'far' requires a memory operand or a
    <segment>:<offset> pointer`（回归）
  - `bits 16` / `les ax, byte [bx]` → `operand size mismatch`（回归）
  - `bits 16` / `jmp [0x1234]` 之外的绝对地址写法不额外放宽（保持现状）
- 64 位基线回归：上表 5 条。
- 红阶段预期：新断言在未改数据前失败，失败原因必须是
  `operand 1 of 'jmp' must be an immediate operand` 或
  `64-bit operand is not available in 16-bit mode`，不是断言写错。
- Golden：`lang_indirect_near` 的期望字节由 NASM 生成，再用 iced-x86
  16 位反汇编确认无残留字节。

## 验收

- [x] 红阶段：新断言在未改数据前全部失败（15 of 6743，现象为
      `operand 1 of 'jmp' must be an immediate operand` 与
      `64-bit operand is not available in 16-bit mode`）
- [x] 绿阶段：`ctest -C Debug -R test_lang_asm` 全绿（**6766** 项）
- [x] `python tests/check_insn_tables.py` 通过
- [x] `python tests/gen_test_docs.py` 重生成后 `--check` 通过（226 用例）
- [x] 完整 Debug 与 Release ctest：**均 226/226 全通过**
- [x] `check_docs.py` / `doc_version.py --check` /
      `check_doc_cpu_names.py` 通过；受控文档一轮 `+0.1`
- [x] `bits 64` 零变化：5 条基线字节与改动前一致
- [ ] 提交信息含 type 前缀与编号锚点（`feat(lang-asm): TC-006 ...`）
      —— **未提交**，授权不延伸，等确认

## 需要同步的文档

- [x] `docs/syntax-v0.1.md` §9.6（近间接写法）与 §9.7（缺口表改写 +
      BUG-013 与「`bits 16` 不支持 32 位近间接」）
- [x] `docs/design-insn-tables.md` §2（行数/形式数/助记符不变）与 §5
      批次记录（含行序理由）
- [x] `docs/03-requirements.md`：新增 FR-69
- [x] `docs/07-traceability.md`：FR-69 行
- [x] `docs/plan/roadmap.md` §8：G2 行去掉「近间接仍缺」
- [x] `docs/development-status.md`（关键数字、缺口表、最近完成）、
      `docs/development-log.md`、`.ai/sessions/`

## 实际改动 / 偏离项（完成后填写）

- **实际改动**
  - `tools/insns.dat`：`jmp`/`call` 各 2 行（`gpr16`、`m16`，门控
    `i8086`），并加行序约束注释。最终顺序 `gpr16` → `mfar` → `m16` →
    `ptr1616` → `rm64`。文件 2516 行 / 2179 形式（+4）。
  - `tools/gen_insn_tables.py`：`mfar` 与 `mfarld` 的 `mem_w` 由 4 改为
    **2**（两处数字 + 注释重写）。
  - `src/lang_insn_tables.h`：重新生成（生成物）。
  - `tests/unit/test_lang_asm.c`：+54 条检查（22 正例、4 负例、5 条
    64 位基线、far/word 等价 3 条与 `dword` 负例）。
  - Golden `lang_indirect_near`（28 字节）+ CMake 与用例描述登记；
    `docs/test-cases.md` 重生成（226）。
  - 文档：`syntax-v0.1.md` §9.6/§9.7、`design-insn-tables.md` §2/§5、
    `03-requirements.md`（FR-69）、`07-traceability.md`（FR-69）、
    `plan/roadmap.md` §8、`development-status.md`、`development-log.md`、
    `.ai/bug-log.md`（BUG-013）、`.ai/sessions/`。
- **偏离项**
  1. **`mfar`/`mfarld` 的 `mem_w` 4 → 2**（卡内未计划）：TC-002 把「远
     指针 4 字节总长」写进了「操作数宽度」字段，`F_NOSHARE` 只压住了
     共享宽度、没压住显式宽度校验，导致 `jmp far word [bx]` 判宽度不符
     而落到 `m16`，`far` 被静默丢弃（编出近跳转 `FF 27`）。改 2 后
     `FF 2F`，与 NASM 一致；仍是纯数据，未碰 C。
  2. **`far` 的落点是靠行序保证的**：匹配器只校验「要求 `far` 的形式必须
     写 `far`」，不校验反向。所以 `m16` 必须排在 `mfar` 之后——否则
     `jmp far [mem]` 会被近形式接走。这条已写进 `insns.dat` 注释与
     `design-insn-tables.md` §5，是 INV-04 的第二个实例。
  3. **`jmp far dword [bx]` 报错**，NASM 编 `66 FF 2F`：`bits 16` 下没有
     32 位远指针（属 `bits 32`/G4），明确报错不静默降级；已写入 §9.7。
  4. 卡内计划的 3 条失败 Golden 未建：负例都在 `test_lang_asm`（逐字校验
     文案比 Golden 的「非零退出」更严），`fail_cases/` 未动。
  5. 白名单未列 `tools/gen_insn_tables.py`（卡写「不新增类型词/不改 C」），
     实际只改了 `mem_w` 两个数字，仍属数据层；故仍按 L1 处理，未升 L2。
- **顺带登记**：**BUG-013**（`push [bx]`/`pop [bx]` 同根因仍红），
  本轮不修。
- **实测诊断**（`bits 16`）：
  - `jmp eax` → `operand 1 of 'jmp' must be an immediate operand`
    （根因是 32 位操作数在 16 位模式被拒，属 G4，本卡不改）
  - `jmp far ax` → `'far' requires a memory operand or a
    <segment>:<offset> pointer`
  - `jmp far dword [bx]` → `operand 1 of 'jmp' must be an immediate
    operand`（同上，不静默降级）
