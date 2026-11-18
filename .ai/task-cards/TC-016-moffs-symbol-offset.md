---
card_id: TC-016
title: `moffs` 绝对地址接受符号偏移（修订 ADR-0012 D5）
level: L2
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0016]
related_task: [G3, G6]
related_inv: [INV-01, INV-06]
---

# TC-016 `moffs` 绝对地址接受符号偏移

> **状态说明**：本卡为 `Confirmed`（2026-11-18 用户批准）。改动让
> `bits 16` 下 `mov al, [sym]` 一类写法的产物**短 1 字节**，属
> `change-control.md` §1 的「编码器核心代码」+「产物字节变化」，按 L2 走。
> ADR-0016 已写好，卡与 ADR 一并确认后再动代码。

## 目标

`A0`–`A3` 的绝对地址形式不再排除符号偏移。可判定标准：

1. `bits 16` 下 `mov al, [sym]` / `mov ax, [sym]` / `mov [sym], al` /
   `mov [sym], ax` 四条产出 `A0`/`A1`/`A2`/`A3` + 16 位偏移，与 NASM 3.02
   逐字节一致；
2. `bits 64` 的同类写法字节零变化（仍走 `8A 04 25 <disp32>` + 重定位）；
3. 符号值超 16 位时报 `offset N out of range for the 16-bit absolute
   address form`，不再静默回退到 ModRM。

| 源码（`bits 16` + `org 0x100` + `msg: db 1`） | 改动前 | 改动后 |
| --- | --- | --- |
| `mov al, [msg]` | `8A 06 00 01`（4B） | `A0 00 01`（3B） |
| `mov ax, [msg]` | `8B 06 00 01`（4B） | `A1 00 01`（3B） |
| `mov [msg], al` | `88 06 00 01`（4B） | `A2 00 01`（3B） |
| `mov [msg], ax` | `89 06 00 01`（4B） | `A3 00 01`（3B） |
| `mov al, es:[msg]` | `26 8A 06 00 01`（5B） | `26 A0 00 01`（4B） |

## 依据

- ADR-0016（本卡的设计依据）；ADR-0012 D5 是被修订的原决策。
- 实测（2026-11-18，`temp/build-v2`，`bits 16`）：tatum 与 NASM 3.02 的
  四条产物差异均为 1 字节，见 `docs/development-log.md` 同日条目。
- `bits 16` 强制 `-f bin`：bin 无重定位段，符号在第二趟即有确定值，
  D5 当初「需要新增 16 位重定位类型」的前提不成立。
- `MOFFS` 只有 `MOFFS.B16.A0`–`A3` 四条数据行，行级 `b16` 让它们在
  `bits != 16` 时不参与匹配，模式隔离无需新写判据。

## 变更级别与理由

**L2**。判据：`change-control.md` §1「编码器核心代码」与「语言可见的
产物变化」（同一源码的字节数改变，且 Golden 与对拍矩阵的期望需要核）。
不影响语法、不新增诊断类型（沿用既有越界文案）。

## 设计方案（编码前必填）

1. **`match_moffs_desc()`**：删掉 `op->disp_has_symbol` 这一个排除条件。
   其余（`op->kind != OP_MEM`、`base`/`index`/`vsib`/`rip_rel` 非空、
   `!op->disp`）保持。注释改为「符号偏移在第二趟求值，宽度恒为 16 位，
   两趟长度一致；模式边界由数据行的 `B16` 承担」。
2. **`emit_moffs_form()`**：不改逻辑。`eval_maybe_symbol()` 在 `pass == 1`
   且含符号时返回 0，长度即为 3；`pass == 2` 走 `asm_eval` 求真值，
   越界报既有文案。只把文件头注释从「只接受常量偏移」改成两趟口径。
3. **不新增重定位路径**：16 位模式不允许 ELF 输出（`bits 16 requires
   flat binary output`），`LANG_FMT_ELF64` 分支零改动。

**已知风险**：`[sym]` 在第二趟若解析到未定义符号，报的是
`undefined symbol`（与 ModRM 路径一致，无新行为）。

## 允许改动的文件（白名单）

- `src/lang_asm.c`（`match_moffs_desc` 一处条件 + 两处注释）
- `tests/unit/test_lang_asm.c`
- `tests/compare_nasm/nasm_diff.py`（如需补样例）
- `docs/syntax-v0.1.md` §9.6（`moffs` 条目）
- 文档收尾：`docs/development-status.md`、`docs/development-log.md`、
  `docs/design-insn-tables.md` §5、`.ai/bug-log.md`（如涉及）、
  `docs/adr/README.md`（状态）、受控文档版本号

## 明确禁止

- 不改 `tools/insns.dat`、`tools/gen_insn_tables.py`、`src/lang_insn_tables.h`。
- 不动 `bits 64` 的 moffs 缺口（64 位本就无 `MOFFS` 行，属另一件事）。
- 不为 16 位偏移新增 ELF 重定位类型（ADR-0016 否决方案 B）。
- 不改分支松弛、段前缀发射顺序与 `mem_analyze`。

## 测试计划（先于实现填写）

- 正例（逐字节）：`bits 16` + `org 0x100` + `msg: db 1`，四条写法断言
  `A0 00 01` / `A1 00 01` / `A2 00 01` / `A3 00 01`；
  `mov al, es:[msg]` → `26 A0 00 01`。
