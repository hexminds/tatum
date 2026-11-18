---
title: FIXED 规格补「非 64 位」模式限定，收口段寄存器 push/pop 的静默放行
adr_id: ADR-0014
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-18
source_of_truth: true
---

# ADR-0014 FIXED 规格补「非 64 位」模式限定

- **状态**：Accepted（2026-11-18 用户批准；同日按卡 TC-014 实施完成）
- **日期**：2026-11-18
- **影响范围**：`tools/gen_insn_tables.py`（`ENC_FIXED_RE` 与字段发射）、
  `tools/insns.dat`（7 行）、`src/lang_insn_tables.h`（生成物）、
  `src/lang_asm.c`（模式限定判定）、`tests/unit/test_lang_asm.c`、
  `docs/design-insn-tables.md`、`docs/syntax-v0.1.md` §9.7、
  `docs/guide-add-instruction.md`
- **相关**：BUG-014、ADR-0001（数据驱动，INV-03）、ADR-0010（能力门控先例）

## 1. 背景与问题

`bits 64` 下 `push es`/`pop es`/`push cs`/`push ss`/`pop ss`/`push ds`/
`pop ds` 七条**全部编出单字节**（`06`/`07`/`0E`/`16`/`17`/`1E`/`1F`），
而 NASM 3.02 对七条全部报 `instruction not supported in 64-bit mode`。
64 位模式只剩 `push fs`/`push gs`（`0F A0`/`0F A8`）与对应 `pop` 合法，
而 `fs`/`gs` 在 tatum 尚未登记为寄存器（属 16 位边角，另一张卡）。

根因在数据层的表达能力：`FIXED` 规格的编码串只认三个前缀
（`ENC_FIXED_RE` 的 `o16`/`o32`/`m64`），其中 `m64` 表达的是
「**仅** 64 位模式」；而这七条要的恰好是**反方向**——「除 64 位以外都合法」。
`GPR` 规格有 `B16`/`B64` 两个模式限定字段，但：
`B16` 只放行 16 位，`bits 32` 落地（G4）后 `push es` 在 32 位也合法，
用 `B16` 等于写下一句将来必须改的谎言；`B64` 是「仅 64 位」，方向相反。

现状实测（`bits 64`，2026-11-18，`temp/build-v2`）：

| 源码 | tatum | NASM 3.02 |
| --- | --- | --- |
| `push es` / `pop es` | `06` / `07` | 报 `instruction not supported in 64-bit mode` |
| `push cs` | `0E` | 同上 |
| `push ss` / `pop ss` | `16` / `17` | 同上 |
| `push ds` / `pop ds` | `1E` / `1F` | 同上 |

## 2. 决策

**D1（新增 `n64`「非 64 位」限定，与 `B16`/`B64` 同族）**：`FIXED` 编码串
允许再加一个模式前缀 `n64.`，语义是「`bits != 64` 时可选」，即 16 位与
32 位都放行、64 位拒绝。判据用 `bits != 64` 而不是「列出 16/32」——
后者每加一档位宽就要改一次，前者是**结构性的**（64 位是唯一让这七条
非法的模式）。

数据里写小写 `n64.`（如 `FIXED.n64.06`），与既有的 `FIXED.o16`/
`FIXED.m64` 保持同一风格——`FIXED` 的前缀一律小写，`n64` 只是叙述里的
名字。

**D2（判定放在发射阶段，与 `only64` 相邻，不放在匹配阶段）**：`FIXED`
规格已有同类先例——`only64`（`CDQE`/`CQO`/`SWAPGS`）不是「多形式里选一个」，
而是「这一条在某模式下非法」，所以它在 `emit_insn_form` 里直接报
`instruction '%s' is only available in 64-bit mode`。`n64` 是它的镜像，
放在同一处报 `instruction '%s' is not available in 64-bit mode`。

为什么**不**跟 `b16`/`b64` 一起放进匹配阶段：那两者是「同一操作数签名的
两种形态里挑一个」（`push imm` 的 `iw` 与 `is`），必须按模式筛掉；而这里
没有竞争形式，若在匹配阶段跳过，操作数匹配会落到别的形式上失败，最终
诊断退化成 `operand 1 of 'push' must be …` 这种**误导性**文案。模式非法
是「这一条不能编」，不是「操作数不对」。

