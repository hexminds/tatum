---
title: 正确性补口（imm64、rax 累加器、别名、64 位段超越、ELF 对齐、字符常量）
adr_id: ADR-0031
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-19
source_of_truth: true
---

# ADR-0031 正确性补口

- **状态**：Accepted（用户 2026-11-19 指令「根据建议进行修复，先完成
  正确性的修复」）
- **日期**：2026-11-19
- **影响范围**：`tools/insns.dat`（`mov` 一行、算术/`test` 各一行、
  `movsxd`、`pushfq`/`popfq`）、`src/lang_insn_tables.h`（生成物）、
  `src/lang_asm.c`（立即数可选性、`st0`–`st7`、64 位段超越、节对齐、
  字符串/字符常量）、`src/preproc.c`（`%assign` 告警）、
  `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_obj.c`、
  `docs/syntax-v0.1.md`、`docs/design-object-files.md`、`docs/03-*`、
  `docs/07-*`、`development-{status,log}`
- **前置**：`temp/analysis/2026-11-19-nasm-gap-analysis.md`（一次性分析稿，
  非受控文档）、ADR-0025（短形式择优先例）、ADR-0030（`rax` 类型词）

## 1. 背景与问题

对 240 余条指令逐条与 NASM 3.02 对拍、并对 5 万–80 万行合成语料做规模
测试后，确认一批**不是「缺优化」而是「编不出或编错」**的问题。本 ADR 只
处理这一类，性能与择优另立批次。

| 编号 | 现象 | 实测 |
| --- | --- | --- |
| P1 | `mov rax, 0x100000000` 报 `value out of range` | NASM `48 B8 00 00 00 00 01 00 00 00`；64 位立即数只挂在 `movabs` 上 |
| P2 | `mov rax, 0xFFFFFFFF` **静默编成 `mov rax, -1`** | tatum `48 C7 C0 FF FF FF FF`；NASM `B8 FF FF FF FF`（零扩展）——两者语义不同，tatum 错 |
| P3 | `add rax, 0x1234` 比 NASM 长 1 字节、`test rax, 0x1234` 长 1 字节 | 累加器短形式只做到 `al/ax/eax`，没有 `rax` 行 |
| P4 | 64 位模式**任何**段超越都被拒 | `mov rax, fs:[0x28]` 是 TLS/栈保护的唯一写法，两条语法都堵死 |
| P5 | `movsxd`、`pushfq`/`popfq`、`st0`–`st7` 不认识 | 反汇编文本与编译器产物直接汇编失败 |
| P6 | ELF64 的 `sh_addralign` 恒为 1（除非写 `align`） | `.data` 里 `dq` 之后仍是 1，链接后可能落在奇地址，`vmovdqa` 会 #GP |
| P7 | `db 'hello'` 报 `character constant must contain exactly one byte` | NASM 单双引号等价；`%` 前端反而**已经**支持多字节（`'ab'` = 0x6261） |
| P8 | `%assign i i+1` 在 `%rep` 里每轮告警 | NASM 的 `%assign` 语义就是可重复赋值，噪声随循环次数线性放大 |

P2 是本轮**新发现**、且比 P1 更严重：它不报错，产物语义与源码不同。

## 2. 决策

### D1 `mov gpr64, imm` 增 `B8/o+io`（imm64）

在 `C7/0+iz` 行之后追加一行 `mov gpr64,imm GPR.NONE:B8/o+io`。排序由
生成器的「同签名窄立即数在前」契约保证：`iz`（秩 7）先于 `io`（秩 8），
能装进 32 位符号扩展的常量仍走 `C7`，装不下的落到 `B8`。

只修**能不能编**，不改长度：`mov rax, 0x1234` 仍是 7 字节（NASM 5 字节），
长度差属 D2 之外的择优问题，留给后续「多匹配取最短」批次。

### D2 64 位操作数的 32 位立即数必须能往返

`id`/`is`/`iz` 写入 64 位操作数时，硬件把 4 字节字段**符号扩展**到 64 位。
因此值必须满足 `(int64_t)(int32_t)v == v`；否则编出来的值与源码不同
（P2）。判据加在**匹配阶段**（`insn_imm_selectable`）与**发射阶段**
两处，同源同判：

- 匹配阶段排除该形式，使 D1 的 `B8/io` 行可达；
- 全部形式落空时报值域错误，文案点明「64 位操作数只接受符号扩展的
  32 位立即数」，而不是含混的「no matching form」。

