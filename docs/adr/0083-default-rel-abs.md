---
title: NASM `default rel|abs` 全局寻址默认值
adr_id: ADR-0083
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: true
---

# ADR-0083 NASM `default rel|abs` 全局寻址默认值

- **状态**：Accepted（2026-11-23T19:22:47+08:00；用户在 TC-118 收口后
  选择继续补剩余 NASM 缺口，先做 `default rel|abs`）
- **日期**：2026-11-23（TC-119）
- **影响范围**：`src/lang_asm.c`（`default` 伪指令、内存操作数默认值）、
  `src/preproc.c`（`%ifdirective default` 名字表）、`src/diag_codes.def`
  （`AS249`）、`tests/compare_nasm/nasm_syntax_matrix.py` 与单测。
- **相关**：ADR-0074（NASM 方言与逐字节判据）、ADR-0048（32 位格式无
  RIP-relative）、ADR-0078（`%ifdirective` 能力口径）、ADR-0054（取证层级）

## 1. 背景

`nasm_syntax_matrix` 的 `default-rel` 仍是 `gap:`：

```asm
bits 64
default rel
section .text
    mov rax, [x]
x:  dq 0
```

NASM 产出 `48 8B 05 00 00 00 00 ...`，Tatum 把 `default` 当未知指令报
`AS121`。`[rel ...]` 早已支持，缺的是**全局默认值**与 `abs` 的回切。
本卡只做这一条；矩阵里另一条 `rel-address` 同时含 `global f`，那是
`-f bin` 符号声明的独立缺口，不在此卡内。

## 2. 实测事实

### 2.1 取证口径

- 参考实现：NASM version 3.02 compiled on Jun 28 2026；`nasm -f bin`
  逐字节读回，脚本 `temp/tc119/probe_default_rel.py`（临时，不进门禁）。
- 源码：NASM 3.02 `asm/directiv.c` 的 `D_DEFAULT` 分支（只读查证）。

### 2.2 NASM 源码事实

```c
case D_DEFAULT: /* [DEFAULT] */
{
    enum ea_flags relabs_applies = EAF_NOTFSGS;
    bool eat_colon = false;
    stdscan_reset(value);
    while (!bad_param) {
        enum token_type type = stdscan(NULL, &tokval);
        if (type <= 0) break;
        switch (tokval.t_type) {
        ...
            case S_REL: globl.rel |= relabs_applies;
                        globl.reldef |= relabs_applies; break;
            case S_ABS: globl.rel &= ~relabs_applies;
                        globl.reldef |= relabs_applies; break;
        ...
            case ',': break;
        ...
        }
    }
}
```

参数按记号流读取，逗号只是分隔符；多个 `rel`/`abs` 依次应用，**最后一个
生效**。非法参数走 `invalid parameter to [default] directive`。`fs`/`gs`
限定与 `bnd`/`nobnd` 也在同一分支里，本卡不实现（见 D6）。

### 2.3 逐字节样本（`bits 64`、`-f bin`）

| 源码片段 | NASM 3.02 输出（指令部分） |
| --- | --- |
| `mov rax, [x]`（无 default） | `48 8b 04 25 08 00 00 00`（绝对 SIB + disp32） |
| `default rel` + 同上 | `48 8b 05 00 00 00 00`（RIP 相对） |
| `default rel` → `default abs` + 同上 | 绝对 SIB |
| `default abs` → `default rel` + 同上 | RIP 相对 |
| `default rel` + `[abs x]` | 绝对 SIB（显式覆盖默认） |
| `default abs` + `[rel x]` | RIP 相对（显式覆盖默认） |
| `default rel` + `[x+8]` | `48 8b 05 08 00 00 00`（符号仍算相对） |
| `default rel` + `[rbx+x]` | `48 8b 83 07 00 00 00`（有基址时符号当绝对位移） |
| `default rel` + `[0x1000]` | 绝对 SIB（纯常量不转相对） |
| `default rel` + `[.x]`（局部标号） | RIP 相对 |
| `default rel` 写在 `bits 64` 之前 | RIP 相对（状态不是位置相关的） |
| `bits 32` 下 `default rel` / `default abs` | 都接受，仍是绝对 `a1 disp32`，无告警 |

