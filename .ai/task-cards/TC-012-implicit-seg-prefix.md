---
card_id: TC-012
title: 隐含内存访问指令的段前缀词（cs xlatb / cs movsb）
level: L2
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0013]
related_task: [G2 收口后续 / BIOS 移植]
related_inv: [INV-01]
---

# TC-012 隐含内存访问指令的段前缀词（`cs xlatb` / `cs movsb`）

## 目标

`bits 16` 下这几行从「报 `unsupported instruction 'cs'`」变为编出对应字节：

```asm
cs xlatb        → 2E D7
es xlatb        → 26 D7
ss lodsb        → 36 AC
cs movsb        → 2E A4
cs movsd        → 2E 66 A5      // 段前缀在 0x66 之前
```

以下写法仍然报错，但报错原因要**说清是哪一种**：

```asm
cs stosb              → error: 'ES' cannot be overridden（ES:[DI] 段固定）
cs add ax, bx         → error: 该指令没有隐含内存访问
cs mov ax, [bx]       → error: 有显式操作数时写 cs:[bx]
rep cs movsb          → error: 前缀不能叠加
bits 64 下的 cs xlatb → error: 段前缀只在 16 位模式可用
```

**跨行不生效**（沿用 `rep`/`lock` 的既有语义，刻意偏离 NASM）：
`cs` 单独一行再换行写 `xlatb` 报 `'cs' must be followed by an instruction`，
不把前缀留到下一行。`rep` 换行 `movsb` 今天就是这个行为（已实测），段前缀
走同一层自然一致；NASM 那边是 `2E D7`。这条要进 `syntax` §9.7 的偏离清单。

改完后 IBM 5150 BIOS 移植侧可以去掉 `mov al, cs:[bx]` 兜底，把
`XLAT CS:表` 直译成 `cs xlatb`，产物中那两处与原始 ROM 的 `2E D7` 逐字节
一致（长度差 31 → **33**，结构差异 8 段 → 6 段；兜底每处多 1 字节，
去掉后产物反而更短）。

## 依据

- 规范条款：`docs/syntax-v0.1.md` §9.6「16 位模式」段超越条、
  §9.7「本期限制」的偏离清单
- 设计章节：`docs/05-high-level-design.md` 前端分层（词法/语法/编码）
- ADR：**ADR-0013**（修正 ADR-0009 §2(1)，须为 Accepted）
- 缺陷：`.ai/bug-log.md` BUG-018（`cs: xlatb` 被当标签定义；本卡不修它，
  只消掉「合法写法无处表达」这半个问题）
- 上游计划项：`docs/plan/roadmap.md` G2 收口后续
- 外部依据：SDM Vol.2 `XLAT`（`AL ← DS:[(E)BX+AL]`）、SDM Vol.1
  §3.7.1.1（`stos`/`scas` 目的段固定 ES）、NASM 3.02 实测矩阵

## 变更级别与理由

**L2**：改变语言可见行为——`syntax-v0.1.md` 的规范性条款（段超越的
合法位置）扩展一类写法，同时新增一类诊断。按 `process/change-control.md`
§1，语言可见行为变化属 L2，必须有 Accepted 的 ADR（ADR-0013）。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `src/lang_asm.c`：`PrefixKind` 扩 4 个段值；`prefix_kind` 认段寄存器
     名；`prefix_name` 改穷举；`validate_prefix` 加段前缀分支；
     `prefix_byte` 加 4 个前缀字节；新增两个静态判定集合
     （`seg_overridable` / `seg_fixed_es`）。
   - `tests/unit/test_lang_asm.c`：1 组正例（六条）+ 5 条负例。
   - `tests/compare_nasm/nasm_diff.py`：`cs xlatb`/`es xlatb`/`cs movsb`/
     `cs movsd` 四条 `EXPECT=same`，`cs stosb` 一条 `nasm_err`… 见测试计划。
   - `docs/syntax-v0.1.md`、`docs/03-requirements.md`（FR-73）、
     `docs/07-traceability.md`、`docs/development-status.md`、
     `docs/development-log.md`、`docs/adr/README.md`（索引）、
     `.ai/bug-log.md`（BUG-018 追记）。

2. **取向**
   - **复用前缀层，不新建语法层**：`rep`/`lock` 已经建立了「语句首词 →
     前缀字节」的通路（`encode_insn` 的 `prefix_kind` → `put8(prefix_byte)`
     → 重定位与 rip-fix 偏移各 +1）。段前缀只是往这个枚举里加 4 个值，
     发射路径零改动，`2E` 自然落在 `0x66`/REX 之前（与 NASM 的
     `2E 66 A5` 一致）。
   - **合法性判据放在 `validate_prefix`**：那是一处集中校验点，已经拿到
     `Asm *a`（模式）、助记符与 `OperandList`。新增分支只做三件事：
     查模式、查操作数个数、查指令是否在可超越集合里。
   - **两个集合用静态字符串表**：「可超越」= `xlat`/`xlatb` + `lods*` +
     `movs*` + `cmps*`；「ES 固定」= `stos*` + `scas*`。不并进
     `StrInsnDef`——`xlat` 不在 `STR_INSNS` 里（它走 `insns.dat` 的
     `FIXED.D7`），并进去会把两种不同的编码路径绑在一起。
   - **不动数据层**：`tools/insns.dat`、`gen_insn_tables.py`、
     `lang_insn_tables.h` 零改动（`xlat`/`xlatb` 的 `FIXED.D7` 不变）。

