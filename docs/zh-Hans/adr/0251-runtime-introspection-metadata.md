---
title: "可选的运行时内省元数据节（L2）"
adr_id: ADR-0251
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-21
category: decision
source_of_truth: false
---

# ADR-0251 可选的运行时内省元数据节（L2）

- **状态**：Accepted（2026-12-19；0.3 用标签对指令 `reflect start, end` 取代 `reflect_proc <name>`，使 `start`/`end` 可重定位，定义链接器感知的 `.tatum.strtab` 合并，退役 `emit_layout`，并保留四个边界符号）。
- **日期**：2026-12-19
- **范围**：`--frontend=lang` 默认 tatum 方言：`src/lang_asm_directive.c`、`src/lang_asm_data.c`、`src/lang_asm_output.c`、`src/lang_asm.c`、`src/lang_ir.*`、`src/link/link_merge.c` 及相关链接器文件、`src/diag_codes.def`、`docs/design-object-files.md`、`docs/syntax-v0.1.md`、新增单元与 e2e 测试。无新 CLI 选项；指令缺席时不改任何现有输出的字节。
- **前序**：ADR-0245（固定边界符号集与 `PROVIDE` 语义）、ADR-0246 §D5（`--keep-section` 推迟）、ADR-0247（`-g`/`--emit-symtab` 仅 ELF64 且独立）、ADR-0250（汇编期内省分层）、TC-402（实现卡片，待修订）。消费者上下文：Atalanta ADR-0004 §4 拒绝内核内 DWARF/CodeView 解析，需要 PC→函数映射来做 panic 栈回溯。

## 1. 背景与问题

裸机内核无法调用宿主调试器，也无法在运行时解析 ELF/DWARF。因此 Atalanta 的引导 panic 协议打印裸 `RIP`，并明确拒绝内核内 DWARF/CodeView 解析。缺失的是一张**格式无关、定长记录**的元数据表：由汇编器仅在要求时产出，且链接器能通过普通符号暴露。

lang 前端有标签、节、`equ`/`extern` 符号与 `-f bin`/ELF/PE/Mach-O 输出。它没有用户可见的过程或 struct 类型，因此元数据必须以**标签范围**表达，而非 MASM `PROC` 或 `MasmType`。现有部件是：带属性的自定义节（`section`）、一组固定的链接器合成边界符号（ADR-0245）、带重定位的两趟汇编器，以及作为独立仅 ELF64 调试路径的 `-g`/`--emit-symtab`（ADR-0247）。不存在的是：把一个标签范围变成确定性只读节加无需任何宿主支持即可使用的边界符号的指令。

默认零膨胀要求很硬：一个不写任何 `reflect` 指令的消费者必须得到逐字节相同的输出，包括黄金镜像、平铺二进制布局与 NASM 矩阵。

## 2. 决策

### D1 `reflect start, end` 产出一条标签范围记录

`reflect` 是**裸指令**（它产出字节，不同于 `#` 前缀元语句），带两个标签操作数：

```text
reflect start, end
```

- 操作数遵循 `docs/syntax-v0.1.md` §9.1 的标签引用规则，因此局部标签
  （`.name`）被接受，并相对当前归属基址解析。
- 两个标签都必须**在本对象中定义**，且位于**同一节**。`end` 是范围
  最后一个字节之后一字节。`start == end` 允许（空范围）；`end < start`、extern
  操作数或跨节对报新的 `AS` 诊断。
- 记录的名字是 `start` 标签的名字。

该指令把一条固定的 24 字节记录追加到新的只读、可分配节 `.tatum.symtab`：

| 偏移 | 大小 | 含义 |
| --- | --- | --- |
| 0 | 8 | `start` VMA |
| 8 | 8 | `end` VMA（最后一个字节之后一字节） |
| 16 | 4 | 名字在 `.tatum.strtab` 中的偏移 |
| 20 | 4 | flags（今天为 0；保留） |

名字写入一次到伴随的 `.tatum.strtab`（NUL 结尾，单对象内去重）。
`reflect` 总是追加到 `.tatum.symtab`；它不切换、也不写入当前节。

**趟行为**：第 1 趟在 `.tatum.symtab` 预留 24 字节，并把名字驻留到
`.tatum.strtab`，使节大小稳定；第 2 趟通过普通符号重定位路径写入 `start`/`end`，
并填充名字偏移。因此 `start`/`end` 值在平铺二进制中布局后即为最终值，在对象输出中由链接器解析。定义在另一个对象中的过程会产出自有记录；链接器像对 `.text` 那样拼接节。

消费者用 `__tatum_symtab_start` 与 `__tatum_symtab_end` 遍历表，并把运行时 RIP 与 `[start, end)` 比较。不涉及 ELF/PE 解析。

