---
card_id: TC-022
title: 80386 阶段三：控制/调试/测试寄存器（S3）
level: L2
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0022]
related_task: [G4]
related_inv: [INV-01, INV-03, INV-06]
---

# TC-022 80386 阶段三：控制/调试/测试寄存器（S3）

> **状态说明**：本卡 `Done`（2026-11-18 实施完成，四面验证全绿）。
> 定为 L2 的依据（`change-control.md` §1）：①「语言可见行为」——
> 20 个新寄存器名进入词法层，`cr0:` 一类标签从「可用」变「被拒」
> （ADR-0015 的拒绝集扩大）；②「生成物契约」——
> `src/lang_cpu_tables.h`（`RegDef` 三个新字段 + 20 条寄存器）与
> `src/lang_insn_tables.h`（三个新类型词 + 10 个形式）都要重生成。
> 不改语法结构。

## 目标

补完 ADR-0020 §1.1 的 **S3**：`mov` 与 CR/DR/TR 之间的传送。
基准是 NASM 3.02（`bits 16` + `cpu 386`；`bits 64` 无 `cpu` 限制）：

| 源码 | 期望字节 |
| --- | --- |
| `mov eax, cr0` | `0F 20 C0` |
| `mov ecx, cr3` | `0F 20 D9` |
| `mov eax, cr4` | `0F 20 E0` |
| `mov cr0, eax` | `0F 22 C0` |
| `mov cr3, ecx` | `0F 22 D9` |
| `mov eax, dr0` | `0F 21 C0` |
| `mov dr7, eax` | `0F 23 F8` |
| `mov eax, tr3` | `0F 24 D8` |
| `mov tr3, eax` | `0F 26 D8` |
| `mov tr7, eax` | `0F 26 F8` |

`bits 64`：

| 源码 | 期望字节 |
| --- | --- |
| `mov rax, cr0` | `0F 20 C0`（**无 REX.W**） |
| `mov cr0, rax` | `0F 22 C0` |
| `mov rax, cr8` | `44 0F 20 C0`（REX.R） |
| `mov cr8, rax` | `44 0F 22 C0` |
| `mov rax, dr0` / `mov dr0, rax` | `0F 21 C0` / `0F 23 C0` |

## 不变式

1. **`mov eax, cr0` 在 `bits 16` 不出现 `0x66`**（`N66`），
   **`mov rax, cr0` 在 `bits 64` 不出现 REX.W**（`D64`）。
2. 没有 16 位形式：`mov ax, cr0` 拒绝（两侧一致）。
3. 没有内存形式：`mov dword [bx], cr0` 拒绝（两侧一致）。
4. `bits 64` 的 `mov eax, cr0` 拒绝（`N64`）；`mov eax, tr3` 拒绝
   （TR 没有长模式形式）。
5. `cr8` 只在 64 位模式可用；`cr5`/`cr1` 不存在（ADR-0022 D5，与 SDM
   对齐、与 NASM 的宽松**刻意不同**）。
6. `nasm_diff_8086`（303 例）与 `iced_check_8086`（276 例）零 mismatch。
7. `cpu 8086`/`286` 下 CR/DR/TR 报寄存器级能力缺口，不静默发字节。
8. `0x66` 仍只有 `want_size_prefix()` 一个判据；32 位门控仍是
   `width_needs_i386()` 三处共用（ADR-0020 D1/D2 不退化）。

## 改动清单

| 文件 | 改动 |
| --- | --- |
| `tools/regs.dat` | 20 条：`cr0`–`cr4`、`cr8`（`c`）、`dr0`–`dr7`（`d`）、`tr3`–`tr7`（`t`） |
| `tools/gen_cpu_tables.py` | 标志字符 `c`/`d`/`t` 与 `RegDef` 三个新字段 |
| `src/lang_cpu_tables.h` | 重生成 |
| `tools/gen_insn_tables.py` | 类型词 `cr`/`dr`/`tr`（`K_CREG`/`K_DREG`/`K_TREG`），加入 `REG_TYPES` |
| `src/lang_insn_tables.h` | 重生成 |
| `src/lang_asm.c` | `OPK_CREG=12`/`OPK_DREG=13`/`OPK_TREG=14` 与三个匹配分支 |
| `tools/insns.dat` | 10 行 `mov`（`N66.N64` 的 `gpr32` 与 `D64` 的 `gpr64`） |
| `tests/unit/test_lang_asm.c` | S3 正例 / 负例 / 门控 / 不变式（+24 条） |
| `tests/check_insn_tables.py` | 1 非法（`cr,cr` 当 rm）+ 1 合法（`gpr32,cr` 旗标组合） |
| `docs/syntax-v0.1.md` §9.6/§9.7 | CR/DR/TR 小节；缺口收窄到 S4/S5；记 `cr5` 的刻意差异 |
| `docs/adr/README.md` | ADR-0022 索引行 |
| `docs/design-insn-tables.md` §5 | 实施记录（新寄存器类 + 三个 OPK） |
| `docs/development-{status,log}.md`、`.ai/sessions/` | 状态与批次记录 |

