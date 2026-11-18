---
card_id: TC-011
title: 16/32 位位移按位宽接受无符号值（修 BUG-016）
level: L2
status: Draft
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0010]
related_task: [G3 后续 / BIOS 移植]
related_inv: [INV-01]
---

# TC-011 16/32 位位移按位宽接受无符号值（修 BUG-016）

## 目标

`bits 16` 下 `mov al, cs:[si+0xE876]` 从「报 `displacement 59510 out of
range for disp16`」变为编出 `2E 8A 84 76 E8`；`bits 32` 下对应的
`[eax+0xE876]` 同样放行。超出 16 位的值（如 `0x10000`）仍然报错。

改完后 IBM 5150 BIOS 移植可以删掉 `cs:[SI+M7-0xE000]` 这个绕法——它把
`F000:E876` 的表地址写成了 `F000:0876`，静默差 `0xE000`（BUG-016）。

## 依据

- 缺陷记录：`.ai/bug-log.md` BUG-016（现象、复现、危害、6 处受影响站点）
- 规范条款：SDM Vol.2 表 2-1/2-2——ModRM 的 `disp16` 是**无符号 16 位**
  字段；行内没有「必须 ≤ 0x7FFF」的约束
- 对拍基线：S-02 NASM 3.02 对同源码编出 `2E 8A 84 76 E8`，exit 0
  （`docs/reference/sources.md` S-02，仅作对拍不作标准）
- 设计章节：`docs/design-insn-tables.md` §2（GPR 编码规格）、
  `docs/05-high-level-design.md` 内存操作数分析
- ADR：ADR-0010（8086 编码正确性，Accepted）——本卡只改范围校验，不改
  编码选择策略

## 变更级别与理由

L2。判据：改动落在编码器的内存操作数分析路径，会影响「哪些源码能编过」，
属于 `change-control.md` §1 的「编码正确性」；不影响公共 API 与 CLI 契约，
不新增指令数据行，因此不动 ADR-0012 的决策结论。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `src/lang_asm.c`：新增 `disp_fits(int64_t v, int bits)`，把 16 位与
     32 位位移校验从 `value_fits(..., true)` 换成它。
   - `tests/unit/test_lang_asm.c`：加 3 条正例 + 2 条负例。
   - `tests/compare_nasm/nasm_diff.py`：加 3 条与 NASM 的对拍用例。
   - `tools/bios-port/masm2tatum.py`：删掉方括号内的 `-0xE000` 变换。
2. **取向**：**不修改 `value_fits` 本身**。它被立即数、`disp8`、分支位移
   多处共用，"有符号" 对 `disp8`（8086 的 disp8 是符号扩展）和立即数
   （`mov al, -1` 与 `mov al, 0xFF` 应当同宽）都是必需的语义。新增的
   `disp_fits` 只在「整个 16/32 位字段被原样写入」的位置使用：
   `disp_fits(v, n) = value_fits(v, n, true) || value_fits(v, n, false)`，
   即合法域 `[-2^(n-1), 2^n - 1]`。放在 `value_fits` 定义之后，只被
   16 位与 32 位两处调用。
3. **兼容性与影响面**：
   - 原本能编过的输入**字节零变化**——放开的只有原先报错的取值域
     （`0x8000`–`0xFFFF` / `0x80000000`–`0xFFFFFFFF`），这些值此前
     100% 报错，不可能有既有产物依赖。
   - 因此 Golden 字节不变、`iced_check_8086` 判据不变；`nasm_diff` 的
     `EXPECT=both_err` 里若有「靠 tatum 报错兜住」的用例需重新确认
     （已知没有：`nasm_diff` 的 `both_err` 全是语法/组合错误，不是范围）。
   - CLI、诊断文本、生成物（`lang_insn_tables.h`）均不变；本卡不碰
     `insns.dat`。
