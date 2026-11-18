---
card_id: TC-023
title: 80386 阶段四：32 位地址（S4）
level: L2
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0023]
related_task: [G4]
related_inv: [INV-01, INV-03, INV-06]
---

# TC-023 80386 阶段四：32 位地址（S4）

> **状态说明**：本卡 `Done`（2026-11-18 实施完成，四面验证全绿）。
> 定为 L2 的依据（`change-control.md` §1）：①「语言可见行为」——
> `bits 16` 下 `[eax]` 从「报错」变「可编」，`bits 64` 下 `[eax]` 同理；
> 地址寄存器组合的拒绝集与文案都变（ADR-0015 家族）；
> ②「编码字节」——新增 `0x67` 前缀，且它会重排前缀组，
> 影响所有含内存操作数的指令。

## 目标

补完 ADR-0020 §1.1 的 **S4**：`0x67` 地址尺寸前缀 + 32 位寻址。
基准是 NASM 3.02：

`bits 16`：

| 源码 | 期望字节 |
| --- | --- |
| `mov eax, [eax]` | `67 66 8B 00` |
| `mov eax, [ebx]` | `67 66 8B 03` |
| `mov eax, [eax+4]` | `67 66 8B 40 04` |
| `mov eax, [eax+ecx]` | `67 66 8B 04 08` |
| `mov eax, [eax+ecx*4]` | `67 66 8B 04 88` |
| `mov eax, [ecx*4]` | `67 66 8B 04 8D 00 00 00 00` |
| `mov eax, [esp]` | `67 66 8B 04 24` |
| `mov eax, [ebp]` | `67 66 8B 45 00` |
| `mov eax, [eax+0x1234]` | `67 66 8B 80 34 12 00 00` |
| `mov ax, [eax]` | `67 8B 00` |
| `mov byte [eax], 1` | `67 C6 00 01` |
| `lea eax, [eax+ecx*2]` | `67 66 8D 04 48` |
| `jmp [eax]` | `67 FF 20` |
| `mov eax, es:[eax]` | `26 67 66 8B 00` |
| `mov eax, [eax+esp]` | `67 66 8B 04 04` |
| `mov eax, [edi+esi*8+0x40]` | `67 66 8B 44 F7 40` |

`bits 64`：

| 源码 | 期望字节 |
| --- | --- |
| `mov rax, [eax]` | `67 48 8B 00` |
| `mov eax, [ebx+ecx*4]` | `67 8B 04 8B` |
| `mov rax, [eax+0x10]` | `67 48 8B 40 10` |

## 不变式

1. **地址尺寸由操作数决定**：有 base 取 base 宽度、无 base 取 index
   宽度、都没有取模式默认（`bits 16` → 16，否则 32）。
2. `0x67` 只有一个判据（地址尺寸 ≠ 模式默认尺寸），且**在语句级
   发射一次**，顺序 `rep/lock` → 段前缀 → `0x67` → `0x66` → REX。
3. `bits 16` 的 16 位寻址（`[bx]`/`[bp+si]`/`disp16`）**零字节变化**；
   `bits 64` 的 64 位寻址**零字节变化**。
4. `bits 16` 的 32 位地址要求 `cpu 386`；`bits 64` 的 32 位地址
   无额外门控。
5. 地址寄存器尺寸不可混用（`[bx+eax]` 拒绝）；`bits 16` 拒 64 位
   地址寄存器；`bits 64` 拒 16 位地址寄存器。
6. `[eax+esp]` 正确编成「base=esp、index=eax」；`esp`/`rsp` 作比例
   变址仍拒绝，但 `r12` 作变址必须放行。
7. **手写编码路径也发段前缀**（`sgdt fs:[bx]` → `64 0F 01 07`）。
8. `nasm_diff_8086`（303 例）与 `iced_check_8086`（276 例）零 mismatch。

## 改动清单

| 文件 | 改动 |
| --- | --- |
| `src/lang_asm.c` | 解析层地址寄存器校验；esp/rsp 交换；`code == 4` 判据；`mem_analyze` 的 `abits`；`want_addr_prefix`；`emit_seg_prefix` 上提到语句级；`emit_addr_prefix`；`shift` 归一化 |
| `tests/unit/test_lang_asm.c` | S4 正例 / 负例 / 门控 / 既有缺陷回归 |
| `tests/compare_nasm/` | 可选：`cpu 8086` 下 32 位地址的 `both_err` 用例 |
| `docs/syntax-v0.1.md` §9.6/§9.7 | 32 位地址小节；缺口收窄到 S5 |
| `docs/adr/README.md` | ADR-0023 索引行 |
| `docs/design-insn-tables.md` | 若涉及生成物则记；否则记「不涉及」 |
| `docs/development-{status,log}.md`、`.ai/sessions/` | 状态与批次记录 |

