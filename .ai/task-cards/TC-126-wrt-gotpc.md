---
card_id: TC-126
title: NASM ELF wrt ..gotpc
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-24
related_adr: [ADR-0090, ADR-0074, ADR-0048, ADR-0054]
related_task: [TC-125]
related_inv: [INV-01]
---

# TC-126 NASM ELF `wrt ..gotpc`

## 目标

在 `--syntax=nasm` + `elf32`/`elf64` 下接受后缀修饰 `expr wrt ..gotpc`，
让节字节、重定位类型、重定位符号与加数与 NASM 3.02 一致；默认 tatum
方言、非 ELF 格式与其他 `wrt` 特殊符号不静默通过。

## 依据

- 事实与源码取证：ADR-0090 §2（`temp/gotpc/{probe,data_probe,local_probe,
  dump_relocs}.py`，NASM 手册 §9.10.3 与 `output/outelf.c`）。
- 决策与理由：ADR-0090 D1–D6。
- 判据层级（ADR-0054）：对象格式看节字节 + 重定位结构，不做整文件
  逐字节比较；`diff` 比 `gap` 危险，未支持组合一律显式报错。

## 变更级别与理由

L2：新增语言可见后缀修饰、两条内部重定位类型与一条诊断码；不改 CLI、
不改公共 API、不改符号模型。按黄区完整流程执行。

## 设计方案（编码前必填）

1. **改动点与文件**：`src/lang_asm.c` 识别并携带 `wrt ..gotpc` 修饰、
   分流非 PC / PC 相对重定位；`src/lang_obj.{c,h}` 加内部类型与 ELF32
   映射；`src/diag_codes.def` 加 `AS256`；
   `tests/unit_tests.py` 加 ELF64 结构与负例；
   `tests/compare_nasm/obj32_struct.py` 加 ELF32 结构对拍。
2. **语法**：只在 nasm 模式识别 `expr wrt ..gotpc`；右侧大小写敏感，
   其他特殊符号报 `AS256`。左侧沿用「至多一个符号引用」的求值口径，
   常量偏移合法；PC 相对场景仅接受单个符号。
3. **重定位公式**：
   - 非 PC 相对：ELF32 `R_386_GOTPC` 字段 = 求值值 + 字段偏移；
     ELF64 `R_X86_64_GOTPC32` 字段 0、加数同式。
   - ELF64 `call`/`jmp`：`R_X86_64_GOTPCREL` 字段 0、加数 = 求值值 − 4。
   - ELF32 `call`/`jmp`：报 `AS256`。
4. **兼容性与影响面**：默认方言不认 `wrt`（保持 `PA006`）；`-f bin`、
   COFF、Mach-O 报 `AS256`；`type`、`global sym:type` 与 `dd`/`dq`
   既有路径零变化。
5. **被否决的方案与理由**：当普通标识符（A，未定义/静默错字节）、
   只做数据伪指令特例（B，漏最常见写法）、伪装 PC32/PLT32
   （C，链接语义静默错误）、writer 文本特判（D，绕开唯一关口）。
6. **验证方式**：红阶段结构对拍与单测因 `PA006` 失败；绿阶段按
   ADR-0090 §7 的上下文矩阵逐项比较 NASM 输出。

## 允许改动的文件（白名单）

- `src/lang_asm.c` / `src/lang_obj.c` / `src/lang_obj.h` /
  `src/diag_codes.def`（生成物由脚本重生成，不手改）
- `tests/unit_tests.py` / `tests/compare_nasm/obj32_struct.py`
- `docs/adr/0090-wrt-gotpc.md` / `docs/adr/README.md` /
  `docs/adr/0074-nasm-syntax-mode.md` / `docs/syntax-v0.1.md` /
  `docs/plan/roadmap.md` / `docs/development-status.md` /
  `docs/development-log.md` / `.ai/sessions/`
- `.ai/task-cards/TC-126-wrt-gotpc.md`

## 明确禁止

- 不改默认 tatum 方言对 `wrt` 的 `PA006`。
- 不实现 `..gotoff`、`..got`、`..plt`、`..sym` 与 OBJ `wrt dgroup`。
- 不为 GOTPC 扩符号模型或生成 GOT 节内容。
- 不把 GOTPC 伪装成 PC32/PLT32 绕过 `reloc_add()` 唯一关口。
- 不手改 `src/diag_codes_table.h` / `docs/diagnostics.md` 生成物。

## 测试计划（先于实现填写）

- 红阶段：`dd sym wrt ..gotpc`、`mov eax,[sym wrt ..gotpc]`、
  `call sym wrt ..gotpc` 的 ELF32/ELF64 结构比较在现实现上因 `PA006`
  失败；默认方言与 `-f bin` 负例先钉住零变化。
- 绿阶段：ELF32/ELF64 的非 PC 场景与 NASM 的字段、重定位类型、符号、
  加数一致；ELF64 `call`/`jmp` 为 GOTPCREL 且加数 −4；
  ELF32 PC 相对与非 ELF 格式两侧都拒。
