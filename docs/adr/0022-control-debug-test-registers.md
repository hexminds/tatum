---
title: 80386 指令集补完（阶段三：控制/调试/测试寄存器）
adr_id: ADR-0022
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: true
---

# ADR-0022 80386 指令集补完（阶段三：控制/调试/测试寄存器）

- **状态**：Accepted（2026-11-18 批准并实施，卡 TC-022 已 Done；
  §7 记录实施中的 5 处偏离）
- **日期**：2026-11-18
- **影响范围**：`tools/regs.dat`（20 条新寄存器）、
  `tools/gen_cpu_tables.py`（`RegDef` 三个新标志位）、
  `src/lang_cpu_tables.h`（生成物）、`tools/gen_insn_tables.py`
  （`cr`/`dr`/`tr` 三个类型词）、`src/lang_insn_tables.h`（生成物）、
  `src/lang_asm.c`（三个 `OPK_*` 匹配分支）、`tools/insns.dat`（10 行）、
  `tests/unit/test_lang_asm.c`、`tests/check_insn_tables.py`、
  `docs/syntax-v0.1.md`、
  `docs/design-insn-tables.md`、`docs/development-{status,log}.md`
- **前置**：ADR-0020（S1）已 Accepted；本段不依赖 S2

## 1. 背景与问题

ADR-0020 §1.1 的 **S3**：`mov` 与 386 的控制寄存器（CR）、调试寄存器
（DR）、测试寄存器（TR）之间的传送。它是五段里唯一**需要新的操作数
类别**的一段——`cr0` 这些名字现在连词法层都不存在，报的是
`undefined symbol 'cr0'`（不是「指令不支持」），所以补数据行无从下手。

### 1.1 当前实测（`temp/build-v2`，2026-11-18，`bits 16` + `cpu 386`）

| 源码 | Tatum（现在） | NASM 3.02 |
| --- | --- | --- |
| `mov eax, cr0` | `undefined symbol 'cr0'` | `0F 20 C0` |
| `mov ecx, cr3` | 同上 | `0F 20 D9` |
| `mov cr0, eax` | `operand 1 of 'mov' must be 'al'` | `0F 22 C0` |
| `mov cr3, ecx` | 同上 | `0F 22 D9` |
| `mov eax, dr0` | `undefined symbol 'dr0'` | `0F 21 C0` |
| `mov dr7, eax` | `operand 1 of 'mov' must be 'al'` | `0F 23 F8` |
| `mov eax, tr3` | `undefined symbol 'tr3'` | `0F 24 D8` |
| `mov tr3, eax` | `operand 1 of 'mov' must be 'al'` | `0F 26 D8` |
| `mov eax, cr8`（`bits 16`） | 同上 | `error: invalid operands in 16-bit mode` |
| `mov ax, cr0` | 同上 | `error: invalid combination of opcode and operands` |
| `mov dword [bx], cr0` | 同上 | 同上 |

`bits 64`（NASM）：

| 源码 | 字节 |
| --- | --- |
| `mov rax, cr0` | `0F 20 C0`（**无 REX.W**） |
| `mov cr0, rax` | `0F 22 C0` |
| `mov rax, cr8` | `44 0F 20 C0`（REX.R） |
| `mov cr8, rax` | `44 0F 22 C0` |
| `mov rax, dr0` / `mov dr0, rax` | `0F 21 C0` / `0F 23 C0` |
| `mov eax, cr0` | `error: not supported in 64-bit mode` |
| `mov eax, tr3` / `mov rax, tr3` | 报错 |

### 1.2 三条与 S1 不同的宽度事实

1. **GPR 侧永远是「模式下最大的通用寄存器」**：`bits 16` 的 `mov eax, cr0`
   是 `0F 20 C0`——**没有 `0x66`**；`bits 64` 的 `mov rax, cr0` 是
   `0F 20 C0`——**没有 REX.W**。即操作数尺寸由指令隐含（CR/DR 在
   16/32 位模式下是 32 位、64 位模式下是 64 位），不由源码里的寄存器名
   决定前缀。
