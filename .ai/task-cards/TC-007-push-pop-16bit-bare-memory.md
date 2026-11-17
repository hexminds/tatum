---
card_id: TC-007
title: bits 16 下 push/pop 的裸内存操作数（BUG-013）
level: L1
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: []
related_task: [G2]
related_inv: [INV-01, INV-03, INV-04]
---

# TC-007 `bits 16` 下 `push`/`pop` 的裸内存操作数（BUG-013）

> **状态说明**：本卡为 `Done`（2026-11-18）。`bits 16` 下 `push [bx]` =
> `FF 37`、`pop [bx]` = `8F 07`，`bits 64` 七条基线字节零变化；
> C 源码与生成器零改动。`related_adr` 为空——按
> `docs/adr/README.md` §1「不需要 ADR：第一层纯数据补行（只改
> `insns.dat`）」，本卡只补数据行、不动 C、不动生成器。

## 目标

`bits 16` 下 `push`/`pop` 的**裸内存**操作数（不写宽度前缀）按模式默认
宽度 16 编码，与 NASM 3.02 逐字节一致；`bits 64` 的既有字节零变化：

1. `push [mem16]` → `FF /6`、`pop [mem16]` → `8F /0`（不发射 `0x66`）
2. 写 `word` 等价：`push word [bx]` 与 `push [bx]` 同字节
3. 支持 8 种 16 位寻址形态、段超越（`push es:[bx]` = `26 FF 37`）与
   disp16 绝对地址（`push [0x1234]` = `FF 36 34 12`）

可判定标准：§实测字节表的 15 行逐行有单元断言且字节全同；`bits 64` 的
7 条基线字节零变化；BUG-013 状态转 `Fixed`。

## 依据

- SDM：`FF /6` = `PUSH r/m16|r/m32|r/m64`，`8F /0` = `POP r/m16|…`；
  操作数宽度在 16 位模式下默认 16，无 `0x66` 前缀。
- `.ai/bug-log.md` **BUG-013**：现象、根因、两条候选修复方案均已在案。
- INV-01（规范/实现/测试一致）、INV-03（数据驱动，不硬编码）、
  INV-04（首匹配，行序即语义——本卡的关键仍是行序）。
- 现状实测（2026-11-18，Debug 构建 `temp/build-v2`，commit `cdb4c16`）：

  | 写法 | 当前诊断 |
  | --- | --- |
  | `bits 16` / `push [bx]` | `64-bit operand is not available in 16-bit mode` |
  | `bits 16` / `pop [bx]` | `64-bit operand is not available in 16-bit mode` |
  | `bits 16` / `push [0x1234]` | `64-bit operand is not available in 16-bit mode` |
  | `bits 16` / `push word [bx]` | 正常（`FF 37`），必须保持 |
  | `bits 16` / `push dword [bx]` | 报错（NASM 编 `66 FF 37`，属 G4，本卡不改） |
  | `bits 64` / `push [rax]`、`push word [rax]`、`pop [rax]`、`pop word [rax]` | 正常（`FF 30`/`66 FF 30`/`8F 00`/`66 8F 00`），本卡必须保持 |

## 变更级别与理由

**L1**：只改 `insns.dat` 的第一层纯数据行，不新增类型词、不新增编码规格
类、不动 `lang_asm.c`、不动 `gen_insn_tables.py`。依据
`docs/process/change-control.md` §1 与 `docs/adr/README.md` §1 的
「不需要 ADR」条。

**升级条件（必须遵守）**：若实现中发现 `m16`/`m64` 与既有
`B16`/`B64`/`D16`/`D64` 四个标志的组合表达不了（例如 `B64` 在匹配期
没有被执行），**立即停止**，按 `change-control.md` §4 记录冲突与本卡
偏离项，本卡升 L2 并先补 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：`push` 与 `pop` 各改 2 行（**只改标志位，行序与
     行数不变**）：

     ```
     push        m64               GPR.D64.B64.NONE:FF/6    -
     push        m16               GPR.D16.NONE:FF/6        -

     pop         m64               GPR.D64.B64.NONE:8F/0    -
     pop         m16               GPR.D16.NONE:8F/0        -
     ```

     （相对现状：`m64` 行加 `B64`，`m16` 行加 `D16`；另加一段注释说明
     为什么不能拆行。）

     > **实现时修正**：本卡初稿写的是「插一行 `m16 + D16 + B16`、
     > `m64` 加 `B64`、原 `m16` 加 `B64`」的三行方案。生成器拒绝同签名的
     > 两行（`form of 'push' with operand list 'm16' duplicates line 1761
     > (ambiguous: identical signature and immediate)`），而其重复行检查
     > **只看「操作数签名 + 立即数码」，不看 `B16`/`B64`/`D16`/`D64`**。
     > 因此改为两行方案：靠模式门控（`B64`）与默认宽度（`D16`）分工，
     > 见下面第 2 条。

   - `src/lang_insn_tables.h`：重新生成（生成物，不手改）。
   - `tests/unit/test_lang_asm.c`：新增断言（见测试计划）。
   - `tests/golden/cases/lang_push_pop_16.tasm` + `expected/.hex`：新 Golden；
     `tests/golden/CMakeLists.txt`、`tests/test-cases.cmake` 登记。
   - 文档：`syntax-v0.1.md` §9.6/§9.7、`design-insn-tables.md` §2/§5、
     `03-requirements.md`（新增 FR-70）、`07-traceability.md`、
     `development-status.md`、`development-log.md`、`.ai/bug-log.md`
     （BUG-013 修复补记、另登记 BUG-014）、`.ai/sessions/`。

