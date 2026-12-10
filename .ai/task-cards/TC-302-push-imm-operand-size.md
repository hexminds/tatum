---
card_id: TC-302
title: 补 push imm 的显式操作数尺寸（word/dword/qword）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-10
confirmed: 2026-12-10
related_adr: [ADR-0214]
related_task: ADR-0181 D6 / ADR-0213 §6 的 push imm 0x66 缺口
related_inv: [INV-01, INV-02, INV-03, INV-07]
---

# TC-302 补 `push imm` 的显式操作数尺寸（word/dword/qword）

## 目标

`--syntax=nasm` 下 `push byte/word/dword/qword <imm>` 按 ADR-0214 D1 的
尺寸表编码，四类偏差全部收口：

- `bits 16` 的 `push dword <imm>` 发 `66`（`66 6A/68 …`）；
- `bits 32`/`bits 64` 的 `push word <imm>` 发 `66`；
- `push word 0x1234` 等不再误报 `AS105`；
- `push qword` 在 16/32 位报 `AS185`，`push dword` 在 64 位报 `AS281`。

`-O2` 默认档的既有 `push`（无声明）字节不变；`-O0`/`-O1` 仍按 ADR-0213
的档位规则（短形式只在 `-O1`+ 可选）。

## 依据

- 规范条款：`docs/syntax-v0.1.md`（NASM 方言的宽度声明）、
  ADR-0074 D3（`decl_w`）、INV-01/INV-03/INV-07
- 设计章节：`docs/design-insn-tables.md`（GPR 旗标与立即数后缀）
- ADR：ADR-0214（批准后必须为 Accepted）、ADR-0025 D2/D3、
  ADR-0181 D6、ADR-0213 §6
- 取证：NASM 3.02 `-f bin` 实测（`temp/pushprobe/probe*.py`，不入库）

## 变更级别与理由

