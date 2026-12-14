---
title: NASM `[list]` 清单开关在 --syntax=nasm 下支持
adr_id: ADR-0210
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: false
---

# ADR-0210 NASM `[list]` 清单开关在 `--syntax=nasm` 下支持

- **状态**：Accepted（2026-12-10 用户在剩余方括号缺口中选定 `[list]`）
- **日期**：2026-12-10
- **影响范围**：`src/lang_asm.c`（方括号白名单与清单记录）、
  `src/lang_asm_internal.h`（`Asm.list_on`、`LstRec.listed`）、
  `src/lang_asm_output.c`（初始化与渲染跳过）、`src/lang_asm_directive.c`（`asm_list`）、
  `src/diag_codes.def`（新增 `AS280`）、生成物 `docs/diagnostics.md`、
  `tests/unit/test_lang_asm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`、
  `tests/test-cases.cmake`、`docs/adr/0074-nasm-syntax-mode.md` §4.2
- **相关**：ADR-0074（NASM 方言）、ADR-0208（方括号伪指令）、
  ADR-0209（`[absolute]`）、ADR-0063/0064/0106（清单）、TC-298（本卡）

## 1. 背景与问题

TC-294/TC-297 之后，`[map]`/`[list]`/`[warning]` 仍以 `AS277` 拒收，
矩阵用 `bracket-gap-list` 等 `gap` 标签锁定。
`[list]` 控制后续源码行是否进入 `-l` 清单，不改变目标字节；
tatum 已有清单设施（`LstRec`、`render_listing`）与 `--list`，是最小的一步。

NASM 3.02 实测（2026-12-10）：

| 写法 | NASM 行为 |
| --- | --- |
| `[list -]` + `db 1` | 通过；`db 1` 不出现在清单里 |
| `[list +]` + `db 1` | 通过；`db 1` 出现 |
| `[list -]` 之后 `[list +]` | `[list -]` 行仍列出，`[list +]` 行本身不列出，其后恢复 |
| `[list]` | `invalid parameter to [list] directive` |
| `[list foo]` | 同上（无 `-l` 时也报） |
| `[list +/-]` / `[list -x]` / `[list ++]` / `[list + -]` | 接受，只看参数首字符：`+` 开、`-` 关 |
| `[list x-]` | 拒绝（首字符不是 `+`/`-`） |
| `list -`（不带方括号） | **不是**伪指令：被当作标签 `list`，随后报 `instruction expected` |
| `[LIST -]` | 与 `[list -]` 等价（伪指令名大小写不敏感） |

## 2. 决策

### D1 只接受方括号形式，只在 `--syntax=nasm` 下

把 `list` 加入 ADR-0208 的方括号白名单。裸写 `list -` 不新增分派：
NASM 自己也不认，默认方言与 NASM 方言都沿用原有「标签 + 未知语句」路径。

### D2 参数判据：首个记号的首字符

内层切片至少有一个记号；取其首字符：`+` → 打开清单，`-` → 关闭清单，
其余 → `AS280`。后续字符与多余记号忽略，
与 NASM 实测一致（`+/-`、`-x`、`++`、`+ -` 均按首字符生效）。

### D3 可见性按语句开始时的状态

每条语句在开始执行前记录当前 `list_on` 到 `LstRec.listed`：

- `[list -]` 这一行仍列出（开始时清单是开的）；
- `[list +]` 这一行不列出（开始时清单是关的），其后的行恢复；
- 只影响 `render_listing` 是否输出该行；地址、
  字节、段标记的算法不变，符号区、交叉引用与统计仍覆盖整份文件。

### D4 与 `--list` 无关地校验

`[list]` 无论是否给了 `--list` 都执行参数校验并维护状态；
只有渲染时才看 `listed`。这与 NASM 一致，也避免「有 `-l` 才报错」的行为分叉。

### D5 两趟一致

`list_on` 在 `asm_init` 置真，第二趟开始前与其它位置类状态一起重置；
`LstRec.listed` 在两趟都按同样规则写入，渲染使用第二趟的记录。

### D6 诊断

新增 `AS280`：`[list] 参数非法（须以 '+' 或 '-' 开头）`。
缺参数与首字符非法都由它覆盖，
不复用 `AS277`（书写形式与参数语义的修复动作不同，ADR-0056 D8）。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 接受 `[list]` 但不改变清单输出 | 静默丢失用户意图，且无法与 NASM 对拍清单内容；比拒收更隐蔽 |
| 只接受精确的 `+`/`-`，拒绝 `+/-`、`-x` 等 | NASM 接受这些写法，会凭空制造新的 `gap` 条目 |
| 让 `[list -]` 连目标字节也跳过 | `[list -]` 只控制清单，不控制汇编；跳过字节会改变产物 |
| 复用 `AS277` 报参数错误 | 书写形式非法与参数非法是不同修复动作，混码削弱诊断分辨力（ADR-0056 D8） |

## 4. 后果

**正面**

- NASM 源码里的 `[list ±]` 可直接汇编，目标字节不变，清单行为对齐。
- 方括号缺口从 3 个收窄到 2 个（`[map]`/`[warning]`）。

**负面**

- 新增一个诊断码与一个清单记录字段，
  `docs/diagnostics.md`、矩阵计数与清单相关测试需要同步。
- 参数后缀被忽略（与 NASM 一致），但不如严格校验直观；文档需写明。

## 5. 复审触发条件

满足任一条件时重新评估本决策：

- 出现需要按参数后缀做区分的真实需求（如 NASM 后续版本改变 `+/-` 语义）；
- 需要让 `[list]` 影响符号区、交叉引用或统计；
- 需要支持裸写 `list`（目前 NASM 本身不支持）。

## 6. 依据

- NASM 3.02 实测（2026-12-10）：见 §1 表格。
- ADR-0208（方括号识别与 `AS277` 边界）、ADR-0209（白名单扩展先例）。
- 清单实现：`LstRec`、`asm_stmt`、`render_listing`（ADR-0063/0064/0106）。
- 诊断分级规则：ADR-0056 D8。
