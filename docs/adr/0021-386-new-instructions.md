---
title: 80386 指令集补完（阶段二：386 新增指令）
adr_id: ADR-0021
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: true
---

# ADR-0021 80386 指令集补完（阶段二：386 新增指令）

- **状态**：Accepted（2026-11-18 用户「继续」指令后批准，TC-021 已按本
  ADR 落地；实施偏离见 §7）
- **日期**：2026-11-18
- **影响范围**：`tools/insns.dat`（`shld`/`shrd`、`lfs`/`lgs`/`lss`、
  `pushad`/`popad`/`pushfd`/`popfd`/`pushfw`/`popfw`/`insd`/`outsd`、
  `pusha`/`popa`/`pushf`/`popf` 四行修正）、`tools/gen_insn_tables.py`
  （`FIXED` 组合模式前缀）、`src/lang_insn_tables.h`（生成物）、
  `src/lang_asm.c`（`emit_gpr_form` 的 `cl` 尾操作数）、
  `tests/unit/test_lang_asm.c`、`docs/syntax-v0.1.md`、
  `docs/design-insn-tables.md`、`docs/development-{status,log}.md`
- **前置**：ADR-0020（S1 32 位操作数）已 Accepted 并落地

## 1. 背景与问题

ADR-0020 §1.1 把「80386 的全部指令」分成五段，S1 已完成。本段是
**S2：386 新增指令**，即 8086/80186/286 完全没有、由 386 引入的那批
助记符。它们与前缀机制无关，缺的纯粹是数据行与两处小的机制空白。

### 1.1 当前实测（`temp/build-v2`，2026-11-18，`bits 16` + `cpu 386`）

| 源码 | Tatum（现在） | NASM 3.02 |
| --- | --- | --- |
| `shld ax, bx, 4` | `unsupported instruction 'shld'` | `0F A4 D8 04` |
| `shld ax, bx, cl` | 同上 | `0F A5 D8` |
| `shld eax, ebx, 4` | 同上 | `66 0F A4 D8 04` |
| `shld eax, ebx, cl` | 同上 | `66 0F A5 D8` |
| `shld word [bx], ax, 4` | 同上 | `0F A4 07 04` |
| `shld dword [bx], eax, cl` | 同上 | `66 0F A5 07` |
| `shrd ax, bx, 4` / `shrd eax, ebx, cl` | 同上 | `0F AC D8 04` / `66 0F AD D8` |
| `pushad` / `popad` | 同上 | `66 60` / `66 61` |
| `pushfd` / `popfd` | 同上 | `66 9C` / `66 9D` |
| `lfs ax, [bx]` / `lfs eax, [bx]` | 同上 | `0F B4 07` / `66 0F B4 07` |
| `lgs ax, [bx]` / `lgs eax, [bx]` | 同上 | `0F B5 07` / `66 0F B5 07` |
| `lss ax, [bx]` / `lss eax, [bx]` | 同上 | `0F B2 07` / `66 0F B2 07` |
| `insd` / `outsd` | 同上 | `66 6D` / `66 6F` |
| `smsw eax` / `lmsw ax` | `66 0F 01 E0` / `0F 01 F0` ✅ | 同 |
| `pusha` / `pushf`（`bits 16`） | `60` / `9C` ✅ | 同 |

### 1.2 顺带查出的两个既有缺陷（同一批行，必须一起改）

改 `pushad`/`pushfd` 要动 `FIXED.o16`/`FIXED.o32` 那四行，实测期间发现
它们在 `bits 64` 下本来就错：

| `bits 64` 源码 | Tatum（现在） | NASM 3.02 |
| --- | --- | --- |
| `pusha` / `popa` | `66 60` / `66 61` | `error: instruction not supported in 64-bit mode` |
| `pushf` / `popf` | `66 9C` / `66 9D` | `9C` / `9D` |
| `pushfw` / `popfw` | `unsupported instruction` | `66 9C` / `66 9D` |

- `pusha`/`popa` 在 64 位模式根本不存在，Tatum 却发出 `66 60`（错码）。
- `pushf`/`popf` 在 64 位模式压的是 64 位 RFLAGS（`9C`），Tatum 当成
  16 位形式发了 `66`——**这是 `FIXED.o16` 在 `bits 64` 下的系统性误解**：
  `o16` 的含义是「本形式的操作数宽度是 16」，而 `pushf` 的宽度其实是
  **模式默认宽度**（16 位模式 16、32 位模式 32、64 位模式 64）。
  `cbw`/`cwd`（`98`/`99`）同样受影响，但它们在 `bits 64` 下的
  `66 98`/`66 99` **恰好与 NASM 一致**（NASM 把 `cbw` 定义成「16 位
  累加器」而非模式默认），故只有 `pushf`/`popf` 是错的。

