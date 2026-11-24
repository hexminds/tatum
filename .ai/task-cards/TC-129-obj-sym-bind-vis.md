---
card_id: TC-129
title: 对象格式符号 bind/visibility 与 Mach-O private_extern
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-24
related_adr: [ADR-0093, ADR-0074, ADR-0089, ADR-0046]
related_task: [TC-125]
related_inv: [INV-01]
---

# TC-129 对象格式符号 bind/visibility 与 Mach-O `private_extern`

## 目标

在 `--syntax=nasm` + 对象格式下接受 NASM 的符号绑定/可见性特殊词：
ELF32/ELF64 的 `weak`、`hidden`、`protected`、`internal`、`default`、
`gnu_ifunc`，以及 Mach-O 的 `private_extern`；按 NASM 3.02 实测落到
`st_info`/`st_other`/`n_type`。默认 tatum 方言、`-f bin` 与 COFF 分支
零变化。

## 依据

- 事实取证：ADR-0093 §2（NASM 3.02 实测 `st_info`/`st_other`/`n_type`，
  单特殊词、不一致属性报错、Mach-O 未定义不置 `N_PEXT`）。
- 决策与理由：ADR-0093 D1–D6。
- 防漂移：`tests/unit_tests.py` 解析 ELF 与 Mach-O 符号表逐字段断言；
  COFF / 跨格式词 / 不一致属性负例。

## 变更级别与理由

L2：新增语言可见语法与一条诊断码，改对象格式符号字段（`LangObjSym`）。
需 Accepted ADR（ADR-0093）与 Confirmed 本卡后方可写实现。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `src/lang_obj.h`：`LangObjSym` 增 `bind`/`vis`/`private_extern`；
     `LangSymType` 增 `LANG_SYM_IFUNC = 10`；新增 `LangSymBind`/`LangSymVis`
     枚举与 `ELF64_STB_WEAK`、`MACHO_N_PEXT` 常量。
   - `src/lang_obj.c`：`lang_obj_add_sym()` 初始化 bind/vis；ELF64/ELF32
     的 `st_info` 改读 `bind`、`st_other` 写 `vis`；Mach-O 已定义符号置
     `N_PEXT`。
   - `src/lang_asm.c`：`TypeDecl` 增 `kind` 与 bind/vis/private_extern；
     `nasm_parse_sym_type` 改为 `nasm_parse_sym_attr`；`type_decl_set` 改为
     `sym_attr_set` 做一致性校验；`asm_global_extern_nasm_obj` 应用属性；
     收尾阶段按 kind 落 `sym_type`/`bind`/`vis`/`private_extern`。
   - `src/diag_codes.def`：新增 `AS257`。
2. **取向**：一个符号一个特殊属性；同词幂等、异词 `AS257`（类型词之间
   沿用 `AS160`）。`global` 布尔继续决定排序与 COFF StorageClass；ELF
   `st_info` 绑定位改读 `bind`。
3. **兼容性与影响面**：只在 `--syntax=nasm` + 对象格式生效；默认方言
   `AS156`、bin `AS253`、tatum `type` 指令、`-l` 清单、重定位零改动；
   既有 `global sym:type` 用例的字节与符号字段不变。
4. **被否决的方案与理由**：writer 按名字特判（散落语义，ADR-0093 A）；
   允许多词组合（NASM 自己拒收，B）；静默忽略（改链接语义，C）；
   另立下标数组（重复一致性与查找，D）。
5. **验证方式**：`tests/unit_tests.py` 用 `_elf64_syms`（扩读 `st_other`）
   与新增 Mach-O nlist 解析器，对照 ADR-0093 §2 的数值；负例覆盖 COFF、
   跨格式词、不一致属性、默认方言、bin。

## 允许改动的文件（白名单）

- `src/lang_asm.c` / `src/lang_obj.c` / `src/lang_obj.h` /
  `src/diag_codes.def`（生成物由脚本重生成，不手改）
- `tests/unit_tests.py`
- `docs/adr/0093-obj-sym-bind-vis.md` / `docs/adr/README.md` /
  `docs/adr/0074-nasm-syntax-mode.md` / `docs/syntax-v0.1.md` /
  `docs/design-object-files.md` / `docs/plan/roadmap.md` /
  `docs/development-status.md` / `docs/development-log.md`