### D2 本决策不含类型布局描述符

`emit_layout <Type>` 与 `.tatum.layout` **退役**。默认 tatum 方言没有类型系统，因此汇编器没有可信的布局来源；读 MASM 的 `MasmType` 注册表会耦合两个方言并制造第二事实源。

若生产者（Matum/Atalanta）需要 struct 布局描述符，它自己用 `db`/`dw`/`dd`/`dq` 把描述符字节写到固定节。Tatum 的贡献是节、对齐与边界符号机制，而非类型反射。未来的 lang 类型系统 ADR 可能增加专门的布局指令；本 ADR 不包含。

### D3 边界符号使用 ADR-0245 机制

用恰好四个名字扩展 ADR-0245 `PROVIDE` 集：

`__tatum_symtab_start` / `__tatum_symtab_end`、`__tatum_strtab_start` / `__tatum_strtab_end`。

它们仅在被引用且未被定义时合成（ADR-0245 §D2），在静态 ELF64 与 PE32+ 输出中解析为最终 VMA，并因 ADR-0246 已在字节产出前解析边界符号而与 `--oformat=binary` 一起工作。用户定义获胜且无重复错误。无 CLI 选项、无任意名字合成：通用 `--keep-section` 按 ADR-0246 §D5 继续推迟。

### D4 默认零膨胀

两个节**仅**当至少一条 `reflect` 指令请求它们时产出。无指令时，汇编器走当前路径不变；链接器的新名字因 ADR-0245 合成要求引用而惰性。默认输出、黄金镜像哈希、NASM 矩阵与反汇编往返必须逐字节相同。

### D5 格式范围

支持：`-f bin`、静态 ELF64（`-f elf64`）与静态 PE32+（`-f win64`）。Mach-O、OMF、动态 ELF（`-l`）与所有 32 位对象格式以新的 `AS` 诊断拒绝 `reflect`，并指明不支持的格式；它们不会被静默丢弃。32 位格式需要定宽记录变体，推迟。`-g`/`--emit-symtab` 保持独立（ADR-0247）；两者并用是允许的，产出两种元数据而不共享字符串。

### D6 重定位与跨对象字符串表合并

0.2 文本声称记录无需重定位，因为值在布局后即为最终。这只对 `-f bin` 成立；对象格式在链接期才确定最终 VMA。0.3 修正：

- `start` 与 `end` 在对象输出中写为**标准符号重定位**：ELF64
  `R_X86_64_64` 与 COFF AMD64 `ADDR64`。在 `-f bin` 中汇编器直接解析它们。
- `name_off` 是 `.tatum.strtab` 内的节相对偏移。当链接器从多个输入对象拼接
  `.tatum.strtab` 时，记录源字符串的偏移会变。
  `tatum-link` 因此执行**链接器感知合并**：它识别 `.tatum.symtab` 与
  `.tatum.strtab`，按输入顺序拼接字符串表，并把每条记录的
  `name_off` 加上源对象 `.tatum.strtab` 在合并节中的基址。
- 记录不跨对象去重；字符串去重仍仅单对象。
  `.tatum.symtab` 中的记录顺序遵循节拼接顺序。
- 合并趟必须使用与节拼接相同的输入对象顺序；否则某条
  记录可能用错误的字符串表基址调整。

这使记录布局成为汇编器/链接器契约的一部分，记录在 `docs/design-object-files.md`。

### D7 本决策明确不含的内容

- 无内核内解析器、运行时库、panic 栈实现或调试器协议：本 ADR
  只定义这类代码消费的数据契约。
- 无 `file:line` 记录。源码行需要来自 `lang_ir_debug_line` 的独立映射与新 ADR。
- 无压缩、无跨对象名字驻留、无类型/布局描述符。
- 无 32 位记录变体，无 Mach-O/OMF 支持。

## 3. 替代方案与拒绝理由

| 方案 | 拒绝理由 |
| --- | --- |
| 总是产出元数据节 | 违反默认零膨胀契约；改变每一个从未要求的消费者的黄金镜像与对象布局。 |
| 复用 `-g` 产出的 ELF `.symtab`/DWARF（ADR-0247） | PE 没有等价物，内核需要 ELF 解析器，且 `-g` 仅 ELF64；Atalanta ADR-0004 §4 恰好拒绝这种耦合。 |
| 为任意节增加通用 `--keep-section <name>` | ADR-0246 §D5 因需要任意名边界合成而推迟它；此处只需四个固定名字，更小的扩展保持 CLI 不变。 |
| 把名字内联到定宽记录字段 | 要么截断名字，要么让记录变长，破坏 O(1) `RIP` 查找；带偏移的字符串表使记录固定在 24 字节。 |
| 从 `tatum-link` 而非汇编器产出元数据 | 标签范围在对象符号表中有，但在链接期重建逐范围记录会重复前端的源码级配对并失去可选指令。 |
| 只支持单对象 / 仅 `-f bin` | Atalanta 链接多个对象；链接后消失或变错的元数据不是运行时契约。 |
| 把 `name_off` 当普通常量并忽略多对象链接 | 输入拼接时字符串表基址会移动，名字会静默指向错误字符串。 |
| 用 `reflect_proc <name>` 与 MASM `PROC` 范围 | 默认 tatum 方言没有 `PROC`；单个标签没有结束。标签对形式在每个与方言无关的源码中可用，且使范围显式。 |
| 基于 MASM 类型注册表实现 `emit_layout` | 与 ADR-0250 §3 同样的耦合问题；布局属于生产者，不属于汇编器。 |