### 1.3 为什么这一段值得单独做

- 规模小、收益直接：`shld`/`shrd` 与 `lfs`/`lgs`/`lss` 是 16 位保护模式
  代码里最常用的 386 特有指令，`pushad`/`popad` 是中断/过程序言的标准写法。
- 机制空白只有两处，且都在「形式的表达力」而非「编码计算」上：
  ①`FIXED` 无法表达「同时是 32 位操作数、又只属于非 64 位模式」；
  ②`/s` 形式无法把 `cl` 放在末尾（`shld` 的 `0F A5` 是「rm ← rm+reg 移位
  cl 位」，寄存器源在中间、`cl` 在末尾）。

## 2. 决定

### D1 `shld`/`shrd` 用既有的 `/s` 形式，补一条 `cl` 尾部规则

数据行（与 `bt`/`bts` 同一形状，`/s` 即「rm = 第一操作数、reg = 最后一个
非立即数操作数」）：

```
shld        gprmW,gprW,cl     GPR.0F:A5/s          i386
shld        gprmW,gprW,imm    GPR.0F:A4/s+ib       i386
shrd        gprmW,gprW,cl     GPR.0F:AD/s          i386
shrd        gprmW,gprW,imm    GPR.0F:AC/s+ib       i386
```

生成器早就算对了 `last`（`gen_insn_tables.py` 的 `/s` 校验里已有
`while last >= 0 and ops[last] in ("imm", "cl")`），但**发射端没有**：
`emit_gpr_form` 只跳过 `f->imm`，`cl` 会被当成 reg 字段取 `cl->code`（=1），
编出错误的 ModRM。修法是在 `emit_gpr_form` 里补同样的一句：

```c
    if (last >= 0 && f->ops[last] == INSN_OP_CL) { last--; }
```

**为什么改发射端而不是给 `shld` 造新形式**：`cl` 的「不进 ModRM、只是
寄存器源」语义与移位指令的 `D2/D3` 完全一样（那边靠 `/N` 把 reg 字段
写死，掩盖了这个空白）。补齐后 `/s` + `cl` 是通用能力，`rcl`/`rcr`
将来若要走 `/s` 也不用再动。

`gprmW`/`gprW` 让它自动覆盖 16/32/64 三种宽度：`shld rax, rbx, 4`
= `48 0F A4 D8 04`（REX.W 由 `build_rex` 给出），`0x66` 由
`want_size_prefix`（ADR-0020 D1）给出。

### D2 `FIXED` 支持组合模式前缀（`o32.n64`）

`pushad`/`popad`/`pushfd`/`popfd` 既要「32 位操作数」（`bits 16` 下发
`0x66`）又要「64 位模式不可编码」，而 `ENC_FIXED_RE` 的前缀组只允许
**一个**前缀。改为「零个或多个」：

```python
r"^FIXED\.((?:(?:o16|o32|m64|n64)\.)*)((?:[0-9A-Fa-f]{2}){1,4})"
r"(?:\.(rep|repc))?$"
```

解析改为在集合里查（`pfx = m.group(1).split(".")`）。`o16`/`o32`/`m64`/`n64`
彼此正交，组合语义无需新定义：`o32` 管 `0x66`、`n64` 管模式拒绝，
判定仍在原有两处（`o32` 在 `emit_fixed_form`，`n64` 在
`emit_insn_form` 入口，见 TC-014）。

**否决的替代方案**：给 `FIXED` 加一个 `m32`（「只在 32 位模式」）前缀
去和 `n64` 二选一——不成立，因为 `bits 16` 也要能编 `pushad`。

### D3 `pushf`/`popf` 改为模式默认宽度，新增 `pushfw`/`popfw`

`pushf`/`popf` 去掉 `o16`（`FIXED.9C`/`FIXED.9D`），语义变为「压本模式
默认宽度的标志」：`bits 16` → `9C`、`bits 32` → `9C`、`bits 64` → `9C`。
原本想要的 16 位形式由新增的 `pushfw`/`popfw`（`FIXED.o16.9C`）承担，
`pushfd`/`popfd`（`FIXED.o32.n64.9C`）承担 32 位形式。三者与 NASM
在 `bits 16`/`bits 32`/`bits 64` 三档逐一对齐（`pushfw` 在 64 位模式
= `66 9C`，NASM 同样接受）。

