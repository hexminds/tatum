---
card_id: TC-017
title: `fs`/`gs` 段寄存器与寄存器级 CPU 层级
level: L2
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0017]
related_task: [G1, G2, G6]
related_inv: [INV-01, INV-06]
---

# TC-017 `fs`/`gs` 段寄存器与寄存器级 CPU 层级

> **状态说明**：本卡为 `Confirmed`（2026-11-18 用户批准）。改动
> 扩大数据格式（`regs.dat` 新增 `cpu` 列、`InsnForm` 之外生成物变化）、
> 新增语言可见行为（16 位下多认 `fs`/`gs`）、并让 `fs:`/`gs:` 作标签名
> 由可用变为报错，属 `change-control.md` §1 的「语言可见行为」+
> 「生成物契约」，按 L2 走。ADR-0017 已写好，卡与 ADR 一并确认后再动代码。

## 目标

`fs`/`gs` 与 `es`/`cs`/`ss`/`ds` 地位相同（编码 4/5），并带「386 起
可用」的层级。可判定标准：

1. `bits 16` + `cpu 386`（及默认 cpu）下，`mov ax, fs` = `8C E0`、
   `mov fs, ax` = `8E E0`、`push fs` = `0F A0`、`pop fs` = `0F A1`、
   `push gs` = `0F A8`、`pop gs` = `0F A9`；`gs` 同理（`8C E8`/`8E E8`）。
2. 段超越与前缀词可用：`mov ax, fs:[bx]` = `64 8B 07`、
   `mov ax, gs:[bx]` = `65 8B 07`、`fs movsb` = `64 A4`、`gs movsb` = `65 A4`。
3. `cpu 8086`/`cpu 286` 下上述写法报
   `register 'fs' requires 80386 or later`；`cpu 386` 放行。
4. `bits 64` 下 `push fs`/`pop fs`/`push gs`/`pop gs` 可用（64 位模式
   仅存的两个段寄存器），`push es` 仍报 `not available in 64-bit mode`。
5. `fs:`/`gs:` 作顶层标签名报 `label name 'fs' is a register`；
   `base: nop` + `.fs: nop` + `jmp .fs` 仍 `90 90 EB FD`。

| 源码（`bits 16` + `cpu 386`） | 改动前 | 改动后 |
| --- | --- | --- |
| `mov ax, fs` | `undefined symbol 'fs'` | `8C E0` |
| `mov fs, ax` | `undefined symbol 'fs'` | `8E E0` |
| `push fs` | `undefined symbol 'fs'` | `0F A0` |
| `pop gs` | `undefined symbol 'gs'` | `0F A9` |
| `mov ax, fs:[bx]` | `expected expression` | `64 8B 07` |
| `fs movsb` | `unsupported instruction 'fs'` | `64 A4` |

## 依据

- ADR-0017（本卡的设计依据）；ADR-0014 修完 BUG-014 后，64 位侧只剩
  fs/gs 这一组仍报 `undefined symbol`。
- 实测（2026-11-18，`temp/build-v2`，`bits 16` + `cpu 386`）：上表六条
  全部失败，见 `docs/development-log.md` 同日条目。
- 现有 `emit_seg_prefix` 用 `0x26 + (code & 3) * 8` 算前缀，`code 4/5`
  会得到 `0x26`/`0x2E`（与 ES/CS 撞车）；`prefix_kind` 的
  `default → PFX_DS` 会把 fs/gs 当 DS。两处必须同时改，否则静默错码。
- `mov r16/m16, sreg`（`8C /s`）一行覆盖全部段寄存器，行级 feature
  无法只禁 fs/gs（ADR-0012 D2 的同类陷阱），必须做寄存器级门控。

## 变更级别与理由

**L2**。判据：`change-control.md` §1「语言可见行为」（新增写法可用、
`fs:`/`gs:` 标签名开始报错）+「生成物契约」（`regs.dat` 列格式与
`RegDef` 结构变化）。不改语法、不改既有字节。

## 设计方案（编码前必填）

1. **`tools/regs.dat`**：新增可选第 5 列 `cpu`（写 `cpus.dat` 的 isa key），
   加两行 `fs 2 4 s i386`、`gs 2 5 s i386`；文件头注释补列说明。