含符号引用的立即数在匹配阶段不判（值未知，两趟长度一致），仍由发射
阶段的值域检查兜底——与既有的 `ibs`/`iz` 分工一致。

**刻意偏离 NASM**：`and rax, 0xFFFFFFFF` 在 NASM 里**告警后照编**
（`48 83 E0 FF`，即与 -1 做与，不是零扩展；`add rax, 0xFFFFFFFF` 同理
得 `48 83 C0 FF`），本仓改为报错。
判据是「产物语义必须等于源码语义」，静默错码不可接受。

### D3 `rax` 累加器短形式（P3）

新增 `$arith rax,imm GPR.NONE:{p+5}/f+id` 与 `test rax,imm
GPR.NONE:A9/f+id`。位置与 `eax` 行相同：`83`（符号扩展 imm8）之后、
`81`（通用 iz）之前。`/f` 形式的操作数宽度取自固定寄存器操作数
（`OPK_FIXREG` 的 `reg_w = 8`），`REX.W` 由既有的
`width == 8 && !f->d64` 判定发出，无需新编码种类。

效果：`add rax, 0x1234` 7 → 6 字节、`test rax, 0x1234` 7 → 6 字节，
与 NASM 逐字节相同；`add rax, 1` 仍是 `48 83 C0 01`（`83` 在前）。

### D4 三个别名（P5）

| 别名 | 数据行 | 说明 |
| --- | --- | --- |
| `movsxd` | `movsxd gpr64,rm32 GPR.NONE:63/r` | 与 `movsx rax, ebx` 同编码；反汇编文本用这个名字 |
| `pushfq` | `pushfq void FIXED.m64.9C` | 只在 64 位模式可用（`pushf` 仍是模式默认宽度） |
| `popfq` | `popfq void FIXED.m64.9D` | 同上 |
| `st0`–`st7` | 代码（`x87_name_index`） | 与 `st(0)`–`st(7)`、裸 `st` 并存；`ST_REGS[8]` 之外不再新增表 |

`st0`–`st7` 走的是与 `st(i)` 同一个 `OP_ST` 分支，`fadd st0, st1`、
`fadd st1`（隐式 `st0`）、`ffree st0`、`fld st2` 因此全部可用。标签名
判定同步扩展（这两个名字在操作数位置会被优先吃掉，与 ADR-0015 同理）。

**不扩**：`movsxd rax, [rbx]`（省略内存宽度）仍报错，与既有
`movsx rax, [rbx]` 一致（`rm32` 要求显式宽度词）。

### D5 64 位模式开放 `fs:`/`gs:` 段超越（P4）

长模式只认 `FS`/`GS` 两个段超越（`64`/`65`），这是 TLS 与 per-CPU
访问的唯一表达方式。语法仍是既有的「方括号外」写法（`fs:[0x28]`），
`[fs:rbx]` 继续报错并指引改写——不动 `parse_mem` 的段超越模型。

`cs:`/`ds:`/`es:`/`ss:` 在 64 位模式报错：
`segment override 'ds:' has no effect in 64-bit mode (only fs: and gs: are
recognized)`。**偏离 NASM**（它照编不误），理由是 SDM 明确这四个段在长
模式被忽略，编出去的前缀只会让读者误以为有效。

### D6 ELF64 节对齐跟内容走（P6）

两条一起改：

1. **内容抬升**：`db`/`dw`/`dd`/`dq` 与 `float`/`double` 发射时把当前节
   的 `max_align` 抬到元素宽度（1/2/4/8），与既有的 `align n` 同一条
   通路。
2. **默认下限**：`section` 未显式给 `align=` 时，`.text` 取 16、
   `.data`/`.rodata`/`.bss` 取 8；其余节名仍是 1。

`sh_addralign` 取 `max(attr_align, max_align)`，两处改动都走这个式子。
**偏离 NASM**：NASM 3.02 的 `.data` 给 4，`dq` 之后仍是 4——本仓取 8，
理由是对齐不足会让要求对齐的访存 #GP，宁可比 NASM 保守。

### D7 单引号多字节按字符串/打包常量处理（P7）

两条语义，与 `%` 前端（`src/expr.c` 的 `parse_charconst`）对齐：

1. **数据伪指令**：`db`/`dw`/`dd`/`dq` 里的引号记号（单双引号等价）按
   字节串写出。宽度 > 1 时**零填充到元素宽度的整数倍**
   （`dw 'abc'` → `61 62 63 00`），与 NASM 一致。原先「字符串只允许
   在 `db`」的限制随之取消。
