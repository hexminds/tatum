---
card_id: TC-024
title: 80386 阶段五 A：bits 32 模式地基（S5a）
level: L2
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0024]
related_task: [G4]
related_inv: [INV-01, INV-03, INV-06]
---

# TC-024 80386 阶段五 A：bits 32 模式地基（S5a）

> **状态说明**：本卡 `Done`（2026-11-18 开工，同日收口；ADR-0024 §6
> 把 S5 拆成 S5a/S5b 两张卡，本卡是 S5a）。
> 定为 L2 的依据（`change-control.md` §1）：①「语言可见行为」——
> `bits` 伪指令接受新取值、多个诊断文案随模式变化、段超越在
> `bits 32` 从「拒绝」变「可用」；②「编码字节」——默认操作数/地址
> 尺寸与分支位移全变；③「生成物契约」——`InsnForm` 新增 `B32` 字段。

## 目标

让 `bits 32` 从「直接报未实现」变成**能编 32 位代码的模式**。
基准是 NASM 3.02（`-f bin`），ADR-0024 §1.1 的 20 条：

| 源码 | 期望字节 |
| --- | --- |
| `mov eax, ebx` | `89 D8` |
| `mov ax, bx` | `66 89 D8` |
| `mov [eax], ax` | `66 89 00` |
| `add eax, 1` | `83 C0 01` |
| `inc eax` | `40` |
| `push eax` | `50` |
| `push 0x1234` | `68 34 12 00 00` |
| `in eax, dx` | `ED` |
| `mov eax, cr0` | `0F 20 C0` |
| `smsw eax` | `0F 01 E0` |
| `movsd` | `A5` |
| `movsw` | `66 A5` |
| `mov al, [bx]` | `67 8A 07` |
| `mov ax, [bx+si]` | `67 66 8B 00` |
| `mov eax, es:[eax]` | `26 8B 00` |
| `lfs eax, [eax]` | `0F B4 00` |
| `mov eax, [eax+ecx*4+8]` | `8B 44 88 08` |
| `pusha` / `popa` | `60` / `61` |
| `push fs` | `0F A0` |
| `mov eax, ebx` + `mov ax, bx` 连写 | `89 D8 66 89 D8` |

## 不变式

1. **`bits 16` 与 `bits 64` 的字节零变化**（7664 项单测、306 例对拍、
   276 例 iced 回读全部零差异）。
2. `bits 32` 的默认操作数尺寸 32、默认地址尺寸 32、无 REX：
   `mov eax, ebx` 无 `66`、`mov ax, bx` 有 `66`、`[bx]` 有 `0x67`。
3. 64 位操作数与 64 位寄存器在 `bits 32` 一律拒绝（不得静默丢位）：
   `mov rax, rbx`、`mov r8d, eax`、`movsq`、`[rax]`。
4. `rel`（RIP 相对）在 `bits 32` 拒绝——它是 64 位模式专属。
5. 段超越（`es:[eax]`）与段前缀词（`cs movsb`）在 `bits 32` 可用。
6. `push imm` 在 `bits 32` 用 `68 id`（经新增的 `B32` 旗标）。
7. `pusha`/`popa` 是**模式默认宽度**（`bits 32` 为 `60`/`61`），与
   `pushf`/`popf` 同一口径；`bits 16` 字节不变。
8. `bits 32` 只在 `-f bin` 可用；`-f elf64` 报错。
9. 诊断文案按实际模式说「in 32-bit mode」，不出现「非 16 位即 64 位」。

## 改动清单

| 文件 | 改动 |
| --- | --- |
| `src/lang_asm.c` | `bits` 接受 32 + 格式约束；`build_rex`/`rel`/`enc_string`/宽度 8 判据改三态；解析层地址寄存器三套；段超越与段前缀词放行；文案按模式拼 |
| `tools/gen_insn_tables.py` | `B32` 旗标（正则、字段、互斥检查） |
| `tools/insns.dat` | `push imm` 加 `68 id` 一行；`pusha`/`popa` 去掉 `o16` |
| `src/lang_insn_tables.h` | 重生成 |
| `tests/unit/test_lang_asm.c` | S5a 正例 / 负例 / 回归 |
| `docs/syntax-v0.1.md` §9.6/§9.7 | `bits 32` 小节；缺口收窄到 S5b |
| `docs/plan/roadmap.md` | G4 状态（S5a 完成 / S5b 待做） |
| `docs/adr/README.md` | ADR-0024 索引行 |
| `docs/development-{status,log}.md`、`.ai/sessions/` | 状态与批次记录 |

## 验收

- [x] §目标表 20 条字节与 NASM 3.02 一致（22 例逐例独立目录，含 2 条负例）
- [x] 不变式 1–9 全部成立
- [x] `bits 16`/`bits 64` 既有字节零变化（`jcxz` 家族在 `bits 64` 由静默错码改为报错，见 BUG-020）
- [x] `check_insn_tables.py` 与 `gen_cpu_tables.py --check` 通过
- [x] `test_lang_asm` 全绿（7664 → **7764**）
- [x] `nasm_diff_8086` 306 例、`iced_check_8086` 276 例零 mismatch
- [x] 完整 Debug 与 Release ctest 全通过（各 232/232）
- [x] 四道文档门禁通过；受控文档一轮 `+0.1`
- [x] ADR-0024 转 `Accepted`（S5a 部分），索引行同步
- [x] 提交（`feat(lang-asm): TC-024 bits 32 模式地基`）

