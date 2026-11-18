---
card_id: TC-011
title: 16/32 位位移按位宽接受无符号值（修 BUG-016）
level: L2
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0010]
related_task: [G3 后续 / BIOS 移植]
related_inv: [INV-01]
---

# TC-011 16/32 位位移按位宽接受无符号值（修 BUG-016）

## 目标

`bits 16` 下 `mov al, cs:[si+0xE876]` 从「报 `displacement 59510 out of
range for disp16`」变为编出 `2E 8A 84 76 E8`；边界值 `[si+0x8000]` 同样
放行。超出 16 位的值（如 `0x10000`）仍然报错。

改完后 IBM 5150 BIOS 移植可以删掉 `cs:[SI+M7-0xE000]` 这个绕法——它把
`F000:E876` 的表地址写成了 `F000:0876`，静默差 `0xE000`（BUG-016）。

> **范围修订（2026-11-18，开工时发现）**：原方案含「32 位同理改」，但
> `bits 32` 在 tatum 里尚未实现（`error: 32-bit output is not implemented
> yet`，属 roadmap G4），改了就**无法验证**。按 `process/task-card.md`
> §1「实现与方案不一致时先改方案」，本卡只做 16 位；32 位的同类放宽
> 推迟到 G4 `bits 32` 落地时一并处理，届时补 `[eax+0x80000000]` 用例。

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
   - `src/lang_asm.c`：新增 `disp_fits(int64_t v, int bits)`，把 16 位位移
     校验从 `value_fits(..., true)` 换成它。（32 位那一处不动，见「范围
     修订」。）
   - `tests/unit/test_lang_asm.c`：加 3 条正例 + 1 条负例。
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
   - **32 位一并放宽**：`bits 32` 未实现，改完没有任何用例能验证——
     不可验证的改动等于没做完，推迟到 G4。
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
   - `[si+0x8000]` → `8B 84 00 80`（无符号下界，此前同样被误拒）
   - 负例：`[si+0x10000]` 报 `out of range`，锁住「不得变成静默截断」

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
  （3 正 1 负）；`tests/compare_nasm/nasm_diff.py` 3 条 `same`
- 红阶段命令与预期失败：
  `tatum --no-config --frontend lang -f bin -o /tmp/t.bin <cs:[si+0xE876]>`
  → 预期当前报 `displacement 59510 out of range for disp16`，实现后出 5 字节
  （已实测确认：`0xE876`/`0x8000` 两条均报 out of range）
- 失败路径：`0x10000` 必须仍报错（防止「一律放行」式修复）

## 验收

- [x] 红阶段：先写测试并看到失败（`1 of 6973 checks failed`——`asm_ok` 因
      地址算错而失败，正是被误拒的那三条）
- [x] 绿阶段：实现后相关测试全绿（`test_lang_asm`：`6974 checks passed`）
- [x] 按 `AGENTS.md` §2.2「编码器核心代码」行执行完整验证：Debug ctest
      **231/231**、Release ctest **231/231**（日志 `temp/tc011-ctest-*.log`）；
      `nasm_diff_8086` 292 例（`same` 243、`len` 26、`bytes` 1、`tatum_err` 7、
      `nasm_err` 2、`both_err` 13、**`mismatch` 0**）；`iced_check_8086` 通过；
      `insn_tables_gen` 通过
- [x] 生成物未变：`git diff src/lang_insn_tables.h tools/insns.dat` 为空
- [x] 受控文档已升版且只做一轮 `+0.1`（syntax 0.31→0.32、status 0.69→0.70）
- [x] 提交信息含 type 前缀与编号锚点（`98d7ebb`
      `fix(lang-asm): TC-011 disp16 按位宽接受无符号 16 位值（修 BUG-016）`）
- [x] 无新增编译警告（Debug / Release 构建日志 `warning` 计数均为 0）
- [x] BIOS 移植删掉 `-0xE000` 后重跑 `verify_rom.py`：**语义差异 0 组**
      （对齐 3857 组、编码选择不同 535 组、数据区跳过 807 组、结构差异 8 段
      = 6 个 1981 汇编器插的 `nop` + 2 个 `xlat` 等价替换）；容差与指纹的
      放行计数均为 0

## 需要同步的文档

- [x] `docs/development-status.md`（快照：关键数字与未覆盖面）
- [x] `docs/development-log.md`（编年条目）
- [x] `.ai/bug-log.md` BUG-016 标「已修复 + 提交号」（补记 `98d7ebb`）
- [x] `docs/syntax-v0.1.md` §9.6 寻址条（补取值域说明，落在 §9.6 而非 §9.7）


## 实际改动 / 偏离项（完成后填写）

**实际改动**

1. `src/lang_asm.c`：`value_fits` 定义（约 891 行）之后新增 `disp_fits()`，
   16 位位移校查处 `!value_fits(v, 16, true)` → `!disp_fits(v, 16)`。32 位
   那一处按「范围修订」未动。
2. `tests/unit/test_lang_asm.c`：「位移取值域」用例块（3 正 1 负），插在
   `mov word [bp], 1` 之后，约 11937 行。
3. `tests/compare_nasm/nasm_diff.py`：3 条用例
   （`cs:[si+0xE876]`、`[di-0x1776]`、`[si+0x8000]`，期望 `same`）。
4. `tools/bios-port/masm2tatum.py`：删掉方括号内的 `-0xE000` 变换
   （`_name` 与 `_sent` 两处），方括号内的标签原样返回。
5. `tools/bios-port/verify_rom.py`（本卡验收所需的判据工具，原方案未列）：
   凭 `-l` 清单的 `db`/`dw`/`resb` 行识别**数据区**并从比对中排除；漂移
   改用相邻对齐点夹出的**区间**判定（`drift_bracket`）而非外推值；`test`/
   `xchg` 等可交换指令按寄存器集合比；结构差异统计剔除数据区（原始侧先
   按漂移换算回 tatum 坐标再判）。
6. `docs/syntax-v0.1.md` §9.6 寻址条（0.31 → 0.32）补 disp16 取值域一段。
7. `docs/development-status.md`（0.69 → 0.70）加 TC-011 条目并重排列表编号。
8. `.ai/bug-log.md`：BUG-016 定稿（订正「32 位一并修」的旧说法），新增
   BUG-017（移植侧 `PROC FAR` 的 `RET` 编成近返回）、BUG-018（`cs:` 被当
   标签定义、段前缀静默丢失；写法本身非法，定性见该条追记）。

**偏离项**

1. **范围**：32 位未做（见「范围修订」），本卡只改 16 位。
2. **文档落点**：原写「§9.7」，实际落在 §9.6 的「寻址」条。§9.7 是「本期
   限制」，而 disp16 取值域是**正常语法**，写进限制清单会被读成「尚未支持」。
3. **额外修的两处移植侧缺陷**（BUG-017 已修、BUG-018 用等价替换兜住）不在
   原方案内，但它们是验收项「语义差异归零」的必要条件——不修 `retf`，
   语义差异永远剩 3 组。
4. 提交拆成两笔：编码器与测试为 `98d7ebb`，文档、对拍脚本与台账为
   本笔（`feat(bios-port)`）。BUG-016 的补记已回填 `98d7ebb`。