2. **没有 16 位形式**：`mov ax, cr0` 两侧都拒。
3. **没有内存形式**：`mov dword [bx], cr0` 两侧都拒。

这三点决定了不能简单复用 `gpr32`/`gprW` 的既有语义（它们会被
`want_size_prefix` 判定为「宽度 4 ≠ 默认 2」而发出 `0x66`）。

## 2. 决定

### D1 新增三个寄存器类，而不是复用段寄存器

既有的机制是 `RegDef` 上的一个布尔标志 + 一个 `OPK_*` 匹配分支
（段寄存器 `sreg` 就是这个套路，ADR-0017 的 `fs`/`gs` 也走它）。
本轮按同一形状扩三个：

| 类 | 名字 | 标志字符 | 编码域 | 宽度 |
| --- | --- | --- | --- | --- |
| 控制寄存器 | `cr0`–`cr4`、`cr8` | `c` | 0..4、8 | 0（特殊） |
| 调试寄存器 | `dr0`–`dr7` | `d` | 0..7 | 0（特殊） |
| 测试寄存器 | `tr3`–`tr7` | `t` | 3..7 | 0（特殊） |

- 宽度写 **0**：`reg_is_gpr()`（宽 1/2/4/8）与地址寄存器解析都不会
  收它们，`r32` 那类类型词也不会误匹配。
- 编码域就是 ModRM.reg 的编号，`build_rex` 对 `code >= 8` 自动给 REX.R
  （`cr8` 在 64 位模式 = `44 0F 20 C0`），16 位模式下 `code >= 8`
  已被 `build_rex` 拒绝。
- `RegDef` 增三个布尔字段 `creg`/`dreg`/`treg`；`regs.dat` 的标志列
  扩 `c`/`d`/`t` 三个字母。

**为什么不用「名字前缀判断」**：`reg_lookup` 的结果要参与地址寄存器、
标签名拒绝集、`reg_is_gpr` 等多处判断，用字符串前缀判定会把这些路径
全部污染；标志位是既有且已验证的形状。

### D2 三个新操作数 kind，只增匹配分支

`OPK_CREG = 12`、`OPK_DREG = 13`、`OPK_TREG = 14`（追加，不改既有值）。
匹配分支只做一件事：

```c
case OPK_CREG:
    if (op->kind != OP_REG || !op->reg || !op->reg->creg) {
        return MATCH_KIND;
    }
    return MATCH_OK;
```

**不碰 `*gw`**：这些寄存器不提供操作数宽度，宽度由 GPR 侧给出
（与 `sreg` 不同——段寄存器固有 16 位且要参与共享宽度）。

### D3 GPR 侧用 `gpr32`/`gpr64` + `N66`/`D64`，不用 `gprm32`

> **实施修订**：本节原案写的是 `r32`/`r64`，实施时实测不成立（`r32` 不设置
> 共享宽度，`mov eax, cr0` 一律报「operand size required」），已改为
> `gpr32`/`gpr64`。完整原因见 §7 偏离 1；下面的数据行是**最终形态**。

数据行（`mov` 只有这一个助记符需要 CR/DR/TR）：

```
mov  gpr32,cr    GPR.N66.N64.0F:20/s   -
mov  cr,gpr32    GPR.N66.N64.0F:22/r   -
mov  gpr32,dr    GPR.N66.N64.0F:21/s   -
mov  dr,gpr32    GPR.N66.N64.0F:23/r   -
mov  gpr32,tr    GPR.N66.N64.0F:24/s   -
mov  tr,gpr32    GPR.N66.N64.0F:26/r   -
mov  gpr64,cr    GPR.D64.0F:20/s       -
mov  cr,gpr64    GPR.D64.0F:22/r       -
mov  gpr64,dr    GPR.D64.0F:21/s       -
mov  dr,gpr64    GPR.D64.0F:23/r       -
```