## 4. 影响

**正面**

- 内核可以用四个边界符号加一个步长 24 的循环实现 PC→标签 panic 回溯。
- 数据契约在 PE、ELF 与平铺二进制中一致，因此不把内核耦合到某种对象文件格式。
- 可选产出使改动可度量：默认字节相等可以直接断言。
- 标签对形式不需要过程构造也不需要类型注册表。

**负面**

- 两个新节、四个新边界名、标准重定位与链接器感知字符串表合并，扩大了对象/链接契约与文档面。
- 记录占用镜像空间；大量带长名的标签可能逼近消费者的加载窗口。这必须在 e2e 测试中度量。
- 消费者获益前需要跨仓库工作：Matum/Atalanta 必须产出该指令或在 `.ttm` 源码中手写它。
- 汇编器不提供类型/布局描述符；消费者必须把它们作为数据产出。

## 5. 复审触发条件

满足以下任一条件时重新评估本决策：

- 有消费者需要在 panic 报告中包含源码 `file:line`（Atalanta ADR-0004 §5 触发条件）；则定义
  单独的映射节，而非扩展这些记录。
- 有消费者需要类型/布局描述符；则在新 ADR 中定义 lang 类型系统或生产者产出的描述符契约。
- 有内核链接 32 位镜像并需要该表；则定义定宽记录变体。
- 有消费者需要 Mach-O 或 OMF 元数据；则在单独 ADR 中扩展链接器的边界符号与合并支持。
- 超过两个消费者请求任意命名节边界；则复审 ADR-0246 §D5 与通用 `--keep-section`。
- 元数据把消费者镜像推过其加载窗口；则复审记录密度或增加按标签可见性的可选过滤器。

## 6. 依据

- ADR-0245 §D1–D4：边界符号集与 `PROVIDE` 解析；本 ADR 只扩展该集合。
- ADR-0246 §D5：`--keep-section` 推迟，无任意名合成。
- ADR-0247：可选 `-g` 路径证明默认字节可保持不变。
- `docs/syntax-v0.1.md` §9.1（标签名与局部标签）、§9.4（两趟解析、重定位与同节标签差）、§9.5（输出格式）。
- `src/lang_asm_directive.c` / `src/lang_asm_data.c` / `src/lang_asm_output.c`：节创建、数据产出与重定位路径。
- `src/link/link_merge.c`：节拼接与边界符号解析。
- Atalanta `docs/adr/0004-boot-panic-protocol.md` §2/§4（只读消费者上下文）：格式无关、定形、可测试的 panic 数据；拒绝内核内 DWARF 解析。

## 7. 修订 — 标签对指令与可重定位记录（0.3）

0.2 决策假设了 MASM `PROC` 范围，并声称记录无需重定位。两个假设都被修正：

- **`reflect_proc <name>` → `reflect start, end`**：默认 tatum 方言没有过程构造；显式标签对在每个源码中定义范围。名字是 `start` 标签的名字。
- **重定位**：`start`/`end` 通过标准符号重定位写入（ELF64 `R_X86_64_64`、COFF AMD64 `ADDR64`），因为对象格式的 VMA 在链接期才最终确定。只有 `-f bin` 在汇编期解析它们。
- **链接器感知字符串表合并**：`tatum-link` 识别 `.tatum.symtab`/`.tatum.strtab`，按输入顺序拼接字符串表，并把每条记录的 `name_off` 加上源对象基址。不执行跨对象去重。
- **`emit_layout` 与 `.tatum.layout` 退役**：lang 前端没有类型系统；类型布局描述符是生产者产出的数据。边界集从六个名字缩减到四个。
- **格式范围**限定为 `-f bin`、静态 ELF64 与静态 PE32+；Mach-O、OMF、动态 ELF 与 32 位格式显式拒绝 `reflect`。
- **卡片影响**：TC-402 必须实现标签对形式、重定位、链接器合并趟与四个符号；不再实现 `emit_layout`。