2. **`tools/gen_cpu_tables.py`**：解析第 5 列（`load_regs`），按 isa 顺序
   映射到 `CPU_FEAT_*`，`RegDef` 增 `CpuFeat cpu;` 字段并在初始化式输出；
   非法 isa key 报错（与 `insns.dat` 的 feature 校验同口径）。
3. **`src/lang_asm.c`**：
   - `PrefixKind` 加 `PFX_FS`、`PFX_GS`（**放在 `PFX_DS` 之后**，保持
     `is_seg_prefix` 的 `>= PFX_ES` 判据成立）。
   - `prefix_kind()`：`case 4 → PFX_FS`、`case 5 → PFX_GS`，删掉
     `default → PFX_DS` 的兜底。
   - `prefix_byte()`：加 `PFX_FS → 0x64`、`PFX_GS → 0x65`。
   - `emit_seg_prefix()`：把 `0x26 + (code & 3) * 8` 换成
     显式表 `{0x26, 0x2E, 0x36, 0x3E, 0x64, 0x65}`，按 `code` 索引
     （`code > 5` 走防御分支报错）。
   - 新增 `reg_cpu_allows(Asm *a, const RegDef *r, ...)`：`r->cpu` 为 0
     或 `cpu_has(a, r->cpu)` 时通过，否则报
     `register '%s' requires 80386 or later`。三处调用：
     `prefix_kind()` 命中之后（前缀词路径）、操作数解析的 `seg:` 绑定处、
     `enc_insn_db()` 入口遍历寄存器操作数。
4. **`tools/insns.dat`**：加四行
   `push fs FIXED.0FA0 i386`、`pop fs FIXED.0FA1 i386`、
   `push gs FIXED.0FA8 i386`、`pop gs FIXED.0FA9 i386`（**不加** `n64`，
   64 位模式合法），重生成 `lang_insn_tables.h`。
5. **标签名**：不动校验逻辑——`fs`/`gs` 进 `reg_lookup` 后由 ADR-0015 的
   `label_name_operand_word()` 自动拒绝。

**已知风险**：`fs`/`gs` 进入 `reg_lookup` 后，任何把 `fs`/`gs` 当符号名
使用的外部源码会开始报错（`undefined symbol` 或 `is a register`）。
仓内自查无实例（`tests/**/*.tasm`、`temp/bios8086`、`tests/compare_nasm`）。

## 允许改动的文件（白名单）

- `tools/regs.dat`、`tools/gen_cpu_tables.py`、`src/lang_cpu_tables.h`（生成）
- `tools/insns.dat`、`src/lang_insn_tables.h`（生成）
- `src/lang_asm.c`
- `tests/unit/test_lang_asm.c`、`tests/check_insn_tables.py`（如需样例）
- `docs/syntax-v0.1.md` §9.1/§9.7、`docs/design-insn-tables.md` §5
- 文档收尾：`docs/development-status.md`、`docs/development-log.md`、
  `.ai/bug-log.md`（BUG-014 / BUG-018 遗留）、`docs/adr/README.md`、
  受控文档版本号

## 明确禁止

- 不改分支松弛、`0F` 映射级门控、`moffs` 形式（TC-016 的范围）。
- 不给 `8C /s`、`8E /r` 行标 `i386` feature（会连 `es`/`cs` 一起禁）。
- 不顺手支持 `bits 32`（G4）。
- 不改 `fs`/`gs` 之外任何寄存器的 `cpu` 列（保持 `0`）。

## 测试计划（先于实现填写）

- 寄存器（`bits 16` + `cpu 386`，逐字节）：`mov ax, fs` = `8C E0`、
  `mov fs, ax` = `8E E0`、`mov ax, gs` = `8C E8`、`mov gs, ax` = `8E E8`、
  `mov word [bx], fs` = `8C 1F`、`mov fs, word [bx]` = `8E 1F`。
- 压栈（`bits 16` + `cpu 386` 与 `bits 64` 两组）：`push fs` = `0F A0`、
  `pop fs` = `0F A1`、`push gs` = `0F A8`、`pop gs` = `0F A9`。