## 3. 决策

- **D1 作用面**：只在 `--syntax=nasm` 下认 `default` 伪指令；默认 Tatum
  方言里它仍是未知语句，语义不变。
- **D2 语法与状态**：新增位置类伪指令 `asm_default()`，接受一串以空白或
  逗号分隔的 `rel` / `abs`，最后一个写入 `Asm.default_mode`
  （`-1` 未声明 / `0` abs / `1` rel）。无参数、未知参数、`fs`/`gs`/`bnd`
  等一律报新码 `AS249`。它不产生字节，也不推进位置；带标签前缀时与其它
  位置指令一样只记语句发生。
- **D3 内存默认值**：`Operand` 解析里显式 `[rel ...]` / `[abs ...]` 仍
  优先返回。普通 `[...]` 在 `bits == 64`、无基址/变址且位移含符号时，
  若 `default_mode == rel` 则置 `rip_rel`；若 `default_mode == abs` 则
  明确不置（包括关掉对象格式原有的 Tatum 默认 RIP 相对）。未声明时保留
  既有口径：bin 绝对，对象格式仍默认 RIP 相对。**纯常量不转相对**，
  有基址/变址时不转相对。
- **D4 非 64 位**：`default rel` 与 `default abs` 都合法保存，编码期因
  `bits != 64` 不产生 RIP 相对；显式 `[rel ...]` 仍按既有 `AS030` 拒收。
- **D5 能力回答**：`preproc.c` 的 `ASM_DIR_NAMES` 加入 `default`，
  `%ifdirective default` 与 `%isdirective(default)` 从 0 变 1，与
  `asm_body()` 分派链同源（ADR-0078）。
- **D6 明确不做**：`default fs rel` / `default gs abs` 的按段默认值，
  以及 `default bnd` / `default nobnd`；这些参数本卡拒收 `AS249`，
  不做「看着像就静默吞掉」。方括号形式 `[default rel]` 也不纳入
  lang 方言（预处理后的展开链与既有括号内存操作数冲突）。
- **D7 清单与诊断**：`default` 是位置类语句，不进 `LST_KIND_INSN`/
  `DATA`、不改 `xref`、`; stats` 或 `org` 位置检查口径。除 `AS249` 外
  不新增诊断码。

## 4. 替代方案

- **A 只在矩阵里加一行 `%define` 绕过**：判据失真，否决。
- **B 把 `default rel` 做成宏展开时改源码**：改不了最终内存编码选择，
  且会破坏行列映射，否决。
- **C 让 bin 模式无条件默认 RIP 相对**：会改掉无 `default` 的既有字节，
  破坏 ADR-0074 的方言隔离，否决。
- **D 把对象格式默认也改成 NASM 的绝对**：这是 Tatum 既有语义
  （ADR-0031 / 对象格式设计），超出本卡；只在用户显式 `default abs`
  时覆盖，未声明保持原样。

## 5. 风险与验证

- 默认值是全局状态，必须在两趟与松弛轮一致初始化；否则第一趟按绝对
  算长度、第二趟按相对写字节会错位。
- `default abs` 对对象格式的覆盖必须只作用于**未显式写 rel/abs** 的
  操作数；已有 `[rel sym]` 用例与语料不得退化。
- 验证：`nasm_syntax_matrix` 删除 `default-rel` 的 `gap`，并新增 abs
  回切、显式覆盖、32 位接受与非法参数正/负例；`nasm_corpus_syntax`
  71/71、`nasm_macro_matrix` 186 条不退化；Debug/Release CTest、
  `unit_tests.py` 与七道文档门禁全绿。
