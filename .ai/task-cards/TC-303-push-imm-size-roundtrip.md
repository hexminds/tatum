---
card_id: TC-303
title: push imm 的操作数尺寸表达与反汇编往返
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-10
confirmed: 2026-12-10
related_adr: [ADR-0215]
related_task: ADR-0214 D5 / ADR-0181 D6 的 push imm 往返缺口
related_inv: [INV-01, INV-02, INV-03, INV-07]
---

# TC-303 `push imm` 的操作数尺寸表达与反汇编往返

## 目标

1. 默认方言支持 `push word/dword/qword <imm>`：宽度前缀是**操作数尺寸**，
   语义与 NASM 方言一致（D1）。
2. 让 `strict word` / `strict qword` 在 `push imm` 的 `iz` 形式上可用，
   用于钉住 `68` 的字段宽度（D2）。
3. 反汇编对带 `0x66` 的 `6A/68` 输出尺寸词，必要时叠加 `strict`，
   使 `66 6A 01`、`66 68 01 00`、`66 68 34 12` 均能逐字节重编（D3）。
4. 解析器只对存在 `STK` 形式的助记符放行立即数宽度前缀，其余助记符
   保持 `AS055`（D4）。

## 依据

- 规范条款：`docs/syntax-v0.1.md` §9.5/§9.7、
  `docs/design-disassembler.md` §8.1；INV-01/INV-03/INV-07
- ADR：ADR-0215（批准后必须为 Accepted）、ADR-0214 D1/D5、
  ADR-0181 D6、ADR-0025 D2/D3、ADR-0054 D8、ADR-0074 D3
- 取证：NASM 3.02 `-f bin` 与 `tatum --disasm` 实测（ADR-0215 §2，
  临时探针不入库）

## 变更级别与理由

L2：改变语言可见的解析行为（默认方言放行 `push word` 等）与反汇编
输出文本（`--disasm` / `tatum-dbg` 的 `U`）。需要 Accepted ADR。不涉及
数据表、生成物契约、新诊断码或 CLI 选项。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `src/lang_asm_internal.h`：`Asm` 增加语句级标志
     `unsigned char imm_w_stk`（注释指向 ADR-0215 D4）。
   - `src/lang_asm_parse.c`：`parse_operand()` 的 `AS055` 判据改为
     「默认方言且该语句不是 STK 形式」；寄存器操作数的拒绝保持。
   - `src/lang_asm_encode.c`：
     - `asm_body()` 在 `parse_operands()` 之前用
       `insn_db_lookup(head->text)` 扫描 `f->stk` 设置 `imm_w_stk`；
     - 新增内部辅助 `stk_decl_w()`（`decl_w` 优先，其次默认方言的
       `width`，`strict` 不计入操作数尺寸）；
     - `insn_imm_selectable()`：`iz` + 操作数尺寸声明按 D1 取字段宽；
       `iz` + `strict` 按 D2 放行 2/4/8（8 只在 64 位）；`ibs` 的值域
       目标宽度也读操作数尺寸声明；
     - `emit_gpr_form()`：STK 分支分开处理操作数尺寸声明（含
       `AS185`/`AS281`）与 `strict` 字段宽度（`strict qword` 非 64 位
       `AS185`）。
   - `src/lang_disasm_render.c`：`render_imm()` 对 `f->stk && c->has66`
     输出 `word ` / `dword `；与 `imm_short` 的 `strict` 合并，只写一次。
   - `tests/unit/test_lang_asm.c`：默认方言的尺寸断言与负例。
   - `tests/unit/test_lang_disasm.c`：三模式 `66 6A/68` 的解码文本
     与往返用例。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：`tc303-*`（`strict
     word/dword/qword` 与 NASM 逐字节对比）。
   - 文档：`docs/adr/0215-…`（新）、`docs/adr/README.md`、
     ADR-0214 D5、ADR-0181 D6、`docs/syntax-v0.1.md`、
     `docs/design-disassembler.md` §8.1、
     `docs/development-status.md`、`docs/development-log.md`、
     `.ai/handoff-practices.md`、`.ai/sessions/`、本卡。