- 段前缀（`bits 16` + `cpu 386`）：`mov ax, fs:[bx]` = `64 8B 07`、
  `mov ax, gs:[bx]` = `65 8B 07`、`fs movsb` = `64 A4`、
  `gs movsb` = `65 A4`、`mov al, fs:[0x1234]` = `64 A0 34 12`；
  `gs stosb` 必须报错（`stosb` 的目的固定是 `ES:[DI]`，不可超越）。
- 门控：`cpu 8086` 与 `cpu 286` 下六条写法全部报
  `register 'fs' requires 80386 or later`；`cpu 386` 放行；
  `bits 16` + 默认 cpu 放行。
- 标签名：`fs: nop` / `gs: nop` 报 `label name 'fs' is a register`；
  `.fs:` / `.gs:` 局部豁免仍成立。
- 回归：`bits 64` 既有 Golden 零变化；`nasm_diff_8086` 299 例与
  `iced_check_8086` 276 例零 mismatch；`check_insn_tables.py` 头文件一致
  （形式数 2209 → 2213）。

## 验收

- [x] 红阶段：六条写法在改动前全部失败，原因与预期一致
- [x] 绿阶段：`test_lang_asm` 全绿
- [x] 与 NASM 3.02 逐字节一致（寄存器/压栈/前缀三组）
- [x] `cpu 8086`/`cpu 286` 报 `requires 80386 or later`，`cpu 386` 放行
- [x] `fs:`/`gs:` 标签名报错，局部 `.fs:`/`.gs:` 仍可引用
- [x] `bits 64` 既有字节零变化；`nasm_diff_8086` 与 `iced_check_8086` 零 mismatch
- [x] `check_insn_tables.py` 通过（生成物与数据一致）
- [x] 完整 Debug 与 Release ctest 全通过
- [x] 四道文档门禁通过；受控文档一轮 `+0.1`
- [x] ADR-0017 转 `Accepted`，索引行同步
- [x] 提交（`feat(lang-asm): TC-017 ...`）——已并入 `43f5fea`

## 需要同步的文档

- `docs/syntax-v0.1.md` §9.1（标签拒绝集合加 `fs`/`gs`，注明破坏性）
- `docs/syntax-v0.1.md` §9.7（段寄存器全集 es/cs/ss/ds/fs/gs 与 cpu 层级）
- `docs/design-insn-tables.md` §5（实施记录：`regs.dat` 新列、前缀表两处
  坑、寄存器级门控的选型）
- `docs/guide-add-instruction.md`（若涉及 `FIXED.0FA0` 这类多字节固定编码
  的写法，补一句）
- `.ai/bug-log.md`（BUG-014 的「`fs`/`gs` 未登记」遗留 → 已解决；
  BUG-018 的「`fs:`/`gs:` 目前可用」例外 → 已收口）
- `docs/plan/roadmap.md` §8（G1/G2 行的段寄存器范围）
- `docs/development-status.md`、`docs/development-log.md`

## 实际改动 / 偏离项（完成后填写）

