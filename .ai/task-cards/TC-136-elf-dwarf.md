---
card_id: TC-136
title: 汇编前端 ELF32/ELF64 的 -g DWARF 调试信息（T8 第一阶段）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-26
related_adr: [ADR-0099]
related_task: [T8]
related_inv: [INV-01, INV-02, INV-05, INV-07, INV-08]
---

# TC-136 汇编前端 ELF32/ELF64 的 -g DWARF 调试信息

> **L2**：新增 CLI/API 契约与对象格式生成物契约，必须先有 `Accepted`
> 的 ADR-0099。范围按 ADR-0099 D1：只做 ELF32/ELF64 的 DWARF 3
> 最小可用子集；win 的 CodeView、Mach-O 的 `__debug_*`、局部变量与
> 类型 DIE 全部不在本卡内。

## 目标与取证事实

NASM 3.02 `-h -F` 与产物解析（证据见 ADR-0099 §1）：

- ELF32/ELF64 默认 DWARF **版本 3**；`-f bin` 无调试格式；
  win32/64 走 CodeView 8，Mach-O 另有一套节布局。
- CU DIE 属性：`producer`、`name`、`comp_dir`、`language`、
  `low_pc`、`high_pc`、`stmt_list`；函数 DIE 只有 `low_pc` 等少量属性。
- 行表只记录**产生字节的语句**，形如
  `addr=0x0 line=7 → addr=0x5 line=8 → addr=0xa line=9 → end_sequence`；
  不产生字节的 `bits`/标签不进表。
- NASM 另外写 `.debug_frame`/`.debug_loc`/`.debug_pubnames` 三个**空节**，
  本卡不生成（按 ADR-0099 D2）。

Tatum 已有数据：`LangAsmSpan`（`src/lang_asm.h`，ADR-0052 D5）逐语句带
`line`/`sec`/`addr`/`len`；`LangSrcMap`（ADR-0063/0095）是唯一的
`%line` → 源文件/源行判据。不需要新位置解析器。

## 设计方案（五要素）

1. **改动点与文件**
   - 新增 `src/dwarf.{c,h}`：ULEB128/SLEB128 编码、DWARF 3 头、
     abbrev 表、CU/函数 DIE 与行表编码；纯 C11，无第三方依赖（INV-05）。
   - `include/tatum/tatum.h`：`TatumOptions` 增 `int debug_info`。
   - `src/cli.{c,h}` / `src/config.{c,h}`：`-g` / `--debug-info` 布尔，
     配置键 `debug-info`，优先级命令行 > 配置 > 默认，`--show-config`
     增键；非法组合用 `CL006`，不新增诊断码。
   - `src/lang_run.{c,h}`：`LangRunOptions` 传 `debug_info`，汇编成功后
     把 DWARF 节追加到 `LangObj`；`LangImage` 生命周期负责释放。
   - `src/lang_obj.{c,h}`：必要时补 `PROGBITS` 节与重定位的公共入口
     （writer 主体不改：ELF writer 已遍历所有节并自动生成 `.rela.*`）。
   - `tests/unit_tests.py`、`tests/golden/expected/`、`syntax-v0.1.md`、状态/编年。

2. **数据语义**
   - 每条产生字节的 span 经 `lang_srcmap_find()` 换成源行/源文件；
     无标记时用 `-g` 入口文件名与 `line` 原值。
   - 行表地址 = `span.addr`（与 `-l` 清单同算法）；同一源行多条语句
     可压成一条（地址取最后一条的起点或按 NASM 逐条，测试时定口径）。
   - `DW_AT_low_pc`/`high_pc` 用代码节首尾地址，地址字段走
     `LANG_R_X86_64_64`（ELF64）/ 32 位等价（ELF32）重定位。

3. **错误与边界**
   - `-g` 与 `bin`/`win32`/`win64`/`macho32`/`macho64` 组合报 `CL006`；
     与 `-E`/`--dump-tokens`/`--disasm` 互斥沿用 `CL006`。
   - 无输出字节的源文件（只有 `bits`/标签）仍生成合法空行表。
   - `-g` 不改变主诊断、清单、符号表、`-E` 输出与无 `-g` 的对象字节。

