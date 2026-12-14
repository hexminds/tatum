---
title: NASM `[absolute]` 绝对空间在 --syntax=nasm 下支持（常量式实现）
adr_id: ADR-0209
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: false
---

# ADR-0209 NASM `[absolute]` 绝对空间在 `--syntax=nasm` 下支持（常量式实现）

- **状态**：Accepted（2026-12-10 用户在「继续清理 NASM 方言缺口」
  中选定 `[absolute]` 为下一项）
- **日期**：2026-12-10
- **影响范围**：`src/lang_asm.c`（语句分派与发射拦截）、
  `src/lang_asm_directive.c`（新增 `asm_absolute`、
  `asm_section` 退出绝对空间、`asm_org` 在绝对空间内忽略）、
  `src/lang_asm_symbol.c`（`define_label`/`asm_labels`）、
  `src/lang_asm_data.c`（`asm_res`/`asm_align_ex`）、
  `src/lang_asm_eval.c`（`$`/`$$`）、`src/lang_asm_output.c`（初始化与两趟重置）、
  `src/diag_codes.def`（新增 `AS278`/`AS279`）、生成物 `docs/diagnostics.md`、
  `tests/unit/test_lang_asm.c`、`tests/compare_nasm/nasm_syntax_matrix.py`、
  `docs/adr/0074-nasm-syntax-mode.md` §4.2
- **相关**：ADR-0074（NASM 方言）、ADR-0208（方括号伪指令首批 7 个）、
  ADR-0085 D3（`equ` 常量）、TC-294（缺口登记）、TC-297（本卡）

## 1. 背景与问题

TC-294 把 `[bits]`/`[org]`/`[section]`/`[global]`/`[extern]`/`[cpu]`/`[default]`
七个映射型方括号伪指令转正后，`[absolute]` 仍以 `AS277` 拒收，
矩阵 `bracket-gap-absolute` 用 `gap:AS277` 锁定。
`[absolute]` 是 NASM 的绝对空间：在其中定义的名字是**绝对常量**，
`res*` 只推进偏移、不产出字节；数据与指令不能落在绝对空间。
它也是 NASM 标准宏 `struc` 的内部实现基础（`struc NAME` 展开为 `[absolute 0]`）。

NASM 3.02 实测（2026-12-10，`nasm -f bin`）：

| 写法 | NASM 行为 |
| --- | --- |
| `[absolute 0x100]` + `foo: resb 4` + `bar: resw 2` + `[section .text]` + `dd foo, bar` | `foo=0x100`、`bar=0x104`，字节 `00 01 00 00 04 01 00 00` |
| `[absolute 0]` + `resb 1` | 通过，0 字节 |
| `[absolute 0]` + `dd 1` / `nop` | `attempt to assemble code in [ABSOLUTE] space` |
| `[absolute]`（无基址） | `expression syntax error` |
| `[absolute NOPE]`（未定义名） | `symbol 'NOPE' not defined before use` |
| `[absolute 0]` + `[absolute 4]` + `x: resb 1` | 重新设定基址：`x=4`（不是累加） |
| `org 0x100` + `[absolute 0]` + `x: resb 1` | `x=0`：绝对基址不受 `org` 影响 |
| `[absolute 0]` + `org 0x300` + `x: resb 1` | 通过；`x=0`，`org` 在绝对空间内无效果 |
| `[absolute 0]` + `x: resb 1` + `align 8` | 需要填充时报 `attempt to assemble code ...` |
| `[absolute 0]` + `x: resb 1` + `alignb 8` + `y: resb 1` | 通过；`y=8`（`alignb` 按 `resb` 推进偏移） |
| `[absolute 0x100]` + `x: resb 4` + `y equ $` | `y=0x104`（`$` 是绝对位置） |
| `absolute 0`（不带方括号） | 与 `[absolute 0]` 等价 |
| `x resb 4`（绝对空间内无冒号标签） | 接受 |

## 2. 决策

### D1 只在 `--syntax=nasm` 下识别，方括号与裸写两种形式

`[absolute expr]` 加入 ADR-0208 的方括号白名单，
递归到新处理器 `asm_absolute()`；
同时 `asm_body` 在 nasm 方言下把裸写的 `absolute expr`
分派到同一处理器（NASM 两种写法等价）。默认 `tatum` 方言完全不变。

### D2 常量式绝对空间

`Asm` 增加 `abs_depth`、`abs_base`、
`abs_off` 三个字段。进入绝对空间时求值基址（必须是布局期可求值的常量，
允许已定义的 `equ` 常量与绝对标签），`abs_base = 值`、
`abs_off = 0`、`abs_depth = 1`；再次进入则整体重置，不嵌套累加。

绝对空间内：

- 标签（含无冒号标签与 `.local`）定义为 **`equ` 常量**，
  值为 `abs_base + abs_off`，不进入符号表、不产生重定位。
  这是对 ADR-0074 D8 中 `struc` 成员做法的复用：绝对偏移本来就只作为纯数值参与表达式。
- `res*` 只把 `abs_off` 推进 `count * width`，不碰当前节、不写填充字节。
- `alignb` 按 `resb` 口径推进 `abs_off`；
  `align` 在需要填充时报 `AS279`（与 NASM 一致），不需要填充时什么也不做。
