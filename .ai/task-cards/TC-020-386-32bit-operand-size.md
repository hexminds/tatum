---
card_id: TC-020
title: 80386 阶段一：32 位操作数尺寸（`0x66`）
level: L2
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0020]
related_task: [G4, G7]
related_inv: [INV-01, INV-03, INV-06]
---

# TC-020 80386 阶段一：32 位操作数尺寸（`0x66`）

> **状态说明**：本卡 `Done`（2026-11-18 用户批准后实施完成）。
> 定为 L2 的依据（`change-control.md` §1）：①「语言可见行为」——
> `bits 16` 下一大批此前报错的写法开始可编；②「生成物契约」——
> 新增 `N64` 旗标、`moffs32`/`eax` 类型词与 `MOFFS.o32` 会重写
> `src/lang_insn_tables.h`（类型词 75 → **76**、形式 2214 → **2237**）。
> 不改语法结构；`bits 16` 的既有 16 位字节与 `bits 64` 的全部字节
> **零变化**（后者除一条 `xchg` 断言因短形式补齐而变短，见下方偏离 3）。

## 目标

让 `bits 16` 能用 `0x66` 走 32 位操作数，与 NASM 3.02 逐字节一致。
「80386 五段」的分段见 ADR-0020 §1.1；本卡只做 **S1**（32 位操作数），
不含 386 新增指令（S2）、控制寄存器（S3）、32 位地址（S4）、
`bits 32`（S5）。

可判定标准（`bits 16` + `cpu 386`，全部以 NASM 3.02 实测为基准）：

| 源码 | 期望字节 |
| --- | --- |
| `mov eax, ebx` | `66 89 D8` |
| `mov eax, 0x12345678` | `66 B8 78 56 34 12` |
| `add eax, 1` | `66 83 C0 01` |
| `add eax, 0x12345678` | `66 05 78 56 34 12` |
| `mov eax, [bx]` | `66 8B 07` |
| `mov eax, [bx+2]` | `66 8B 47 02` |
| `mov eax, [bx+si+0x100]` | `66 8B 80 00 01` |
| `mov dword [bx], 5` | `66 C7 07 05 00 00 00` |
| `inc eax` | `66 40` |
| `push eax` | `66 50` |
| `pop eax` | `66 58` |
| `jmp eax` | `66 FF E0` |
| `call eax` | `66 FF D0` |
| `shl eax, 1` | `66 D1 E0` |
| `shl eax, cl` | `66 D3 E0` |
| `test eax, eax` | `66 85 C0` |
| `mul ecx` | `66 F7 E1` |
| `imul eax, ebx, 3` | `66 6B C3 03` |
| `lea eax, [bx]` | `66 8D 07` |
| `xchg eax, ebx` | `66 93` |
| `neg eax` / `not eax` | `66 F7 D8` / `66 F7 D0` |
| `cmp eax, -1` | `66 83 F8 FF` |
| `and eax, 0xff` | `66 25 FF 00 00 00` |
| `mov eax, [0x1234]` | `66 A1 34 12` |
| `mov [0x1234], eax` | `66 A3 34 12` |
| `in eax, dx` / `out dx, eax` | `66 ED` / `66 EF` |

不变式（必须零变化）：

1. `bits 16` 的既有 16 位断言全部不变（`mov ax, bx` 仍 `89 D8`）。
2. `bits 64` 的全部字节不变（`mov eax, ebx` 仍 `89 D8`；`mov ax, bx` 仍
   `66 89 D8`）。
3. `bits 16` 下 32 位**地址**仍报错：`mov eax, [eax]` →
   `address register must be bx, bp, si or di in 16-bit mode`。
4. `bits 16` 下 64 位操作数仍报错：`mov rax, rbx` →
   `64-bit operand is not available in 16-bit mode`。
5. `bits 64` 下 `push eax` / `pop eax` / `jmp eax` / `call eax` 报错
   （新 `N64` 守卫：「非 64 位模式才可编码」）。
6. `bits 32` 仍报 `32-bit output is not implemented yet`。

## 依据

- ADR-0020（本卡的全部决定 D1–D8）
- ADR-0012 §4：`bits 32` 是「已知不覆盖」的最后一项，本卡只做其基础
- ADR-0018：`8C`/`8E` 的 `N66` 口径，本卡**不改**这两行
- `docs/syntax-v0.1.md` §9.6（16 位模式小节）、§9.7（缺口）
- `docs/design-insn-tables.md` §3（`kind` 与编码串语法）
- 实测：NASM 3.02 于 2026-11-18，`bits 16` + `cpu 386`，每例独立目录

