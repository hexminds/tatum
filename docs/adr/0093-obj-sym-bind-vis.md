---
title: 对象格式符号 bind/visibility 与 Mach-O private_extern
adr_id: ADR-0093
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-24
source_of_truth: true
---

# ADR-0093 对象格式符号 bind/visibility 与 Mach-O `private_extern`

- **状态**：Accepted（2026-11-24；ADR-0074 §4.2 的 P16 剩余实质缺口之一）
- **日期**：2026-11-24（TC-129）
- **影响范围**：`src/lang_asm.c`、`src/lang_obj.{c,h}`、
  `src/diag_codes.def`、`tests/unit_tests.py`、`tests/compare_nasm/` 与文档。
- **相关**：ADR-0074（NASM 方言与逐字节判据）、ADR-0089（对象格式
  `global sym:type`）、ADR-0046（`type` 指令与 `TypeDecl` 单一路径）、
  ADR-0045/0047/0048（COFF / Mach-O writer）

## 1. 背景

ADR-0089 把对象格式的 `global sym:type` 接进 `TypeDecl`，但把 ELF 的
`weak`/`hidden`/`protected`/`internal`/`default`/`gnu_ifunc` 与 Mach-O 的
`private_extern` 一律报 `AS255` 并登记为 gap（ADR-0074 §4.2）。这些词
改变的是**符号表的绑定、可见性或类型**，不是节字节；静默忽略会让链接
语义（抢占、导出、IFUNC 解析）出错，是最危险的 `diff`。本卡把这块补齐。

## 2. 实测事实（NASM 3.02，2026-11-24）

### 2.1 每个符号只允许一个特殊词

`global foo:weak`、`global foo:hidden` 等都只带**一个**特殊词。`global
foo:weak+hidden`、`global foo:function:weak`、`global foo:function:hidden`
在 ELF 下均报 `expression syntax error`（解析层就拒绝）。同一符号分两行
声明两个不同的特殊词，NASM 报
``symbol `foo' has inconsistent attributes `weak' and `hidden'``。
同一特殊词重复声明幂等。

### 2.2 ELF32 / ELF64 落点（`st_info` / `st_other`，实测）

| 词 | st_info | st_other | 含义 |
| --- | --- | --- | --- |
| `function` | `0x12` | 0 | `STB_GLOBAL \| STT_FUNC` |
| `data` / `object` | `0x11` | 0 | `STB_GLOBAL \| STT_OBJECT` |
| `notype` | `0x10` | 0 | `STB_GLOBAL \| STT_NOTYPE` |
| `weak` | `0x20` | 0 | `STB_WEAK`（类型仍 NOTYPE） |
| `hidden` | `0x10` | 2 | `STV_HIDDEN` |
| `protected` | `0x10` | 3 | `STV_PROTECTED` |
| `internal` | `0x10` | 1 | `STV_INTERNAL` |
| `default` | `0x10` | 0 | `STV_DEFAULT` |
| `gnu_ifunc` | `0x1A` | 0 | `STB_GLOBAL \| STT_GNU_IFUNC`（10） |
| `private_extern` | 拒收 | — | ELF 无此概念 |

`extern bar:weak` 同样落 `st_info = 0x20`、`st_shndx = 0`（弱未定义符号）。

### 2.3 Mach-O 落点

- 只接受 `private_extern`：定义的符号 `n_type = 0x1F`
  （`N_SECT 0x0E | N_EXT 0x01 | N_PEXT 0x10`）。
- **未定义**的 `extern bar:private_extern` 实测 `n_type = 0x01`
  （`N_UNDF | N_EXT`，**不带** `N_PEXT`）——`N_PEXT` 只对已定义符号发射。
- 其余类型词（`function`/`data`/`weak`/`hidden`…）在 Mach-O 下 `unrecognised
  symbol type`。

### 2.4 COFF（win32 / win64）

`weak`/`hidden`/`gnu_ifunc`/`private_extern` 等一律
`unrecognised symbol type`，只有 `function` 可用（ADR-0089 已落地）。

## 3. 决策

- **D1 作用面**：只在 `--syntax=nasm` + 对象格式下解析特殊词。默认
  tatum 方言仍报 `AS156`；`-f bin` 仍走 ADR-0086（无类型接受、带类型
  `AS253`）。两处都不动。
- **D2 词表与落点**：
  - ELF32/ELF64：`function`/`data`/`object`/`notype` 落 `sym_type`（既有）；
    `weak` → bind `STB_WEAK`；`hidden`/`protected`/`internal`/`default`
    → visibility；`gnu_ifunc` → `LANG_SYM_IFUNC`（10）。
  - COFF：只接受 `function`；其余一律 `AS255`。
  - Mach-O：只接受 `private_extern` → 已定义符号置 `N_PEXT`；其余
    `AS255`。
