---
title: NASM 方括号内段超越 `[es:di]`
adr_id: ADR-0084
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: true
---

# ADR-0084 NASM 方括号内段超越 `[es:di]`

- **状态**：Accepted（2026-11-24；用户在 TC-119 收口后选择按 ADR-0074
  §4.2 的优先级先补 `[es:di]`）
- **日期**：2026-11-24（TC-120）
- **影响范围**：`src/lang_asm.c`（`parse_mem()` 与段超越校验的共用函数）、
  `tests/compare_nasm/nasm_syntax_matrix.py`、`tests/unit/test_lang_asm.c`
  与文档。
- **相关**：ADR-0074（NASM 方言与逐字节判据）、ADR-0009（段超越的三条
  刻意偏离）、ADR-0031 D5（长模式只认 fs/gs）、ADR-0054（取证层级）

## 1. 背景

`nasm_syntax_matrix` 的 `brackets-seg` 仍是 `gap:`：

```asm
bits 16
mov ax, [es:di]
```

NASM 3.02 产出 `26 8B 05`，与 `es:[di]` 同字节；Tatum 报 `AS029`
（`segment override must be written outside the brackets`）。ADR-0009 §3
把「只收方括号外」列为刻意偏离，但那是在 Tatum 默认方言下保护既有
语义；`--syntax=nasm` 的目标是接受 NASM 源，这条限制在该方言下没有
理由保留。

## 2. 实测事实

### 2.1 取证口径

- 参考实现：NASM version 3.02 compiled on Jun 28 2026；`nasm -f bin`
  逐字节读回（临时脚本，不进门禁）。
- 与 ADR-0074 D4 一致：判据是逐字节相同，不是「Tatum 不报错」。

### 2.2 逐字节样本（`-f bin`）

| 源码片段 | NASM 3.02 输出 |
| --- | --- |
| `bits 16` + `mov ax, [es:di]` | `26 8B 05` |
| `bits 16` + `mov ax, [es:di+4]` | `26 8B 45 04` |
| `bits 16` + `mov ax, [cs:bx]` | `2E 8B 07` |
| `bits 32` + `mov eax, [fs:eax]` | `64 8B 00` |
| `bits 16` + `jmp far [es:bx+si+8]` | `26 FF 68 08` |
| `bits 16` + `les dx, [es:di+0x10]` | `26 C4 55 10` |
| `bits 64` + `mov rax, [es:rbx]` | `26 48 8B 03`（NASM 照发前缀） |
| `bits 64` + `mov rax, [fs:rbx]` | `64 48 8B 03` |
| `bits 16` + `mov ax, [bx+es:di]` | error `invalid segment override` |
| `bits 16` + `mov ax, [es:ds:di]` | error `conflicting segment overrides` |
| `bits 16` + `mov ax, ds:[es:bx]` | error `conflicting segment overrides` |
| `bits 16` + `mov ax, [di:es]` | error `invalid segment override` |

## 3. 决策

- **D1 作用面**：只在 `--syntax=nasm` 下接受方括号内的段超越；Tatum
  默认方言继续报 `AS029`，ADR-0009 §3 的刻意偏离对默认方言不变。
- **D2 语法位置**：只认方括号内**首位**的「段寄存器 + 冒号」，剥掉后
  继续按既有地址表达式解析。`[bx+es:di]`、`[di:es]` 这类错位写法仍
  拒收（前者落到既有 `AS029`，后者落到地址表达式错误），与 NASM 的
  `invalid segment override` 同为拒绝。
- **D3 复用校验**：新增 `apply_seg_override()`，方括号外路径
  （`es:[bx]`）与括号内路径共用同一套检查——`reg_cpu_allows()` 的 cpu
  层级、64 位只认 `fs`/`gs` 的 `AS056`、重复段超越的 `AS228`。不复制
  规则，避免两种写法的门控漂移。
- **D4 冲突写法**：`[es:ds:di]` 与 `ds:[es:bx]` 在 Tatum 报 `AS228`
  （每条指令最多一个段超越）。NASM 的文案是 `conflicting segment
  overrides`，语义相同，不新增诊断码。
- **D5 长模式**：64 位下 `es:`/`cs:`/`ss:`/`ds:` 仍按 ADR-0031 D5 报
  `AS056`，不跟随 NASM 照发无效前缀。`fs:`/`gs:` 正常接受。这是
  ADR-0074 §4.2 明确登记的已知偏离，矩阵用 `gap:` 钉住。
- **D6 诊断**：不新增诊断码；`AS029` / `AS056` / `AS228` 的文案与
  Golden 不变。方括号内写法若在默认方言出现，`AS029` 的「写到方括号
  外」建议仍然成立。
- **D7 编码**：不碰前缀发射。`op->seg` 由 `emit_seg_prefix()` 按既有
  顺序（rep/lock 之后、`0x66`/REX 之前）发出，16/32 位六个段全部可用。

## 4. 替代方案

- **A 两个方言都接受 `[es:di]`**：改默认方言的语言可见行为，会动
  ADR-0009 §3 的既有契约与反例测试；本卡只补 nasm 兼容，否决。
- **B 在预处理层把 `[es:di]` 改写成 `es:[di]`**：要理解嵌套括号与
  字符串，改坏行列映射的风险高，且 `parse_mem` 本来就知道段寄存器，
  否决。
- **C 接受后在 64 位照发 `es:` 前缀以追 NASM**：与 ADR-0031 D5 冲突，
  发出的是硬件忽略的前缀，比拒绝更危险，否决。
- **D 把错位写法（`[bx+es:di]`）也解释成对 `di` 的段超越**：NASM 自己
  拒绝，且会让「段超越作用于整个内存操作数」的语义变得含糊，否决。

## 5. 风险与验证

- 括号内前缀剥离必须发生在括号分配与 `dword` 地址尺寸强制之前；否则
  `[es:di+4]` 会把 `es:` 当成符号参与表达式。实现顺序按 D2。
- 递归入口只剥一层；重复段超越由 `op->seg` 已置位拦下，不会静默覆盖。
- 验证：矩阵 `brackets-seg` 转 `same`，新增 disp、32 位、远间接、
  `les` 正例与错位/冲突反例、64 位 `es` 的 `gap` 与 `fs` 的 `same`；
  单测逐字节覆盖同一组样本；Debug/Release CTest、`unit_tests.py` 与
  `nasm_corpus_syntax` / `nasm_macro_matrix` 不退化。