- `.ai/sessions/` / `.ai/task-cards/TC-129-obj-sym-bind-vis.md`

## 明确禁止

- 不改默认 tatum 方言的 `AS156`。
- 不改 ADR-0086 的 `-f bin` 无类型 `global`/`extern` 与 `AS253`。
- 不改 COFF 的 StorageClass 口径（`global` 布尔仍决定）。
- 不手改 `src/diag_codes_table.h` / `docs/diagnostics.md` 生成物。
- 不改重定位类型、节字节与 `-l` 清单符号区。

## 测试计划（先于实现填写）

- 红阶段：新增 `test_obj_sym_bind_vis_elf64` 等用例，断言 `weak` → `0x20`、
  `hidden` → `st_other=2` 等；当前实现报 `AS255` 必然失败。
- 绿阶段：ELF32/ELF64 各词字段与 ADR-0093 §2.2 一致；Mach-O 已定义
  `n_type=0x1F`、未定义 `n_type=0x01`；COFF 与跨格式词仍 `AS255`。
- 失败路径：`global foo:weak` + `global foo:hidden` 报 `AS257`；
  `global foo:weak` 在 win64 / `global foo:function` 在 macho64 报 `AS255`；
  默认方言仍 `AS156`；bin 带类型仍 `AS253`。

## 验收

- [x] 红阶段：新用例在改实现前失败
- [x] 绿阶段：新用例通过，既有 `global sym:type` 用例零变化
- [x] 完整验证：Debug/Release CTest、`unit_tests.py`、三判据与七道门禁全绿
- [x] 受控文档已升版（ADR-0093 新增、ADR 索引、0074/语法/对象格式/路线图/
      状态/日志）
- [ ] 提交信息含 type 前缀与编号锚点（待用户授权）

## 需要同步的文档

- [x] `docs/adr/0074-nasm-syntax-mode.md` §4.2 移除本缺口
- [x] `docs/syntax-v0.1.md` §9.5 增加 bind/visibility 与 private_extern
- [x] `docs/design-object-files.md` 符号表字段（bind/vis/private_extern）
- [x] `docs/plan/roadmap.md` §12 P16 缺口表
- [x] `docs/development-status.md` / `docs/development-log.md`

## 实际改动 / 偏离项（完成后填写）

- 代码：`src/lang_obj.h`（`LangSymBind`/`LangSymVis`、`LANG_SYM_IFUNC`、
  `LangObjSym` 三新字段、`ELF64_STB_WEAK`、`MACHO_N_PEXT`）；
  `src/lang_obj.c`（`elf_sym_info`/`elf_sym_other` 辅助、`lang_obj_add_sym`
  派生默认 bind、Mach-O 已定义符号 OR `N_PEXT`）；`src/lang_asm.c`
  （`SymAttrKind` + `TypeDecl` 单属性化、`nasm_parse_sym_attr`、
  `sym_attr_set`、收尾按 kind 落字段）；`src/diag_codes.def`（`AS257`）。
- 测试：`tests/unit_tests.py` 七个新用例 + `_elf64_syms` 读 `st_other`
  + 新增 `_elf32_syms`/`_macho_syms`；原 `test_obj_global_type_rejected_words`
  的 `weak` 改用 `syscall`（`weak` 现已支持）。
- 验证：Debug/Release CTest 各 280/280；`unit_tests.py` 289/289；三判据
  117（95 same / 2 gap / 0 diff）、186（183 same）、71/71；七道门禁全绿；
  诊断码 489 / 覆盖 800；ADR 93；受控文档 147 / ID 引用 2841。
- 偏离项：
  - Mach-O 未定义 extern 的 `private_extern` 不置 `N_PEXT`（复刻 NASM 实测，
    与直觉不同，已在 ADR-0093 §2.3 写明）。
  - `weak` 与 `function` 不能同时声明（NASM 同款），一个符号一个特殊词。
  - 发现 ADR-0074 §4.2 的 `%pragma` 行与实际不符（预处理层已实现），
    按 AGENTS.md §10 未自行修改，已在交接记录中登记待用户决策。
- 未提交：等待用户授权。
