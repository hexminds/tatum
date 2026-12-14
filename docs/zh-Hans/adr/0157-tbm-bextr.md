---
title: P20 第三十六批：TBM 的 BEXTR 立即数形式（XOP +id）
adr_id: ADR-0157
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0157 P20 第三十六批：TBM 的 BEXTR 立即数形式（XOP +id）

- **状态**：Accepted（2026-12-01 用户确认「按方案开工」）
- **日期**：2026-12-01
- **影响范围**：`tools/gen_insn_tables.py`（XOP 新增 `+id` 后缀、类型词 `imm32`、`Form.ibw` 与生成头字段）、`src/lang_asm.c`（32 位立即数发射与匹配宽度）、`src/lang_disasm.c`（尾随立即数按 `ibw` 读回）、`tools/insns.dat`（2 行）、`src/lang_insn_tables.h`（重新生成）、`tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、`tests/compare_nasm/nasm_syntax_matrix.py`、`docs/design-insn-tables.md`、`docs/plan/roadmap.md`、`docs/development-status.md`、`docs/development-log.md`、`docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）、`.ai/sessions/`
- **相关**：ADR-0153（XOP 编码种类地基与 TBM 族）、ADR-0156 D6（把 TBM `bextr` 列入后续批次）、ADR-0074 D3（可省略操作数简写）、ADR-0065 D3（访存分类）、ADR-0044（能力键按 CPUID 位）、ADR-0025（立即数宽度与值域）、ADR-0031（值域诊断）

## 1. 背景与问题

ADR-0153 建立 `kind=11`（XOP）并落地 TBM 的 9 条逻辑指令与 LWP，明确把 TBM 的 `bextr` 留到后续批次；ADR-0156 D6 再次把它列为「本批不做」。它是审计候选里最后一条 TBM 编码指令。

`bextr` 与 BMI1 同名但**编码、操作数种类都不同**：

- BMI1：`bextr r32, r32/m32, r32` / `r64, r64/m64, r64`，`VEX.NDS3.L0.NP.0F38:F7/r`，第三操作数是**寄存器**（控制位）。
- TBM：`bextr r32, r32/m32, imm32` / `r64, r64/m64, imm32`，`XOP.L0.W?NP.M10:10/r id`，第三操作数是 **32 位立即数**。

两者都是 3 个操作数、首操作数都是目的寄存器、第二操作数都可访存；区别只在第三操作数种类与前缀命名空间。现有匹配器按操作数种类区分两族没有问题，但 `kind=11` 的尾随立即数只有 `+ib`（8 位）一档，表达不了 `id`（32 位）。若把立即数写成 `imm8`，值域、诊断与发射宽度都会错。

## 2. 上游依据与实测字节

**编码事实**（AMD TBM，`XOP.L0[.W].NP.M10:10 /r id`）：

- 三字节 XOP 前缀 `8F`；第二字节低 5 位 `01010` = map **10**（M10）。
- 第三字节：`W` 区分 32/64 位（W=0 `r32`、W=1 `r64`）、`vvvv = 1111`（保留值）、`L = 0`（LZ）、`pp = 00`（NP）。
- 操作码 `10`；`ModRM.reg` = 目的（第一操作数），`ModRM.rm` = 源（第二操作数，可访存）。
- 尾随 **imm32**（小端），不是 imm8。

**NASM 3.02 实测**（`-f bin`；寄存器与操作码都选得能定位字段）：