## 实施要点

1. `src/lang_asm.c`
   - 新增 `want_size_prefix(a, width)`（D1），替换 `emit_gpr_form` 里
     `width == 2 && !f->no66 && a->bits != 16` 与 `enc_in_out` 的
     `w == 2 && a->bits != 16`；
   - `emit_insn_form` 的闸门只拦宽度 8（D2）；
   - `N64` 守卫与 `only64`/`n64` 相邻，用同一句检查（D3）；
   - `emit_moffs_form` 支持 `f->op32`（D4）；
   - `xchg` 的 `90 + r` 短形式按 D1 补 `66`（D6，实施时按实测确认）。
2. `tools/gen_insn_tables.py`：`GPR` 旗标加 `N64`、`TYPE_WORDS` 加
   `moffs32`、`ENC_MOFFS_RE` 加可选 `o32`；`InsnForm` 注释同步。
3. `tools/insns.dat`：`push`/`pop`/`jmp`/`call` 四行 r32（`GPR.N64.NONE:`，
   `i386`）+ `mov` 两行 `moffs32`（`MOFFS.o32.B16.`，`i386`）。
4. 单元测试：上表 27 条正例 + 6 类负例/不变式。
5. 文档：`syntax-v0.1.md` §9.6 新增「32 位操作数」小节、§9.7 缺口改写；
   `design-insn-tables.md` §5 一条实施记录；status/log/session。

## 验收

- [x] 红阶段：`bits 16` 下 `mov eax, ebx` 实测
      `32-bit operand is not available in 16-bit mode`
- [x] 绿阶段：上表 27 条字节全部与 NASM 3.02 一致
- [x] `bits 16` 既有 16 位字节零变化；`bits 64` 字节除 `xchg eax, r8d`
      一条（短形式补齐后 `44 87 C0` → `41 90`）外零变化
- [x] `bits 64` 的 `push eax`/`jmp eax` 报 `N64` 错（新守卫）
- [x] `bits 16` 的 `[eax]` 仍报地址寄存器错；`bits 32` 报错文案不变
- [x] `check_insn_tables.py` 通过（类型词 76、形式 **2237**、助记符 1043）
- [x] `test_lang_asm` 全绿（7312 → **7430**）
- [x] `nasm_diff_8086` 303 例 0 mismatch；`iced_check_8086` 276 例 0 mismatch
- [x] 完整 Debug 与 Release ctest 全通过（各 232/232）
- [x] 四道文档门禁通过；受控文档一轮 `+0.1`
- [x] ADR-0020 转 `Accepted`，`docs/adr/README.md` 索引行同步
- [x] 提交（`feat(lang-asm): TC-020 80386 32 位操作数尺寸`）——`534012d`

## 推迟项（不在本卡）

| 项 | 去处 |
| --- | --- |
| `shld`/`shrd`、`pushad`/`popad`/`pushfd`/`popfd`、`lfs`/`lgs`/`lss`、`insd`/`outsd` | S2（新卡） |
| `mov cr`/`dr`/`tr` | S3（依赖本卡） |
| 32 位地址 `[eax]`/SIB/`0x67` | S4 |
| `bits 32` | S5 = roadmap G4 |
| `esc`（8087 转义） | 不做（NASM 也不接受裸写） |

## 实际改动 / 偏离项（完成后填写）

**改动文件**

| 文件 | 改动 |
| --- | --- |
| `src/lang_asm.c` | `want_size_prefix()`（D1）替换四处判据；`emit_gpr_form` 闸门只拦宽度 8 + `width_needs_i386()` 三处门控（`emit_gpr_form`/`enc_in_out`/`enc_desc_rm`，D2）；`n64` 提到函数入口统一判 + 匹配阶段对 `kind == 4` 排除（D3）；`emit_moffs_form` 的 `f->op32`（D4）；`enc_in_out`（D5）；`xchg`（D6）；`far` 反向检查 + `OPF_FAR_OK`；`report_match_error` 的 `reg_w * 8` |
| `tools/gen_insn_tables.py` | `ENC_GPR_RE` 加 `N64\.` + 旗标白名单；`TYPE_WORDS` 加 `eax`/`moffs32`；`ENC_MOFFS_RE` 加可选 `o32` + 成对校验；循环头统一清零 `op16/op32/only64/n64`；`F_FAR_OK = 2048` |
| `tools/insns.dat` | +15 行 → **+23 形式**：`mov gpr32/moffs32` 两行、`xchg gpr32,eax`/`eax,gpr32` 两行、`$arith eax,imm` 一行（8 条）、`$incdec gpr32` 一行（2 条）、`test eax,imm`、`push/pop gpr32`+`m32` 四行、`jmp/call gpr32`+`m32` 四行 |
| `src/lang_insn_tables.h` | 重生成：形式 2214 → **2237**、类型词 75 → **76**、助记符 1043（不变） |
| `tests/unit/test_lang_asm.c` | 新增「32 位操作数」小节约 55 条断言（正例 36、不变式 2、门控 6、负例 17）；改既有断言 5 处（见偏离 5） |
| `tests/check_insn_tables.py` | GOOD_ROWS +2（`N64` 落盘 `.n64`、`moffs32`+`o32` 落盘 `.op32`）；BAD_ROWS +1（`moffs32` 缺 `o32`）；一条描述改为「GPR 的 `N64` 必须大写」 |
| 文档 | `adr/0020`（→ Accepted，补 §7）、`adr/README.md`、`syntax-v0.1.md` §9.6/§9.7、`design-insn-tables.md` §2/§5、`development-status.md`、`development-log.md`、`SESSION-20261118-21.md` |