3. **兼容性与影响面**
   - 既有字节零变化：段前缀词是**新接受的写法**，`es:[bx]` 那条路径
     （操作数级 `op->seg`）不碰。
   - 唯一的行为风险：`es`/`cs`/`ss`/`ds` 之前作语句首词会走
     `dispatch_insn` 报 `unsupported instruction`；现在会先被
     `prefix_kind` 认走。若某处把 `ds` 之类当**标签**用（`ds: db 0`），
     走的是标签分支（在 `encode_insn` 之前），不受影响——测试里补一条
     `ds: nop` 仍按标签处理的用例兜住。
   - 生成物不受影响（`git diff src/lang_insn_tables.h` 应为空）。
   - 公共 API / CLI 契约不变。

4. **被否决的方案与理由**（详见 ADR-0013 §3）
   - `xlatb cs:[bx]` 式方括号写法：给「不参与编码的内存操作数」开特例。
   - 只给 `xlat` 开口：同一机制留无理由的不一致。
   - 完全照 NASM（含 `cs stosb`）：接受语义无作用的字节。
   - 前缀组合 `rep cs movsb`：无需求，需前缀排序与组合矩阵。
   - 把 `cs:` 当段超越：与标签语法冲突，NASM 也拒绝。

5. **验证方式**
   - 单元：`test_lang_asm`（期望字节由 NASM 3.02 实测 + SDM 表 2-2 定；
     `cs movsd` 的 `2E 66 A5` 与 NASM 逐字节一致）。
   - 对拍：`nasm_diff.py`（`bits 16` + `cpu 8086`）；`cs stosb` 一条标
     `nasm_err`… 见下「测试计划」的逐条期望。
   - 端到端：IBM 5150 BIOS 重新翻译并跑 `verify_rom.py`，语义差异仍为 0，
     结构差异 8 → 6 段，长度差 31 → 33。

## 允许改动的文件（白名单）

