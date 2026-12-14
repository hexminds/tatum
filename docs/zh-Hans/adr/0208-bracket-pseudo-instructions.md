---
title: NASM 方括号伪指令（映射型 7 个）在 --syntax=nasm 下支持
adr_id: ADR-0208
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: false
---

# ADR-0208 NASM 方括号伪指令（映射型 7 个）在 `--syntax=nasm` 下支持

- **状态**：Accepted（2026-12-10 用户选择「实现方括号伪指令」，
  并选定首批「7 个映射型」）
- **日期**：2026-12-10
- **影响范围**：`src/lang_asm.c`（语句分派）、`src/diag_codes.def`（新增 `AS277`）、
  `docs/diagnostics.md`（生成物）、`tests/unit/test_lang_asm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`、
  `tests/test-cases.cmake`、`docs/adr/0074-nasm-syntax-mode.md` §4.2
- **相关**：ADR-0074（NASM 方言）、ADR-0083（`default rel|abs`）、
  ADR-0168（`org` 的位置约束）、TC-293（缺口登记）、TC-294（本卡）

## 1. 背景与问题

NASM 的旧式伪指令可以写成 `[bits 64]`、`[section .text]`、
`[default rel]` 等方括号形式，语义与不带方括号的写法相同。
tatum 在 `--syntax=nasm` 下把语句首的 `[` 当作非法语句，报：

```
error[AS165]: expected label, directive or instruction, got '['
```

TC-293 已把这一族逐条登记到 ADR-0074 §4.2，
并用矩阵 `bracket-bits`/`bracket-org`/`bracket-section`/`bracket-default`
的 `gap:AS165` 标签锁住。
现在要把其中能直接映射到既有伪指令处理器的 7 个转正，同时保留不能映射的 4 个为登记缺口。

NASM 3.02 实测（2026-12-10）确认了三条边界：

| 写法 | NASM 行为 |
| --- | --- |
| `[bits 64]` / `[org 0x100]` / `[section .text]` / `[global f]` / `[extern puts]` / `[cpu 8086]` / `[default rel]` | 接受，与不带方括号等价 |
| `[bits 64] db 1` | 拒绝：`garbage found on line after directive` |
| `[bits 64` | 拒绝：`invalid directive line` |
| `[db 1]` | 拒绝：`unrecognized directive [db]` |
| `foo: [bits 64]` | 拒绝：`instruction expected, found '['` |
| `[absolute 0]` + `dd 1` | 接受（数据落绝对空间） |
| `[map all x.map]` / `[list -]` / `[warning +all]` | 接受（不影响目标字节） |
| `[error "x"]` | 按用户意图报错（`rc=1`），不是「接受的伪指令」 |

## 2. 决策

### D1 只在 `--syntax=nasm` 下识别，首批 7 个

语句首（标签之后、指令之前）出现 `[` 时，按方括号伪指令处理；
内层伪指令名必须是以下 7 个之一（大小写不敏感），并递归交给既有处理器：

`bits`、`org`、`section`、`global`、`extern`、`cpu`、`default`。

默认 `tatum` 方言完全不变，`[bits 64]` 仍报 `AS165`。

### D2 语法边界与 NASM 对齐

- 必须有配对的 `]`。语句分组层（`lang_parser.c` 的 `parse_raw`）
  已经把 `[` 纳入分组深度，缺失 `]` 在到达汇编层之前就报 `PA011`
  `unterminated '{' in statement`；本层不重复造码。
- `]` 之后不得再有记号；
  有则报 `AS277`（对应 NASM 的 `directive-garbage-eol`）。
- 空括号 `[]` 报 `AS277`。
- 方括号伪指令不能带标签前缀（NASM 同样拒绝），
  仍由既有标签/语句分派报错。
- 不做嵌套解析：以第一个 `]` 为结束符；
  伪指令参数里不引入新的括号语法。

### D3 诊断

新增 `AS277`：`方括号伪指令非法（缺少 ']'、']' 后有残留、空括号或未识别）`。
其中缺少 `]` 由语句分组层的 `PA011` 先行拦截，`AS277` 实际覆盖空括号、
`]` 后残留与未识别名字。支持列表内的伪指令沿用各处理器原有诊断（如 `AS140`「org 需要 flat binary」），
不改文案。未识别名字报 `AS277` 并点名，
不落到 `AS121 unsupported instruction`，避免把伪指令写成指令。

### D4 其余项继续登记为缺口

`[absolute]`（需要绝对段语义）、`[map]`/`[list]`/`[warning]`（需要映射文件/清单/警告开关）不在首批，继续在
ADR-0074 §4.2 与矩阵里以 `gap:AS277` 登记。
`[error]` 是 NASM 的用户错误触发伪指令，
本身就会让汇编失败，不列入「NASM 接受而 tatum 拒绝」的缺口。

### D5 验证

- 矩阵：7 个支持项转 `same`；4 个剩余项保持 `gap:AS277`；
  3 个非法写法（残留、未闭合、未识别）登记为 `nasm_err`。
- 单元测试：逐字节对照 NASM 3.02 的 7 组输入，
  外加 `AS277` 负例与 tatum 方言仍报 `AS165`。
- 完整 Debug/Release CTest 与文档门禁。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 在词法层直接丢弃语句首的 `[`/`]` | 词法层不知道语句边界，也无法区分 `[es:di]` 操作数与伪指令；会把宏展开文本与预处理输出一起改掉 |
| 一次实现全部 11 个 | `[absolute]` 要引入绝对段，`[map]`/`[list]`/`[warning]` 要新增输出与抑制设施；改动面与验证量远超本次目标 |
| 把方括号伪指令当无操作接受 | 会静默丢失 `bits`/`org`/`section` 的布局语义，比拒收更危险（ADR-0074 §5 的 `diff:` 教训） |
| 复用 `AS165` 报所有括号错误 | 缺失 `]`、残留记号、未识别名字是不同修复动作，混在一个码里会削弱诊断分辨力（ADR-0056 D8） |

## 4. 后果

**正面**

- 常见 NASM 源码里的 `[bits 64]` 一类写法可直接汇编，
  且与不带括号的写法逐字节相同。
- 缺口从「整族未实现」收窄到 4 个有明确理由的项，登记更准确。

**负面**

- 方括号形式不能带标签前缀（与 NASM 一致，但比不带括号的写法窄）。
- 新增一个诊断码，`docs/diagnostics.md` 与覆盖率门禁需要同步。
- `[absolute]` 与输出类伪指令仍不可用；使用它们的 NASM 源码继续失败。

## 5. 复审触发条件

满足任一条件时重新评估本决策：

- 出现使用 `[absolute]` 的真实源码需求，且绝对段语义有明确用例；
- 需要支持 `[map]`/`[list]`/`[warning]` 的产物级行为；
- NASM 后续版本改变方括号伪指令的语法边界（如允许嵌套或尾随语句）。

## 6. 依据

- NASM 3.02 实测（2026-12-10）：见 §1 的表与 `nasm -f bin` 返回码。
- ADR-0074 §4.2 的方括号伪指令登记行（TC-293）。
- 既有伪指令处理器：`asm_bits`/`asm_org`/`asm_section`/
  `asm_global_extern`/`asm_cpu`/`asm_default`（`src/lang_asm_directive.c`、
  `src/lang_asm_symbol.c`）。
- 诊断分级规则：ADR-0056 D8。
