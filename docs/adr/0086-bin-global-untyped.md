---
title: NASM -f bin 下接受无类型 global/extern
adr_id: ADR-0086
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: true
---

# ADR-0086 NASM `-f bin` 下接受无类型 `global`/`extern`

- **状态**：Accepted（2026-11-24；TC-121 收口后按 ADR-0074 §4.2 的优先级
  接 `-f bin` 的 `global sym`）
- **日期**：2026-11-24（TC-122）
- **影响范围**：`src/lang_asm.c`、`src/diag_codes.def`、
  `tests/compare_nasm/nasm_syntax_matrix.py`、`tests/unit/test_lang_asm.c`
  与文档。
- **相关**：ADR-0074（NASM 方言与逐字节判据）、ADR-0054（取证层级）、
  ADR-0033（符号顺序与 global 应用）、ADR-0003（生成物由脚本产出）

## 1. 背景

`nasm_syntax_matrix` 的 `rel-address` 仍是 `gap:`：

```asm
bits 64
section .text
global f
f:
    mov rax, [rel f]
```

Tatum 在 `-f bin` 下对 `global` 一律报 `AS155`（requires an object format）。
NASM 3.02 的 bin 后端则接受**无类型**的 `global`/`extern` 声明，只是把它们
记进 map 文件的标签表，不产生任何字节；带类型后缀（`:function` / `:data` /
`:global`）才报错。因此这条 `gap` 里既有「Tatum 纲纪过严」也有「本来就不该
有字节差」两层，按 ADR-0074 §4.2 排进 P16。

## 2. 实测事实

### 2.1 取证口径

- 参考实现：NASM version 3.02 compiled on Jun 28 2026；`nasm -f bin`
  逐字节读回。
- 源码：`output/outbin.c` 的 `bin_deflabel()`——`special != NULL` 报
  `binary format does not support any special symbol types`；`..name`（除
  `..@`）报 `unrecognised special symbol`；`is_global == 2` 报不支持 common
  变量；其余只把标签记入 map 文件标签表。
- 本地 13 条探针覆盖单符号、多符号、未定义符号、空列表、extern 与各类
  带类型写法。

### 2.2 逐字节样本（`-f bin`）

| 源码 | NASM 3.02 结果 |
| --- | --- |
| `global foo` + `foo: db 1` | `01` |
| `global foo, bar` + `foo: db 1` / `bar: db 2` | `01 02` |
| `global foo` + `db 1`（未定义符号） | `01` |
| `global`（空参数） | 接受，无字节 |
| `global foo:` | 接受，无字节 |
| `extern foo` + `db 1` | `01` |
| `global foo:function`（不定义 `foo`） | 接受，无字节 |
| `global foo:function` + `foo: db 1` | error `binary format does not support any special symbol types`，坐标在 `foo:` 那行 |
| `global foo:data` / `:global` / `:function 1` + 符号定义 | 同上 |

带类型的 `global` 在 NASM 里是把类型挂到后续标签定义上的 `special` 状态，
不是声明处就报错：`bin_deflabel()` 只在标签真正定义时才拿到 `special != NULL`。


## 3. 决策

- **D1 作用面**：只在 `--syntax=nasm` **且** `format == bin` 下放宽；
  Tatum 默认方言仍报 `AS155`（ADR-0074 D3 的默认方言边界）。对象格式
  （elf64/win64/macho64/elf32/win32/macho32）的现有路径完全不动。
- **D2 接受范围**：`global` / `extern` 后接 0..N 个逗号分隔的**裸符号名**，
  不做声明登记、不产生字节、不影响符号顺序与清单统计（bin 下本来就没有
  导出符号表）。`merge_local_refs()` 仍先把 `.name` 归属到当前基，保持与
  对象格式路径同样的名字口径。
- **D3 带类型形式**：在声明处就拒收「`:` 后还有记号」的写法（`:function` /
  `:data` / `:global` / `:function 1`），报新码 `AS253`
  （`binary output format does not support special symbol types`）。这与
  NASM 的报错坐标不同（它在符号定义处报错），但**凡 NASM 拒绝的源 Tatum
  也拒绝**，不会产生静默错字节。代价是「声明了类型却从不定义该符号」的源
  NASM 接受而 Tatum 拒收——登记为 `gap`（ADR-0074 §4.2 的口径），不假装
  支持。
  **`global foo:` 的末尾空冒号按 NASM 接受**：源码里 `special == NULL`
  即可，末尾冒号不构成类型；精确判据是「`:` 后还有记号」。
- **D4 特殊名字**：`..name`（两个点起始且第三字符不是 `@`）按 NASM 报
  `AS253`；`..@N.name`（局部引用合并产物）不受影响。Tatum 默认方言本就
  不接受这种名字，不需要额外门控。
- **D5 对象格式的带类型声明**：NASM 在对象格式下接受 `global foo:function`，
  Tatum 仍报 `AS156`——这是 ADR-0074 §4.2 已登记的**另一项**缺口，本卡
  不改，避免把两件事混在一起。
- **D6 诊断**：新增 `AS253`；`AS155` / `AS156` 文案与调用点不变。新码由
  `gen_diag_codes.py` 重生成码表与文档，只增不改。
- **D7 判据**：`rel-address` 由 `gap` 转 `same`；新增单符号、多符号、
  未定义、空参数、`extern` 正例与带类型反例（`nasm_err`）；语料与宏矩阵
  不退化。

## 4. 替代方案

- **A 两个方言都在 bin 下接受**：改 Tatum 默认方言的语言可见行为，
  推翻 ADR-0074 D3 的边界，否决。
- **B 当作无操作、连语法都不校验**：那会让 `global foo:function` 在 bin 下
  被静默吞掉，而 NASM 明确报错——属于「静默差异」这类最危险的兼容缺口，
  否决。
- **C 顺手把对象格式的带类型声明也补了**：与 ADR-0074 §4.2 的独立缺口
  混在一张卡里，取证面与验证面都翻倍；否决，另开卡。
- **D 让 `global` 在 bin 下往符号表登记**：bin 没有导出符号表，白增状态
  还可能改动清单统计口径，否决。

## 5. 负面后果

- `asm_global_extern()` 多一条 bin 分支，`AS253` 与既有 `AS156` 在「带类型」
  这一语义上有重叠，维护者需要按 ADR 区分「bin 无特殊符号类型」与
  「对象格式的声明语法不对」。
- `global` 空参数在 Tatum 默认方言仍报错，nasm 方言接受——两方言的
  `AS155` / 无操作差异需要在单测里显式钉住，避免日后被「统一」掉。

## 6. 复审触发条件

- 矩阵或语料出现 `-f bin` 下带类型 `global` 的 `diff:`（两侧都过但字节
  不同）→ 立即检查 D3 的判据是否被绕过。
- NASM 后续给 bin 后端增加特殊符号类型支持 → 重开 D3/D4。
- 对象格式带类型 `global` 的缺口另开卡落地时 → 复核 D5 的边界是否仍成立。

## 7. 风险与验证

- 必须先写矩阵反例再实现：`global-type` 已登记 `nasm_err`，新实现必须让
  Tatum 仍拒收（只是换成 `AS253`），不能变成静默接受。
- `rel-address` 从 `gap` 转 `same` 后要确认 `[rel f]` 的字节没变——本卡只
  放宽声明，不碰寻址。
- 回归：Debug/Release CTest、tests/unit_tests.py、三个 NASM 判据脚本与
  七道文档门禁全绿。