## 验收

- [x] §目标表 19 条字节全部与 NASM 3.02 一致（`lock` 位次除外，见 ADR §2 D2）
- [x] 不变式 1–8 全部成立
- [x] `bits 16`/`bits 64` 的既有寻址字节零变化
- [x] `test_lang_asm` 全绿（7586 → **7664**）
- [x] `nasm_diff_8086` **306** 例（新增 3 条 32 位地址锁定门控）、
      `iced_check_8086` 276 例，均零 mismatch
- [x] 完整 Debug 与 Release ctest 全通过（各 **232/232**）
- [x] 四道文档门禁通过；受控文档一轮 `+0.1`
- [x] ADR-0023 转 `Accepted`，`docs/adr/README.md` 索引行同步
- [x] 提交（`feat(lang-asm): TC-023 80386 32 位地址`）
- [x] 三处既有缺陷一并修掉（§1.2），并各有单测断言

## 推迟项

| 项 | 原因 |
| --- | --- |
| `bits 32` | S5（G4） |
| moffs 的 32 位地址（`67 66 A1 disp32`） | 缺「强制 32 位绝对地址」的写法；NASM 在这条上静默截断，不跟 |
| NASM 的「无基址变址」分解（`[eax*2]` → `[eax+eax]`） | 与 SDM 一致优先，本仓按 SIB base=101 + disp32 |
| `lock`/`rep` 与 `0x67` 的位次（NASM 把 67 放最前） | legacy 前缀无序；本仓口径是语句级前缀在前 |
| 16 位地址在 `bits 64` | 长模式没有 16 位寻址 |

## 实际改动 / 偏离项（完成后填写）

相对原案 4 处偏离，均记入 ADR-0023 §7，摘要：

1. **模式默认地址尺寸是 16/32/64 不是 16/32**：ADR 原表写「否则 32」，
   在 `bits 64` 上会让 `mov rax, [rbx]` 多发一个 `0x67`、
   `mov rax, [eax]` 反而不发。抽成 `mode_addr_bits(a)`。这也是
   「`want_addr_prefix` 与 `want_size_prefix` 同构但不能共用默认值」
   的注记（64 位模式下 64 vs 32）。
2. **`[reg*1]` 按基址编**（ADR 未提）：原先走无基址 SIB + disp32
   （8 字节），`[rax*1]` 现在是 `48 8B 00`；`[rsp*1]` 也从报错变为
   正确编码。
3. **段寄存器作地址寄存器有专属文案**：`segment registers cannot be
   used as address registers`（原先混在「必须是 bx/bp/si/di」里）。
4. **`bits 64`/`bits 16` 的地址寄存器文案各自拆成两条**（16 位地址
   在长模式 / 64 位地址在 16 位模式 / 宽度不符分别报不同文案）。

实施要点（本卡真正的机制改动）：

- **解析层**：`bits 16` 放行 32 位地址寄存器（拒 `r8d`+ 与 64 位）、
  `bits 64` 放行 32 位（拒 16 位）；尺寸一致性检查；`esp`/`rsp` 换到
  base 位；`(code & 7) == 4` 收窄成 `code == 4`（r12 是合法变址）；
  `scale == 1 && !base` 按基址编。
- **`mem_analyze`**：新增 `mem_addr_bits()`/`mode_addr_bits()`，
  分支条件由 `a->bits == 16` 改成 `abits == 16`——16 位 mod/rm 计算
  一行未改，32 位地址复用既有的 32/64 位表。
- **语句级前缀**：`emit_seg_prefix` 从 `enc_insn_db` 上提到
  `encode_insn`（手写路径这才有段前缀）；新增 `emit_addr_prefix`
  发 `0x67`；重定位偏移与 `resolve_rip_fixes` 的调整量由「有前缀 +1」
  改成实际的 `body_shift`。

三处顺带修掉的既有缺陷（都有单测钉住）：

| 缺陷 | 修前 | 修后 |
| --- | --- | --- |
| `[rax+rsp]` 静默丢变址 | `48 8B 04 20`（= `[rax]`） | `48 8B 04 04` |
| `[rax+r12*2]` 被误拒 | 报 `rsp/r12 cannot be an index register` | `4A 8B 04 60` |
| `sgdt fs:[bx]` 丢段前缀 | `0F 01 07` | `64 0F 01 07` |

数字：`test_lang_asm` 7586 → **7664**（+78）；`nasm_diff_8086`
303 → **306** 例（`same` 279 / `bytes` 1 / `tatum_err` 10 /
`both_err` 16）；`iced_check_8086` 276 例不变；`insns.dat` 未改
（2654 行 / 2262 形式全部不变，本段不动数据行）。