- **实际改动**
  - `tools/regs.dat`：文件头补第 5 列 `cpu` 的说明；段寄存器段加
    `fs 2 4 s i386`、`gs 2 5 s i386`。
  - `tools/gen_cpu_tables.py`
    - `load_regs()`：接受 3–5 字段，第 5 列解析为 `cpu`，校验必须是
      `cpus.dat` 的 isa key；`(fields + [""] * 5)[:5]`（写 `[""]` 只补
      一个元素，4 字段的行会解包失败）。
    - `REGS = load_regs()` 从 `load_dat()` **之前**移到之后（校验 isa key
      需要 `ISA` 已赋值）。
    - `RegDef` 增 `CpuFeat cpu;` 字段（注释：最低可用能力位，0 = 无要求），
      初始化式按 `feat_ident(cpu)` 输出。
  - `tools/insns.dat`：四条 `push/pop fs/gs` = `FIXED.0FA0/0FA1/0FA8/0FA9`
    + `i386`（**不加** `n64`，64 位模式合法）。
  - `tools/gen_insn_tables.py`：`TYPE_WORDS` 加 `fs`/`gs`（`K_SFIX`、
    reg_code 4/5）；`FIXED` 行的操作数白名单由 `ax/es/cs/ss/ds` 扩到含
    `fs`/`gs`（否则报 `unknown operand type 'fs'`）。
  - `src/lang_asm.c`
    - `PrefixKind` 加 `PFX_FS`/`PFX_GS`（放在 `PFX_DS` 之后，
      `is_seg_prefix` 的 `>= PFX_ES` 判据不变）。
    - `prefix_kind()`：`case 3/4/5` 穷举，删掉 `default → PFX_DS` 兜底。
    - `prefix_byte()`：加 `PFX_FS → 0x64`、`PFX_GS → 0x65`。
    - `emit_seg_prefix()`：`0x26 + (code & 3) * 8` 换成显式表
      `{0x26, 0x2E, 0x36, 0x3E, 0x64, 0x65}`（原算式对 4/5 会算成 ES/CS），
      `code > 5` 走防御分支。
    - 新增 `reg_cpu_allows()`（文案 `register '%s' requires 80386 or
      later`）与前置声明；三处调用：`dispatch_insn` 入口、
      `encode_insn` 的段前缀词分支、`parse_operands` 的 `seg:` 绑定处。
  - `src/lang_cpu_tables.h` / `src/lang_insn_tables.h`：重生成
    （186 寄存器、2213 形式、1042 助记符）。
  - `tests/unit/test_lang_asm.c`：新增「fs/gs 段寄存器与寄存器级 CPU 层级」
    小节（24 条断言）；把 TC-014 时写的「`push fs` 报 undefined symbol」
    两条旧断言改成 `0F A0`/`0F A8` 的正例。
  - `tests/check_insn_tables.py`：正向样例加 `vfoo fs FIXED.0FA0 i386`。
- **偏离项**
  1. **`regs.dat` 的第 5 列是 `i386` 而不是 `386`**：列里写的是
     `cpus.dat` 的 isa key（`[isa]` 段的第一列），不是型号别名。型号
     `386dx`/`80386` 走的是 `[cpu]` 段，两者不能混。
  2. **`REGS = load_regs()` 的位置调整**：卡里只写「生成器解析第 5 列」，
     实际必须把加载移到 `load_dat()` 之后（否则校验 isa key 时 `ISA`
     还不存在）。
  3. **`TYPE_WORDS` 与 `FIXED` 白名单也要改**：卡里只提了 `insns.dat`
     加四行，但生成器不认 `fs` 作操作数类型词，直接报
     `unknown operand type 'fs'`。这是「数据驱动的代价」：类型词表与
     `FIXED` 白名单各有一份手写清单。
  4. **ADR-0017 §5 的 `gs stosb` = `65 AA` 是错的**：`stosb` 的目的段
     固定是 `ES:[DI]`，不可超越（NASM 同样报错）。已改为 `gs movsb`
     = `65 A4`，并在验证口径里加一条「`gs stosb` 必须报错」。
  5. **`mov ax, fs` 在 `bits 64` 少发 `66`**：卡的目标 4 只承诺
     `push/pop fs/gs`，实测连带发现 `bits 64` 的 `mov r16, sreg` 整类
     都有问题（且 `mov eax, es` 会编成写段寄存器）。这不是本卡引入的，
     已记为 BUG-019，不在本卡修。
- **实测差异（有意，未改）**
  1. `cpu 8086` + `push fs` 报「register 'fs' requires 80386 or later」，
     而不是「0F 指令不存在于 8086」——寄存器级检查在 `dispatch_insn`
     入口，早于映射级门控。ADR-0017 D2 已写明这个优先级。
  2. `bits 64` + `mov ax, fs:[rax]` 仍报 `segment override is only
     available in 16-bit mode`（既有约束，与 fs/gs 无关）。
- **遗留**
  - **BUG-019**：`bits 64` 下 `mov ax, es`/`mov ax, fs` 少发 `66`，
    `mov eax, es` 编成 `8E C0`（写段寄存器）。候选修法：按位宽把
    `r16/m16` 拆成 `B16`/`B64` 两行。