## 推迟项（S5b / 独立 ADR）

| 项 | 原因 |
| --- | --- |
| moffs 的 32 位偏移（`A1 id`） | 需给 `MOFFS` 加 `B32` 行并按模式取偏移宽度（S5b） |
| 远指针的 `seg:off32` | 现有 `ptr1616` 只表达 16 位偏移（S5b） |
| `bits 32` 的清单地址列 | 现按 `bits == 16 ? 4 : 8` 走，32 位也取 8 列，够用（S5b 复核） |
| ELF32 输出格式 | ADR-0024 D1：独立输出格式工作 |

## 实际改动 / 偏离项（完成后填写）

### 改动（按文件）

- `src/lang_asm.c`
  - `bits` 接受 32（`unsupported bit width %d (use 16, 32 or 64)`）；
    `bits 32` 与 `bits 16` 一样只支持 flat binary。
  - `build_rex` 首分支、`rel` 门控、`enc_string` 宽度 8、两处
    「64 位操作数」拒绝：判据由 `a->bits == 16` 改 `a->bits != 64`，
    文案改 `in %d-bit mode`。
  - 解析层地址寄存器校验重构成「`bits 64` 一套 / 其它一套」；
    段超越与段前缀词的判据改 `a->bits == 64` 拒绝。
  - 匹配侧加 `f->b32` 过滤；新增 `mode_skip`（BUG-021 修复）。
  - `emit_branch_form` 加 `ia`（指令级地址尺寸）与 `0x67` 发射，
    函数签名加 `const InsnDef *d` 以报出助记符。
- `tools/gen_insn_tables.py`：`B32` 旗标（`ENC_GPR_RE`、白名单、
  `Form.b32`、`InsnForm.b32`）；`BR.A16|A32|A64` 限定 + `Form.ia`、
  `InsnForm.ia`；`ia` 只允许 `BR.sjmp`。
- `tools/insns.dat`：`push imm` 加 `68 id` 行（`B32`）；
  `pusha`/`popa` 去 `o16`；`jcxz` 加 `A16`、新增 `jecxz`（`A32`，i386）
  与 `jrcxz`（`A64`）；`les`/`lds` 由 `r16,B16,D16` 改 `gprW,N64`。
- `src/lang_insn_tables.h`：重生成（1043 → **1058** 助记符，
  2262 → **2265** 形式）。
- `tests/unit/test_lang_asm.c`：S5a 段 60 余条断言（正例 40、负例 10、
  回归 6）；既有 3 条断言随文案/放行改写。

### 偏离与实施中的发现

1. **`jcxz` 一族的地址尺寸（BUG-020）**：ADR-0024 没预见 `E3` 的计数
   寄存器由助记符固定。偏离前 `bits 32` 的 `jcxz` 编成 `E3`（= `jecxz`）、
   `bits 64` 的 `jcxz` 编成 `E3`（= `jrcxz`），两处都是静默错码。
   新增 `BR.A16/A32/A64` 限定与 `InsnForm.ia` 修掉，并补 `jecxz`/`jrcxz`
   两个助记符。代价：`bits 64` 的 `jcxz` 由「静默编成 `E3`」改为报错
   （`jcxz` 在长模式无编码），属缺陷修复。
2. **`les`/`lds` 在 `bits 32` 完全不可用**：原行带 `B16`。`C4`/`C5` 在
   32 位模式是合法 LES/LDS（VEX 只在 64 位模式占用这两个字节），改成
   `gprW,N64` 后三模式正确。
3. **BUG-021：唯一形式被模式门控排除时静默零字节输出**。`les ax, [bx]`
   在 `bits 32` 只发出一个 `0x67`、`bits 64` 什么都不发，两者 rc 都是 0。
   根因是兜底走 `expect_nops`，个数「对得上」时它直接返回 `true`。
   加 `mode_skip` 标记后报 `instruction 'x' is not available in N-bit mode`。
4. **短形式择优缺口未修**（ADR-0024 §7.4）：`add al, 1`/`test al, 1`/
   `inc ax`/`shl eax, 1`/`xchg ax, cx` 在 `bits 32` 比 NASM 长 1 字节，
   根因是同一批 `B16` 限定，`bits 64` 至今相同。统一处理会改 `bits 64`
   的字节，须独立开卡。
5. **`smsw ax` 在 `bits 32` 与 NASM 不一致是 NASM 的缺陷**（漏 `0x66`，
   BUG-015 家族）；tatum 按 SDM。`arpl`/`lar`/`lsl` 在任何模式下都缺，
   属 80286 的既有缺口，与 `bits 32` 无关。

### 验证（2026-11-19 凌晨）

| 项 | 结果 |
| --- | --- |
| 目标表 22 例（每例独立目录，与 NASM 3.02 逐字节） | 22/22 一致 |
| 逐例 sweep（207 例，`bits 32`） | 196 例字节相同；11 例差异全部可解释（5 例短形式择优、1 例 NASM 缺陷、3 例 286 缺口、1 例 moffs 归 S5b、1 例 `8C` BUG-015） |
| `test_lang_asm` | 7664 → **7764** 全过 |
| `nasm_diff_8086` / `iced_check_8086` | 306 / 276 例零 mismatch |
| ctest | Debug **232/232**、Release **232/232** |
| 四道文档门禁 | 全绿 |