- **D3 一符号一特殊属性**：每个符号最多一个特殊属性。同词重复幂等；
  不同词（含类型词与 bind/visibility 词交叉）报新码 **`AS257`**
  `symbol '%s' has inconsistent attributes '%s' and '%s'`。类型词之间的
  冲突（`function` vs `data`）沿用既有 **`AS160`**，避免改动既有诊断。
- **D4 模型扩展**：`LangObjSym` 增加 `bind`（LOCAL/GLOBAL/WEAK，取值对齐
  `STB_*`）、`vis`（DEFAULT/INTERNAL/HIDDEN/PROTECTED，取值对齐
  `STV_*`）与 `private_extern`。`LangSymType` 增加
  `LANG_SYM_IFUNC = 10`（对齐 `STT_GNU_IFUNC`）。`LangObjSym.global` 布尔
  保留：它继续决定「LOCAL 组 / 非 LOCAL 组」的排序与 COFF 的 StorageClass；
  ELF 的 `st_info` 绑定位改读 `bind`。`lang_obj_add_sym()` 由 `global`
  派生默认 bind，调用方再按声明覆盖。
- **D5 排序与 `sh_info`**：`weak`/`gnu_ifunc` 只能出现在 `global`/`extern`
  声明上，故其 `global` 布尔为真，自然落在非 LOCAL 组；`sh_info = 首个
  非 LOCAL 符号` 的既有算法无需改。ELF 要求 LOCAL 在前，得到满足。
- **D6 数据路径不变**：特殊词只进符号表字段，不产节字节、不改重定位、
  不改 `-l` 清单的符号区口径（清单读 `LangObjSym.name/global`，本卡
  不扩清单输出）。`gnu_ifunc` 在 COFF/Mach-O 被拒，故不会流到只认
  `DT_FCN` 的 COFF writer。

## 4. 替代方案

- **A 在 writer 里按名字特判**：把 bind/visibility 语义散落到三个 writer，
  且绕过 `TypeDecl` 单一路径，否决。
- **B 允许一个符号组合多个特殊词**：NASM 3.02 自己就拒收（§2.1），
  实现超集只会让「同一源码在 NASM 编不过、在 tatum 编得过」，违反
  「按 NASM 语义报错」，否决。
- **C 静默忽略 bind/visibility**：会改变链接语义（抢占/导出），最危险
  的 `diff`，否决（与 ADR-0089 D4 同理）。
- **D 新增独立的下标数组而不扩 `TypeDecl`**：需要再写一遍按名查找与
  一致性校验，且与「`type` 指令共用一条路径」的既有决策分叉，否决。

## 5. 负面后果

- `LangObjSym` 增三个字段，三个 writer 的符号发射各改一处；`TypeDecl`
  增 `kind` 与 bind/vis/private_extern 字段，内存略增。
- `weak` 与 `function` 不能同时声明（NASM 同款），用户需要接受「一个
  符号一个特殊属性」。
- 新增 `AS257`：同一符号两个不同特殊词时只报一条，先后顺序决定消息里
  两个词的出现次序。
- Mach-O 未定义符号的 `private_extern` 不置 `N_PEXT`（复刻 NASM 实测），
  与「私有外部」的直觉不一致，需在文档写明。

## 6. 复审触发条件

- 结构对拍或语料出现 `weak`/`hidden`/`gnu_ifunc`/`private_extern` 的
  `diff:`（两侧成功但符号字段不同）→ 立即检查 D2/D4/D5。
- NASM 后续支持组合特殊词或改变 `N_PEXT` 的未定义符号口径 → 重新取证。
- 有真实语料需要把 bind/visibility 反映到 `-l` 清单 → 另开卡扩清单。

## 7. 风险与验证

- 先写红阶段：单测把 `global foo:weak`（ELF）与
  `global foo:private_extern`（Mach-O）断言为成功并核对符号字段，改实现
  前必然失败（当前报 `AS255`）。
- 绿阶段要求：ELF32/ELF64 的 `st_info`/`st_other` 与 §2.2 一致；Mach-O
  已定义 `n_type=0x1F`、未定义 `n_type=0x01`；COFF 与跨格式词仍 `AS255`；
  不一致属性报 `AS257`。
- 回归：Debug/Release CTest、`unit_tests.py`、三判据与七道门禁全绿；
  既有 `global sym:type` 用例与默认方言/bin 分支零变化。