## 验收

- [x] §目标表 15 条字节全部与 NASM 3.02 一致
- [x] 不变式 1–5 全部成立（尤其 `66`/REX.W 的缺失）
- [x] `bits 16`/`bits 64` 既有字节零变化
- [x] `check_insn_tables.py`（15 拒 / 10 收）与 `gen_cpu_tables.py --check`
      （43 features / 61 cpus / 204 registers）通过
- [x] `test_lang_asm` 全绿（7538 → **7586**）
- [x] `nasm_diff_8086` 303 例、`iced_check_8086` 276 例零 mismatch
- [x] 完整 Debug 与 Release ctest 全通过（各 **232/232**）
- [x] 四道文档门禁通过；受控文档一轮 `+0.1`
- [x] ADR-0022 转 `Accepted`，`docs/adr/README.md` 索引行同步
- [x] 提交（`feat(lang-asm): TC-022 80386 控制/调试/测试寄存器`）
- [x] 与 NASM 的刻意差异（`tr0`/`cr1`/`cr5`）写进 `syntax-v0.1.md` §9.6

## 推迟项

| 项 | 原因 |
| --- | --- |
| `bits 32` | S5（G4） |
| `tr` 的「Pentium 起移除」 | `cpus.dat` 不表达「某代之后移除」 |
| `cr5`/`cr1` 等非 SDM 编号 | 刻意不收（ADR-0022 D5） |
| 32 位地址（`[eax]`、SIB） | S4 |

## 实际改动 / 偏离项（完成后填写）

相对原案 5 处偏离，均记入 ADR-0022 §7，摘要：

1. **`r32`/`r64` → `gpr32`/`gpr64`**：`match_vpath_desc` 的非向量寄存器
   分支只比对 `d->reg_w`、**不设置**共享宽度，`r32` 行 10 条全部报
   `operand size required for 'mov'`。既有的 `les`/`lds` 是靠 `D16` 兜底，
   CR/DR 没有那层。
2. **`MEM_TYPES` 扩 `gpr32`/`gpr64`**：`/s` 校验的语义是「能当 rm」而非
   「一定是内存」，`gpr32` 因 `F_REG_ONLY` 被漏掉，导致生成器报
   `store form (/s) requires the first operand to be memory-capable`。
   内存形式并未因此放开（`mem_w = 0` 仍拒）。
3. **`reg_cpu_allows` 文案分层**：原文案硬编码 `requires 80386 or later`，
   `cr8` 是 `x86-64` 会给出错诊断。i386 沿用原文案，其余走 `cpu_feat_name`。
4. **`n64` 文案择优判据收严**：原判据「有 `n64` 形式且操作数含 `r32`」
   在 `mov` 有了 cr 行后把 `bits 64` / `mov es, eax` 误判成
   `is not available in 64-bit mode`。改为忽略 `n64` 重跑
   `match_insn_op` + `insn_imm_selectable` 也成立才认定。
5. **名字集窄于 NASM**（D5 的落实结果）：`tr0`/`cr1`/`cr5` 报
   `undefined symbol`，NASM 会编出 `0F 24 C0` / `0F 20 C8` / `0F 20 E8`。
   53 条对拍里唯一的字节差异就是这一族。

顺带修掉的两处（TC-020 遗留）：

- `emit_gpr_form` 的 `cl` 尾操作数：`/s` 形式的最后一位若是 `cl`，
  发射端原先只跳过 `f->imm`，会把 `cl` 的编码号 1 当 reg 字段
  （`shld ax, bx, cl` 曾编成 `0F A5 C8`）。
- `emit_insn_form` 的 `far` 反向校验循环 `i < ol->n`（int vs unsigned）
  的 C4018 告警，改 `(unsigned)ol->n`。

数字：`regs.dat` 184 → **204** 寄存器；`insns.dat` 2644 → **2654** 行；
形式 2252 → **2262**；助记符 1056（不变）；类型词 77 → **80**；
`test_lang_asm` 7538 → **7586**。
