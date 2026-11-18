---
card_id: TC-025
title: 80386 阶段五 B：bits 32 边角（S5b）
level: L2
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0024]
related_task: [G4]
related_inv: [INV-01, INV-03, INV-06]
---

# TC-025 80386 阶段五 B：`bits 32` 边角（S5b）

> **状态说明**：本卡 `Done`（用户 2026-11-18 选「继续 S5b」授权开工，
> 同日收口）。
> ADR-0024 §6 把 S5 拆成 S5a（TC-024，已 `Done`）与本卡 S5b。
> 定为 L2 的依据（`change-control.md` §1）：①「语言可见行为」——
> `bits 32` 新增远指针 `seg:off32`、远间接各宽度写法，两条既有报错
> 变合法；②「编码字节」——`bits 32` 的 `mov eax, [0x1234]` 由 7 字节
> ModRM 变 5 字节 moffs、`bits 64` 的 `jmp far [rax]` 由报错变 `48 FF 28`；
> ③「生成物契约」——类型词 `ptr1616` 改名 `ptrfar`、`mfar` 语义改宽。

## 目标

补齐 `bits 32` 模式下三处「模式决定宽度」的边角，基准仍是 NASM 3.02
（`-f bin`）：

| 源码 | 模式 | 现状 | 目标字节 |
| --- | --- | --- | --- |
| `mov eax, [0x1234]` | `bits 32` | `8B 04 25 34 12 00 00`（ModRM 退化） | `A1 34 12 00 00` |
| `mov ax, [0x1234]` | `bits 32` | `66 8B 04 25 ...`（7 字节） | `66 A1 34 12 00 00` |
| `mov al, [0x1234]` | `bits 32` | `8A 04 25 ...` | `A0 34 12 00 00` |
| `mov [0x1234], eax` | `bits 32` | `89 04 25 ...` | `A3 34 12 00 00` |
| `jmp 0x1234:0x56789ABC` | `bits 32` | 报错 `far pointer is only available in 16-bit mode` | `EA BC 9A 78 56 34 12` |
| `call 0x1234:0x56789ABC` | `bits 32` | 同上 | `9A BC 9A 78 56 34 12` |
| `jmp far [eax]` | `bits 32` | 报错 `'jmp' has no far form for this operand` | `FF 28` |
| `call far [eax]` | `bits 32` | 同名报错 | `FF 18` |
| `jmp far word [eax]` | `bits 32` | 报错 | `66 FF 28` |
| `jmp far dword [bx]` | `bits 16` | 报错 | `66 FF 2F` |
| `jmp far [rax]` | `bits 64` | 报错 | `48 FF 28` |
| `jmp far qword [bx]` | `bits 16` | 报错 | 报错（保持） |
| `jmp far word [rax]` | `bits 64` | 报错 | 报错（保持） |

## 不变式

1. **`bits 16` 与 `bits 64` 的既有字节零变化**（例外只允许「原来报错、
   现在能编」的三类：`bits 16` 的 `far dword`、`bits 32` 全线、
   `bits 64` 的 `far [mem]`）。`bits 64` 的 moffs **不得**启用
   （NASM 在长模式不走 `A1`，tatum 现在也走 ModRM，字节必须不变）。
2. moffs 的偏移宽度 = 模式默认地址尺寸：`bits 16` 2 字节、`bits 32`
   4 字节；值域按该宽度（`bits 16` 仍是 `-0x8000..0xFFFF`）。
3. moffs 的 `0x66` 由 `want_size_prefix()` 单点判定，不再有
   `o32 && bits == 16` 这个专属分支。
4. 远指针：`EA`/`9A` 后是**偏移在前、段在后**；偏移宽度随模式
   （16 位 2 字节、32 位 4 字节），段恒 2 字节；两者都必须是常量。
5. 远间接（`FF /5`、`FF /3`）的操作数宽度 = 显式宽度优先，缺省按
   模式默认（16→m16:16、32→m16:32、64→m16:64）；显式宽度的合法性
   按模式判：8 只在 `bits 64`、2 不在 `bits 64`、4 三模式都行。
6. 单行数据 + 模式内宽度变化，**不得**靠「同签名多行 + 模式旗标」
   表达（生成器的重复行检查不看模式旗标，会直接判重复行）。
7. 诊断按实际模式说话（`in 32-bit mode`），不新增「非 16 位即 64 位」。

## 设计要点