- `gpr32` **不是** `gprm32`：`/s` 形式要求第一操作数在生成器的
  `MEM_TYPES` 里，`gpr32` 原本不在（它是 `F_REG_ONLY`），已按 §7 偏离 2
  把 `gpr32`/`gpr64` 加进 `MEM_TYPES`（那条校验的语义是「能当 rm」，
  不是「一定是内存」）。`gpr32` 的 `mem_w = 0`，`match_vpath_desc` 在
  `d->mem_w == 0` 时直接 `MATCH_KIND`——所以 `mov dword [bx], cr0`
  仍然被拒（与 NASM 一致）。
- `N66`：`bits 16` 下宽度 4 不发射 `0x66`（`8C`/`8E` 的同一旗标，
  ADR-0018 已固定语义）。
- `D64`：`bits 64` 下宽度 8 不发射 REX.W（`D64` 的既有语义之一）。
- `N64`：`bits 64` 只有 `gpr64` 形式——`mov eax, cr0` 在长模式下是
  「操作 rax」，不拒绝就会静默错码（NASM 直接报错）。
- `tr` 的 gpr64 行**不写**：`mov rax, tr3` 在 NASM 是
  `invalid combination of opcode and operands`，长模式没有 TR 形式。

### D4 能力门控放在寄存器上，不放在数据行

`cr0`–`cr4`、`dr0`–`dr7`、`tr3`–`tr7` 的 `RegDef.cpu` 写 `i386`，
`cr8` 写 `x86-64`（isa 键名，不是 cpu 名 `x64`）——与 ADR-0017 给
`fs`/`gs` 的做法一致（寄存器级层级）。
数据行**不写 feature**：写了会与寄存器级检查形成两条路径，两条都得
维护。诊断走既有的 `register 'cr0' requires 80386 or later` 家族文案
（`cr8` 例外，见 §7 偏离 3）。

### D5 严格按 SDM 收名字集，不跟 NASM 的宽松

NASM 接受 `cr5`（`0F 20 E8`）与任意 `crN`/`drN`；SDM 只有 CR0–CR4
（长模式另有 CR8）、DR0–DR7、TR3–TR7。本项目对「NASM 编码了 SDM 没有
的东西」这一类差异的既有判据是「与 SDM 一致 + 解码能还原源码写法」
（见 `development-status.md` 的 BUG-015 一节），故：

- `mov eax, cr5` 报 `undefined symbol 'cr5'`（NASM 会编 `0F 20 E8`）。
- `cr1` 也不收（SDM 保留）。

这条差异要写进 `syntax-v0.1.md` §9.7，避免后来者当缺陷去「修」。

### D6 标签名拒绝集会扩大，属预期

ADR-0015 的拒绝集是「在操作数位置会被优先吃掉的名字」= `reg_lookup`
命中者。新增 20 个寄存器名后 `cr0:`/`dr7:`/`tr3:` 这类标签会被拒
（文案 `label name 'cr0' is a register`）。这与 `fs:`/`gs:` 在 TC-017
之后被拒是同一件事，属预期，**不是回归**。

## 3. 不做的事

1. **不做 `mov` 之外的 CR/DR 传送**：`lmsw`/`smsw` 收的是 r/m16，
   与 CR 无关；`clts`/`wbinvd` 等无操作数指令不在本段。
2. **不做 `bits 32`**（S5）。
3. **不做 CR 的 `m32` 形式**：SDM 没有，NASM 也没有。
4. **不补 `tr` 的「Pentium 起移除」门控**：`cpus.dat` 的能力位不表达
   「某代之后移除」，且 NASM 也不表达。只在 `bits 64` 拒绝。
5. **不为 CR/DR 改名做别名**（`cr0`/`CR0` 大小写不敏感沿用
   `reg_lookup` 的既有规则）。