- `$` 求值为 `abs_base + abs_off`，`$$` 求值为 `abs_base`。

### D3 绝对空间内禁止发射字节

数据伪指令（`db`/`dw`/`dd`/`dq`/`dt`/`ddq`/`do`/`dy`/`dz` 等，
含带操作数的宽数据写法）、`float`/`double`、`incbin`、
指令、独立 `o16`/`o32` 行（只有在它确实要发 `0x66` 时）
一律报 `AS279`。空数据声明（`db` 不带操作数）
与 `res*` 不受影响——它们不产生字节。`times` 通过递归分派自然继承同一判据。

### D4 退出与边界

- `section` 与 `[section]` 成功切换节后清除绝对空间状态（NASM 语义：
  进入具名节即离开绝对空间）。
- `org` 在绝对空间内被接受但无效果（NASM 实测），不触发 `AS142`。
- `[absolute]` 嵌在 `struc` 定义内报 `AS278`：
  tatum 的 `struc` 是独立的绝对偏移上下文，再切一层会让标签归属与 `endstruc` 的恢复语义错乱。
- 非 nasm 方言不识别，仍按原路径报 `AS165`/`AS121`。

### D5 诊断

新增两个错误码：

- `AS278`：`absolute 空间声明非法（缺少或非常量基址、嵌套在 struc 内）`。
  缺少基址、基址引用未定义/前向符号、
  在 `struc` 内进入都归此码；点名不可求值的符号。
- `AS279`：`absolute 空间内不能发射数据或指令`。
  数据/指令/`incbin`/ 需要填充的 `align`/会发前缀的独立 `o16`/`o32` 归此码。

两者都不复用 `AS277`：`AS277` 描述的是方括号书写形式本身非法，
修复动作与「绝对空间用法非法」不同（ADR-0056 D8）。

### D6 已知偏离：不进符号表

绝对标签按 `equ` 常量处理，不出现在 `-l` 符号区、
ELF/COFF/Mach-O 符号表与重定位表里。
`global`/`type` 指向绝对标签时会报既有的 `AS162`/`AS164`。
数值用法（表达式、数据初值、立即数）与 bin 产物逐字节相同；对象格式的 SHN_ABS 符号与重定位不承诺。
这与 `struc` 成员的既有偏离同口径，登记在 ADR-0074 §4.2。

### D7 两趟一致性

绝对空间状态在 `asm_init` 初始化；第二趟开始前与其它位置类状态一起重置。
绝对空间内的标签在两趟都重新定义（`asm_labels`
的定义条件加入 `abs_depth > 0`），
`res*`/`alignb` 在两趟都推进同一偏移，保证 `$` 与标签值不随趟次漂移。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 建真实的绝对段（伪节 + 对象符号） | 要改节模型、符号表与三个对象写入器（SHN_ABS / IMAGE_SYM_ABSOLUTE / N_ABS），改动面与验证量远超本次目标；数值用法并不需要符号 |
| 只实现 `res*`，其余（标签/`$`/`equ`）不做 | 绝对空间的主要用途就是定义偏移常量；没有标签等于没实现，`struc` 的实际展开也跑不通 |
| 绝对空间内的数据/指令静默丢弃 | 比拒收更危险：用户以为写了字节，产物里却没有（ADR-0074 §5 的 `diff:` 教训） |
| 只支持 bin 格式 | NASM 在对象格式也接受 `[absolute]`，数值语义与格式无关；按格式拒绝会凭空制造缺口 |
| 复用 `AS277` 报全部错误 | 「书写形式非法」与「空间用法非法」的修复动作不同，混码削弱诊断分辨力（ADR-0056 D8） |

## 4. 后果

**正面**

- NASM 源码里的 `[absolute]` 段可直接汇编，
  偏移常量与 bin 产物逐字节相同；标准宏 `struc` 的展开形式也有了语言层落点。
- 方括号缺口从 4 个收窄到 3 个（`[map]`/`[list]`/`[warning]`）。

**负面**

- 绝对标签不是对象符号；`global`/`type` 指向它们时仍报错（D6）。
- 新增两个诊断码，`docs/diagnostics.md`、覆盖率门禁与矩阵计数需同步。
- `[absolute]` 与 `struc` 不能嵌套，比 NASM 窄（D4）。

## 5. 复审触发条件

满足任一条件时重新评估本决策：

- 出现对象格式里需要绝对符号（`global` 一个 `[absolute]` 标签）
  的真实需求；
- 需要让 `[absolute]` 与 tatum 的 `struc` 嵌套；
- NASM 后续版本改变绝对空间的基址/`align`/`org` 语义。

## 6. 依据

- NASM 3.02 实测（2026-12-10）：见 §1 表格与 `nasm -f bin` 返回码；
  ELF64 下绝对标签是 `*ABS*` 符号，本仓按 D6 偏离。
- ADR-0208（方括号伪指令的识别与诊断边界）。
- ADR-0074 D8（`struc` 用 `equ` 常量模拟绝对偏移的既有做法）。
- ADR-0056 D8（诊断分辨力）。