| 源码 | 字节 |
| --- | --- |
| `bits 64` / `bextr eax, ebx, 0x12345678` | `8F EA 78 10 C3 78 56 34 12` |
| `bits 64` / `bextr rax, rbx, 0x12345678` | `8F EA F8 10 C3 78 56 34 12` |
| `bits 64` / `bextr eax, [rbx], 0x12345678` | `8F EA 78 10 03 78 56 34 12` |
| `bits 64` / `bextr rax, [rbx], 0x12345678` | `8F EA F8 10 03 78 56 34 12` |
| `bits 64` / `bextr r8, r9, 0x12345678` | `8F 4A F8 10 C1 78 56 34 12` |
| `bits 64` / `bextr r8d, [r9+r10*2+16], 0x12345678` | `8F 0A 78 10 44 51 10 78 56 34 12` |
| `bits 32` / `bextr eax, ebx, 0x12345678` | `8F EA 78 10 C3 78 56 34 12` |
| `bits 16` / `bextr eax, ebx, 0x12345678` | `8F EA 78 10 C3 78 56 34 12` |

**字段判读示例**：`8F EA 78 10 C3 78 56 34 12` 中 `EA` = `R̄X̄B̄=111`、`map=01010`（10）；`78` = `W=0`、`vvvv=1111`（保留值取反后为 0）、`L=0`、`pp=00`；`C3` = `reg=eax`、`rm=ebx`；`78 56 34 12` = `0x12345678`。`r8/r9` 例的 `4A` 与 `C1` 证明 R/X/B 仍按 XOP 的取反位承载扩展寄存器。

**第三方复核**：iced-x86 1.22.0 把 9 字节解为 `Code=4171`（`XOP_BEXTR_r32_rm32_imm32`）与 `Code=4172`（`XOP_BEXTR_r64_rm64_imm32`），长度均为 9，操作数顺序 `dst, src, imm32`。把第三字节的 `L` 置 1（`8F EA 7C 10 C3 ...`）后 iced 判为无效（`Code=0`, `is_invalid=True`），与 SDM 的 LZ 一致。

**模式实测**：`bits 16`/`bits 32`/`bits 64` 对同一条 32 位源码产出相同字节——XOP 不因模式发 `0x66`，也没有独立 REX 前缀；W 只由操作数宽度决定。

**NASM 的两处口径**：

- 默认 CPU 下接受并编码，但带 warning `instruction obsolete and removed from the target CPU`；显式 `cpu x64` 拒绝（`no instruction for this cpu level`）。因此本实现仍按 TBM 的能力键 `tbm` 门控，不跟随 NASM 的「obsolete」标记。
- 对象格式下第三操作数可以是符号，NASM 产出 `R_X86_64_32` 绝对重定位（实测 `bextr eax, ebx, target` 的 `.rela.text` 项 type=10）。本实现按既有 VEX/XOP 立即数口径暂不支持符号（见 D3 与 §4）。

**负例实测**：`bextr ax, bx, 1` 等 16 位寄存器形式不在 NASM 接受集内；第三操作数给寄存器时 NASM 落回 BMI1 的 VEX 编码（`bextr eax, ebx, ecx`），与 TBM 形式互不遮蔽。

## 3. 决策

**D1 数据 2 行，紧挨既有 BMI1 `bextr` 行（同助记符必须连续，BMI1 行在前）**：

```text
bextr   r32,r32/m32,imm32  XOP.L0.NP.M10:10/r+id     tbm
bextr   r64,r64/m64,imm32  XOP.L0.W.NP.M10:10/r+id   tbm
```

- `role=0`（vvvv 保留）、`/r`（`reg=op0`、`rm=op1`）、尾随一个 `imm32`。
- `L0` 显式写出（LZ）：编码恒为 `L=0`，反汇编也只接受 `L=0`。
- `W` 区分 32/64 位；`pp=NP`、map M10、操作码 `10`。
- BMI1 两行保持在前：`bextr eax, ebx, ecx` 仍先命中 VEX 的寄存器控制形式，既有字节不变；第三操作数是立即数时 BMI1 行种类失配，自然落到 TBM 行。
- 能力挂既有 `tbm` 键（CPUID `8000_0001H:ECX[21]`），型号不动。

**D2 生成器扩展**（`tools/gen_insn_tables.py`）：

