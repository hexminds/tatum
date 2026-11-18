---
card_id: TC-018
title: `mov` 与段寄存器（`8C`/`8E`）的操作数宽度语义
level: L2
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0018]
related_task: [G1, G6]
related_inv: [INV-01, INV-06]
---

# TC-018 `mov` 与段寄存器（`8C`/`8E`）的操作数宽度语义

> **状态说明**：本卡 `Confirmed`（2026-11-18 用户批准，范围 = ADR-0018 的
> **D1 + D6**，D3/D4 推迟，见文末「推迟项」）。定为 L2 的依据
> （`change-control.md` §1）：①「语言可见行为」——`bits 64` 下
> `mov ax, es` 的既有字节由 `8C C0` 变为 `66 8C C0`；②「生成物契约」——
> `tools/insns.dat` 的标志位变化会重写 `src/lang_insn_tables.h`。
> 不改语法，`bits 16`（8086 主战场）**字节零变化**，类型词与形式数不变。

## 目标

让 `8C`（`MOV r/m, Sreg`）的写出宽度与操作数尺寸一致——`8C` 的方向是
「把段选择子**写出**到 r/m」，写出宽度就是操作数尺寸，16/32/64 是三个
不同语义，必须区分。可判定标准（全部 `bits 64`，除第 4 条）：

1. `mov ax, es` = `66 8C C0`、`mov ax, fs` = `66 8C E0`、
   `mov ax, gs` = `66 8C E8`、`mov ax, cs` = `66 8C C8`。
2. 内存目的同样补 `66`：`mov word [rax], es` = `66 8C 00`
   （现状 `8C 00`，实际写 4 字节）。
3. 裸内存按类型词的 `m16` 处理：`mov [rax], es` = `66 8C 00`
   ——这是**连带行为变化**（实施时发现，见「实际改动」的偏离项 1），
   与 `mov [rax], ax` = `66 89 00` 的既有惯例一致。
4. `bits 16` **零变化**：`mov ax, es` = `8C C0`、`mov ax, fs` = `8C E0`、
   `mov word [bx], es` = `8C 07`、`mov es, ax` = `8E C0`、
   `mov cs, ax` = `8E C8`。
5. `8E` 方向**零变化**（`N66` 保留）：`bits 64` 下 `mov es, ax` =
   `8E C0`、`mov es, word [rax]` = `8E 00`——`8E` 只取低 16 位，
   位宽不改变编码，不需要 `66`。
6. iced 回读判据：`66 8C **` 必须解为 `MOV_rm16_Sreg`（`Code` 287），
   `8C **` 为 `MOV_rm32_Sreg`（288），`48 8C **` 为 `MOV_rm64_Sreg`（289）。

| 源码（`bits 64`） | 改动前 | 改动后 |
| --- | --- | --- |
| `mov ax, es` | `8C C0`（iced：`mov eax, es`） | `66 8C C0` |
| `mov ax, fs` | `8C E0` | `66 8C E0` |
| `mov ax, cs` | `8C C8` | `66 8C C8` |
| `mov word [rax], es` | `8C 00`（写 4 字节） | `66 8C 00` |
| `mov [rax], es` | `8C 00`（写 4 字节） | `66 8C 00`（连带变化） |
| `mov es, ax` | `8E C0` | `8E C0`（不变） |

## 依据

- ADR-0018（本卡的设计依据，含 §1.1 逐字节实测表、§2「批准范围」、§5 否决方案）。
- 根因（ADR-0018 §1.3）：`emit_gpr_form` 的 `0x66` 判据已经是模式感知的
  `width == 2 && !no66 && a->bits != 16`——「`bits 16` 不发 `66`」已由
  `a->bits != 16` 承担。`N66` 在 `8C` 行是**重复抑制**：`bits 16` 多余、
  `bits 64` 有害（默认操作数尺寸是 32，宽度 2 必须发 `66`）。`8E` 行则
  必须保留 `N66`（位宽不改变编码）。