`pusha`/`popa` 加 `n64`（`FIXED.o16.n64.60`/`.61`）：16 位模式 `60`、
32 位模式 `66 60`、64 位模式拒绝。`pushad`/`popad` 同理
（`FIXED.o32.n64.60`/`.61`）。

**代价**：`pushf` 在 `bits 64` 的字节从 `66 9C` 变 `9C`——这是**修 bug**，
不是破坏兼容；受影响的旧断言为零（`test_lang_asm` 里没有 `bits 64` 的
`pushf` 断言，已核对）。

### D4 `lfs`/`lgs`/`lss` 两个宽度各一行，不限模式

```
lfs         gpr16,mfarld      GPR.0F:B4/r              i386
lfs         gpr32,mfarld      GPR.0F:B4/r              i386
lgs         gpr16,mfarld      GPR.0F:B5/r              i386
lgs         gpr32,mfarld      GPR.0F:B5/r              i386
lss         gpr16,mfarld      GPR.0F:B2/r              i386
lss         gpr32,mfarld      GPR.0F:B2/r              i386
```

- 复用 `les`/`lds` 已有的 `mfarld` 操作数类型（`far` 可省略、写了也算
  冗余修饰符，`F_FAR_OK` 见 ADR-0020 §7）。
- **不加 `B16`**：`0F B4/B5/B2` 在 64 位模式是合法指令（`lfs rax, [rbx]`
  = `48 0F B4 03`），与 `les`/`lds` 不同（后两者的 `C4`/`C5` 在 64 位
  模式是 VEX 前缀，必须 `B16`）。
- 宽度完全由寄存器操作数给出（`mfarld` 带 `F_NOSHARE`），`0x66`/REX.W
  照旧由 S1 的判据负责。
- **实施时改为每个助记符一行 `gprW,mfarld`**（`gprW` 带 `F_NO_BYTE`，
  本身就是 16/32/64 且排除 `al`），原因见 §7 第 1 条。

### D5 `insd`/`outsd` 只是 `FIXED.o32`

`6D`/`6F` 在 `bits 16` 下要 `66`、在 `bits 64` 下不要（`insd`/`outsd`
在 64 位模式仍是 32 位操作数）——正是 `o32` 的语义，**不加 `n64`**。
与既有的 `insw`/`outsw`（`FIXED.o16`）成对。

### D6 `smsw`/`lmsw`/`str`/`sldt` 的 32 位形式已可用，只补测试

实测 `smsw eax` = `66 0F 01 E0`、`lmsw ax` = `0F 01 F0`，与 NASM 一致
（S1 的 `allow_wide` + `want_size_prefix` 已覆盖）。本段**不改代码**，
只在 `test_lang_asm` 补断言把这个契约钉住。

## 3. 不做的事

1. **不加 `push imm32`**：仍卡在「立即数宽度择优」（ADR-0020 §7 已记），
   与 S2 无关。
2. **不做 `shld`/`shrd` 的 `bts` 式宽内存形式**：不需要——`gprmW` 已覆盖
   寄存器与内存两种目的操作数。
3. **不改 `cbw`/`cwd` 在 `bits 64` 的 `66`**：与 NASM 一致，不动。
4. **不做 `bits 32`**（S5/G4）：`pusha` 在 32 位模式的 `66 60` 无人验证，
   S5 落地时再一起看。
5. **不补 `386` 的其余边角**：`mov cr/dr/tr`（S3）、32 位地址（S4）不在
   本段。

## 4. 替代方案与否决

| 方案 | 否决理由 |
| --- | --- |
| `shld`/`shrd` 用专门的新 `kind`（像 `enter` 那样） | 运算数结构是标准「rm, reg, cl/imm」，`/s` 加一条 `cl` 规则即可；新 kind 要多写匹配 + 发射 + 门控三套代码，且 `enter` 之所以新 kind 是因为**两个立即数的宽度不同**，这里不存在 |
| 给 `cl` 造一个「隐式操作数」类型词 | 生成器的 `/s` 校验已经认 `cl`，缺的只是发射端一句跳过；造新词会让 `D2/D3` 的既有行也要跟着改 |
| `FIXED` 用 `m32`（只在 32 位模式）代替 `o32.n64` | `bits 16` 也要能编 `pushad`，`m32` 表达不了 |
| `pushf` 保持 `FIXED.o16`，另加 `pushfq` | 那 `bits 64` 的 `pushf` 仍是 `66 9C`（错），且 NASM 的 `pushf` 就是模式默认；让 `pushf` 正确、`pushfw`/`pushfd` 显式更符合「默认宽度」这条既有不变量 |
| `lfs`/`lgs`/`lss` 只做 `bits 16`（加 `B16`） | `0F B4` 在 64 位模式合法且 NASM 支持，人为限制反而制造新的「与 NASM 不一致」缺口 |
| `insd`/`outsd` 加 `n64` | 它们在 64 位模式**是**合法的，而 `o32` 恰好不发 `66`，加 `n64` 会错拒 |

