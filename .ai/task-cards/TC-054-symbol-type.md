---
card_id: TC-054
title: 符号 type 指令（STT_FUNC / STT_OBJECT）
level: L2
status: Done
owner: funnyddq
created: 2026-11-19
related_adr: [ADR-0046]
related_task: [P9]
related_inv: [INV-01, INV-02]
---

# TC-054 符号 `type` 指令

> **L2**：新增一条语言可见指令，并改变对象文件产物契约（符号表
> `st_info` / COFF `Type`）。ADR-0046 已 Accepted（用户 2026-11-19 对
> 语法形式、win64 的 `object`、作用范围三个分叉均选推荐项），本卡已落地。

## 目标

`type <name> <kind>`（`function` | `object`）给符号标类型，落到 ELF64 的
`st_info` 与 COFF 的 `Type`：

| kind | ELF64 | COFF |
| --- | --- | --- |
| `function` | `STT_FUNC`(2) | `0x0020` |
| `object` | `STT_OBJECT`(1) | `0x0000` |
| 未声明 | `STT_NOTYPE`(0) | `0x0000` |

不在范围内（ADR-0046 D6 / §4）：`st_size`、`tls`/`common`、一条指令多个
符号名。

## 设计方案

1. **指令解析**：`asm_stmt_inner()` 增分支（`global`/`extern` 之后）；
   名字操作数走 `merge_local_refs`（支持 `.name`），再 `split_operands`
   要求恰好两项：`<name>` 与 `<kind>`。
2. **kind 词表**：`function` / `object`，大小写不敏感；非法词报
   `unknown symbol type '…'; expected 'function' or 'object'`。
3. **声明表**：仿 `DeclEntry` 新增 `type_decls`（名字 + 行列 + kind），
   第一趟收集、第二趟空操作；重复同值幂等、异值报错。
4. **校验**（第一趟末，`asm_validate_decls()` 内）：符号既无定义也无
   `extern` 声明 → `type symbol 'x' is not defined`。
5. **应用**：`global` 应用之后，用同一套 `name_idx_build` + 二分把 kind
   写进 `sym_order[idx].sym_type`；`asm_finalize_obj()` 带进 `LangObj`。
6. **两个 writer**：ELF 的 `st_info` 与 COFF 的 `Type` 各改一处；节符号
   保持 `STT_SECTION`。

## 改动清单（白名单）

- `src/lang_asm.c`（指令解析、`type_decls`、校验、应用）
- `src/lang_obj.h`（`LangObjSym.sym_type`、`ELF64_STT_OBJECT/FUNC`、
  `lang_obj_add_sym` 改返回下标）、`src/lang_obj.c`（两个 writer）
- `tests/unit/test_lang_obj.c`（三个 kind × 两个格式的符号字段断言）
- `tests/compare_nasm/nasm_diff.py` 或新增类型对拍用例
  （与 `nasm -f elf64` 的 `readelf -s` 类型列比对）
- `docs/syntax-v0.1.md`、`docs/design-object-files.md`、
  `docs/development-status.md`、`docs/development-log.md`、
  `docs/plan/roadmap.md`、`.ai/sessions/`

## 验收

1. `type f function` + `type g object` 下，`-f elf64` 的 `.symtab` 里
   `f` 是 `FUNC`、`g` 是 `OBJECT`（与 `nasm -f elf64` 的 `global f:function`
   一致）；`-f win64` 的符号表里 `f` 的 `Type = 0x0020`、`g` 为 `0`。
2. 负例三条：非法 kind 词、符号未定义、同符号两种类型；`-f bin` 下
   `type` 报 `requires an object format`。
3. 重复声明同值是幂等（不报错、产物不变）。
4. 未写 `type` 的既有用例产物**逐字节不变**（`bin` 与 `elf64` 都验）。
5. Debug/Release 全量 ctest 全绿（240 起），五道门禁全绿。

## 验证矩阵

`docs/testing.md` §1.1「编码器/输出 writer」行：先写失败测试（符号字段
断言 + 三条负例），再实现；未改数据表，`check_insn_tables.py` 不受影响。