4. **测试策略（红→绿）**
   - 红阶段先加 `TestDwarfDebugInfo`（建议 8–10 例）：
     ① ELF64 产物能被 `pyelftools` 解析且 CU version=3；
     ② 行表 `(地址→源行)` 与 NASM 同源码语义一致；
     ③ ELF32 同上；④ `-f bin -g` 报 `CL006`；⑤ `-g -E` 报 `CL006`；
     ⑥ `--show-config` 含 `debug-info`；⑦ 无 `-g` 的 golden 字节零变化；
     ⑧ `%line` 手工标记下源行正确；⑨ 多函数/全局符号的 subprogram DIE；
     ⑩ `TatumOptions.debug_info` 公共 API 可用（C 单测）。
   - 语义对拍脚本放 `tests/` 或 `tools/`，但**不得**把 `pyelftools`
     写进构建门禁（INV-05）：只做人工/开发机取证脚本。
   - 绿色后跑 Debug/Release CTest、`unit_tests.py`、三判据、七道门禁。

5. **文档同步**
   - `syntax-v0.1.md` §9 覆盖表加 `-g` 行与第一阶段范围；
     `docs/comparison/nasm-gap-analysis-2026-11.md` T8 拆成
     `-g`（部分落地）与 `-w/-Werror`（未做）两行。
   - `docs/development-status.md` / `docs/development-log.md` 与会话交接。

## 白名单（允许改动）

`include/tatum/tatum.h`、`src/cli.{c,h}`、`src/config.{c,h}`、
`src/lang_run.{c,h}`、`src/lang_obj.{c,h}`、新增 `src/dwarf.{c,h}`、
`src/CMakeLists.txt`（如需登记新源文件）、`tests/`、`tests/golden/expected/`、
`docs/adr/README.md`、`docs/adr/0099-dwarf-debug-info.md`、
`docs/syntax-v0.1.md`、`docs/comparison/nasm-gap-analysis-2026-11.md`、
`docs/development-status.md`、`docs/development-log.md`、
`.workbuddy/memory/`。不改对象 writer 的既有输出路径（除追加节）。

## 验收

- [x] ADR-0099 转 Accepted，本卡转 Confirmed（人工批准范围）
- [x] 红阶段：新用例在改实现前 8/8 失败
- [x] 绿阶段：ELF32/ELF64 的 DWARF 3 结构合法、行表语义与 NASM 一致
- [x] 无 `-g` 时所有 golden、三判据、七道门禁零变化
- [x] Debug/Release CTest 各 280/280、`unit_tests.py` 346/346 全绿
- [x] 不新增运行时依赖（`pyelftools` 只在开发机取证）
- [x] 受控文档、ADR 索引、状态与编年同步
- [ ] 提交信息含 type 前缀与 TC-136/ADR-0099 锚点（待用户授权）

## 实际改动 / 偏离项

- 新增 `src/dwarf.{c,h}`；`src/CMakeLists.txt` 登记；`lang_run` 只在
  `-g` 时请求 spans。CLI/公共 API/配置键按卡落地，复用 `CL006`。
- 诊断码调用点 796→798（两处新 `CL006`），码表已重生成。
- `pyelftools` 语义对拍（开发机脚本）：NASM/Tatum 同为 CU v3，
  行表 `[(0,5),(5,6),(6,6,end)]` 完全一致；ELF32 `.rel.debug_*`
  为 `R_386_32`，ELF64 `.rela.debug_*` 为 `R_X86_64_64`。
- **两处实现修正**：NASM 为 `.text` 内**每个标签**生成 subprogram，
  不限于 `global function`；`end_sequence` 前必须再发一次
  `set_address(text_size)`，否则结束地址停在最后一条指令起点。
- **已知边界**：win32/64 与 macho32/64 的 `-g` 报 `CL006`（T8 未全收口）；
  未实现局部变量/类型 DIE、`.debug_frame`/`.debug_loc`/`.debug_pubnames`；
  本机无 gdb，消费者端到端验证未做；`%line` 多文件场景文件表只列入口文件。
- 行表口径：每条产生字节的语句一条记录，未做同源码行压缩。