## 4. 替代方案与否决

| 方案 | 否决理由 |
| --- | --- |
| 复用 `sreg` 的标志与 `OPK_SREG` 分支 | 段寄存器参与共享宽度（固有 2），CR/DR 不参与；混用会让 `mov eax, cr0` 的 `gw` 变成 2 而发出 `0x66` |
| 用 `gpr32` + 额外旗标表达「不发 66」 | `gpr32` 不在 `MEM_TYPES`，`/s` 形式直接被生成器拒；改用 `gprm32` 又会放开内存形式（`mov dword [bx], cr0` 应报错） |
| 把 CR/DR/TR 当作「标签 + 特殊语法」（如 `cr:0`） | 语法层新增词法单位，超出本段；且与 NASM 源码不可互编 |
| 接受任意 `crN`（跟 NASM） | 会让 `cr5`/`cr1` 编出 SDM 未定义的寄存器号；本项目对 NASM 宽松处的既有口径是与 SDM 对齐 |
| 只做 32 位形式（不做 `bits 64`） | `0F 20` 在长模式合法且 NASM 已给基准，人为限制会制造新的不一致；`D64` 已能让字节对齐 |

## 5. 验证计划

1. **逐例对拍**（每例独立目录）：D3 表里 10 行 × `bits 16`/`bits 64`，
   加负例（`mov ax, cr0`、`mov dword [bx], cr0`、`mov eax, cr8`、
   `bits 64` 的 `mov eax, cr0`、`mov eax, tr3`）与 NASM 3.02 对照——
   负例按「两侧都拒」判，不要求文案一致。
2. **单测**：正例（`cr0`–`cr4`、`dr0`/`dr7`、`tr3`/`tr7` 双向、
   `bits 64` 的 `rax` 与 `cr8`）、负例（上列 + `cr5` 未定义）、
   门控（`cpu 8086`/`286` 报 386、`cr8` 在 16 位模式报错）、
   不变式（`mov eax, cr0` 在 `bits 16` 不出现 `66`）。
3. **回归**：`nasm_diff_8086`（303 例）与 `iced_check_8086`（276 例）
   零变化——全部新形式都要 386 且不在固定 `cpu 8086` 的矩阵里。
4. **完整 ctest**：Debug 与 Release 各 232 用例全通过。
5. **四道文档门禁** + `doc_version --bump`。

## 6. 落地顺序

1. `regs.dat` 加 20 行（`c`/`d`/`t`）；`gen_cpu_tables.py` 扩标志解析与
   `RegDef` 字段；重生成 `src/lang_cpu_tables.h`。
2. `gen_insn_tables.py` 加 `cr`/`dr`/`tr` 三个类型词（`K_CREG`/`K_DREG`/
   `K_TREG`）；`lang_asm.c` 加 `OPK_CREG`/`OPK_DREG`/`OPK_TREG` 与三个
   匹配分支。
3. `insns.dat` 加 10 行；重生成 `src/lang_insn_tables.h`。
4. 补单测 → 逐例对拍 → 四面验证 → 文档同步 → 提交。

## 7. 实施偏离（2026-11-18，TC-022）

五处，全部是「按原案写代码后发现原案的假设不成立」的被动修订，
方向未变（仍是三个新 kind + `N66`/`D64`/`N64`）。

### 偏离 1：`r32`/`r64` → `gpr32`/`gpr64`

原案 D3 选 `r32` 的理由是「它 `mem_w = 0`，能天然拒掉内存形式」。
实施时 10 行全部编不过：

```
operand size required for 'mov'
```

原因是 `match_vpath_desc` 的**非向量寄存器分支**只比对 `d->reg_w`，
**不写** `*gw`——`r32` 自身没有「告诉我这里出现了多大宽度的操作数」的
能力，而 `gw` 空着就走到了「需要尺寸前缀」的报错路径。既有能跑通的
`les`/`lds` 是靠数据行的 `D16` 兜底把 `gw` 补上的，CR/DR 没有那层。