L2：改变语言可见的编码字节（`0x66` 与立即数字段宽度）以及两条既有的
静默接受路径（`push qword` 在 16/32 位、`push dword` 在 64 位改为报错）。
需要 Accepted ADR。默认档的无声明写法字节不变，不属 L3。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `tools/insns.dat`：两条 `push imm` 行加 `STK`（`GPR.R2OK.STK.NONE`）。
   - `tools/gen_insn_tables.py`：`ENC_GPR_RE` 认 `STK`，生成
     `InsnForm.stk` 字段与初始化器；`InsnForm` 注释补语义。
   - `src/lang_insn_tables.h`：重新生成，不手改。
   - `src/lang_asm_encode.c`：
     - `insn_imm_selectable()`：`f->stk` 时按 ADR-0214 D1 解释 `decl_w`
       （`iz` 的候选字段宽、`ibs` 的值域目标宽度）；
     - `emit_gpr_form()`：`f->stk` 且给了 `decl_w` 时把 `width` 设为
       声明值（`qword` 设 4 以免发 `REX.W`），`qword` 在非 64 位报
       `AS185`，`dword` 在 64 位报 `AS281`。
   - `src/diag_codes.def`：新增 `AS281`；重新生成
     `src/diag_codes_table.h` 与 `docs/diagnostics.md`。
   - `tests/unit/test_lang_asm.c`：新增三模式 × 四声明的字节断言、
     短/长形式与值域断言、两条拒收断言。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc302-*` 用例，
     逐字节相同者默认 `same`；NASM 截断或 NASM 自身矛盾的写法登记
     `gap:`；两侧都拒的登记 `nasm_err`。
   - 文档：ADR-0214（新）、ADR-0074 §4.2、ADR-0181 D6、ADR-0213 §6、
     `docs/adr/README.md`、`docs/syntax-v0.1.md`、
     `docs/design-insn-tables.md`、`docs/external-tools/nasm-bugs.md`
     （BUG-055）、`docs/development-status.md`、`docs/development-log.md`、
     `.ai/handoff-practices.md`、`.ai/sessions/`、本卡。

2. **取向**：宽度声明对 `push imm` 是**操作数尺寸**，由数据行的 `STK`
   旗标声明；编码器只按 `f->stk` 分支，不按助记符/操作码特判。`0x66`
   仍由既有 `want_size_prefix()` 按最终 `width` 发射；值域仍走既有
   `check_value()`，不引入 NASM 的静默截断。`qword` 的字段上限 32 位，
   所以内部操作数宽度取 4，避免 `REX.W`。

3. **兼容性与影响面**：无声明写法的字节、默认档产物、Golden 与既有
   矩阵条目零变化；变化的是显式 `byte/word/dword/qword` 的字节，以及
   `push qword`（16/32 位）与 `push dword`（64 位）从静默接受到报错。
   `InsnForm` 增加一个零值安全的字段；形式数/助记符数/能力键数不变。
   反汇编与往返不变（ADR-0214 D5）。

4. **被否决的方案与理由**：见 ADR-0214 §4（按助记符特判、恢复
   B16/B32/B64 三行、`qword` 直接用 width 8 发 `REX.W`、复制 NASM 的
   `dword`-in-64 行为、本批连同反汇编一起做、用 `strict word` 表达
   `0x66`）。

5. **验证方式**：期望值全部来自 NASM 3.02 `-f bin` 实测（ADR-0214 §2）；
   逐字节核对用 `nasm_syntax_matrix.py` 与 `iced_check_8086`；数据表改动
   跑 `check_insn_tables.py`；诊断改动跑 `diag_codes_check`。

## 允许改动的文件（白名单）

- `tools/insns.dat`、`tools/gen_insn_tables.py`
- `src/lang_insn_tables.h`（仅重新生成）
- `src/lang_asm_encode.c`
- `src/diag_codes.def`、`src/diag_codes_table.h`（后者仅重新生成）
- `docs/diagnostics.md`（仅重新生成）
- `tests/unit/test_lang_asm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/adr/0214-push-imm-operand-size.md`（新）、`docs/adr/README.md`、
  `docs/adr/0074-nasm-syntax-mode.md`、`docs/adr/0181-apx-rex2-push-pop.md`、
  `docs/adr/0213-opt-levels.md`
- `docs/syntax-v0.1.md`、`docs/design-insn-tables.md`、
  `docs/external-tools/nasm-bugs.md`、`docs/development-status.md`、
  `docs/development-log.md`
- `.ai/handoff-practices.md`、`.ai/sessions/`、本卡

## 明确禁止

- 手改 `src/lang_insn_tables.h`、`src/diag_codes_table.h` 或
  `docs/diagnostics.md`；按助记符/操作码在 C 里硬编码 `push` 规则。
- 改变无声明 `push imm` 在默认档的字节，或改变 `-O0`/`-O1` 的既有档位规则。
- 引入 NASM 的静默截断（`push word 0x12345678`、`push qword 0x100000000`）。
- 本批修反汇编渲染/往返；删除或放宽既有矩阵负例。
- 未获提交授权前 git commit/push。

## 测试计划（先于实现填写）

- 新增/修改：
  - `test_lang_asm.c`：`bits 16/32/64` × `byte/word/dword/qword` 的
    短/长形式断言（约 30 条），以及 `push dword`（64 位）→ `AS281`、
    `push qword`（16/32 位）→ `AS185`、`push word 0x12345678`（32 位）
    → `AS023`。
  - `nasm_syntax_matrix.py`：约 20 条 `tc302-*`，`same` 为主，
    NASM 截断/自身矛盾的条目登记 `gap:`。
- 红阶段命令与预期失败：
  - `python tests/unit/test_lang_asm.c` 不可直接跑；构建后执行
    `ctest --test-dir build -C Debug -R test_lang_asm --output-on-failure`
    → 新增断言失败（`66` 缺失、`AS105`）。
  - `python tests/compare_nasm/nasm_syntax_matrix.py --tatum
    build/bin/Debug/tatum.exe --filter tc302` → 多数条目判 `tatum_err`。
- 两趟一致性：符号立即数（`push dword sym` bits 16）两趟长度一致；
  含符号时不做值域结论，由发射阶段兜底。

## 验收

- [x] 红阶段：先写测试并看到失败（记录命令 + 失败数）
- [x] 绿阶段：实现后相关测试全绿（记录命令 + 通过数）
- [x] 按 `AGENTS.md` §2.2「指令数据行/编码表」与「编码器核心代码」两行
      执行：重新生成 + `check_insn_tables.py` + 矩阵 + NASM/iced 逐字节核对 +
      完整 Debug/Release CTest
- [x] `diag_codes_check` 通过（新增 `AS281` 有调用点、文档同步）
- [x] 反汇编既有用例零回退；无新增编译警告
- [x] 受控文档已升版且本卡只做一轮 `+0.1`
- [x] 未获提交授权前不 git commit/push

## 需要同步的文档

- [x] `docs/adr/0214-push-imm-operand-size.md`（状态转 Accepted）
- [x] `docs/adr/README.md`（索引行与版本）
- [x] `docs/adr/0074-nasm-syntax-mode.md` §4.2 / §4.3（`decl_w` 行）
- [x] `docs/adr/0181-apx-rex2-push-pop.md` D6（缺口移出并指向 ADR-0214）
- [x] `docs/adr/0213-opt-levels.md` §6（`bits 16` 的 `push dword` 纳入矩阵）
- [x] `docs/syntax-v0.1.md`（NASM 宽度声明的 `push` 语义）
- [x] `docs/design-insn-tables.md`（`STK` 旗标与批次记录）
- [x] `docs/external-tools/nasm-bugs.md`（BUG-055：`push dword` 在 64 位的
      按值域自相矛盾）
- [x] `docs/development-status.md`（矩阵条数、`test_lang_asm` 检查数、
      NASM 未支持项行）
- [x] `docs/development-log.md`（编年条目）
- [x] `.ai/handoff-practices.md`、交接记录（`.ai/sessions/`）

## 实际改动 / 偏离项（已完成）

- **实际改动**：
  - `tools/insns.dat`：两条 `push imm` 行改 `GPR.R2OK.STK.NONE`，补
    `STK` 旗标说明。
  - `tools/gen_insn_tables.py`：`ENC_GPR_RE` 与旗标白名单认 `STK`；
    `Form.stk` + `InsnForm.stk`（尾部条件初始化器，避免打断
    `check_insn_tables.py` 的固定前缀断言）。
  - `src/lang_asm_encode.c`：`insn_imm_selectable()` 在 `f->stk` 下按
    `decl_w` 取 `iz` 字段宽（word 2 / dword·qword 4 / byte 挡掉）与
    `ibs` 值域目标宽度；`emit_gpr_form()` 按声明设 `width`（qword 记 4、
    不发 `REX.W`），非 64 位 qword 报 `AS185`，64 位 dword 报 `AS281`。
  - `src/diag_codes.def` 新增 `AS281`；重生成表与 `docs/diagnostics.md`。
  - `tests/unit/test_lang_asm.c`：29 条新断言；`nasm_syntax_matrix.py`：
    25 条 `tc302-*`。
- **偏离项**：
  - 白名单未列 `tests/check_insn_tables.py`；最终通过把 `stk` 放进尾部
    条件初始化器，未改该脚本。
  - `push strict word`（默认方言）仍不产生 `0x66`：`strict` 只约束字段
    宽度，属既有行为，本批未动（ADR-0214 D5 的留白同源）。
- **验收**：
  - 红阶段：`test_lang_asm` 29 项失败；矩阵 `tc302-*` 21 条不符。
  - 绿阶段：`test_lang_asm` **14615** checks；矩阵 **2269** 条
    （逐字节相同 2104、不符 0）；`check_insn_tables.py`、
    `gen_diag_codes.py --check` 通过；Debug/Release CTest 各 287/287。
  - 诊断 521→522 码、924→925 调用点；文档门禁全过。