| 项 | 做法 |
| --- | --- |
| moffs 的模式门控 | 6 行去掉 `B16` 与 `o32`、统一加 `n64`；匹配侧让 `n64` 对 `kind == 8` 生效（原先只对 `kind == 4`），`bits 64` 回落到 ModRM，字节不变 |
| moffs 的偏移宽度 | `emit_moffs_form` 按 `a->bits` 取 2/4，值域用 `disp_fits(v, bits*8)` |
| 远指针类型词 | `ptr1616` 改名 **`ptrfar`**（原名只描述 16 位偏移，现在随模式），`FAR.<opc>` 校验同步 |
| 远指针的偏移宽度 | `emit_far_form` 按 `a->bits` 取 2/4；解析层门控由 `bits != 16` 改 `bits == 64` 拒绝 |
| 远间接的宽度 | `mfar` 的 `mem_w` 由 2 改 **-2（任意）** 并加新标志 **`F_MEM_MODE`**；行去掉 `B16`/`D16`。发射端：显式宽度优先、缺省取模式默认，并按模式校验 |
| 清单地址列 | 复核后确认 `bits == 16 ? 4 : 8` 已正确（32 位地址要 8 位十六进制），只补测试与文档说明 |

## 改动清单

| 文件 | 改动 |
| --- | --- |
| `tools/gen_insn_tables.py` | `F_MEM_MODE = 4096`；`ptr1616` → `ptrfar`；`mfar` 改 `mem_w = -2` + 新标志；`ENC_MOFFS_RE` 改 `MOFFS[.n64].<opc>`（去 `o32`）；`FAR` 的操作数校验改名 |
| `tools/insns.dat` | 6 条 MOFFS 行改 `MOFFS.n64.*`；`jmp`/`call` 的 `mfar` 行去 `D16`/`B16`；`ptr1616` → `ptrfar`；头部规格说明同步 |
| `src/lang_insn_tables.h` | 重生成 |
| `src/lang_asm.c` | `OPF_MEM_MODE` 的匹配与宽度解析；`n64` 覆盖 `kind == 8`；`emit_moffs_form` / `emit_far_form` 按模式取偏移宽度；远指针解析门控改 `bits == 64` |
| `tests/unit/test_lang_asm.c` | 改 2 条既有断言（`bits 16 jmp far dword [bx]` 现在合法）；新增 S5b 正例/负例/回归 |
| `docs/adr/0024-bits-32.md` | 追加 §8（S5b 的实施决定与偏离） |
| `docs/syntax-v0.1.md` | §9.6 的 `bits 32` 小节补 moffs/远指针/远间接；§9.7 缺口表收窄 |
| `docs/design-insn-tables.md` | 类型词表 `ptr1616` → `ptrfar`、`mfar` 语义、§5 小节 |
| `docs/03-requirements.md`、`07-traceability.md` | FR-67 的类型词语义、FR-75 补 S5b 覆盖面 |
| `docs/plan/roadmap.md`、`development-{status,log}.md`、`.ai/sessions/` | G4 收口与批次记录 |

## 验收

- [x] §目标表 13 条与 NASM 3.02 逐字节一致（每例独立目录）
- [x] 不变式 1–7 全部成立
- [x] `bits 16`/`bits 64` 既有用例字节零变化（除「原报错变可编」的三类）
- [x] `check_insn_tables.py` 与 `gen_cpu_tables.py --check` 通过
- [x] `test_lang_asm` 全绿（7764 → **7810**）
- [x] `nasm_diff_8086` 306 例、`iced_check_8086` 276 例零 mismatch
- [x] 完整 Debug 与 Release ctest 全通过（各 232/232）
- [x] 四道文档门禁通过；受控文档一轮 `+0.1`
- [x] 提交（`feat(lang-asm): TC-025 bits 32 边角`）并推送

## 推迟项

| 项 | 原因 |
| --- | --- |
| `bits 64` 的 moffs（`A1` + 8 字节偏移） | NASM 在长模式不用 moffs，启用会改 `bits 64` 字节，且属独立取舍 |
| `bits 32` 的短形式择优 | ADR-0024 §7.4：与 `push imm32` 同一件事，须独立开卡 |
| 80286 的 `arpl`/`lar`/`lsl` | 不在 ADR-0020 五段范围 |
| ELF32 输出格式 | ADR-0024 D1 |

## 实际改动（完成后填写）

### 按文件

- `tools/gen_insn_tables.py`
  - `F_MEM_MODE = 4096`（新标志，配 `mem_w = -2` 使用）、类型词注释同步。
  - `ptr1616` → **`ptrfar`**（C 侧 `INSN_OP_PTRFAR`），`FAR.<opc>` 的操作数
    校验同步改名。
  - `mfar`：`mem_w` 2 → **-2**，flags 加 `F_MEM_MODE`。
  - `ENC_MOFFS_RE` 改为 `^MOFFS\.(?:(n64)\.)?([0-9A-Fa-f]{2})$`（去 `o32`
    与 `B16`，加 `n64`），删掉「`moffs32` 必须配 `o32`」的校验。