- 正例（无 org）：`msg: db 1` 时偏移 0，产物 `A0 00 00`。
- 前向引用：`mov al, [later]` 后置 `later: db 1`，产物 `A0 06 00`
  （`later` 在偏移 6：`A0`+2 字节偏移 = 3，再 `nop`…按实际布局断言）。
- 负例：`bits 16` + `org 0xFFF0` 下 `mov al, [sym]`（`sym` 越过 `0xFFFF`）
  报 `out of range for the 16-bit absolute address form`；
  `mov al, [undefined_sym]` 报 `undefined symbol`。
- 回归：`bits 64` 的 `mov al, [sym]` 与 `mov al, [0x1234]` 字节零变化。
- 红阶段预期：正例四条在改动前得到 4 字节 ModRM 形式（字节断言失败）。

## 验收

- [x] 红阶段：四条正例在改动前失败，原因与预期一致
- [x] 绿阶段：`test_lang_asm` 全绿
- [x] 与 NASM 3.02 逐字节一致（四条 + 段超越组合）
- [x] `bits 64` 字节零变化；既有 Golden 全绿
- [x] `nasm_diff_8086` 全绿，`len` 保持 0；`iced_check_8086` 不新增 mismatch
- [x] 完整 Debug 与 Release ctest 全通过
- [x] 四道文档门禁通过；受控文档一轮 `+0.1`
- [x] ADR-0016 转 `Accepted`，索引行同步
- [x] 提交（`perf(lang-asm): TC-016 ...`）——已并入 `43f5fea`

## 需要同步的文档

- `docs/syntax-v0.1.md` §9.6（`moffs`：去掉「含符号回退」的说法，写明
  符号偏移在第二趟求值、超 16 位报错）
- `docs/design-insn-tables.md` §5（新增实施记录，说明 D5 的修订理由：
  16 位强制 bin，无需重定位）
- `docs/adr/0012-8086-completeness.md` §2 D5（标注「已由 ADR-0016 修订」）
- `docs/plan/roadmap.md` §8（G3 行的 `len` 数字如变化需同步）
- `docs/development-status.md`、`docs/development-log.md`

## 实际改动 / 偏离项（完成后填写）

- **实际改动**
  - `src/lang_asm.c`
    - `match_moffs_desc()`：删掉 `op->disp_has_symbol` 这一个排除条件；
      其余判定（`OP_MEM`、无 base/index/vsib/rip_rel、有 disp）不变。
      注释改为「符号偏移第一趟取 0 定长、第二趟求真值；模式边界由
      数据行的 `B16` 承担」。
    - `emit_moffs_form()`：逻辑零改动（本来就走 `eval_maybe_symbol`），
      只把文件头注释从「只接受常量偏移」改为两趟口径。
  - `tests/unit/test_lang_asm.c`：新增 12 条断言（四条写法 + 段超越 +
    前向引用 + 无 org + 表达式偏移 + `cpu 8086` + 两条负例 + `bits 64`
    零变化）；并把既有断言 `mov al, [msg]\nmsg: db 1` 的期望从
    `8A 06 04 00 01`（旧行为）改为 `A0 03 00 01`。
  - `tests/compare_nasm/nasm_diff.py`：新增 4 条含符号定义的 mov 用例。
  - `tests/compare_nasm/iced_check.py`：新增 `DATA_DIRECTIVE_RE`，含
    `db`/`dw`/`res*` 的用例跳过「单条指令回读」核对（产物里的数据字节
    会被解码成指令，判据不适用；字节一致性由 nasm_diff 覆盖）。
- **偏离项**
  1. **没有改 `docs/syntax-v0.1.md` §9.6 之外的地方**：卡里只列了 §9.6，
     实际同时改了 §9.7（把「`moffs` 的符号重定位」从缺口清单里删掉）
     与 ADR-0012 §2 D5 的修订标注、§4 的「已知不覆盖」。
  2. **`iced_check.py` 的跳过口径变了**：`one()` 对含数据定义的写法直接
     返回 skip，统计里的「N 例跳过」不再全是「tatum 报错」。卡里没写这
     一条，是实现时才发现的——`CASES` 被两个脚本共用，多行用例必然带
     数据定义。
  3. **既有断言锁住旧行为**：`test_lang_asm.c` 里有一条 2026-11-18 早先
     写的 `/* 符号位移不匹配 moffs（16 位偏移重定位未实现，ADR-0012 D5）*/`
     断言，期望 `8A 06 04 00 01`。改编码选择的卡必须先把这类断言找出来，
     否则绿阶段会红在「旧期望」上。
- **实测差异（有意，未改）**
  1. 符号值超 `0xFFFF` 时由「静默回退 ModRM」变为报错
     （`offset N out of range for the 16-bit absolute address form`）。
     ADR-0016 D3 已写明这个取舍。
  2. `mov al, [sym]` 在 `bits 64` 仍是 `8A 04 25 <disp32>` + 重定位
     （`MOFFS` 没有 64 位行），字节零变化。
- **遗留**
  - 64 位模式的 `A0`–`A3`（`moffs64`）未实现，属另一件事；届时若要支持
    符号偏移，需要真的重定位（ADR-0016 只处理 16 位）。
