---
card_id: TC-068
title: `8C` 的内存形式收回 `m16`（BUG-023 修复）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-20
related_adr: [ADR-0018, ADR-0054]
related_task: [P8]
related_inv: [INV-01]
---

# TC-068 `8C` 的内存形式收回 `m16`

> **L2**：只动 `tools/insns.dat` 两行的类型词 + 一处 C 侧注释 + 单测。
> 不改匹配器逻辑、不改生成器（`r32/m16` / `r64/m16` 两个类型词都已存在）。

## 背景

TC-067 按 ADR-0018 D3 给 `8C` 补了 `r32/m32,sreg` / `r64/m64,sreg` 两行，
于是 `mov dword [rax], es` / `mov qword [rax], es` 被接受并产生 `8C 00` /
`48 8C 00`。BUG-023 记录这两条「标注不生效」——用户写 `dword` 却只写 2 字节。

**根因是形式声明错了，不是「标注被忽略」**：`8C /r` 的内存目的在硬件上恒为
2 字节，与 `66` / `REX.W` 无关。ADR-0018 D3 当年按「写出宽度就是操作数尺寸」
把 `8E` 侧的 `r32/m16` 写成了 `8C` 侧的 `r32/m32`——同一 ADR 的两个方向不同构。

## 判据（硬件实测，不引第三方解码器）

探针 `temp/masm/hwprobe/`（ml64 发原始字节 + C 驱动填 `0xFF` 读回）：

| 字节 | 目的 | 结果 |
| --- | --- | --- |
| `8C 00` | `[rcx]` | `2B 00 FF FF …`（**只写 2 字节**） |
| `66 8C 00` | `[rcx]` | 同上 |
| `48 8C 00` | `[rcx]` | 同上 |
| `8C C0` | `eax`（RAX 预置全 F） | `00…00 2B`（写 32 位，零扩展） |
| `66 8C C0` | `ax` | `FF…FF 00 2B`（只写 16 位） |
| `48 8C C0` | `rax` | `00…00 2B`（写 64 位） |

即：**寄存器目的按操作数尺寸写 16/32/64 位，内存目的恒 16 位**。这正是
AMD APM 的 `r16/m16` / `r32/m16` / `r64/m16` 记法，与 `8E` 侧 TC-067 已用的
形式**同构**。Intel SDM 对 `8C` 只列 `r/m16` 与 `REX.W + r/m64` 两行，中间
的 32 位档就是靠 AMD 的 `r32/m16` 补上的。

## 目标

| 源码（`bits 64`） | 现状 | 目标 |
| --- | --- | --- |
| `mov [rax], es` | `66 8C 00` | 不变 |
| `mov word [rax], es` | `66 8C 00` | 不变 |
| `mov dword [rax], es` | `8C 00` | **报错**（宽度标注与 `m16` 冲突） |
| `mov qword [rax], es` | `48 8C 00` | **报错** |
| `mov eax, es` / `mov rax, es` | `8C C0` / `48 8C C0` | 不变 |
| `bits 32` `mov dword [eax], es` | `8C 00` | **报错** |

## 落法

1. `tools/insns.dat`：`r32/m32,sreg` → `r32/m16,sreg`、`r64/m64,sreg` →
   `r64/m16,sreg`；行序不动（`r16/m16` 仍在前，裸内存归属靠它）。
2. `src/lang_asm.c`：`OPK_SREG` 与 `emit_gpr_form` 的注释删掉「`mov dword
   [rax], es` = `8C 00`」一类举例（逻辑不动：`rd->mem_w > 0` 对 `m16` 仍成立）。
3. 单测：`mov dword/qword [rax], es` 由 `asm_ok` 改 `asm_fail`（`bits 64` 与
   `bits 32` 各一条）；ADR-0054 D2 的见证套件补 `mov word [rax], es`、
   `mov dword [rax], es`（负例）、`mov eax, ebx`（方向位）。
4. 反汇编用例：`8C 00` / `48 8C 00` 的期望文本随形式声明变化，按实测更新，
   并要求往返成立。

## 测试计划

- `test_lang_asm`：上表 6 条 + `bits 16` 全族零变化 + `8E` 方向零变化。
- `test_lang_disasm`：`8C 00` / `48 8C 00` / `66 8C 00` 三条按新声明更新，
  并跑全量往返确认 `bad` 不上升。