**D3（只改这 7 行，不加 64 位别名）**：`insns.dat` 七行改成
`FIXED.n64.06` 等；`push fs`/`pop fs`/`push gs`/`pop gs` 仍然缺，
但缺的原因是 `fs`/`gs` 不在 `regs.dat` 里，与本次无关，不在这张卡里补。

**D4（`n64` 先只给 `FIXED` 用）**：`B16`/`B64` 之所以要出现在 `GPR`
规格，是因为 `push imm` 的立即数长度随模式不同、必须拆行；目前没有
第二个规格需要「非 64 位」，所以 `GPR`/`VEX`/`EVEX` 的正则不放开
`n64`。将来需要时再放开，只改正则与文档，不改运行时。

## 3. 被否决的方案

| 方案 | 结论 | 理由 |
| --- | --- | --- |
| (A) 用现成的 `B16` 表达「非 64 位」 | 否决 | `bits 32` 落地后 `push es` 在 32 位合法，`B16` 会把合法写法拒掉；这是「将来必须改」的欠账 |
| (B) 在 `enc_fixed_form` 里硬编码字节表（`06`/`07`/…在 64 位报错） | 否决 | 违反 INV-03 / ADR-0001：指令是否可用必须由数据表表达；新指令还得改 C 代码 |
| (C) 把七行改成 `GPR.n64.06/f es` 之类的固定寄存器形式 | 否决 | 要为 `es`/`cs`/`ss`/`ds` 造类型词并让 `/f` 接受段寄存器，改动面比加一个前缀大；而 `FIXED` 本来就是这类「操作码内置、无 ModRM」形式的归属 |
| (D) 只报错、不门控（在匹配失败时统一说「不支持」） | 否决 | 数据层没表达，报错就得靠代码特判，等同于方案 (B) |
| (E) 顺手把 `fs`/`gs` 一起补上 | 否决 | 那要扩 `regs.dat` 的段寄存器集合与 `cpu` 门控（386 前缀），属另一类改动，按「一张卡一个模块」拆开 |
| (F) 判定放进匹配阶段（照 `b16`/`b64` 的做法跳过该形式） | 否决 | `b16`/`b64` 是「同一签名选哪一形态」，`n64` 是「这一条非法」；跳过会让诊断退化成「操作数类型不对」，见 D2 |

## 4. 影响面与兼容性

- `bits 64`：七条由「编出单字节」变为报错
  `instruction 'push' is not available in 64-bit mode`（文案以卡内实测为准）。
- `bits 16`：字节零变化（`FIXED.n64.06` 与 `FIXED.06` 在 16 位下等价）。
- `bits 32`：**当前不可用**（`bits 32` 报未实现），落地后七条天然放行；
  这条在 G4 的卡里补断言，本卡不写「已支持 32 位」。
- 生成物：`InsnForm` 新增一个 `unsigned char n64;` 字段，生成器与
  `src/lang_insn_tables.h` 同批再生；`check_insn_tables.py` 的合法/非法
  样例各补一条（`FIXED.n64.06` 合法、`GPR.n64.…` 非法）。
- 诊断面：无新文案（复用既有的「匹配失败」路径），但**受影响输入**
  从静默变成报错，属语言可见行为。

## 5. 验证口径

1. `test_lang_asm`：7 条负例（`bits 64`）+ 7 条正例（`bits 16`，字节
   `06`/`07`/`0E`/`16`/`17`/`1E`/`1F`），并锁住 `bits 64` 的 `push fs`/
   `push gs` 仍报 `undefined symbol`（不是本次的缺口）。
2. 对拍矩阵 `nasm_diff_8086`：用例全为 `bits 16`，应零变化（299 例、
   `mismatch` 0）；不新增 `bits 64` 用例——矩阵定位就是 8086 侧。
3. `check_insn_tables.py` 重生成后 header 一致；`gen_insn_tables.py`
   的 diff 只含新增字段与 7 行前缀。
4. `bits 64` 既有 Golden 与断言零变化（这七条此前没有 Golden 覆盖）。
5. 完整 Debug/Release ctest；四道文档门禁；受控文档一轮 `+0.1`。

## 6. 实施顺序

1. 生成器：`ENC_FIXED_RE` 加 `n64` 分支、`InsnForm` 加字段、发射该字段。
2. `insns.dat` 七行加 `n64.` 前缀 → 重生成 → `check_insn_tables.py`。
3. `lang_asm.c`：模式限定判定加一条。
4. 测试与文档；卡为 TC-014。