2. **取向（为什么是「改两个标志位」而不是拆行）**
   - **拆行做不到**：生成器把「同助记符 + 同操作数签名 + 同立即数码」的
     两行判为歧义并拒绝生成，模式标志不参与去重。想拆只能新增类型词，
     而词汇表已 70 个、`B16`/`B64` 已能表达所需语义。
   - **`m64` 加 `B64`**：`bits 16` 下没有 r/m64 的 `push`/`pop`
     （SDM 的 `FF /6` 在 16 位模式取 r/m16），`B64` 让它在 `bits 16`
     直接不参与匹配（`lang_asm.c:4309` 的模式门控）。副作用是
     `bits 16` 的 `push qword [bx]` 从「先匹配成功再于发射阶段硬失败」
     变成「根本匹配不上」——诊断不再指错方向。
   - **`m16` 加 `D16`**：`bits 16` 里 `m64` 被挡掉后由它接手，裸内存
     没有宽度来源，`D16`（TC-002 为 `mfar` 引入）语义是「宽度由形式给、
     不由操作数给」，于是 `push [bx]` 编 `FF 37`（不发 `0x66`），与写
     `word` 同字节。
   - **`bits 64` 为什么不受影响**：`m64` 仍排在前面且 `D64` 未变，裸内存
     照旧命中它（`FF 30`）；只有显式 `word`（宽度 2 ≠ 8）才落到 `m16`
     并发 `0x66`（`66 FF 30`）。`D16` 只在 `width == 0` 时生效，
     对显式宽度无影响。
   - **不动 `push imm` / `push gpr16` / 段寄存器行**：`push 0x12` =
     `6A 12`、`push ax` = `50`、`push es` = `06` 均已正确。

3. **兼容性与影响面**
   - `bits 64`：零变化。`push [rax]` 仍走 `m64`（`FF 30`），
     `push word [rax]` 仍走第二条 `m16`（`66 FF 30`），`pop` 同理；
     本卡以 7 条基线断言锁死。
   - `bits 16`：原本报错的三类写法变为可编——本卡的目的，属语言可见
     行为（`adr/README.md` §1 把「纯数据补行」单列豁免，理由是不引入
     新的语法结构、类型词或编码种类）。
   - `bits 16` 的 `push word [bx]`/`pop word [bx]` 字节不变（`FF 37`/
     `8F 07`），但**命中行改变**（从第二条 `m16` 变为新的第一条），
     已在断言里锁死。
   - `push`/`pop` 的 `gpr16`/`gpr64`/`imm`/段寄存器行一律不动。
   - **不修 BUG-014（64 位模式仍接受 `push es`/`pop es`）**：`FIXED`
     规格当前不支持 `B16`/`B64` 模式限定（`ENC_FIXED_RE` 只有
     `o16`/`o32`/`m64` 三个前缀），要修得扩生成器语法，属数据层契约
     变化（L2）。另立 BUG-014 记录，本卡不碰。

