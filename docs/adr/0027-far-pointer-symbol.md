---
title: 远指针的符号求值（bin）与「不做重定位」的边界
adr_id: ADR-0027
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-18
source_of_truth: true
---

# ADR-0027 远指针的符号求值（bin）与「不做重定位」的边界

- **状态**：Accepted（用户 2026-11-18 在「下一步」卡片中选「远指针的
  符号/重定位」；实施范围按实测收窄，见 §1 末段）
- **日期**：2026-11-18
- **影响范围**：`src/lang_asm.c`（`parse_operand` 的远指针分支与
  `emit_far_form` 的注释）、`tests/unit/test_lang_asm.c`、
  `docs/syntax-v0.1.md`（§9.7）、`docs/03-requirements.md`（FR-67 / FR-77）、
  `docs/07-traceability.md`、`docs/guide-user-manual.md`（及 `.tex`）、
  `docs/development-{status,log}.md`、`docs/plan/roadmap.md`
- **前置**：ADR-0009（远指针的语法与编码边界、§2(2) 的常量约束）、
  ADR-0024 §8.2（偏移宽度随模式）、ADR-0016（moffs 的符号偏移）

## 1. 背景与问题

ADR-0009 §2(2) 规定远指针立即数的两侧**都必须是 16 位常量**：

> `seg` 与 `off` 必须是 16 位常量（`0..0xFFFF`）；符号、表达式、寄存器
> 一律报错。理由：bin 输出下无重定位概念，elf64 的 64 位模式不接受
> `EA`/`9A`，可判定性优先于表达力。

ADR-0009 §5 把「需要远指针的符号/重定位」列为复审触发条件，
`development-status.md` 的缺口表一直挂着这一条，也是 TC-027 之后指令集
侧**唯一登记的真实能力缺口**。

按现状复核，这条缺口其实是**两件事**，其中一件是空集：

| 事项 | 结论（2026-11-18 实测） |
| --- | --- |
| 「重定位」 | **当前输出格式下不存在**。`--format=elf64` 只接受 `bits 64`（`bits 16 requires flat binary output`），而长模式没有 `ptr16:16` / `ptr16:32` 形式的 `jmp`/`call`——形式本身不存在，就没有需要重定位的字段 |
| 「符号」 | **真实缺口**。`-f bin` 下符号有确定的绝对地址（`org` 参与），可判定，但被语法层一律拒收 |

`jmp far [bx+sym]` 这类**内存**形式早已支持符号（走 `disp` 的常规
重定位/求值路径），缺的只有立即数形式：

```
bits 16
org 0x7C00
jmp 0x1000:target      ; 现状：error: far pointer operands must be constants
target: nop            ; 期望：EA 05 7C 00 10（NASM 3.02 同字节）
```

两条与实施相关的性质：

1. **长度与值无关**：段恒 2 字节、偏移 2（`bits 16`）或 4（`bits 32`）
   字节，全由模式决定（ADR-0024 §8.2）。因此符号不会引入「第一趟猜长、
   第二趟变长」的松弛问题，两趟定长，无需迭代。
2. **符号的值是绝对地址**：`org 0x7C00` 下 `target` 的值就是 `0x7C05`，
   求值口径与 `moffs` 的符号偏移（ADR-0016）完全一致，不做段基折算。

## 2. 决策

### D1 偏移侧接受常量表达式（含符号），求值为绝对地址

删掉语法层对 `fp_off` 的常量限制，保留现有的发射期求值与值域检查。
求值口径与 NASM 3.02 一致：符号取其**绝对地址**（`org` 参与），
`target+4` 一类表达式照常求值。

```
bits 16
org 0x7C00
start:
    jmp 0x1000:target     ; EA 05 7C 00 10
    call 0x1000:target    ; 9A 05 7C 00 10
    jmp 0x1000:target+4   ; EA 09 7C 00 10
target: nop
```

代价是「偏移是绝对地址，不是段内偏移」这件事要使用者自己算：段基 `0x1000`
下若想要段内 `0x05`，得写 `jmp 0x1000:target-0x10000`。这一点与 `moffs`、
`[disp]` 的口径一致（本仓没有「段基折算」这个概念），写进 `syntax` §9.7。

### D2 段侧仍必须是常量，与 NASM 刻意偏离

NASM 3.02 允许段侧写符号（`jmp start:0x10` → `EA 10 00 05 7C`，把
`start` 的绝对地址 `0x7C05` 直接当段基）。本仓拒绝：

```
error: far pointer segment must be a constant (0..0xFFFF); a label's value
       is an address, not a segment selector
```

理由：标签的值是**地址**，段基是**段选择子/段落基址**，两者差一个 `/16`
的折算关系；NASM 的写法能编出字节，但没有任何语义层面对应，属「能编但
几乎总是错的写法」。段侧写符号也不存在「用户想省打字」的场景——段基来自
常量或加载时的选择子，不是链接期地址。

### D3 不引入任何重定位类型

`elf64` 没有 `EA`/`9A`（长模式无 `ptr16:64` 的立即远跳），`bits 16`/`bits 32`
又只能出 flat binary，因此**当前没有任何输出格式需要远指针重定位**。
`parse_operand` 里 `a->bits == 64` 的分支（`far pointer is not available in
64-bit mode`）保持原样，这就是 elf64 场景的最终答复。

将来若出现 ELF32 或 16 位目标文件，远指针才需要重定位——届时必须在
ELF 里定义「段字段」与「偏移字段」各自的类型与可加性，属独立工作（§5）。