4. **被否决的方案与理由**：
   - **只放宽 16 位、32 位留到以后**：同一类判据留两套，下次会以「新
     bug」的面目再出现一次，且 32 位路径同样没有 SDM 依据。
   - **在表达式层把超范围值折算成有符号**（`v - 0x10000`）：会改变
     `dw 0xE876`、`mov ax, 0xE876` 这类**数据**的求值结果，破坏
     「立即数保持无符号」的既有行为，影响面远大于本缺陷。
   - **保留限制、让移植侧绕开**：即 BUG-016 现状——绕法静默算出错地址，
     已用语义级对拍证伪，不可接受。
   - **把限制改成「一律不校验」**：`0x10000` 这类真越界会被静默截断，
     属于同类缺陷的另一种形态。
5. **验证方式**：用例与期望值来源逐条写清，不写「与 NASM 一致」这种
   判据（BUG-015 的教训）：
   - `cs:[si+0xE876]` → `2E 8A 84 76 E8`，依据 SDM disp16 定义 + iced
     解码回读 disp = `0xE876` + NASM 3.02 同字节（三重一致）
   - `[di-0x1776]` → `8A 85 8A E8`（负值路径不回退）
   - `bits 32` `[eax+0xE876]` → `8B 80 76 E8 00 00`（disp32 形式）
   - 负例：`[si+0x10000]` 报 `out of range`；`[si+0x8000]` 出 `00 80`
     （`0x8000` 是有符号最小值，两侧都该通过，锁住边界）

## 允许改动的文件（白名单）

- `src/lang_asm.c`
- `tests/unit/test_lang_asm.c`
- `tests/compare_nasm/nasm_diff.py`
- `tools/bios-port/masm2tatum.py`
- `docs/syntax-v0.1.md`（若需在 §9.7 补一句 16 位位移的取值域）
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/bug-log.md`（BUG-016 勾「已修复」）

## 明确禁止

- 不得改 `tools/insns.dat` 与生成物 `src/lang_insn_tables.h`（本卡不动指令数据）
- 不得改 `value_fits` 的既有语义（`disp8`、立即数依赖它）
- 不得为通过用例而放宽到「不校验」
- 通用禁止项见 `AGENTS.md` §8

## 测试计划（先于实现填写）

- 新增/修改的测试：`tests/unit/test_lang_asm.c` 的「位移取值域」小节
  （3 正 2 负）；`tests/compare_nasm/nasm_diff.py` 3 条 `same`
- 红阶段命令与预期失败：
  `tatum --no-config --frontend lang -f bin -o /tmp/t.bin <cs:[si+0xE876]>`
  → 预期当前报 `displacement 59510 out of range for disp16`，实现后出 5 字节
- 失败路径：`0x10000` 必须仍报错（防止「一律放行」式修复）

## 验收

- [ ] 红阶段：先写测试并看到失败（记录命令 + 失败数）
- [ ] 绿阶段：实现后相关测试全绿（记录命令 + 通过数）
- [ ] 按 `AGENTS.md` §2.2「编码/指令表」行执行完整验证（Debug + Release
      ctest、`nasm_diff_8086`、`iced_check_8086`、`check_insn_tables.py`）
- [ ] 生成物未变（本卡不涉生成器）；`git diff src/lang_insn_tables.h` 为空
- [ ] 受控文档已升版且本卡只做一轮 `+0.1`
- [ ] 提交信息含 type 前缀与编号锚点
- [ ] 无新增编译警告
- [ ] BIOS 移植删掉 `-0xE000` 后重跑 `verify_rom.py`，语义差异逐条复核

## 需要同步的文档

- [ ] `docs/development-status.md`（快照：关键数字与未覆盖面）
- [ ] `docs/development-log.md`（编年条目）
- [ ] `.ai/bug-log.md` BUG-016 标「已修复 + 提交号」
- [ ] `docs/syntax-v0.1.md` §9.7（若补充取值域说明）

## 实际改动 / 偏离项（完成后填写）

（待实现）