## 5. 验证计划

1. **逐例对拍**（每例独立目录，规避 BUG-019 的「失败时残留前例字节」）：
   §1.1 与 §1.2 的**全部** 30 条写法 × `bits 16`/`bits 32`/`bits 64`
   三档与 NASM 3.02 逐字节核对（`bits 32` 只有 NASM 侧有值，用于确认
   `pushad`/`pushfd`/`pusha` 的多档语义没写反）。
2. **单测**：`test_lang_asm` 新增正例（`shld`/`shrd` 四形式 × 三宽度、
   `lfs`/`lgs`/`lss` × 两宽度、`pushad`/`popad`/`pushfd`/`popfd`/
   `pushfw`/`popfw`/`insd`/`outsd`、`smsw`/`lmsw` 32 位）、负例
   （`bits 64` 的 `pusha`/`popa`/`pushad`/`popad`/`pushfd`/`popfd`；
   `cpu 8086` 的 `shld`/`lfs`；`shld` 缺第三操作数）、不变式
   （`pushf` 在 `bits 16`/`bits 64` 都是 `9C`）。
3. **回归**：`nasm_diff_8086`（303 例）与 `iced_check_8086`（276 例）
   必须零变化——S2 的指令全部要 `cpu 386`，进不了固定 `cpu 8086` 的矩阵。
4. **完整 ctest**：Debug 与 Release 各 232 用例全通过。
5. **四道文档门禁** + `doc_version --bump`。

## 6. 落地顺序

1. `gen_insn_tables.py`：`ENC_FIXED_RE` 多前缀 + 文档注释；
   `src/lang_asm.c`：`emit_gpr_form` 跳过 `cl`。
2. `insns.dat`：`shld`/`shrd` 四行（插在 `bt` 族之后）、`lfs`/`lgs`/`lss`
   六行（插在 `les`/`lds` 之后）、`pushad` 族八行（替换 `pusha`/`pushf`
   四行）、`insd`/`outsd` 两行（`insw`/`outsw` 之后）。
3. 重生成 `src/lang_insn_tables.h`，跑 `check_insn_tables.py`。
4. 补单测 → 逐例对拍 → 四面验证 → 文档同步 → 提交。

## 7. 实施偏离与新增（2026-11-18，TC-021）

| # | 项 | ADR 原计划 | 实际做法 | 原因 |
| --- | --- | --- | --- | --- |
| 1 | `lfs`/`lgs`/`lss` 的形式数 | D4 写「两个宽度各一行」（6 行） | 每个助记符**一行** `gprW,mfarld`（3 行） | `gprW` 带 `F_NO_BYTE`，本身就把 16/32/64 全覆盖且排除 `al`。先按 6 行写完实测 `lfs rax, [rbx]` 报「must be a 16-bit general register」（缺 64 位那一段），改用 `gprW` 后一行即够：形式数 2255 → **2252** |
| 2 | `bits 64` 的负例怎么写 | 计划「`bits 64` + `cpu 386`」 | 去掉 `cpu 386` | `bits 64` 与 `cpu 386` 本身冲突，会先报「386 不能执行 64 位代码」，盖住 `n64` 那条判定 |
| 3 | `TC-020` 引入的告警 | 未列 | `emit_insn_form` 的 `far` 循环改 `i < (unsigned)ol->n` | 编译告警 C4018（有符号/无符号比较），是上一卡留下的 |
| 4 | `bits 64` 的 6 条拒绝文案 | 未约定 | 保留 `instruction 'pusha' is not available in 64-bit mode` | NASM 分别是 `not supported in 64-bit mode`（`pusha`/`pushad` 族）与 `not valid with 32-bit operand size`（`pushfd`/`popfd`）。两侧都拒、不该发字节，文案沿用项目既有的 `n64` 口径（TC-014 冻结） |
| 5 | `check_insn_tables` 用例 | 未列 | 新增 1 条合法（`o32.n64` 同时落盘）与 1 条非法（`o32.m32` 拼错） | 组合前缀是新的表达力，需要门禁钉住 |