改用 `gpr32`/`gpr64`（走 `K_GPATH`，会写 `*gw`）。代价是 `gpr32` 属
`F_REG_ONLY`，`mem_w` 语义变了——但这正好引出偏离 2。

### 偏离 2：`MEM_TYPES` 扩 `gpr32`/`gpr64`

换成 `gpr32` 后生成器报：

```
store form (/s) requires the first operand to be memory-capable
```

那条校验的语义其实是「**能当 rm**」（`/s` 是把 reg 字段放进 ModRM.reg、
第一操作数当 r/m），不是「一定是内存」。`gpr32`/`gpr64` 明明能当 rm，
只是被 `MEM_TYPES` 这份白名单漏掉了。故把两者加入，并加注释说明语义，
避免下一个人当成「内存类型表」而删掉。

「不能有内存形式」这一点没有因此放开：`gpr32` 的 `mem_w = 0`，
`match_vpath_desc` 在 `d->mem_w == 0` 时直接 `MATCH_KIND`，
`mov dword [bx], cr0` 仍报错（实测量侧一致）。

### 偏离 3：`reg_cpu_allows` 文案按能力分层

原案说「走既有家族文案」。既有实现里那段文案是**硬编码**的：

```c
"register '%s' requires 80386 or later"
```

它此前只有 `fs`/`gs` 两个使用者，所以写死没问题；`cr8` 的最低层级是
`x86-64`，写死就会给出「cr8 requires 80386」这种明显错的诊断。改为：

- `i386` 仍走原文案（TC-017 已冻结的措辞，且 386 是这批寄存器的主层级）
- 其余走 `cpu_feat_name()` →
  `register 'cr8' requires x86-64, which is not enabled by cpu '386'`

### 偏离 4：`n64` 文案择优判据收严

TC-020 给 `n64` 写的「择优」逻辑判据是「存在 `n64` 形式且操作数含
`r32`」。加了 `mov` 的 cr 行之后，**两条既有断言红了**：

| 源码 | 期望 | 实测（改前） |
| --- | --- | --- |
| `bits 64` / `mov es, eax` | 操作数形状错误 | `instruction 'mov' is not available in 64-bit mode` |
| `bits 64` / `mov eax, es` | 同上 | 同上 |

因为 `mov gpr32,cr` 也是 `n64` + 2 操作数、也含 `r32` 家族，被判成
「这大概是想写长模式形式」。判据改为**真的重跑一遍匹配**：忽略 `n64`
旗标，对每个候选 form 重做 `match_insn_op` + `insn_imm_selectable`，
两条都成立才认定「64 位模式另有形式」并改报 `n64` 文案。

代价是 `match_insn` 尾部多一次 O(forms) 扫描（只在报错路径上，不发热）。

### 偏离 5：名字集刻意窄于 NASM

D5 的原话是「按 SDM 收」，实施后确认差异比预期更显眼：

| 源码 | Tatum | NASM 3.02 |
| --- | --- | --- |
| `mov eax, tr0` | `undefined symbol 'tr0'` | `0F 24 C0` |
| `mov eax, cr5` | `undefined symbol 'cr5'` | `0F 20 E8` |
| `mov eax, cr1` | `undefined symbol 'cr1'` | `0F 20 C8` |

53 条对拍里**唯一**的字节差异就是这一族（其余全部零差）。判据沿用
BUG-015 的「与 SDM 一致 + 解码能还原源码写法」，不写「与 NASM 一致」：
TR0–TR2 在 386 上不存在（386 只有 TR3–TR7），CR1/CR5–CR7 是保留位，
编出来既跑不出意义也还原不回 SDM 的写法。

这条差异已写进 `docs/syntax-v0.1.md` §9.6，避免后来者当缺陷去「修」。
