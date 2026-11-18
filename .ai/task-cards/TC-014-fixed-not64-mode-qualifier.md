---
card_id: TC-014
title: FIXED 规格的「非 64 位」模式限定（修 BUG-014）
level: L2
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0014]
related_task: [G4]
related_inv: [INV-01, INV-03]
---

# TC-014 `FIXED` 规格的「非 64 位」模式限定

> **状态说明**：本卡 `Done`（2026-11-18 用户批准并当日实施完成，提交
> `3d2ef0e`）。改动扩大了数据格式（`FIXED` 编码串新增 `n64.` 前缀）并让
> `bits 64` 下七条写法从「编出字节」变为报错，属 `change-control.md` §1
> 的「语言可见行为」+「生成物契约」，按 L2 走：ADR-0014 已转 `Accepted`。

## 目标

`bits 64` 下不再编出 8086 时代才有的段寄存器 `push`/`pop`，且这条事实
由**数据表**表达（不写死在 C 代码里）。可判定标准：

1. `bits 64` 下七条一律报
   `instruction '<mn>' is not available in 64-bit mode`；
2. `bits 16` 下七条字节**零变化**（`06`/`0E`/`16`/`1E` 与 `07`/`17`/`1F`）；
3. 数据层新增 `FIXED.N64.*` 前缀，`FIXED.n64.06` 与 `FIXED.06` 在 16 位下
   等价、在 64 位下前者报错后者放行（用生成器的 `--selftest` 或样例断言锁住）。

| 源码 | `bits 16`（不变） | `bits 64`（改后） |
| --- | --- | --- |
| `push es` | `06` | 报错 |
| `pop es` | `07` | 报错 |
| `push cs` | `0E` | 报错 |
| `push ss` | `16` | 报错 |
| `pop ss` | `17` | 报错 |
| `push ds` | `1E` | 报错 |
| `pop ds` | `1F` | 报错 |

不改变的（逐条要有断言）：

| 写法 | 现状与改后 | 说明 |
| --- | --- | --- |
| `bits 16` 的七条 | 字节不变 | 本次只动 64 位侧 |
| `bits 64` 的 `push fs`/`push gs` | 仍报 `undefined symbol 'fs'` | `fs`/`gs` 未登记为寄存器，属另一张卡（16 位边角） |
| `bits 64` 的 `push rax`/`push ax` | 不变 | `GPR` 路径不经过 `FIXED` |
| `bits 64` 的 `pushf`/`popf`/`cbw` 等 `FIXED` 行 | 不变 | 只有加了 `N64.` 的行受新判定影响 |

## 依据

- SDM Vol.2：`PUSH ES/CS/SS/DS`（`06`/`0E`/`16`/`1E`）与 `POP ES/SS/DS`
  （`07`/`17`/`1F`）在 64 位模式非法；64 位侧只有 `PUSH FS/GS`
  （`0F A0`/`0F A8`）与 `POP FS/GS`（`0F A1`/`0F A9`）。
- NASM 3.02 实测（2026-11-18）：七条全部报
  `instruction not supported in 64-bit mode`。
- `.ai/bug-log.md` BUG-014（含「等 G4 一起做」的两条候选与取舍）。
- `docs/adr/0014-fixed-non-64-mode-qualifier.md` 决策 D1–D4。
- 现成先例：`only64` 字段与 `emit_insn_form` 里那条
  `instruction '%s' is only available in 64-bit mode`。

## 变更级别与理由

**L2**：改生成器与数据格式（`ENC_FIXED_RE` + `InsnForm` 字段），并让
既有输入的编译结果从「成功」变「报错」，属「语言可见行为」与「生成物
契约」两项。