- `TYPE_WORDS` 末尾追加 `imm32`：`K_IMM`、`err_kind/err_width = E_IMM`、`size_hint = H_DWQ`。匹配只看「是不是立即数」，宽度在发射期检查（与 `imm8` 同构）。
- `ENC_XOP_RE` 的尾随后缀由 `(\+ib2?)` 扩为 `(\+ib2?|\+id)`；`+id` 只属于 XOP（VEX/EVEX/SSE 的正则不接受）。
- `Form` 与生成头 `InsnForm` 各加一个 `ibw` 字段：尾随每个立即数的字节宽度，`+ib`/`+ib2` 为 1、`+id` 为 4；`ib` 仍表示尾随**操作数个数**（`+id` 为 1），既有 `last = nops-1-ib` 与 `+ib2` 循环不受影响。
- 生成期校验：`+id` 仅 XOP；带 `+id` 时末尾操作数必须是 `imm32`；出现 `imm32` 而未写 `+id` 一律报错；`RM_TYPES` 排除 `imm32`（它不能当 `ModRM.rm`）。
- `insns.dat` 头部编码规格说明与 `docs/design-insn-tables.md` 同步登记 `+id` 与 `imm32`。

**D3 编码器**（`src/lang_asm.c`）：

- `emit_trailing_imm8` 泛化为 `emit_trailing_imm`：宽度取 `f->ibw`（缺省 1），按宽度逐个发射尾随立即数。
- `+id` 走 `xop_imm32_operand()`：常量按 32 位无符号值域检查（`0..0xFFFFFFFF`，负数按补码接受，越界报 `AS023`）；对象格式下含符号引用报 `AS199`（与既有 GPR 非 `mov` 立即数同码同文案），完成「暂不支持符号」的收口。
- `insn_imm_selectable()` 的 `+ib` 分支把 `strict` 宽度判据从固定的 1 改为 `f->ibw`，使 `dword 0x...` 显式宽度与 `+id` 对齐。

**D4 反汇编**（`src/lang_disasm.c`）：

- `render_kind0` 的尾随立即数由 `render_imm(..., 1, f)` 改为按 `f->ibw` 读取（`+id` 读 4 字节）。`render_imm` 已支持 1/2/4/8 字节并按有符号打印，负值重编可由 D3 的值域规则还原。
- XOP 的 `L0` 已由 `form_l_expected()` 校验，`L=1` 的字节不解（退 `db`），与 iced 的无效判定一致。

**D5 访存分类与文档**：

- `xref_access.dat` 既有 `bextr - r -` 同时适用于两族：第一操作数目的寄存器、第二操作数 r/m 只读、第三操作数在 BMI1 是寄存器、在 TBM 是立即数，都不访存。**不新增行**。
- 能力键、诊断码、寄存器类均不变；不新增 `isa` 键。

## 4. 被否决的方案

| 方案 | 否决理由 |
| --- | --- |
| 复用 `imm8` 类型词 + `+id` | 类型词参与匹配与诊断：`imm8` 会把 32 位值域说成 8 位，`insn_imm_selectable` 的 `strict` 判据也按 1 字节算；用 `imm32` 一词把宽度语义放在名字上，代价只是一个词汇表条目 |
| 把 `ib` 直接改成「立即数字节数」（`+id` 写 4） | `ib` 同时是「尾随操作数个数」：所有 `nops-1-ib` 定位 `rm`、`+ib2` 的循环都按个数算；改语义会连带改错 `rm` 位置，与 ADR-0054/TC-197 的 `+ib2` 教训同类 |
| 为 TBM `bextr` 新开编码种类 | 它与既有 `kind=11` 的差别只在尾随立即数宽度；新 kind 会重复 XOP 前缀、ModRM、R/X/B 扩展的全部逻辑，违反 INV-03 的最小数据驱动边界 |
| 把 TBM 行放在 BMI1 行之前 | 会改变 `bextr eax, ebx, ecx` 的首匹配归属与能力缺口诊断（`InsnDef.feat` 取首行）；BMI1 是更常见的形式，保持其在先 |
| 用 `bmi1+tbm` 或只挂 `bmi1` | `bulldozer` 有 `tbm` 但没有 `bmi1`，两族能力独立；必须在**形式级**分别挂键，不能合成一个助记符级要求 |
| 本批同时支持 `imm32` 的符号重定位 | NASM 会给 `R_X86_64_32`，但本项目对 VEX/XOP 的立即数一直拒绝符号（`AS177`/`AS199` 口径）；把它并入本批会扩大值域、重定位与两趟定长的验证面，留作独立任务（§6） |
| 给 VEX/EVEX 也加 `+id` | 当前没有消费者；后缀只加在 XOP 分支，保持接受面最小，避免给未来的 VEX 数据行误开一个未验证的宽度 |