- iced-x86 解码判据（64 位模式）：`8C C0` → `MOV_rm32_Sreg`（288）、
  `66 8C C0` → `MOV_rm16_Sreg`（287）、`48 8C C0` → `MOV_rm64_Sreg`（289）、
  `8C 00` → `MOV_rm32_Sreg`、`66 8C 00` → `MOV_rm16_Sreg`。
- NASM 3.02 对 `8C` 的**内存**目的形式漏 `66`（`mov word [rax], es` →
  `8C 00`），与本缺陷同型；按既有口径（ADR-0012 §5、BUG-015）判据写
  「与 SDM/iced 一致」，不写「与 NASM 一致」。
- 台账 BUG-019 的「`mov eax, es` 编成 `8E C0`」是复用输出文件造成的
  **测量假象**（编译失败时 `t.bin` 残留上一例字节），实测是报错；
  现象表按 ADR-0018 §1.1 重写。

## 变更级别与理由

**L2**。见卡首状态说明。改动面：`tools/insns.dat` **一行删一个标志**
+ 注释、生成物重生成、单元测试、台账与文档。**不改 `src/lang_asm.c`**，
不改类型词，形式数与助记符数不变。

## 设计方案（编码前必填）

1. **`tools/insns.dat`**（第 1643–1645 行一带）：
   - `mov r16/m16,sreg GPR.N66.NONE:8C/s` → `GPR.NONE:8C/s`（删 `N66`）；
   - `mov sreg,r16/m16 GPR.N66.NONE:8E/r` → **不动**；
   - 注释块改写：说明 `N66`（「宽度为 2 时也不发 `66`」）在 `8C` 行是
     错的（`8C` 的位宽是写宽度，`bits 64` 下宽度 2 必须发 `66`），在
     `8E` 行是对的（只取低 16 位，位宽不改变编码）；**改动前先读
     ADR-0018，不要「统一清理」把这个标志一起删掉**。
2. **重生成** `src/lang_insn_tables.h`（`no66` 位从 1 变 0）。
   `tests/check_insn_tables.py` 期望**数量不变**（75 类型词 / 2213 形式 /
   1042 助记符），只校生成物与数据一致。
3. **`tests/unit/test_lang_asm.c`**：新增「`8C`/`8E` 位宽语义」小节，
   覆盖目标 1–6 与负例。

**已知风险**：
- `bits 64` 下已按 `8C C0`（写 4 字节）工作的外部源码会改出 `66 8C 00`
  / `66 8C C0`——这是**修缺陷**但属字节变化，须在 `development-log`
  显式记录。
- 裸内存 `mov [rax], es` 会由 `8C 00` 变 `66 8C 00`（实施时发现，
  已接受）：宽度只能取类型词的 `m16`，去掉 `N66` 后 `66` 就显形了；
  新行为与 `mov [rax], ax` = `66 89 00` 的惯例一致。

## 允许改动的文件（白名单）

- `tools/insns.dat`、`src/lang_insn_tables.h`（生成）
- `tests/unit/test_lang_asm.c`
- `docs/syntax-v0.1.md` §9.6、`docs/design-insn-tables.md` §5
- 文档收尾：`.ai/bug-log.md`（BUG-019）、`docs/adr/README.md`、
  `docs/development-status.md`、`docs/development-log.md`、
  `docs/adr/0018-mov-sreg-operand-width.md`、受控文档版本号

## 明确禁止

- 不改 `src/lang_asm.c`（本卡的修法不需要动它；一旦发现必须动，
  停下来说明原因——那意味着 ADR-0018 的根因判断有误）。
- 不给 `8E` 行删 `N66`（会让 `bits 64` 下 `mov es, ax` 多发一个 `66`，
  与 NASM/iced 判据都不符）。
- 不删除或改写 `N66` 的语法与语义。
- 不做 ADR-0018 的 D3/D4（补 `r32/m32`/`r64/m64` 与新增 `r64/m16`
  类型词）——已推迟，另开卡。
- 不放开 `bits 16` 下的 32/64 位操作数（`bits == 16 && width >= 4` 的
  全局策略保持不变）。