**不做的事**：不补 `fs`/`gs`；不做 `bits 32`；不改 `GPR`/`VEX`/`EVEX`
的正则（`N64` 暂只给 `FIXED`）；不动 `only64` 的既有语义。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/gen_insn_tables.py`
     - `ENC_FIXED_RE`：`(?:(o16|o32|m64)\.)?` → `(?:(o16|o32|m64|n64)\.)?`。
     - `Form.__init__`：加 `n64: int = 0` 并落字段。
     - FIXED 分支：`n64 = 1 if m.group(1) == "n64" else 0`，与 `op16`/
       `op32`/`only64` 同处；「非 FIXED 分支清零」那段一并加 `n64 = 0`。
     - 结构体与初始化式（生成器里的模板字符串）：`unsigned char n64;`
       挨着 `b64`，注释写「kind=2：**非** 64 位模式才可选」；初始化式
       `.n64 = %d`。
   - `tools/insns.dat`：七行 `FIXED.06` → `FIXED.N64.06` 等（只改第 3 列）。
   - `src/lang_insn_tables.h`：重生成（不手改）。
   - `src/lang_asm.c`：`emit_insn_form` 的 `kind == 2` 分支，在 `only64`
       判定之后加一条镜像判定：
       ```c
       if (f->n64 && a->bits == 64) {
           diag_error_at(a->file, line, col,
                         "instruction '%s' is not available in 64-bit mode",
                         d->mn);
           return false;
       }
       ```
   - `tests/check_insn_tables.py`：合法样例加 `FIXED.N64.06`、非法样例加
     `GPR.N64.…`（证明 `N64` 只给 FIXED）。
   - `tests/unit/test_lang_asm.c`：7 负 + 7 正 + 2 条边界（见测试计划）。
   - 文档：`design-insn-tables.md` §2 的 `FIXED` 语法行与 §5 追加一条
     实施记录；`syntax-v0.1.md` §9.7 的 64 位限制清单加一行；
     `guide-add-instruction.md` 的 `FIXED.*` 说明补 `N64`。

2. **取向（为什么这样切）**
   - **加一个「非 64 位」限定而不是用 `B16`**：`push es` 在 32 位模式也
     合法，`bits 32`（G4）落地后 `B16` 会把合法写法拒掉。用 `bits != 64`
     表达的是结构性事实，不需要随位宽档数改动（ADR-0014 D1）。
   - **判定放发射阶段**：`N64` 没有竞争形式，不像 `b16`/`b64` 那样是
     「同一签名选形态」；放进匹配阶段跳过会让最终诊断退化成「操作数
     类型不对」，而真正原因是模式非法（ADR-0014 D2）。文案与 `only64`
     对称，便于记忆。
   - **只给 `FIXED` 开 `N64`**：目前没有第二个规格需要它；放开 `GPR`
     等正则等于给将来留一个没测过的出口（ADR-0014 D4）。

3. **兼容性与影响面**
   - `bits 64`：七条由「静默编出单字节」变报错（**唯一的行为变化**）。
     `bits 64` 下这七条此前没有 Golden、也没有单测断言，需要新增。
   - `bits 16`：字节零变化（`N64` 在 16 位下恒真）。
   - `bits 32`：仍报 `32-bit output is not implemented yet`，本卡不宣称
     支持；G4 落地时补一条「`push es` 在 32 位放行」的断言。
   - 生成物：`InsnForm` 增一个字节，`.feat` 之后/`b64` 之后位置固定，
     生成器与 `.h` 同批再生，`check_insn_tables.py` 校验 header 一致。
   - 诊断面：新增一条文案（带源位置）。

4. **被否决的方案与理由**
   - 用 `B16` 表达：语义错，见 ADR-0014 §3(A)。
   - 在 `enc_fixed_form` 里硬编码字节表：违反 INV-03 / ADR-0001。
   - 改成 `GPR.../f` 固定寄存器形式：要为段寄存器造类型词，改动更大。
   - 放进匹配阶段：诊断退化，见 ADR-0014 D2 / §3(F)。
   - 顺手补 `fs`/`gs`：属另一类改动（寄存器表 + 386 前缀门控）。

5. **验证方式**
   - 期望值来源：SDM Vol.2 的操作码表 + NASM 3.02 报错实测（本卡 §依据）。
   - 红阶段：7 条新负例在改动前失败（「该报错却成功」）。
   - 绿阶段：`test_lang_asm` 全绿；`bits 16` 七条字节与原断言一致。
   - 生成器侧：`check_insn_tables.py` 的非法样例（`GPR.N64.…`）必须被拒。
   - 完整 Debug/Release ctest；四道文档门禁。

## 允许改动的文件（白名单）

- `tools/gen_insn_tables.py`、`tools/insns.dat`
- `src/lang_insn_tables.h`（生成）、`src/lang_asm.c`（`emit_insn_form`）
- `tests/check_insn_tables.py`、`tests/unit/test_lang_asm.c`
- `docs/design-insn-tables.md`、`docs/syntax-v0.1.md`、
  `docs/guide-add-instruction.md`、`docs/03-requirements.md`、
  `docs/07-traceability.md`、`docs/development-status.md`、
  `docs/development-log.md`、`.ai/sessions/`

## 明确禁止

- 不补 `fs`/`gs`，不做 `bits 32`，不动 `only64`/`b16`/`b64` 的既有语义。
- 不给 `GPR`/`VEX`/`EVEX`/`SSE`/`X87` 正则放 `N64`。
- 不改 `bits 16` 的字节；不为七条加 64 位的「替代写法」。
- 不手改 `src/lang_insn_tables.h`。
- 不提交、不推送（未获授权）。

## 测试计划（先于实现填写）

- 负例（`bits 64`，逐条断言文案）：`push es`/`pop es`/`push cs`/
  `push ss`/`pop ss`/`push ds`/`pop ds` →
  `instruction 'push'|'pop' is not available in 64-bit mode`。
- 正例（`bits 16`）：同上七条 → `06`/`07`/`0E`/`16`/`17`/`1E`/`1F`。
- 边界：`bits 16` 的 `push es` 与 `bits 64` 的 `push rax` 均不受影响；
  `bits 64` 的 `push fs` 仍报 `undefined symbol 'fs'`（锁住「这不是本卡
  的缺口」）。
- `check_insn_tables.py`：`FIXED.N64.06` 合法、`GPR.N64.…` 非法。
- 红阶段预期：7 条负例全红（改动前编出 `06`/`07`/…）。

## 验收

- [x] 红阶段：7 条负例在改动前失败，原因与预期一致
- [x] 绿阶段：`test_lang_asm` 全绿（含 7 正 7 负 2 边界）
- [x] `check_insn_tables.py` 通过，header 一致；非法样例 `GPR.n64.…` 被拒
- [x] `bits 16` 字节零变化；既有 Golden 与 `nasm_diff_8086` 零变化
- [x] 完整 Debug 与 Release ctest 全通过
- [x] 四道文档门禁通过；受控文档一轮 `+0.1`
- [x] BUG-014 台账标「已修复」并回填提交号
- [x] 提交（`fix(lang-asm): TC-014/TC-015 ...`）——已提交

## 需要同步的文档

- `docs/design-insn-tables.md` §2（`FIXED` 语法：`[o16.|o32.|m64.|n64.]`）
  与 §5（实施记录）
- `docs/syntax-v0.1.md` §9.7（64 位模式不支持的写法清单加一行）
- `docs/guide-add-instruction.md`（`FIXED.*` 的前缀说明）
- `docs/03-requirements.md` / `07-traceability.md`（若需要新增 FR）
- `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`
- `.ai/bug-log.md`（BUG-014 状态）

## 实际改动 / 偏离项（完成后填写）

- **实际改动**
  - `tools/gen_insn_tables.py`：`ENC_FIXED_RE` 的前缀组
    `(o16|o32|m64)` → `(o16|o32|m64|n64)`；FIXED 分支加
    `n64 = 1 if m.group(1) == "n64" else 0`；「非 FIXED 清零」段改成
    `op16 = op32 = only64 = n64 = 0`；`Form.__init__` 加 `n64` 参数（放在
    参数表末尾）与字段；结构体模板加 `unsigned char n64;`（紧跟
    `only64`），初始化式加 `.n64 = %d`。
  - `tools/insns.dat`：七行加 `n64.` 前缀（`FIXED.n64.06`/`.07`/`.0E`/
    `.16`/`.17`/`.1E`/`.1F`），编码列重新补空格到同一列宽。
  - `src/lang_insn_tables.h`：`gen_insn_tables.py` 重生成（7 个形式
    `.n64 = 1`，1042 助记符 / 2209 形式不变）。
  - `src/lang_asm.c`：`emit_insn_form` 的 `kind == 2` 分支在 `only64`
    之后加镜像判定，报
    `instruction '%s' is not available in 64-bit mode`。
  - `tests/check_insn_tables.py`：正向样例 `vfoo es FIXED.n64.06 -`
    （断言 `.n64 = 1`），非法样例 `vfoo gpr32 GPR.n64.NONE:90/o -`。
  - `tests/unit/test_lang_asm.c`：新增「FIXED 的 n64 模式限定」小节
    —— 7 条 64 位负例（文案断言）、7 条 16 位正例（逐字节）、
    `push rax`/`pop rbx`/`push [rax]` 不受波及、`push fs`/`push gs`
    仍报 `undefined symbol`。
- **偏离项**
  1. **前缀是 `n64` 不是 `N64`**：`FIXED` 的前缀在数据文件里一律小写
     （`FIXED.o16.98`/`FIXED.m64.4898`），正则也只认小写；首版写成
     `FIXED.N64.06` 时生成器直接报 `unsupported encoding spec`。
  2. **`Form.__init__` 的新参数放在末尾、只按关键字传**：卡里写「加
     `n64: int = 0` 并落字段」，实际插在 `only64` 与 `b16` 之间会让位置
     参数整体错位，报 `TypeError: Form.__init__() got multiple values for
     argument 'n64'`。改成 `d16=d16, n64=n64` 后正常，也避免下次新增字段
     再踩同一个坑。
  3. **`design-insn-tables.md` §2 没有 `FIXED` 语法行**：卡里要求「§2 的
     `FIXED` 语法加 `n64`」，实际 §2 只有三层边界与九类规格的概述，
     `FIXED.o16/o32/m64` 只出现在 §4 的 G1 行与 §5 的历史记录里。因此
     改动落在 §5 新增的实施记录 + `guide-add-instruction.md` 第 48 条。
- **实测差异（有意，未改）**
  1. `push fs`/`push gs` 在 `bits 64` 仍报 `undefined symbol 'fs'`——
     `fs`/`gs` 未登记为 `regs.dat` 的段寄存器，属 16 位边角（ADR-0014 §3(E)）。
  2. `bits 32` 仍不可用，七条的 32 位放行留到 G4 补断言。
- **遗留**
  - `bits 32`（G4）落地后需补一条「`push es` 在 32 位放行」的断言；
    `n64` 的判据已是 `bits == 64`，届时不需要改实现。