- `tools/insns.dat`
  - 6 条 MOFFS 行：`MOFFS.o32.B16.*` / `MOFFS.B16.*` → `MOFFS.n64.*`。
  - `jmp`/`call` 的 `mfar` 行去 `D16`/`B16`（`GPR.NONE:FF/5`、`:FF/3`）。
  - `ptr1616` → `ptrfar`（两行）。
- `src/lang_asm.c`
  - `OPF_MEM_MODE = 4096`；`match_vpath_desc` 里该标志只否掉 `byte`
    （远指针没有 8 位形式），并注明「模式合法性留给发射期」。
  - 匹配循环的 `n64` 判定由 `kind == 4` 扩到 `(kind == 4 || kind == 8)`
    ——MOFFS 在长模式回落 ModRM，字节不变。
  - `emit_gpr_form`：新增 OPF_MEM_MODE 的宽度解析（显式宽度优先、缺省
    16→2 / 32→4 / 64→8；`word` 在 64 位、`qword` 在非 64 位分别报错）。
  - `emit_moffs_form`：偏移宽度按模式取 2/4，值域改 `disp_fits()`，
    `0x66` 改走 `want_size_prefix(a, mem_w)`（`o32` 分支删除）。
  - `emit_far_form`：偏移宽度按模式取 2/4（段恒 2），值域按宽度分两档。
  - 远指针解析门控：`bits != 16` → `bits == 64`，文案
    `far pointer is not available in 64-bit mode`。
- `src/lang_insn_tables.h`：重生成（1058 助记符 / 2265 形式 / 类型词 80）。
- `tests/unit/test_lang_asm.c`：S5b 段 18 正例 + 3 负例 + 5 条清单断言；
  改 2 条既有断言（`bits 16 jmp far dword [bx]` 现在合法、远指针 64 位
  文案改写）。
- `tests/check_insn_tables.py`：两条 MOFFS 用例换成「不再接受 `o32`/`B16`」
  与「`n64` 落盘」。
- 文档：ADR-0024 §8（新节，version 0.2 → 0.3）、`syntax-v0.1.md`
  §9.6/§9.7、`design-insn-tables.md`（类型词表、`want_size_prefix` 段、
  §5 新小节、G4 行）、`03-requirements.md`（FR-67 / FR-75）、
  `07-traceability.md`、`plan/roadmap.md`、`development-{status,log}.md`。

### 实施偏离与发现

1. **moffs 不能用「加 `B32` 行」实现**：生成器的重复行检查只看「操作数
   签名 + 立即数码」，`B16` 与 `B32` 两行同签名会被判重复。改成单行 +
   发射端按模式取宽度，并把 `n64` 的匹配期覆盖面扩到 `kind == 8`。
2. **`o32` 可以整体去掉**：它此前唯一作用是「`bits 16` 才发 `0x66`」，
   改走 `want_size_prefix()` 后与其它形式合流（`moffs16` 在 `bits 32`
   自动得到 `66`）。数据层少一个只服务单行的前缀。
3. **远间接的三个宽度 + 显式覆盖无法用固定 `mem_w` 表达**：改 `mem_w = -2`
   加 `F_MEM_MODE`，宽度解析放在 `emit_gpr_form`（那里有 `a->bits`）。
   匹配期拿不到模式，故只否 `byte`。
4. **连带把两条「原来报错」写成合法**：`bits 16` 的 `jmp far dword [bx]`
   （`66 FF 2F`）与 `bits 64` 的 `jmp far [rax]`（`48 FF 28`），都与
   NASM 3.02 一致，属缺口修复；相应改了 2 条既有断言。
5. **清单冒号后多一个空格是既有问题**：`jmp 0x1234: 0x5678`（16/32 位
   都有）。地址列宽本身正确（`bits 16` 4 位、32/64 位 8 位），本轮只补
   测试与文档，冒号空格登记进 `development-status.md` 的遗留表。
6. **`jmp far byte [bx]` 的诊断文案仍是「must be an immediate operand」**
   （MATCH_WIDTH 走到既有兜底，与改动前一致）——既有的噪声文案，未在本卡
   处理。

### 验证

| 项 | 结果 |
| --- | --- |
| §目标表 13 条（每例独立目录，与 NASM 3.02 逐字节） | 13/13 一致 |
| `test_lang_asm` | 7764 → **7810** 全过 |
| `nasm_diff_8086` / `iced_check_8086` | 306 / 276 例零 mismatch |
| ctest | Debug **232/232**、Release **232/232** |
| `check_insn_tables.py` | 生成物一致、15 条非法行拒绝、10 条合法行接受 |
| 四道文档门禁 | 全绿 |
