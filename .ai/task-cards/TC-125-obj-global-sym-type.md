---
card_id: TC-125
title: 对象格式接受 global sym:function
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-24
related_adr: [ADR-0089, ADR-0074, ADR-0086, ADR-0046]
related_task: [TC-122]
related_inv: [INV-01]
---

# TC-125 对象格式接受 `global sym:function`

## 目标

在 `--syntax=nasm` + 对象格式（elf64/elf32/win64/win32/macho64/macho32）
下接受 `global`/`extern` 的 `:type` 后缀，按 NASM 3.02 的格式相关词表
落到既有符号类型；默认 tatum 方言与 `-f bin` 分支零变化。

## 依据

- 事实与源码取证：ADR-0089 §2（`temp/gsym/{probe3,alltypes,dump_syms,
  coff_probe}.py`，NASM `output/outelf.c` / `outcoff.c` / `outmacho.c`）。
- 决策与理由：ADR-0089 D1–D6。
- 防漂移：结构对拍 + 单测分别钉住 ELF `st_info`、COFF
  `Type`/`StorageClass`、Mach-O 拒收与方言隔离。

## 变更级别与理由

L2：新增语言可见语法与一条诊断码，复用 ADR-0046 的 `TypeDecl` 路径；
不改 writer、不改公共 API、不改 CLI。按黄区完整流程执行。

## 设计方案（编码前必填）

1. **改动点与文件**：`src/lang_asm.c` 的 `asm_global_extern()` 增加
   nasm 对象格式解析分支；`src/diag_codes.def` 加 `AS255`；
   `tests/unit/test_lang_asm.c` 或 `tests/unit_tests.py` 加 ELF64 符号字段
   断言与负例；`coff_struct.py` / `obj32_struct.py` 加类型对拍用例。
2. **取向**：`name[:type]` 列表支持逗号与空白分隔；末尾空冒号按无类型；
   带类型项同时登记 global/extern 声明与 `TypeDecl`，冲突沿用 `AS160`。
3. **格式门控**：ELF 收 function/data/object/notype；COFF 只收 function；
   Mach-O 全拒；其余词（含 weak/hidden/private_extern）报 `AS255`。
4. **兼容性与影响面**：只在 `--syntax=nasm` + 对象格式生效；默认方言
   `AS156`、bin 的 `AS253`、`type` 指令与 `dd`/`dq` 路径零改动。
5. **被否决的方案与理由**：扩 `LangObjSym` 做 bind/visibility（超出本卡，
   ADR-0089 B）；writer 特判（破坏 ADR-0046 单一路径，C）；忽略类型
   （静默 diff，D）。
6. **验证方式**：红阶段结构对拍失败、绿阶段符号字段与 NASM 一致；
   负例覆盖未知词、格式不支持词、Mach-O、默认方言、bin。

## 允许改动的文件（白名单）

- `src/lang_asm.c` / `src/diag_codes.def`（生成物由脚本重生成，不手改）
- `tests/compare_nasm/coff_struct.py` / `tests/compare_nasm/obj32_struct.py`
- `tests/unit/test_lang_asm.c` 或 `tests/unit_tests.py`
- `docs/adr/0089-obj-global-sym-type.md` / `docs/adr/README.md` /
  `docs/adr/0074-nasm-syntax-mode.md` / `docs/syntax-v0.1.md` /
  `docs/plan/roadmap.md` / `docs/development-status.md` /
  `docs/development-log.md` / `.ai/sessions/`
- `.ai/task-cards/TC-125-obj-global-sym-type.md`

## 明确禁止

- 不改默认 tatum 方言的 `AS156`。
- 不改 ADR-0086 的 `-f bin` 无类型 `global`/`extern` 与 `AS253`。
- 不改 ELF/COFF/Mach-O writer 的符号字段编码（复用 ADR-0046 路径）。
- 不实现 ELF bind/visibility 与 Mach-O `private_extern`。
- 不手改 `src/diag_codes_table.h` / `docs/diagnostics.md` 生成物。

## 测试计划（先于实现填写）

- 红阶段：结构对拍用例改为两端都写 `global add:function`，当前 tatum
  应报 `AS156`；单测 ELF64 `st_info` 断言应失败。
- 绿阶段：ELF64/ELF32 的 function/data/object/notype 与 NASM 符号类型
  一致；COFF function 的 `Type=0x20`/`class=2` 一致；Mach-O 与未知词
  两侧都拒；默认方言与 bin 分支零变化。
- 失败路径：`global foo:weak`（ELF 有 NASM 支持但 tatum 无模型）报
  `AS255` 并在 ADR-0074 登记 gap；`global foo:data` 在 win64 报 `AS255`。

## 验收

- [x] 红阶段：结构对拍与 ELF64 单测在改实现前失败（当前实现报 `AS156`）
- [x] 绿阶段：新用例通过，coff/obj32 两个结构对拍脚本零差异
- [x] 完整验证：Debug/Release CTest 各 280/280、`unit_tests.py` 271/271、
  三判据 117/186/71 与七道门禁全绿
- [x] 受控文档已升版（ADR-0089 0.3、ADR 索引、0074/语法/路线图/状态/日志）
- [ ] 提交信息含 type 前缀与编号锚点（待用户授权）

## 需要同步的文档

- [x] `docs/adr/0074-nasm-syntax-mode.md` §4.2/§4.3 移除本缺口、登记新 gap
- [x] `docs/syntax-v0.1.md` §9.5 增加 nasm 对象格式 `:type` 入口
- [x] `docs/plan/roadmap.md` §12 P16 缺口表
- [x] `docs/development-status.md` / `docs/development-log.md`

## 实际改动 / 偏离项（完成后填写）

- **实现**：`src/lang_asm.c` 新增 `nasm_parse_sym_type()`、`decl_add()`、
  `type_decl_set()` 与 `asm_global_extern_nasm_obj()`；`asm_global_extern()`
  在 nasm + 对象格式分流，`asm_symbol_type()` 改为复用 `type_decl_set()`。
  不改 writer、不改公共 API/CLI。
- **诊断**：`src/diag_codes.def` 加 `AS255`；`diag_codes_table.h` 与
  `docs/diagnostics.md` 由 `tests/gen_diag_codes.py` 重生成（486 / 773）。
- **测试**：`tests/unit_tests.py` +3（ELF64 `st_info`、格式/词表负例、
  方言隔离）；`tests/compare_nasm/coff_struct.py` 与 `obj32_struct.py`
  各 +1 个 `global add:function` 结构对拍用例；`obj32_struct.py` 新增
  `compare_symtype`，只在新用例比较 ELF32 符号类型位；
  `tests/test-cases.cmake` 更新用例数后重生 `docs/test-cases.md`。
- **文档**：ADR-0089 0.3、ADR 索引 0.98、ADR-0074 0.11、`syntax-v0.1.md`
  0.97、roadmap 0.86、status 1.96、log 0.184；新增
  `.ai/sessions/SESSION-20261124-06.md`。
- **偏离**：ELF bind/visibility 与 Mach-O `private_extern` 报 `AS255`（gap）；
  未定义 typed global 仍报 `AS162` + `AS164`；bin 带类型声明仍报 `AS253`；
  默认方言仍报 `AS156`；ELF32 旧 `type` 用例未改比较口径。
- **环境**：`tools/build.sh -c both` 退出态报 failed 但两档产物均已生成；
  `LNK1235` 按 `env-build.md` 定点清 lib/obj 后恢复；PowerShell 下用
  VS 安装目录的 `ctest.exe` 全路径。
- **状态**：实现与验证完成，未提交、未推送，等待用户授权。