- 不动 `8E` 的 CS 写入限制、不动段前缀、不动 `moffs`/`FIXED`。
- 不顺手支持 `bits 32`（G4）。

## 测试计划（先于实现填写）

- `bits 16` 零变化：`mov ax, es` = `8C C0`、`mov ax, fs` = `8C E0`、
  `mov ax, cs` = `8C C8`、`mov word [bx], es` = `8C 07`、
  `mov es, ax` = `8E C0`、`mov cs, ax` = `8E C8`。
- `bits 64` 读段寄存器（寄存器目的）：`mov ax, es` = `66 8C C0`、
  `mov ax, fs` = `66 8C E0`、`mov ax, gs` = `66 8C E8`、
  `mov ax, cs` = `66 8C C8`、`mov ax, ss` = `66 8C D0`、
  `mov ax, ds` = `66 8C D8`。
- `bits 64` 读段寄存器（内存目的）：`mov word [rax], es` = `66 8C 00`、
  `mov word [rax], fs` = `66 8C 20`、`mov word [rbx+1], fs` = `66 8C 63 01`、
  `mov [rax], es` = `66 8C 00`（裸内存取类型词 `m16`）。
- `bits 64` 写方向不变式：`mov es, ax` = `8E C0`、
  `mov es, word [rax]` = `8E 00`、`mov cs, ax` = `8E C8`。
- 负例：`bits 16` 下 `mov eax, es` 仍报
  `32-bit operand is not available in 16-bit mode`；`bits 64` 下
  `mov word [bx], es` 仍报地址尺寸错误（零变化）。
- iced 回读（`bits 64`）：`66 8C **` 解为 `MOV_rm16_Sreg`（287）、
  `8C **` 为 `MOV_rm32_Sreg`（288）。
- 回归：`test_lang_asm` 7238 条既有断言全绿；`nasm_diff_8086` 303 例、
  `iced_check_8086` 276 例零 mismatch；`check_insn_tables.py` 头文件一致
  （2213 形式）；Debug/Release ctest 232 用例全通过。

## 验收

- [x] 红阶段：`bits 64` 的 `mov ax, es` 实测 `8C C0`（iced 判
      `MOV_rm32_Sreg`），`mov word [rax], es` 实测 `8C 00`
- [x] 绿阶段：`test_lang_asm` 全绿（7238 → **7280**，新增 22 条断言）
- [x] `bits 16` 全部既有字节零变化（含 `8C`/`8E` 六条）
- [x] `8E` 方向 `bits 64` 零变化（`8E C0`/`8E C8`/`8E 00`/`8E 20`），无多余 `66`
- [x] iced 回读 `Code` 与源码写法一致（目标 6）
- [x] `check_insn_tables.py` 通过（类型词 75、形式 2213、助记符 1042 不变）
- [x] 完整 Debug 与 Release ctest 全通过（各 232/232）
- [x] 四道文档门禁通过；受控文档一轮 `+0.1`
- [x] BUG-019 现象表按 ADR-0018 §1.1 订正（以「修复补记」追加入台账，
      不改写原条目）
- [x] ADR-0018 转 `Accepted`，`docs/adr/README.md` 索引行同步
- [x] 提交（`fix(lang-asm): TC-018 BUG-019 ...`）——`cee0ce4`

## 需要同步的文档

- `docs/syntax-v0.1.md` §9.6（段寄存器传送的宽度语义：`8C` 写宽度 =
  操作数尺寸、`bits 64` 下 16 位写法需 `66`；`8E` 位宽不改变编码）
- `docs/design-insn-tables.md` §5（实施记录：`N66` 在两行含义相反、
  为何不拆行、判据为何不跟 NASM）
- `.ai/bug-log.md` BUG-019（现象表重写 + 测量假象说明 + 关闭）
- `docs/adr/README.md`（ADR-0018 索引行转 Accepted）
- `docs/development-status.md`、`docs/development-log.md`

## 推迟项（ADR-0018 D3/D4，方案已冻结）