- 失败路径：未知特殊符号、大写 `..GOTPC`、ELF64 `call sym+4 wrt ..gotpc`
  报 `AS256`；其他特殊符号在 ADR-0074 登记 gap。

## 验收

- [x] 红阶段：结构对拍与 ELF64 单测在改实现前失败（3 个单测 15 项 +
      `obj32_struct.py` 新用例全部因 `PA006` 失败）
- [x] 绿阶段：ELF32/ELF64 重定位结构与 NASM 一致，负例全部按 `AS256`
- [x] 完整验证：Debug/Release CTest、`unit_tests.py`、三判据与七道门禁全绿
- [x] 受控文档已升版（ADR-0090、ADR 索引、0074/语法/路线图/状态/日志）
- [ ] 提交信息含 type 前缀与编号锚点（待用户授权）

## 需要同步的文档

- [x] `docs/adr/0074-nasm-syntax-mode.md` §4.2/§4.3 移除本缺口、登记新 gap
- [x] `docs/syntax-v0.1.md` §9.5 增加 nasm ELF 的 `wrt ..gotpc`
- [x] `docs/plan/roadmap.md` §12 P16 缺口表
- [x] `docs/development-status.md` / `docs/development-log.md`

## 实际改动 / 偏离项（完成后填写）

**实际改动**

- `src/lang_ast.{c,h}`：新增 `LANG_EXPR_WRT`（`u.wrt.special` + 内层
  表达式），`lang_expr_free` 认这一支。`src/lang_exec.c` 对 lang 前端报
  `EX022`（`wrt` 只在汇编层有意义）。
- `src/lang_asm.c`：
  - `asm_parse_expr()`——nasm 方言下按括号/方括号/花括号层级扫描后缀
    `wrt NAME`，构造 `LANG_EXPR_WRT`；结构不合法报 `AS256`。默认方言
    直接回落原解析器（仍是 `PA006`），`lang_parser.c` 零改动。
  - `asm_eval` / `asm_eval_refs` / `expr_has_symbol` / `first_unresolved` /
    `expr_refs_extern` 全部认 `LANG_EXPR_WRT`（漏任何一支都会让两趟不等长
    或把外部目标误判成本地标签，`call sym wrt ..gotpc` 曾因此报 `AS012`）。
  - `eval_write()` 增加 `const char **wrt` 出参：非 PC 相对沿用既有
    「本文件定义符号打节符号」口径；PC 相对上下文（`pc_rel`）收口为
    「单个裸外部符号」，ELF32 直接报 `AS256`。
  - 新增 `gotpc_field()` 一处决定字段值与加数；`nasm_wrt_check()` 一处
    判定特殊符号名与输出格式。
  - 六个发射点接入：内存 disp32、rip 回填、`movabs`、立即数、分支目标、
    moffs、数据伪指令（窄字段一律 `AS256`）。
  - `parse_mem_flat` 的默认寻址：带 `wrt ..gotpc` 的裸 `[sym]` 不再套用
    对象格式默认 rip-relative（NASM 隐式默认是 `abs`）。
- `src/lang_obj.{c,h}`：新增内部类型 `LANG_R_X86_64_GOTPC32`(26) /
  `LANG_R_X86_64_GOTPCREL`(9) 与 `LANG_R_386_GOTPC`(10)，ELF32 writer
  按 D4 映射；`reloc_type_supported()` 是唯一格式关口。
- `src/diag_codes.def`：新增 `AS256`。
- `tests/unit_tests.py`：新增 `_elf_sections()`/`_elf_relocs()` 解析器与
  `test_obj_wrt_gotpc_elf64`（8 种上下文）、`test_obj_wrt_gotpc_elf32`
  （3 种）、`test_obj_wrt_gotpc_local_symbol`、`test_obj_wrt_gotpc_rejected`
  （9 条负例），共 4 项。
- `tests/compare_nasm/obj32_struct.py`：新增 `wrt ..gotpc` 用例（ELF32
  挂 `R_386_GOTPC`，win32/macho32 两侧都失败）与 `gotpc` 语义类型归一。
- `tests/test-cases.cmake` + `docs/test-cases.md`：用例数 5 → 6。

**偏离与 gap**

- `db`/`dw sym wrt ..gotpc`、`mov r64, sym wrt ..gotpc`：NASM 接受并把
  32 位重定位写进 1/2/8 字节字段（坏对象），本实现报 `AS256`（D6）。
- `..gotoff`/`..got`/`..plt`/`..sym`、`wrt dgroup`：`AS256` 并登记 gap。
- PC 相对上下文里的常量偏移与本文件已定义符号：NASM 分别报语法错误与
  自身 panic，本实现统一 `AS256`。
- ELF 节符号名：tatum 写节名（`.text`），NASM 写空名——既有命名口径，
  不属本卡引入，链接语义相同。
- 纯常量（`dd 5 wrt ..gotpc`）按 NASM 行为忽略修饰、不产重定位。