### D4 值域检查留在发射期

`emit_far_form()` 的越界检查不动：第一趟符号取 0（`eval_maybe_symbol`
的既有行为），第二趟用真实值判 `0..0xFFFF` / `0..0xFFFFFFFF`，文案不变。
不做「语法层顺带判值域」——语法层拿不到符号值，会把两处判据分裂成
「常量在语法层判、符号在发射期判」两套口径。

### D5 文档口径

- `syntax-v0.1.md` §9.7：把「远指针的段与偏移必须是 16 位常量，含符号报
  `far pointer operands must be constants`」改成「段必须是常量；偏移可以是
  常量表达式（含符号），求值为绝对地址」，并写明与 NASM 的段侧偏离。
- FR-67 相应句子改写；新增 **FR-77** 记本次能力（可判定性 + 两趟定长 +
  段侧拒绝）。
- 用户手册的报错表删掉 `far pointer operands must be constants`，换成新的
  段侧文案（`.md` 与 `.tex` 同源，两处都改）。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 维持「两侧都是常量」 | `-f bin` 下符号有确定值，拒收只是把可判定的加法推给用户手算；而 elf64 侧的形式本来就不存在，不是因为「怕出错」才拒 |
| 让 elf64 也支持远指针（新增重定位类型） | elf64 只能 `bits 64`；长模式没有 `ptr16:16`/`ptr16:32` 的立即远跳，没有承载字段 |
| 段侧也允许符号（NASM 行为） | 标签值是地址，段基是选择子，差一个 `/16` 折算；能编出字节但无语义对应（D2） |
| 偏移侧允许符号后，再放宽到「任意按位截断」 | 与「超宽立即数报错」的既有取舍（ADR-0025）冲突：本仓一律报错，不静默截断 |
| 让 `far` 修饰的立即数也走 `GPR` 的 `iz` 后缀 | `iz` 只表达「一段、宽度随操作数」的值；远指针是「两段、先 off 后 seg」，表达不了（与 ADR-0009 §3 同一理由） |

## 4. 后果

**正面**

- 缺口表里的「唯一真实能力缺口」清零：`-f bin` 下 `jmp`/`call <seg>:<sym>`
  可按 NASM 同字节编出，与 `moffs`、`[disp]` 的符号口径统一。
- 语言层的可判定性没有变差：定长、值域仍由发射期唯一判定，两趟一致。
- 文档不再挂一条「等独立任务」的缺口，复审触发条件从「实现重定位」改写
  成「出现 ELF32/16 位目标文件」。

**负面**

- 与 NASM 多一处刻意偏离（段侧符号），登记进 `syntax` §9.7 的偏离清单。
- 「偏移是绝对地址」的口径需要使用者理解，示例要写在 §9.7 里，不能只写
  「支持符号」。
- 报错文案从一条变两条（段侧新增），用户手册的错误表要跟着换。

## 5. 不覆盖

- ELF32 / 16 位目标文件的重定位（届时才需要定义段字段与偏移字段的类型）。
- 段基折算（`jmp 0x1000:target` 不做 `target - 0x1000*16`；用户自己写减法）。
- 远指针的 `extern` / 跨节符号（`-f bin` 无链接概念，符号必须在本文件内
  可解析）。
- 远指针的 64 位形式（长模式无此编码，`bits 64` 一律报错，属 ADR-0024 §8.2
  的既有边界）。

## 6. 依据

NASM 3.02（`nasm -v` → `NASM version 3.02 compiled on Jun 28 2026`）实测，
`-f bin`，`xxd` 核对：

| 源码（`bits 16` + `org 0x7C00`） | NASM 字节 | tatum（本 ADR 后） |
| --- | --- | --- |
| `jmp 0x1000:target`（`target` 在 `0x7C05`） | `EA 05 7C 00 10` | 同 |
| `call 0x1000:target` | `9A 05 7C 00 10` | 同 |
| `jmp 0x1000:target+4` | `EA 09 7C 00 10` | 同 |
| 无 `org` 时 `jmp 0x1000:target` | `EA 05 00 00 10` | 同 |
| `jmp start:0x10`（`start` 在 `0x7C05`） | `EA 10 00 05 7C` | **报错**（D2） |
| `bits 32` + `org 0x10000`：`jmp 0x1000:target` | `EA 07 00 01 00 00 10` | 同 |

其他依据：

- 现状实测（`temp/build-v2/bin/Debug/tatum.exe`）：
  `bits 16 / cpu 8086 / jmp 0x1000:0x5678` → `EA 78 56 00 10`（常量可用）；
  `jmp 0x1000:target` → `error: far pointer operands must be constants`；
  `jmp far [bx+tgt]` → `90 FF AF 00 7C`（内存形式早已支持符号）。
- `--format=elf64` + `bits 16` → `error: bits 16 requires flat binary output`；
  `bits 64` 的远指针 → `error: far pointer is not available in 64-bit mode`。
- 代码位置：`src/lang_asm.c` 的 `parse_operand` 远指针分支（`expr_has_symbol`
  检查）、`emit_far_form()`（求值 + 值域）、`eval_maybe_symbol()`（两趟口径）。
- `docs/syntax-v0.1.md` §9.7、`docs/03-requirements.md` FR-67、
  `docs/design-insn-tables.md` §5（`FAR` 规格的实施记录）。
- 用户 2026-11-18 在「下一步」卡片中选「远指针的符号/重定位（推荐）」。