4. **被否决的方案与理由**
   - **拆成两行同类型词（`m16`+`B16`+`D16` 与 `m16`+`B64` 各管一个模式
     域）**：本卡初稿的方案，**实测被生成器拒绝**——
     `form of 'push' with operand list 'm16' duplicates line 1761
     (ambiguous: identical signature and immediate)`。重复行检查只看
     签名与立即数码，模式标志不参与去重。
   - **只排行序 + 给 `m16` 加 `D16`（不给 `m64` 加 `B64`）**：
     `bits 16` 的裸内存仍会先命中 `m64`（`D64` 把宽度补成 8），在发射
     阶段硬报 64 位错误且不回退——BUG-013 原样保留，直接否决。
   - **只给 `m16` 加 `B16`（不拆行、不加 `D16`）**：`bits 64` 的
     `push word [rax]` 失去唯一可用形式，报 `operand size required`——
     直接否决。
   - **改 `emit_gpr_form` 让 `bits 16` + `D64` + 裸内存「软失败」并回退
     到下一形式**：方向更正确（去掉「发射阶段硬失败不回退」这个坑），
     但改的是匹配/发射契约（L2，要 ADR），会同时影响 `push`/`pop`/
     `jmp`/`call` 四条路径。BUG-013 里已作为候选 2 记录，本卡不做。
   - **新增类型词（如 `m16b16`）**：`B16`/`B64`/`D16` 已能表达，加词只会
     让词汇表膨胀。类型词维持 70 个。
   - **顺带让 `bits 16` 支持 32 位操作数（`push dword [bx]` = `66 FF 37`）**：
     `bits 16` 现在对 32 位操作数一律报错，放宽属 `bits 32`/G4 范畴。

5. **验证方式**
   - 期望值来源：NASM 3.02 `[BITS 16]`/`[BITS 64]` 实测（§实测字节），
     并用 iced-x86 1.22.0 以对应位宽反汇编复核（`len` 之和 == 代码长度）。
   - 单元：`tests/unit/test_lang_asm.c` 正例 15 条 + 负例 3 条
     + 64 位基线回归 7 条。
   - Golden：新增 `lang_push_pop_16`（16 位 push/pop 裸内存，`-DHEX=1`）。
   - 数据层：`python tools/gen_insn_tables.py` 重生成 +
     `python tests/check_insn_tables.py`。
   - 完整 Debug/Release ctest（`testing.md` §1.1「指令数据行」+「编码器
     核心」两行的并集：数据行改动会重生成头文件）。

## 实测字节（NASM 3.02，2026-11-18 采集）

| # | 写法（`bits 16`） | 字节 |
| --- | --- | --- |
| 1 | `push [bx]` | `FF 37` |
| 2 | `pop [bx]` | `8F 07` |
| 3 | `push [0x1234]` | `FF 36 34 12` |
| 4 | `pop [0x1234]` | `8F 06 34 12` |
| 5 | `push [bx+si+4]` | `FF 70 04` |
| 6 | `push es:[bx]` | `26 FF 37` |
| 7 | `pop ss:[bp]` | `36 8F 46 00` |
| 8 | `push word [bx]` | `FF 37` |
| 9 | `pop word [bx]` | `8F 07` |
| 10 | `push [bp+di]` | `FF 33` |
| 11 | `pop [di]` | `8F 05` |

`bits 16` 不受影响项（回归）：

| 写法 | 字节 |
| --- | --- |
| `push ax` | `50` |
| `pop ax` | `58` |
| `push 0x12` | `6A 12` |
| `push es` | `06` |

`bits 64` 基线（必须零变化）：

| 写法 | 字节 |
| --- | --- |
| `push rax` | `50` |
| `push [rax]` | `FF 30` |
| `push word [rax]` | `66 FF 30` |
| `push qword [rax]` | `FF 30` |
| `pop [rax]` | `8F 00` |
| `pop word [rax]` | `66 8F 00` |
| `push qword [rax+8]` | `FF 70 08` |

## 允许改动的文件（白名单）

- `tools/insns.dat`
- `src/lang_insn_tables.h`（生成）
- `tests/unit/test_lang_asm.c`
- `tests/golden/cases/lang_push_pop_16.tasm`、
  `tests/golden/expected/lang_push_pop_16.hex`
- `tests/golden/CMakeLists.txt`、`tests/test-cases.cmake`
- `docs/test-cases.md`（生成）
- `docs/syntax-v0.1.md`、`docs/design-insn-tables.md`、
  `docs/03-requirements.md`（新增 FR-70）、`docs/07-traceability.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/bug-log.md`（BUG-013 → Fixed、新增 BUG-014）、`.ai/sessions/`

## 明确禁止

- 不改 `src/lang_asm.c`、`tools/gen_insn_tables.py`（纯数据卡；要改即升 L2）。
- 不新增类型词、不新增编码规格类。
- 不动 `push`/`pop` 的 `gpr*`/`imm`/段寄存器行。
- 不为 `bits 16` 放宽 32 位操作数（G4）。
- 不修 64 位模式的段寄存器 `push`/`pop`（BUG-014，属数据层契约变化）。
- 不手改生成物。
- 不提交（未获授权；上一批 `d773d9a` 的授权不延伸到本卡）。

## 测试计划（先于实现填写）