2. **表达式**：多字节字符常量按小端打包为整数（`'ab'` = 0x6261），
   上限 8 字节，超长报 `character constant too long (max 8 bytes)`。

这使 `db 'hello'`、`dw 'hi'`、`mov eax, 'abcd'` 三个写法与 NASM 同字节，
且与 `%assign ch 'ab'`（既有 golden 用例期望 25185）终于一致。

### D8 `%assign` 重定义不再告警（P8）

`ms_put()` 的返回值语义是「替换了已有定义」，`%assign` 的**正常用法**
就是反复赋值。改为：新定义是 `MK_NUM`（`%assign`）时不告警；其余
（`%define`/`%xdefine`/`%macro`）保持既有告警。

`%assign` 覆盖一个 `%define` 也因此静默——可接受，因为名字的所有权
在 `%assign` 一侧是显式声明的。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 只加 `B8/io` 行、不加 D2 的往返判据 | `mov rax, 0xFFFFFFFF` 继续走 `C7`，静默编成 -1；新行永远不可达（首匹配 + 值域检查只在发射阶段） |
| 为 `mov r64, imm32` 加 `B8+id` + `D64`（零扩展、5 字节） | 需要一个「只收非负 32 位」的新立即数码，属择优层（多匹配取最短）的活；本批只保证语义正确，长度留给后续批次 |
| 64 位模式放行全部六个段超越 | SDM 里 cs/ds/es/ss 在长模式被忽略，编出去是「看着有用实际无效」的字节 |
| `st0`–`st7` 进 `regs.dat` + 新寄存器类 | 要新增 `RegDef` 布尔、`regs.dat` 标志列、`OPK_*` 分支三处；现有 `OP_ST` 分支已覆盖全部 x87 语义，只需放宽名字 |
| `[fs:rbx]` 一并接受 | 要改 `parse_mem` 的段超越模型（`OP_MEM` 内部再挂段），与「段超越在语句级发射」的既有权衡冲突，收益只是省一次改写 |
| 节对齐只按内容抬升、不设默认下限 | `.text` 仍会是 1，链接器可把函数放在奇地址；两行代码的差距，没有理由留着 |
| `db 'hello'` 继续报错、只改诊断文案 | 移植 NASM 代码时是高频绊脚石，且 `%` 前端已经支持，双前端语义不一致 |

## 4. 后果

**正面**

- 四类「写不出来」消失：imm64、64 位段超越、`movsxd`/`pushfq`/`st0`、
  多字节字符常量；
- 一类**静默错码**（P2）改为显式报错或正确编码；
- 两条长度差（`add/test rax, imm32` 各 1 字节）归零；
- ELF64 产物不再有对齐不足的隐患；
- 诊断噪声（`%assign`）消失。

**负面**

- `and rax, 0xFFFFFFFF` 一类**从静默错码变为报错**，依赖 NASM 行为的
  源码需要改写（`mov eax, eax`）；
- `mov rax, 0x80000000..0xFFFFFFFF` 从 7 字节变成 10 字节（值由错变对），
  长度优化留给后续批次——这是**明确接受的尺寸回归**；
- `insns.dat` 形式数 +12（1 + 8 + 1 + 1 + 2 - 1，`movabs` 保留），
  生成物与对拍矩阵全部重跑；
- ELF64 的 `sh_addralign` 变化会影响既有对象文件用例的期望值；
- `db 'AB'` 从报错变为写出两字节，属语言可见行为变化（需升版）。

## 5. 复审触发条件

- 出现「多匹配取最短」的择优层（届时 D1 的 7/10 字节代价应重新评估，
  `mov r64, imm32` 应能编成 5 字节）；
- NASM 改变 `.data` 的默认对齐或 `mov r64, imm32` 的选路；
- 有人要求用 `cs:`/`ds:` 等段超越写长模式代码（届时重新评估 D5）。

## 6. 依据

- `temp/analysis/2026-11-19-nasm-gap-analysis.md` §2.1、§2.3、§3.5、§5；
- `tools/insns.dat`：`mov gpr64,imm`（C7/iz）、`$arith` 组、`test` 组、
  `pushf` 组；`tools/gen_insn_tables.py` 的同签名排序契约（§「歧义」段）；
- `src/lang_asm.c`：`insn_imm_selectable`、`emit_gpr_form` 的 `case 5/6/7`、
  `parse_operand` 的 `st` 分支、`sec_default_attrs`、`asm_data`；
- `src/expr.c` 的 `parse_charconst`（多字节字符常量的既有语义）；
- 本机实测：NASM 3.02 与 iced-x86 回读（命令见分析稿 §7）。