2. **取向**：尺寸语义仍由数据行的 `STK` 声明，编码器只按 `f->stk`
   分支（INV-03）。解析器放行同样以形式表为唯一依据，不写死助记符。
   `strict` 的既有词义（立即数字段宽度）不变；`0x66` 仍由
   `want_size_prefix()` 按最终 `width` 发射。

3. **兼容性与影响面**：无声明写法的字节、`-O0/-O1` 档位规则、
   NASM 方言既有字节零变化。变化的是：默认方言新增
   `push word/dword/qword <imm>` 与 `push strict word/qword <imm>`；
   `AS055` 对这些写法不再出现；反汇编带 `0x66` 的 `push imm` 文本
   多出尺寸词。诊断码数量不变；数据表/生成物不变；矩阵条数增加。

4. **被否决的方案与理由**：见 ADR-0215 §4（只让 `strict` 表达尺寸、
   反汇编输出 NASM 专用文本、全面放行立即数宽度前缀、恢复
   `B16/B32/B64` 三行、对 `66 68` 一律加 `strict`）。

5. **验证方式**：期望字节全部来自 NASM 3.02 `-f bin` 实测与
   `tatum --disasm` 现测；解码文本用例进 `test_lang_disasm.c` 的
   往返判据（解码文本 + 重编字节）；`tc303-*` 矩阵与 NASM 逐字节
   对比；iced-x86 对拍沿用 `iced_check_8086`。编码器核心改动按
   AGENTS §2.2 跑完整 Debug/Release CTest。

## 允许改动的文件（白名单）

- `src/lang_asm_internal.h`、`src/lang_asm_parse.c`、
  `src/lang_asm_encode.c`、`src/lang_disasm_render.c`
- `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/adr/0215-push-imm-size-syntax-roundtrip.md`（新）、
  `docs/adr/README.md`、`docs/adr/0214-push-imm-operand-size.md`、
  `docs/adr/0181-apx-rex2-push-pop.md`
- `docs/syntax-v0.1.md`、`docs/design-disassembler.md`、
  `docs/development-status.md`、`docs/development-log.md`
- `.ai/handoff-practices.md`、`.ai/sessions/`、本卡

## 明确禁止

- 按助记符/操作码在 C 里硬编码 `push` 规则；改 `tools/insns.dat` 或
  手改生成物。
- 放宽所有助记符的立即数宽度前缀（`add eax, word 1` 仍须 `AS055`）。
- 让 `strict dword` 在 64 位报 `AS281`（既有合法行为，见 D2）。
- 引入 NASM 的静默截断；改无声明写法的默认字节。
- 未获提交授权前 git commit/push。

## 测试计划（先于实现填写）

- 新增/修改：
  - `test_lang_asm.c`：`bits 16/32/64` × `word/dword/qword` 的裸宽度
    字节断言；`strict word/qword` 在 `iz` 上的字节断言；
    `push dword`（64 位）→ `AS281`、`push qword`（16/32 位）→
    `AS185`；`add eax, word 1` 仍 `AS055`；`push word [rax]` 不变。
  - `test_lang_disasm.c`：`{16,"66 6A 01","push dword 0x1"}`、
    `{32,"66 6A 01","push word 0x1"}`、
    `{64,"66 6A 01","push word 0x1"}`、
    `{64,"66 68 01 00","push strict word 0x1"}`、
    `{64,"66 68 34 12","push word 0x1234"}`、
    `{16,"66 68 78 56 34 12","push dword 0x12345678"}` 等（`_rt` 全部
    参与往返）。
  - `nasm_syntax_matrix.py`：约 8 条 `tc303-*`，覆盖 `strict
    word/dword/qword` 与裸宽度。
- 红阶段命令与预期失败：
  - `ctest --test-dir build -C Debug -R 'test_lang_asm|test_lang_disasm'
    --output-on-failure` → 新增断言失败（`AS055`/文本缺尺寸词）。
  - `python tests/compare_nasm/nasm_syntax_matrix.py --tatum
    build/bin/Debug/tatum.exe --filter tc303` → 新条目 `tatum_err`。