**偏离项（8 处，均为实测推翻初稿）**

1. **`$arith eax,imm` 必须新增**：`add eax, 0x12345678` 修前 `66 81 C0 …`，
   NASM `66 05 …`。位置同 `ax`（`83` 之后、`81` 之前）。
2. **`$incdec gpr32` 必须新增**：`inc eax` 修前 `66 FF C0`，NASM `66 40`。
   带 `N64`——`40` 在 64 位模式是 REX 前缀。
3. **D6 的「既有特例路径补 `66` 即可」不成立**：`90 + r` 是两条数据行
   （`xchg gpr16,ax`/`xchg ax,gpr16`），宽度写死在类型词里，必须新增
   `xchg gpr32,eax`/`xchg eax,gpr32` 两行。连带 `bits 64` 的
   `xchg eax, r8d` 由 `44 87 C0` 变 `41 90`（更短，iced 一致）。
4. **类型词 `eax` 是新增项**：上述三条短形式要写成 `gpr32,eax`/`eax,imm`
   的定寄存器形式，`K_FIXREG` + `reg_w = 4`。
5. **既有断言改 5 处**：`add eax, 300` → `05 2C 01 00 00`；`and eax, 0xFF`
   → `25 FF…`；`xchg eax, r8d` → `41 90`；`bits 16` 的 `jmp eax`/
   `call dword [bx]` 从负例改正例；`push dword [bx]` 改正例并补
   `pop dword [bx]`。另有两处**文案**断言改（`bits 16` 的 `mov eax, es`
   改报 `operand 2 of 'mov' must be a memory operand`——32 位 `mov` 多了
   一个候选，同分时先命中 `gpr32,moffs32` 行，同为拒绝）。
6. **`N64` 必须进匹配阶段（仅 GPR）**：否则 `jmp m32` 先接走 `bits 64` 的
   `jmp [rax]`。`FIXED` 的 `n64` 留在发射阶段，否则 `push es` 文案退化。
7. **`far` 反向检查是既有静默错码**：加 `m32` 行后 `jmp far dword [bx]`
   静默编成 `66 FF 27`、`mov far word [bx], ax` 静默编成 `89 07`。新增
   `OPF_FAR_OK`（2048）给 `mfarld`（`les`/`lds`/`lfs` 的 `far` 可省）。
   放匹配层会退化成噪声文案，故放在 `emit_insn_form` 入口。
8. **32 位闸门是 3 处不是 1 处**：删掉 `enc_in_out` 那句硬报错后，
   `cpu 80286` + `in eax, dx` 静默编出 `66 ED`（自查发现）。判据收成
   `width_needs_i386()`，`emit_gpr_form`/`enc_in_out`/`enc_desc_rm`
   三处共用；描述符类的 32 位形式此前一直没有 CPU 门控，一并补上。

**回滚项（1 处）**

- **`push imm32`（`GPR.B16.NONE:68/n+id`）**：加后 `push 0xFFFF` 从
  `6A FF` 变 `68 FF FF`、`push 0x10000` 反而报错（NASM `6A FF` / `6A 00`）
  ——共享宽度（`gw`）的推导把立即数选宽了。已回滚，留待「立即数宽度
  择优」单独解决。

**顺带发现未修（与本卡无关）**

- `rep` 前缀顺序：`rep movsd` 在 `bits 16` 得 `F3 66 A5`，NASM `66 F3 A5`；
  `rep movsw` 在 `bits 64` 同样。
- 段前缀词：`es mov eax, [bx]` 在 `bits 16` 被拒、`bits 64` 接受。
