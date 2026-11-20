---
card_id: TC-070
title: 反汇编对长立即数形式输出 strict，恢复往返
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-20
related_adr: [ADR-0054]
related_task: [P12]
related_inv: [INV-01]
---

# TC-070 反汇编对长立即数形式输出 `strict`

> **L2**：`InsnForm` 加一个字段 + 反汇编渲染前判断一次。汇编器零改动——
> `strict <width>` 的语义（只匹配对应宽度的立即数形式）早已落地并被实测验证。

## 背景

全量往返残余 12 条（`design-disassembler.md` §8.1）里，被记作「立即数择优 7」
的那一格实际含**两类**，混记在一起掩盖了真边界：

| 类 | 条数 | 例子 | 能否修 |
| --- | --- | --- | --- |
| 符号立即数丢失 | 4 | `add rax, sym` → `48 05 06 00 00 00`，重编时符号名已不存在 | 不能：符号不在字节里 |
| **真·择优** | **3** | `add rax, 5` → `48 05 05 00 00 00`（`05 id`）、`push 0x21` → `68 21 00 00 00`（`68 iz`）、`imul rax, rax, 5` → `48 69 C0 …`（`69 iz`） | **能**：`strict dword` 还原 |

三条的共同点：**解码文本本身是对的，但重编会落到更短的 `ibs` 形式**
（`83 C0 05` / `6A 21` / `6B C0 05`），字节不等。

## 判据

### 硬件/手册层

`83 /0 ib`、`6A ib`、`6B /r ib` 就是对应全宽形式（`05 id`、`68 iz`、`69 /r iz`）
的 imm8 符号扩展版，语义等价、字节更短。**两者都是合法编码**，选哪条属于
汇编器的择优（ADR-0025），字节里没有「我本来是长形式」的标记。

### 表达层

`strict` 是 tatum 已有的语法（`syntax-v0.1.md` §9.6），语义是「只匹配这个宽度
的立即数形式」。实测三条都能还原：

```
add rax, strict dword 5            48 05 05 00 00 00
push strict dword 0x21             68 21 00 00 00
imul rax, rax, strict dword 5      48 69 C0 05 00 00 00
imul rax, strict dword 5           48 69 C0 05 00 00 00
```

### 判据的边界（必须精确，否则文本被 `strict` 淹没）

不能「只要是 4 字节立即数就加 strict」：`mov eax, 5` 的 `B8 05 00 00 00` 没有
可接住它的 imm8 形式（`C6 /0 ib` 的 r/m 是 `gprm8`，与 `eax` 不兼容），重编本来
就回到 `B8`，加 strict 只是噪音。三条同时成立才加：

1. 立即数字节数 `> 1`；
2. 值在 `int8` 范围内（`-128..127`）——超出就不可能有 imm8 形式接住；
3. 同助记符下存在 `ibs` 形式，且它的**非立即数操作数**能接受同一个寄存器宽度。

第 3 条的「能接受」按类型词判：`reg_w > 0` 时要求相等（`gprm8` 只收 8 位，
`eax` 收不到）；`reg_w == 0` 的共享宽度词按 `F_NO_BYTE` 判（`gprmW` 收 16/32/64，
不收 8）；仅内存词直接排除。

## 实施

1. `InsnForm` 加 `unsigned char imm_short;`（kind=4：存在能接住 int8 值的
   `ibs` 兄弟形式）。由 `tools/gen_insn_tables.py` 按上述第 3 条静态算出。
2. `lang_disasm.c` 的 `render_imm()` 加 `const InsnDef *d` 参数，在输出数值前
   若 `f->imm_short && ilen > 1 && sv 在 int8` 则先输出 `strict dword ` /
   `strict word `。
3. 其余三处 `render_imm(c, o, 1)` 调用（VEX/EVEX/其它 kind 的 `+ib` 族）字节数
   为 1，天然不触发。

## 验收结果

- [x] `48 05 05 00 00 00` → `add rax, strict dword 0x5`，重编等长
- [x] `68 21 00 00 00` → `push strict dword 0x21`，重编等长
- [x] `48 69 C0 05 00 00 00` → `imul rax, rax, strict dword 0x5`，重编等长
- [x] `B8 05 00 00 00`（`mov eax, 5`）**不**加 strict
- [x] `48 83 C0 06` / `6A 06` / `48 6B C0 06` 输出不变、不加 strict
- [x] 全量往返 `bad` 12 → **5**（比计划的 9 多消 4 条），`ok` 2712 → **2719**
- [x] Debug/Release ctest 245/245
- [x] `test_lang_disasm` 1524 → **1572**

**实测（`tatum --disasm --disasm-bits 64`，2026-11-20T22:20:00+08:00）**

| 字节 | 输出 |
| --- | --- |
| `48 05 05 00 00 00` | `add rax, strict dword 0x5` |
| `48 3D 0B 00 00 00` | `cmp rax, strict dword 0xb` |
| `68 21 00 00 00` | `push strict dword 0x21` |
| `48 69 C0 05 00 00 00` | `imul rax, rax, strict dword 0x5` |
| `48 69 C3 07 00 00 00` | `imul rax, rbx, strict dword 0x7` |
| `B8 05 00 00 00` | `mov eax, 0x5`（不加） |
| `48 83 C0 06` / `6A 06` / `48 6B C0 06` | 原样（不加） |

**生成表**：`imm_short = 1` 的形式 34 个，全部落在 `$arith` 8 个助记符（各 4 行）
+ `imul` + `push`；`mov` 零误标。

## 偏离项

1. **符号立即数 4 条也被一并修掉**。卡里原判断「符号名丢失 = 边界」是错的：
   往返判据只看字节，`strict` 把宽度钉住之后，文本用数值代替符号名照样能重编
   回同一编码。真正修不了的只剩 `rip-rel` 4 条（不知道加载地址）与 cpu 门控
   1 条。因此 `bad` 落到 **5** 而不是 9。
2. **判据第 3 条放在生成期**（`imm_short`），不在运行期遍历同族形式——反汇编
   的候选循环里再套一层形式扫描会让全量往返慢一个数量级。运行期只判「字节数
   > 1」与「值在 int8」。
3. **`_reg_widths()` 是粗粒度近似**（只看 `reg_w`/`F_MEM_ONLY`/`F_NO_BYTE`），
   不参与匹配，只服务 `imm_short`。它判错的后果是「多标一个 strict」或「少标
   一个」，前者仍可往返、后者会在全量扫描里暴露——实测零回退。