- 两趟一致性：`push word sym` 等含符号写法两趟宽度一致（尺寸来自
  声明，不依赖求值结果）。

## 验收

- [ ] 红阶段：先写测试并看到失败（记录命令 + 失败数）
- [ ] 绿阶段：实现后相关测试全绿（记录命令 + 通过数）
- [ ] 按 AGENTS §2.2「编码器核心代码」执行：模块测试 +
      完整 Debug/Release CTest
- [ ] `nasm_diff` / `iced_check` 矩阵全过（新增 `tc303-*` 无 `gap`
      误标）
- [ ] 反汇编既有用例零回退；无新增编译警告
- [ ] 受控文档已升版；本卡只做一轮 `+0.1`
- [ ] 未获提交授权前不 git commit/push

## 需要同步的文档

- [ ] `docs/adr/0215-push-imm-size-syntax-roundtrip.md`（状态转 Accepted）
- [ ] `docs/adr/README.md`（索引行与版本）
- [ ] `docs/adr/0214-push-imm-operand-size.md` D5（缺口关闭并指向 ADR-0215）
- [ ] `docs/adr/0181-apx-rex2-push-pop.md` D6/§6（往返缺口关闭）
- [ ] `docs/syntax-v0.1.md` §9.5/§9.7（默认方言的 `push imm` 尺寸写法）
- [ ] `docs/design-disassembler.md` §8.1（`push` 不再扩大边界）
- [ ] `docs/development-status.md`（矩阵条数、缺口行）
- [ ] `docs/development-log.md`（编年条目）
- [ ] `.ai/handoff-practices.md`、交接记录（`.ai/sessions/`）

## 实际改动 / 偏离项（完成后填写）

**实际改动**

- `src/lang_asm_internal.h`：`Asm` 新增 `imm_w_stk`（语句级、每句重设）。
- `src/lang_asm_parse.c`：`AS055` 判据改为「默认方言且该语句不是 STK
  形式」；寄存器操作数（`x87`/GPR）带前缀仍拒绝。
- `src/lang_asm_encode.c`：新增 `mn_has_stk()` / `stk_decl_w()`；
  `asm_body()` 在 `parse_operands()` 前设置标志；`insn_imm_selectable()`
  分离操作数尺寸声明与 `strict` 字段宽度；`emit_gpr_form()` 按同一来源
  决定 `width` 并报 `AS185`/`AS281`。
- `src/lang_disasm_render.c`：`render_imm()` 对 `f->stk && has66` 按
  `c->opsz` 输出尺寸词，与 `imm_short` 的 `strict` 合并。
- 测试：`test_lang_asm` 14615→**14651** checks；`test_lang_disasm`
  11115→**11175** checks；矩阵 2269→**2277**（新增 8 条 `tc303-*`
  全部逐字节相同）。

**偏离项**

- `docs/diagnostics.md` 与 `src/diag_codes_table.h` 属生成物：新增一个
  `AS185` 调用点使调用点 925→926，按 INV-02 重新生成（码数仍 522）。
  白名单未列 `docs/diagnostics.md`，在此登记。
- `docs/adr/0214` 与 `docs/adr/0181` 只追加缺口关闭说明与指向
  ADR-0215，不改原决策正文。
- 未新增诊断码；`AS055` 文案不变（放行条件变，文案仍准确）。

**验收勾选**

- [x] 红阶段：`test_lang_asm` 15 项失败、`test_lang_disasm` 解码/往返失败
- [x] 绿阶段：`test_lang_asm` 14651、`test_lang_disasm` 11175
- [x] 完整 Debug/Release CTest 各 287/287
- [x] 矩阵 2277 条（2163 通过、2112 逐字节相同、不符 0）
- [x] 反汇编既有用例零回退；零新增编译警告
- [x] 受控文档已升版（7 份）；本卡 0.1→0.2
- [x] 未提交（未获授权）