用户 2026-11-18 决定本轮不做，理由：现状是**报错**不是静默错码。后续
开卡直接取用以下已核实的判据，不必重新调研：

| 源码（`bits 64`） | 现状 | 目标 | 落法 |
| --- | --- | --- | --- |
| `mov eax, es` | 报错 | `8C C0` | 新增 `mov r32/m32,sreg GPR.NONE:8C/s` |
| `mov rax, es` | 报错 | `48 8C C0` | 新增 `mov r64/m64,sreg GPR.NONE:8C/s` |
| `mov dword [rax], es` | 报错 | `8C 00` | 同上（`r32/m32` 覆盖内存） |
| `mov qword [rax], es` | 报错 | `48 8C 00` | 同上（`r64/m64`） |
| `mov es, eax` | 报错 | `8E C0` | 新增 `mov sreg,r32/m16 GPR.N66.NONE:8E/r` |
| `mov es, rax` | 报错 | `8E C0` | 新增 `mov sreg,r64/m16 GPR.D64.N66.NONE:8E/r`，需给生成器 `TYPE_WORDS` 加 `r64/m16` |

注意：① 新增后类型词 75 → 76、形式 2213 → 2217；② 新增 `r32/m32` /
`r64/m64` 后必须实测裸内存 `mov [rax], es` 是否变成「需要宽度」二义，
若二义则调整行序（`r16/m16` 在 `r32/m32`、`r64/m64` 之前）。

## 实际改动 / 偏离项（完成后填写）

- **实际改动**
  - `tools/insns.dat`：`mov r16/m16,sreg` 行删 `N66`
    （`GPR.N66.NONE:8C/s` → `GPR.NONE:8C/s`）；`mov sreg,r16/m16`
    行**不动**；注释块由 1 行扩为 6 行，写清「`8C` 的位宽是写宽度、
    `8E` 的位宽不改变编码、`N66` 在两行含义相反、改前先读 ADR-0018」。
  - `src/lang_insn_tables.h`：重生成，**diff 只有 1 行**（该形式的
    `no66` 位 1 → 0）；形式 2213、助记符 1042、类型词 75 全不变。
  - `tests/unit/test_lang_asm.c`：在 fs/gs 小节之后新增「`8C`/`8E` 的
    操作数宽度语义」小节（22 条断言：`bits 16` 三条零变化、`bits 64`
    六个段寄存器各一条、内存目的三条、裸内存一条、`8E` 方向四条、
    负例四条）；另把 12024 行那条旧注释里「N66 抑制 66」的归因改成
    「bits 16 不发 66」。
  - `.ai/bug-log.md`：**只追加**，新增「BUG-019 修复补记」小节
    （原条目一字未改，符合台账 append-only 规则）——订正「`mov eax, es`
    是测量假象」、补两条漏记现象、写明确认后的根因与修法。
  - `docs/adr/0018-mov-sreg-operand-width.md`：Proposed → `Accepted`，
    加「批准范围」节（D1+D6 实施、D3/D4 推迟）与 D1 下的连带变化注。
- **偏离项**
  1. **裸内存 `mov [rax], es` 由 `8C 00` 变 `66 8C 00`**（计划里写的是
     「不变」）。实施时实测发现：裸内存没有宽度操作数，宽度只能取数据行
     声明的 `m16`，`N66` 在时这个宽度被掩盖。判定为**可接受且更正确**——
     与 `mov [rax], ax` = `66 89 00` 的既有惯例一致；旧 `8C 00` 写 4 字节
     反而是巧合。ADR-0018 D1 下已加注，卡内目标 3 与测试计划同步改写。
  2. **`tests/compare_nasm/nasm_diff.py` 未改动**：该脚本只跑
     `bits 16` + `cpu 8086`，本缺陷在 `bits 64`，加用例无处落脚；
     `bits 64` 的判据由单元测试 + iced 回读承担。
  3. **未按白名单动 `docs/syntax-v0.1.md` §9.6** 之外的语法文档：
     §9.6 的段寄存器条目按计划补了宽度语义（见下条提交范围）。