- `nasm_diff`：NASM 本来就拒收 `mov dword [rax], es`，修复后与 NASM 一致，
  原先的 `bytes` 例外要删。
- ctest Debug / Release 全绿；五道文档门禁全绿。

## 验收

- [ ] `mov dword [rax], es` / `mov qword [rax], es` 报错，文案说明宽度不符
- [ ] `mov [rax], es` / `mov word [rax], es` 仍 `66 8C 00`
- [ ] 寄存器目的三条字节零变化
- [ ] 全量往返 `bad` 不高于 12
- [ ] ADR-0018 D3 就地订正；BUG-023 结案

## 验收结果

- [x] `mov dword [rax], es` / `mov qword [rax], es` 报错，文案说明宽度不符
- [x] `mov [rax], es` / `mov word [rax], es` 仍 `66 8C 00`
- [x] 寄存器目的三条字节零变化
- [x] 全量往返 `bad` 不高于 12（实测 2704 / 12，`ok` 因新增见证用例 +3）
- [x] ADR-0018 D3 就地订正；BUG-023 结案

**实测（`--frontend lang -f bin`，2026-11-20T14:35:00+08:00）**

| 源码 | 字节 / 诊断 |
| --- | --- |
| `bits 64` `mov [rax], es` | `66 8C 00` |
| `bits 64` `mov word [rax], es` | `66 8C 00` |
| `bits 64` `mov dword [rax], es` | `error: operand 1 of 'mov' must be a 2-byte memory operand (explicit size is 4 bytes)` |
| `bits 64` `mov qword [rax], es` | 同上（`8 bytes`） |
| `bits 64` `mov eax, es` / `mov rax, es` | `8C C0` / `48 8C C0` |
| `bits 32` `mov dword [eax], es` | 报错（同上） |
| `bits 64` `mov es, eax` / `mov es, rax` | `8E C0` / `8E C0` |

**计数**：类型词 83、形式 2462、助记符 1204（均不变）；`test_lang_asm`
8530 → **8546**；`test_lang_disasm` 检查数 1500 → **1494**（两条 db 用例
跳过往返三连断言，用例数不变）；全量往返 2701 → **2704** / `bad` **12**。

## 偏离项

1. **生成器要加一行 `MEM_TYPES`**。卡里写「不改生成器」，实际 `/s` 校验的
   `MEM_TYPES` 集合没有 `r64/m16`（`r32/m16` 有），生成器直接拒绝。只加集合
   成员，不改生成逻辑，形式数不变。
2. **反汇编必须整条退 `db`**（原方案只写了「按实测更新期望文本」）。若按
   `mov word [rax], es` 输出，重编会多一个 `66`（2 → 3 字节），往返断裂。
   新增 `store_mem_width_differs()`（判据「`/s` + 内存目的 + 类型词两侧宽度
   不等」），并把「汇编不出」的字节数（`unrep_len`）带进 `db` 路径——否则
   `8C 00` 只会 db 掉 1 字节，后续字节被误解析成 `add`。
   **判据必须排除向量类型词**（`flags` 的 `OPF_VEC`/`OPF_VEC_ANY`）：
   `movss xmm/m32, xmm` 的两侧宽度也不等（16/4），但它的宽度由 `F3` 与
   `m32` 定、`gw` 不参与，`movss [rax], xmm0` 照常可往返。首版漏了这条，
   把整个 SSE / MMX 存储族误判成「汇编不出」，已补三条护栏用例
   （`movss` / `movd mm` / `movlps`）钉住。
3. **诊断要连带改**。收回 `m16` 后 `mov dword [rax], es` 落到 `best_pos`
   机制，报「operand 2 of 'mov' must be a 16/32/64-bit general register」
   （命中的是 `mov gprW, imm` 一类在 pos 1 才失配的形式），与真实原因无关。
   加 `width_op` 让宽度冲突优先，并用 `form_matches_kinds_only` 限定「其余
   操作数种类都对」——否则 `mov dword [bx], cr0`（真错在 cr0）会被抢报成
   宽度问题。
4. **ADR-0018 §1.1/§1.2 的旧断言被硬件推翻**（超出本卡范围但必须订正）：
   「`8C 00` 写 4 字节」不成立，因此 NASM 的 `8C 00` **不是缺陷**，当年
   是读了 iced 的 `Code` 名（`MOV_rm32_Sreg`）而漏看同一实现的
   `memory_size = 2`。据此撤回 ADR-0054 0.3 的「同一 iced 码 = 等价」。