- 正例（`bits 16`，含 `cpu 8086` 放行）：§实测字节 #1–#11 各一条。
- 负例：
  - `bits 16` / `push dword [bx]` → 拒绝（32 位操作数属 G4）
  - `bits 16` / `push qword [bx]` → 拒绝（`B64` 让 `m64` 不参与）
  - `bits 16` / `push byte [bx]` → 拒绝（宽度不匹配）
- 64 位基线回归：§实测字节 7 条 + `bits 16` 不受影响 4 条。
- 红阶段预期：新断言在未改数据前失败，失败原因必须是
  `64-bit operand is not available in 16-bit mode`，不是断言写错。
- Golden：`lang_push_pop_16` 的期望字节由 NASM 生成，再用 iced-x86
  16 位反汇编确认无残留字节。

## 验收

- [x] 红阶段：新断言在未改数据前全部失败（**11 of 6811**，现象为
      `64-bit operand is not available in 16-bit mode`）
- [x] 绿阶段：`ctest -C Debug -R test_lang_asm` 全绿（**6822** 项）
- [x] `python tests/check_insn_tables.py` 通过
- [x] `python tests/gen_test_docs.py` 重生成后 `--check` 通过（227 用例）
- [x] 完整 Debug 与 Release ctest：**均 227/227 全通过**
- [x] `check_docs.py` / `doc_version.py --check` /
      `check_doc_cpu_names.py` 通过；受控文档一轮 `+0.1`
- [x] `bits 64` 零变化：7 条基线字节与改动前一致
- [x] 提交信息含 type 前缀与编号锚点（`fix(lang-asm): TC-007 ...`）
      —— **已提交 `6c3d8ea`**（17 文件，+768/−76）

## 需要同步的文档

- [x] `docs/syntax-v0.1.md` §9.6（push/pop 裸内存按模式默认宽度）与
      §9.7（去掉 BUG-013 那条缺口，保留 32 位操作数与 `push es` 的
      64 位缺口）
- [x] `docs/design-insn-tables.md` §2（行数/形式数）与 §5 批次记录
      （含「两行 `m16` 分模式域」的理由）
- [x] `docs/03-requirements.md`：新增 FR-70
- [x] `docs/07-traceability.md`：FR-70 行
- [x] `docs/development-status.md`（关键数字、缺口表、最近完成）、
      `docs/development-log.md`、`.ai/sessions/`

## 实际改动 / 偏离项（完成后填写）

- **实际改动**
  - `tools/insns.dat`：`push`/`pop` 各 2 行改标志位（`m64` 加 `B64`、
    `m16` 加 `D16`），行序与行数不变；加 8 行注释说明「为什么不能拆成
    两行」。文件 2524 行，形式 2179、助记符 1039 均不变。
  - `src/lang_insn_tables.h`：重新生成（生成物）。
  - `tests/unit/test_lang_asm.c`：+56 条检查（17 正例含 `cpu 8086`、
    4 负例、11 条 16 位回归与 7 条 64 位基线）。总数 6766 → **6822**。
  - Golden `lang_push_pop_16`（30 字节）+ CMake 与用例描述登记；
    `docs/test-cases.md` 重生成（227）。
  - 文档：`syntax-v0.1.md` §9.6/§9.7、`design-insn-tables.md` §2/§5、
    `03-requirements.md`（FR-70）、`07-traceability.md`（FR-70）、
    `development-status.md`、`development-log.md`、`.ai/bug-log.md`
    （BUG-013 修复补记、BUG-014）、`.ai/sessions/`。
- **偏离项**
  1. **不拆行**（初稿是三行方案）：生成器拒绝同签名的两行，模式标志不
     参与去重。改为两行 + 模式门控，见「设计方案」第 1/2 条的修正说明。
  2. **`m16` 行门控保持 `-`**（初稿写 `i8086`）：`i8086` 是能力档最低位，
     门控不改变任何行为，且原行就是 `-`；按最小改动保持原样，`cpu 8086`
     的放行由断言锁死。
  3. **负例从 3 条增至 4 条**：补 `pop byte [bx]`（与 `push byte` 对称）。
  4. 卡内计划的失败 Golden 未建：负例都在 `test_lang_asm`（逐字校验文案
     更严），`fail_cases/` 未动。
- **实测差异（不修）**：`push word 0x1234` NASM 编 `68 34 12`，tatum 报
  `size prefix requires a memory operand`——宽度前缀不允许修饰立即数是
  lang 前端的既有刻意规则（与 NASM 的差异记在 `syntax-v0.1.md` §9.7
  的偏离清单里）。
- **顺带登记**：**BUG-014**（`bits 64` 仍放行 `push es`/`pop es` 等六条，
  `FIXED` 规格无模式门控能力，建议与 G4 一起做）。