- `src/lang_asm.c`
- `tests/unit/test_lang_asm.c`
- `tests/compare_nasm/nasm_diff.py`
- `docs/syntax-v0.1.md`
- `docs/03-requirements.md`
- `docs/07-traceability.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `docs/adr/README.md`
- `.ai/bug-log.md`
- `.ai/task-cards/TC-012-implicit-seg-prefix.md`

（移植侧改用 `cs xlatb` 属另一个模块，另开卡；本卡只负责编码器可通过
命令行编出 `2E D7`。）

## 明确禁止

- 不得改 `tools/insns.dat`、`tools/gen_insn_tables.py`、
  `src/lang_insn_tables.h`（本卡零数据层改动）。
- 不得支持前缀组合（`rep cs movsb`）或 `fs`/`gs`。
- 不得顺手改 BUG-018（`cs:` 标签名不校验）——那是另一张卡。
- 不得放宽 `cs stosb`（ADR-0013 §2(3) 明确拒绝）。
- 不得改 `tests/test-cases.cmake` 之外的测试登记方式；不得手改生成物。
- 通用禁止项引用 `AGENTS.md` §8。

## 测试计划（先于实现填写）

**新增正例（`tests/unit/test_lang_asm.c`，1 组 `asm_ok`）**

```
bits 16
cs xlatb        → 2E D7
es xlatb        → 26 D7
ss lodsb        → 36 AC
cs movsb        → 2E A4
cs movsd        → 2E 66 A5
ds cmpsb        → 3E A6
```

**新增负例（5 条 `asm_fail`，只校验报错，不校验文案）**

| 写法 | 期望诊断关键词 |
| --- | --- |
| `cs stosb` | `cannot be overridden` |
| `cs add ax, bx` | `no implicit memory access` / 无操作数要求 |
| `cs mov ax, [bx]` | 指向 `cs:[bx]` |
| `rep cs movsb` | 前缀不能叠加 |
| `bits 64` + `cs xlatb` | 只在 16 位模式 |
| `cs` 独占一行 + 换行 `xlatb` | `must be followed by an instruction`（不跨行） |

外加 1 条回归：`ds: nop` 仍按**标签定义**处理（不引入字节回归）。

**对拍（`tests/compare_nasm/nasm_diff.py`）**

| 写法 | EXPECT | 说明 |
| --- | --- | --- |
| `cs xlatb` | `same` | `2E D7` |
| `es xlatb` | `same` | `26 D7` |
| `cs movsb` | `same` | `2E A4` |
| `cs movsd` | `same` | `2E 66 A5` |
| `cs stosb` | `tatum_err` | tatum 拒、NASM 静默编 `2E AA`（ADR-0013 §2(3)） |

**红阶段命令与预期失败**

```
./temp/build-v2/tests/unit/Debug/test_lang_asm.exe
```
预期：新增正例那组失败，报 `unsupported instruction 'cs'`（或该组
1 条失败计数）；`nasm_diff` 的 4 条 `same` 全部报 `tatum_err`。

## 验收

- [x] 红阶段：先写测试并看到失败（记录命令 + 失败数）
- [x] 绿阶段：实现后相关测试全绿（记录命令 + 通过数）
- [x] 按 `AGENTS.md` §2.2「编码/指令表」行执行完整验证（Debug + Release
      ctest、`nasm_diff_8086`、`iced_check_8086`、`check_insn_tables.py`）
- [x] 生成物未变：`git diff src/lang_insn_tables.h` 为空
- [x] 受控文档已升版且本卡只做一轮 `+0.1`
- [ ] 提交信息含 type 前缀与编号锚点（待授权提交）
- [x] 无新增编译警告
- [x] BIOS 移植端到端：语义差异仍 0，结构差异 8 → 6 段（需下游卡）

## 需要同步的文档

- [x] `docs/syntax-v0.1.md` §9.6（段前缀词规则）+ §9.7（`cs stosb` 偏离）
- [x] `docs/03-requirements.md` FR-73
- [x] `docs/07-traceability.md` 对应行
- [x] `docs/development-status.md`（快照）
- [x] `docs/development-log.md`（编年条目）
- [x] `docs/adr/README.md` 索引加 ADR-0013
- [x] `.ai/bug-log.md` BUG-018 追记（能力缺口部分已由本卡消掉）

## 实际改动 / 偏离项（完成后填写）

**实际改动**

- `src/lang_asm.c`：`PrefixKind` 增 `PFX_ES/CS/SS/DS`；`prefix_kind` 用
  `reg_lookup` + `sreg` 认段寄存器（不另立名单）、按 `code` 0..3 映射枚举；
  `prefix_name` 改穷举；新增 `is_seg_prefix`/`seg_overridable`/`seg_fixed_es`；
  `validate_prefix` 加段前缀分支（模式门控 → ES 固定段 → 可超越集合）；
  `prefix_byte` 补 `26/2E/36/3E`。
- `tests/unit/test_lang_asm.c`：1 组正例（6 条，`2E D7 / 26 D7 / 36 AC /
  2E A4 / 2E 66 A5 / 3E A6`）、1 条标签同语句、10 条负例。
- `tests/compare_nasm/nasm_diff.py`：+7 例（6 条 `same` + `cs stosb` 登记
  `tatum_err`）。
- `tests/compare_nasm/iced_check.py`：源侧与解码侧的前缀剥离表加入段寄存器名。
- 文档：`syntax` §9.6/§9.7、`03-requirements` FR-73、`07-traceability`、
  `adr/README` 索引、`development-status`、`development-log`、`bug-log`
  BUG-018 追记；新建 ADR-0013（Accepted）。

**红 / 绿证据**

- 红：`1 of 6973 failed` 之后（新用例就位、实现未改）为
  `11 of 6994 checks failed`，全部落在新增负例与正例组上。
- 绿：`6996 checks passed`；`nasm_diff_8086` 299 例（`same` 249、
  `tatum_err` 8、`mismatch` 0）；`iced_check_8086` 278 例 0 mismatch；
  ctest Debug 231/231、Release 231/231；`check_insn_tables` 头文件一致；
  零新增告警。

**偏离项**

1. **测试计划的 `ds: nop` 回归改成 `l1: cs xlatb`**：原计划用 `ds: nop` 固化
   「`ds:` 仍当标签」这个现状，但那正是 BUG-018 的问题 (a)，固化成测试会在
   修 (a) 时被迫改测试。改为验证「标签在前缀词前不影响」，既不锁死缺陷，
   也覆盖了标签与前缀的共存。
2. **`cs add ax, bx` 的诊断细化**：方案里只写「报错」，实现发现操作数也全是
   寄存器时，若沿用「有显式操作数就写 `cs:[...]`」的文案会误导（该指令根本
   没有内存操作数）。改为按「是否含内存操作数」分流：含内存 → 指引
   `cs:[...]`；不含 → `no implicit memory access`。
3. **`nasm_diff` 里 `cs movsd` 换成 `cs movsw`**：本矩阵头是
   `bits 16` + `cpu 8086`，NASM 对 386 的 32 位串指令直接报
   `no instruction for this cpu level`，与段前缀无关；`2E 66 A5` 的字节顺序
   由单元测试覆盖（不跑 cpu 门控）。
4. **长度差的预测写反了**：方案与 ADR 原写「31 → 29」，实测是 **31 → 33**
   ——原兜底 `mov al,cs:[bx]`（3 字节）比 `2E D7` 多 1 字节，改成直译后产物
   更短。已订正卡、ADR-0013 §4、报告与 README。
5. **`iced_check.py` 不在原方案的文件清单里**，但它是必改项：源侧前缀剥离表
   缺段寄存器名时，`cs xlatb` 会被拿去和解码出的 `xlatb` 比助记符而误报。
