---
title: 既有编码/清单小问题清理（xchg 短形式、les 显式宽度、清单 seg:off）
adr_id: ADR-0030
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: true
---

# ADR-0030 既有编码/清单小问题清理

- **状态**：Accepted（用户 2026-11-19 在「下一步」卡片中选「零散小问题
  清理」）
- **日期**：2026-11-19
- **影响范围**：`tools/insns.dat`（`xchg` 两行）、`src/lang_insn_tables.h`
  （生成物）、`src/lang_asm.c`（`mfarld` 宽度校验）、清单渲染
  （`seg:off` 格式）、`tests/unit/test_lang_asm.c`、
  `tests/golden/expected/*`、`docs/syntax-v0.1.md` §9.7、
  `docs/03-requirements.md`（FR-79）、`docs/07-traceability.md`、
  `docs/design-insn-tables.md`、`development-{status,log}`、`plan/roadmap`
- **前置**：`docs/plan/roadmap.md` §11（批次流程）、
  `docs/syntax-v0.1.md` §9.7（刻意偏离清单）、ADR-0025（短形式择优先例）

## 1. 背景与问题

`development-status.md` 的「未完成事项」里长期挂着一批**已登记、未排期**
的小问题。用户 2026-11-19 选择清理它们。逐条实测（Release 构建 + NASM
3.02 对照）后，四条的真实性质差别很大：

| 现象 | 实测 | 性质 |
| --- | --- | --- |
| `xchg rax, rbx` | Tatum `48 87 D8`，NASM `48 93` | **真实长度差**（3 字节 vs 2 字节） |
| `les eax, dword [eax]` | Tatum 报 `operand size mismatch`，NASM 编 `C4 00` | **缺写法**（显式宽度被拒） |
| `xchg al, bl` | Tatum `86 D8`，NASM `86 C3` | 等价编码、**同长** |
| `rep movsw`（`bits 32`） | Tatum `F3 66 A5`，NASM `66 F3 A5` | 等价前缀序、**同长** |
| 清单 `seg:off` | `0x1234: 0x5678`（冒号后多一个空格） | 纯排版 |

## 2. 决策

### D1 做：`xchg r64, rN` 的短形式（`REX.W + 90+r`）

`90+r` 是 `xchg eAX, rN`，在长模式加 `REX.W` 即为 64 位形式
（`xchg rax, rbx` = `48 93`）。数据表原来只有 `gpr16,ax`/`ax,gpr16` 与
`gpr32,eax`/`eax,gpr32` 四行，64 位没有短形式，于是回落到 `87 /r`
（3 字节）。补两行 `gpr64,rax` / `rax,gpr64`，判据不变（仍是「一个操作数
必须是累加器」）。**这是真实的 1 字节收益**，与 ADR-0025 的短形式择优
同一条线。

### D2 做：`les`/`lds` 接受显式宽度词

`mfarld`（`les`/`lds` 的源）现在**固定**按 2 记宽度、且拒绝显式宽度词，
而 NASM 接受 `les eax, dword [eax]`。本仓的既有取向是「明确优先于隐式」
（写宽度词是推荐写法），却在这里拒收，属自相矛盾。

判据：显式宽度词**必须与目的寄存器宽度一致**（二者都表示远指针的偏移
尺寸）——`les eax, dword [eax]` 合法、`les ax, dword [eax]` 报
`operand size mismatch`。校验放在发射端（那里同时拿到目的宽度与源操作数，
匹配阶段只看单个操作数，判不了一致性）。

### D3 不做：`xchg` 的寄存器定向（`86 D8` vs `86 C3`）

两者都是 `xchg al, bl` 的合法编码，**同长、同义**，iced 解码结果相同。
改成 NASM 的定向要动**全部** `xchg reg, reg` 的字段分配（行序或发射端
交换），而收益只有一个比特位的相同。按「简单优先」保留偏离，已在
`syntax` §9.7 登记。

### D4 不做：`rep` 与 `66`/`67` 的前缀顺序

`F3 66 A5` 与 `66 F3 A5` 都是合法编码，语义完全相同。要让 `66` 出现在
`F3` 之前，必须把尺寸前缀的判定从各发射点（`emit_gpr_form`、`enc_desc_rm`、
`enc_in_out`…）**整体提到语句级**，与 `body_shift` 的重定位调整纠缠在
一起——动的是前缀骨架，收益只是字节序相同。不做。

### D5 做：清单 `seg:off` 去掉冒号后的空格

`0x1234: 0x5678` → `0x1234:0x5678`。纯排版，但它是清单里唯一一处与
通行写法（`seg:off`）不一致的地方。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| `xchg reg, reg` 全部改成「第一操作数进 reg 字段」 | 等价编码，动全部定向只为字节相同 |
| `rep` 前缀重排 | 要重构前缀发射与 `body_shift`，零语义收益 |
| `mfarld` 改成 `F_MEM_MODE`（宽随模式） | `les`/`lds` 的宽度由**目的寄存器**定，不是由模式定（`bits 32` 的 `les ax, [eax]` 仍是 m16:16），模式化会判错 |
| 顺带把 `xchg` 的 64 位短形式也用于 `bits 32` | `bits 32` 没有 `r64`，由 `gpr64` 类型词自身的模式校验挡掉，无需额外门控 |

## 4. 后果

**正面**

- 去掉一处真实的长度差（`xchg rax, rbx` 3 → 2 字节）；
- 显式宽度在 `les`/`lds` 上恢复可用，与「明确优先于隐式」一致；
- 清单排版统一；
- 偏离清单缩短两条（一条修掉、两条写明理由）。

**负面**

- `insns.dat` 改动触发重新生成与全量对拍（形式数 +2）；
- 清单 golden 期望文件要改一处（`seg:off` 行）；
- `rep`/`xchg` 定向两条从此是**有理由的保留**，不再是「待办」。

## 5. 不覆盖

- `rep` 前缀顺序（D4）。
- `xchg` reg-reg 定向（D3）。
- 清单统计信息（各段字节数、指令条数）——仍是可选增强，未排期。
- 宏展开语句标注「来自宏」。

## 6. 依据

- `tools/insns.dat`：`xchg` 四行（`90/o` 短形式与 `86`/`87` 的 `/s`、`/r`）、
  `les gprW,mfarld`。
- `tools/gen_insn_tables.py`：`mfarld` 类型词（`F_MEM_ONLY | F_NOSHARE |
  F_FAR_OK`，`mem_w = 2`）。
- `src/lang_asm.c`：`encode_insn` 的前缀组（`rep/lock` → 段超越 → `0x67`
  → 指令体里的 `0x66`/REX）与 `body_shift`。
- `docs/syntax-v0.1.md` §9.7 的偏离条目。
- 用户 2026-11-19 在「下一步」卡片中选「零散小问题清理」。