## 5. 验证与风险

- **红阶段**：`test_lang_asm` 对 `bextr eax, ebx, 0x12345678` 现报 `AS105`（“operand 3 … must be a 32-bit general register”），`bextr rax, rbx, …` 同；`test_lang_disasm` 对 §2 的 9 字节解不出（`db`）。先写这些用例并留存失败证据。
- **绿阶段**：2 行数据 + 生成器 `+id`/`imm32`/`ibw` + 编码器/反汇编各一处；重新生成 `src/lang_insn_tables.h`，`python tools/check_insn_tables.py` 通过。
- **单测**：正例覆盖 32/64 位寄存器、内存源、`r8/r9` 高位寄存器、`bits 32` 与 `bits 16`；负例覆盖 16 位寄存器、`imm32` 越界（`0x100000000`）、对象格式符号立即数（`AS199`）、`cpu x64` 缺 `tbm`、`cpu bulldozer`（有 `tbm` 无 `bmi1`）下 imm 形式可编而寄存器控制形式仍要求 `bmi1`。
- **反汇编**：§2 代表字节的 DecCase 与整段往返；`L=1` 变体不解。
- **矩阵**：`nasm_syntax_matrix.py` 新增 `tc215-*`（两种宽度、内存、高位寄存器、`bits 32`），预期全 `same`。
- **生成物与数字**：助记符 **1647** 不变；形式 3446→**3448**；`insns.dat` 4169→**4179** 行（+2 数据行、+2 注释、+5 XOP 规格块、+1 类型词）；类型词 87→**88**；能力键 **84** 不变（以生成器实测为准）。
- **审计**：报告未列出 `bextr`，计数预计不变；仍须重新生成并 `--check`。
- **风险（诊断口径）**：`InsnDef.feat` 取同助记符首行（BMI1）。当目标 CPU 同时缺 `bmi1` 与 `tbm`、且源码写 imm 形式时，能力缺口提示可能指向 `bmi1` 而不是 `tbm`；形状匹配正确、字节与接受面不受影响。本批不改生成器的助记符级 feat 归并规则，列为已知诊断边界。
- **风险（符号立即数）**：对象格式的 `bextr eax, ebx, sym` 本批报 `AS199`，与 NASM 的 `R_X86_64_32` 是已登记差异；矩阵与审计均不覆盖该形态。
- **回归**：BMI1 `bextr` 的 VEX 字节、TBM M9 九条、LWP、XOP 向量/比较/`is4` 族与 `0x8F` 的 `pop` 回退均不应变化。

## 6. 复审触发条件

1. 若后续出现其它需要 64 位或可变宽度尾随立即数的 XOP/TBM 形式，复审 `+id` 是否应泛化为 `+iw/+id/+iq` 一族，而不是逐个后缀累加。
2. 若审计或真实语料出现 `imm32` 的符号引用需求，单独立项实现 `R_X86_64_32` 重定位，并同步 `AS199` 的适用面。
3. 若 NASM 后续版本删除 TBM `bextr` 的编码（当前已标 obsolete warning），按新证据复审 D1 与能力键。
4. 若生成器把 `InsnDef.feat` 改为「同助记符各形式能力的交集/空」，复审 §5 的诊断边界并补用例。
