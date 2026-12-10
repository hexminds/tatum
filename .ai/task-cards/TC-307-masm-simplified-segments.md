---
card_id: TC-307
title: --syntax masm 简化段模型（tiny/small）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-10
confirmed: 2026-12-10
related_adr: [ADR-0218, ADR-0217]
related_task: 用户在 TC-306 后选择下一批「简化段模型」
related_inv: [INV-01, INV-02, INV-03, INV-04, INV-07, INV-08]
---

# TC-307 `--syntax masm` 简化段模型（tiny/small）

## 目标

实现 `.MODEL tiny|small` 与 `.CODE/.DATA/.DATA?/.CONST/.STACK/.FARDATA`，
在 `-f bin` 下给出确定的段排列与基址；预定义 `@code/@data/@stack/
DGROUP/@CodeSize/@DataSize`。`--syntax asm86`、默认方言与 `nasm` 不变。

## 设计方案

1. **改动点与文件**
   - `src/lang_asm_internal.h`：`Asm.masm_model`、`masm_stack_size`；
     `Section.masm_role`；`masm_assign_bases()` 原型。
   - `src/lang_asm_directive.c`：`.MODEL`、六个简化段伪指令的解析与
     角色映射；`.DATA?` 只允许未初始化；`.STACK` 常量校验；
     `SEGMENT AT` 与简化段互斥。
   - `src/lang_asm.c`：第一趟后、第二趟前调用 `masm_assign_bases()`。
   - `src/lang_asm_output.c`：初始化新字段；基址分配实现（或放
     directive.c，按最小改动）。
   - `src/diag_codes.def`：沿用 `AS282`，不新增码。
   - `tests/unit/test_lang_asm.c`、`tests/unit_tests.py`。
   - `docs/`：ADR-0218 与索引、syntax-v0.1 §9.5.4、keywords、guide、
     status/log/交接。

2. **取向**
   - 简化段一律建成**绝对段**，`masm_assign_bases()` 第一趟后按
     `_TEXT → _DATA → CONST → _BSS → STACK → FAR_DATA*` 顺序分配
     `abs_base = align16(cursor)`；符号值保持段内偏移，`SEG` 自然可用。
   - tiny：`.CODE/.DATA/.DATA?/.CONST` 全部复用 `_TEXT`；`.STACK`
     只记录大小，不建段、不占文件。small：各自建段。
   - `.STACK n` 第一趟把 `STACK.size = n`（默认 1024），不写字节。
   - 基址分配后就地 `asm_equ_set("@code"/"@data"/"@stack"/"DGROUP"/
     "@CodeSize"/"@DataSize")`，第二趟编码前可见。
   - `.MODEL` 记录模型；用 `n_secs > 1 || secs[0].size > 0` 判定
     「已有代码/数据」，要求 `.MODEL` 先行。
   - 简化段与显式 `SEGMENT AT` 混用：两者都报 `AS282`。

3. **兼容性与影响面**
   - 只有 `a->masm` 分支生效；asm86/默认/nasm 零改动。
   - `masm` 仍只允许 `-f bin`；不新增 CLI 值。
   - tiny 不自动 `ORG 100h`，文档写明。
   - 约定布局与真实链接器不同，属 ADR-0218 D3 的自定规则。

4. **被否决的方案**
   - 见 ADR-0218 §3：声明序布局、自动 ORG 100h、非绝对段、首批六模型。

5. **验证方式**
   - 单测期望值来源：手工推导的段基址/偏移 + 现有编码表。
   - 正例：
     * `.MODEL small` + `.CODE` + `.DATA` + `.CONST` + `.STACK 16`：
       代码从 0 开始；`_DATA` 在 `align16(code_size)`；`SEG`/`@data`/
       `OFFSET` 值符合布局；
     * `.MODEL tiny`：`.CODE/.DATA` 同段；`.STACK` 不产生字节；
     * `.DATA?` 未初始化数据不进入文件；后续段基址仍按对齐推进。
   - 负例（`AS282`）：`.MODEL compact`、无 `.MODEL` 的 `.CODE`、
     `.CODE foo`、tiny 下 `.FARDATA`、`.DATA?` 中 `DB 1`、
     `.MODEL` 与 `SEGMENT AT` 混用、 `.MODEL` 出现在代码之后。
   - 回归：完整 Debug/Release CTest；TC-306 的 masm 用例全绿。

## 允许改动的文件（白名单）

- `src/lang_asm_internal.h`
- `src/lang_asm_directive.c`、`src/lang_asm.c`、`src/lang_asm_output.c`
- `src/lang_asm_symbol.c`、`src/lang_lexer.c`（D4 预定义 `@` 符号必需）
- `tests/unit/test_lang_asm.c`、`tests/unit_tests.py`
- `docs/adr/0218-masm-simplified-segments.md`、`docs/adr/README.md`
- `docs/syntax-v0.1.md`、`docs/keywords.md`、`docs/guide-user-manual.md`
- `docs/development-status.md`、`docs/development-log.md`
- `docs/diagnostics.md`（生成物，重新生成）
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡

## 明确禁止

- 改 asm86/默认/nasm 的段布局、字节或诊断。
- 实现 far 模型、对象格式、自动 PSP/EXE 头或 `GROUP`。
- 为过测试放宽布局断言或改 Golden。

## DoD

- [x] ADR-0218 置 Accepted；本卡置 Confirmed 后再写实现。
- [x] tiny/small 正例逐字节通过；六类负例报 `AS282` 且带位置。
- [x] `@code/@data/@stack/DGROUP` 与 `SEG`/`OFFSET` 值符合 D3。
- [x] TC-306 回归全绿；Debug/Release CTest 通过。
- [x] 文档与交接记录同步。

## 实际改动 / 偏离项

1. **白名单追加 `src/lang_lexer.c`、`src/lang_asm_symbol.c`**：D4 的
   `@data/@code/@stack` 需要词法器把 `@` 当标识符起始字符；`sec_ensure`
   需要初始化新增的 `Section.masm_role`。
2. **`.DATA?` 上下文改用 `Asm.masm_bss` 标志**：tiny 下 `.DATA?` 与
   `.DATA/.CODE` 都复用 `_TEXT`，`masm_role` 无法区分，单用 role==4
   会漏掉 tiny 的初始化数据。标志在 `.data?` 置真，其余简化段伪指令置假。
3. **`.MODEL` 在第一趟先占位定义预定义 EQU（值 0）**：解析器用「EQU
   是否存在」区分立即数与裸数据符号。若等到第二趟前的基址分配才建立，
   第一趟会把 `mov bx, DGROUP` 估成内存操作数（4 字节），第二趟按立即数
   发 3 字节，段长与产物不一致。真实段落值由 `masm_assign_bases` 覆盖。
4. **`.MODEL` 位置判定**：实现为「任一已有段带角色 / 绝对 / size>0」，
   比卡内 `n_secs > 1 || secs[0].size > 0` 更严格且不受段创建顺序影响。

