---
title: Matum TC-0189 交接单 — tatum Mach-O 目标文件未把 PC32 addend 回写节字节，RIP 相对内存操作数带尾随立即数时目标偏移 tail 字节
from: matum（TC-0189 / MAC-09）
to: tatum
date: 2026-12-28
---

# tatum Mach-O 目标文件 PC32 addend 未回写：`[rel sym]` + 立即数时偏移 tail 字节

## 1. 事实

在 macOS 11.7.11 x86_64 上用本仓当前 `tatum` / `tatum-link` 实测：任何带 **RIP 相对内存操作数（`[rel sym]` 或默认 RIP 的 `[sym]`）+ 尾随立即数** 的指令，落到全局符号的写入位置都偏移「立即数字节数」：

| 指令（`bits 64`，`value: dd 1234` 在 `.data`，`instructions` 在 `.text`） | 预期低字节 | 实测退出码（= 读回 `value` 低字节） |
| --- | --- | --- |
| `add dword [rel value], 1`（`83 /0 ib`，tail=1） | 211 | 210（写到 `value + 1`） |
| `add dword [rel value], 100000`（`81 /0 id`，tail=4） | 211 | 210（写到 `value + 4`） |
| `mov dword [rel value], 7`（`C7 /0 id`，tail=4） | 7 | 210（写到 `value + 4`） |
| `cmp/test/or/xor/and dword [rel value], imm`、`lock add dword [rel value], 1` | — | 同样偏移 tail |
| `mov ebx, dword [rel value]`（无尾随立即数） | 210 | 210（正确） |
| `add dword [rel value], eax`（寄存器源，无尾随立即数） | 211 | 211（正确） |
| `inc dword [rel value]`（无立即数） | 211 | 211（正确） |

在 `.mtm` 项目内同一根因直接表现为 `tests/asm/inline_asm` 运行输出 `1234 / 1490`（1234+256）而非 `1234 / 1235`；但根因在 tatum，不在 matum 内联汇编渲染。该缺陷是既有 tatum BUG-054（COFF64 REL32_1..5）的同源问题在 Mach-O 目标文件写入路径的残留。

## 2. 依据（路径 / 行号 / 提交号）

- 反汇编/实测证据（本机复现文件：`/tmp/mprobe9/add_dword_rel_1.s` 等）：`add dword [rel value], 1` 链后 `addl $0x1, 0xcea(%rip)` 的位移比 `mov ebx, dword [rel value]` 算出的 `value` 地址大 1；`add dword [rel value - 1], 1`（手工补偿）恢复为 211。
- Tatum assembler：`src/lang_asm_mem_encode.c:409-420` `resolve_rip_fixes()` 正确算 `addend = field - 4 - tail`（tail 由 `b->len - (pfx_len + fx->off + 4)` 得），并写入 `LANG_R_X86_64_PC32` 重定位。
- Tatum Mach-O writer：`src/lang_obj_macho.c:385-415`（重定位表写出段）只写 `r_address`/`r_info`，**未像 COFF/ELF32 那样把 `rel->addend` 回写到节字节**；`lang_obj_macho.c` 全文无 `addend` 引用。对照 `src/lang_obj_coff.c:217,243-262`（及 ELF32 的 `lang_obj_elf.c:339-412`）有显式 addend 回写。
- Tatum Mach-O linker：`src/link/link_macho.c:754-756`（及 32 位 `398-400`）从节字节读 `field` 后统一 `addend -= 4`；`link_macho.c:734-744` 只接受 `UNSIGNED` / `SIGNED` / `BRANCH`（rtype 0/1/2），不存在 SIGNED_1..4 的尾随立即数编码。
- 结果：assembler 放入 reloc 的 `-tail` 信息在 Mach-O 写出时丢失，linker 只能得到 `field - 4`，等价于 tail=0。对照 tatum 提交 `5db76ad9`（TC-368 / BUG-054）只修了 COFF64 路径的 `REL32_1..5` 与 MASM RIP，未覆盖 Mach-O writer。
- 同源说明：既有 COFF BUG-054 现象与本次完全一致（`add dword ptr [matum_g_value], 1` 把 1234 加 256 成 1490）；matum MAC-08 当时的 `compiler_pkg` 检查未暴露（MASM/COFF 路径已由 `5db76ad9` 修复）。

## 3. 请求事项

1. 在 tatum Mach-O 目标文件写出路径补齐 PC32 addend 处理，建议二选一：
   - **A（改动小）**：`src/lang_obj_macho.c` 写节数据前/时把 `LANG_R_X86_64_PC32` 字段按 addend 回写节字节（与 `lang_obj_coff.c` 的思路一致：`link_macho.c` 读字段后会再 `-4`，故 PC32 字段应写成 `field - tail`，即 `rel->addend + 4`；注意 32 位 i386 同一路径）；
   - **B（更贴 Mach-O 惯例）**：64 位 `macho_reloc_type()` 对 tail=1..4 发 `X86_64_RELOC_SIGNED_1..4`（rtype 5..8），并让 `link_macho.c` 接受并在 addend 中扣除对应 tail；32 位 i386 按 A 回写字段。
2. 补回归用例（tatum `tests/link/` 或单元测试）：`add dword [rel value], 1`、`mov dword [rel value], 7`、`add dword [rel value], 100000` 三种 tail 形态在 macho64 上运行读回 1235/7/100235；无尾随立即数的 `mov ebx, [rel value]` 不变。
3. 修复后在 `tatum/.ai/bug-log.md` 登记对应 BUG 并在完成后删除本交接单。

## 4. 验收建议（供 tatum 自测与 matum 复核）

- tatum 现有 `tests/link/macho64_e2e.py` 增加夹具（沿用 `value: dd 1234` + 退出码断言）；建议分别覆盖 tail=1（`83`）、tail=4（`81`/`C7`）、无 tail 三类的字节/运行验证。
- 全量回归：tatum Debug/Release ctest；重点 `tests/unit/test_lang_asm.c`、`tests/link/`。
- matum 侧复核（本仓已提交交接单并留证）：修复后移除 matum `src/backend/inline_asm.c` 中「Tatum 目标 `mem_sym + imm` 用 push r11/lea r11/[r11]/pop r11 重写」的临时规避（`MATUM-TC0189`），重跑 `python3 tools/test.py --compiler build/debug/matumc -c asm`（期望 12/12）与全量；并复核 matum 后端生成代码里既有 `mov dword [rel __matum_last_error], 0` 等 5 处 RIP+imm 形态（matum `.ai/bug-log.md` BUG-080 记录）不再写偏。

## 5. 回执方式

- 在 matum 仓 `.ai/inbox/` 新建回执文件：`TATUM-<任务卡号>-receipt-macho-pc32-addend-tail.md`，写明修复提交号/文件行号/回归结果；按惯例对方处理完删除本交接单。
- 若短期不修，请回执告知；matum 将把该规避与 BUG-080 风险保留在 `RISK-30` 中并在 MAC-10/11 前评估后端生成形态的规避方案。
