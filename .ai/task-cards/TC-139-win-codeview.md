---
card_id: TC-139
title: -g 调试信息第二阶段：win32/win64 的 CodeView 8
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-27
related_adr: [ADR-0101, ADR-0099]
related_task: [T8]
related_inv: [INV-01, INV-05, INV-08]
---

# TC-139 -g 调试信息第二阶段：win32/win64 的 CodeView 8

> **L2**：新子系统 `src/codeview.{c,h}` + COFF 调试节标志；
> 必须先有 `Accepted` 的 ADR-0101，且建议 TC-138（Mach-O）先落地。
> 按 ADR-0101 D1/D3：本卡只做 win，Mach-O 归 TC-138。

## 目标与取证事实

NASM 3.02 实测（2026-11-27，源 `temp/nasmdbg/a32.asm` / `a64.asm`）：

- `-f win32/win64 -g` 新增 `.debug$S`（292 B、4 重定位）与 `.debug$T`
  （28 B），section flags `0x42100040`（`DISCARDABLE|ALIGN_1|INIT|R`）。
- `.debug$S` signature=4（`CV_SIGNATURE_C13`），是**子节序列**（4字节
  kind + 4字节 size + payload）：`f3` STRTAB、`f4` FILECHKSMS、
  `f2` LINES、`f1` SYMBOLS；SYMBOLS 内为 2字节 len + 2字节 kind 记录，
  实测只含 `S_OBJNAME`=0x1101、`S_COMPILE2`=0x1116、
  `S_LABEL32`=0x1105（**无** S_GPROC32/S_END）。`.debug$T` 含
  `LF_ARGLIST`=0x1201 与 `LF_PROCEDURE`=0x1008。规格：LLVM
  `CodeViewSymbols.html` / `CodeViewTypes.html`。初稿的 S_GPROC32/
  S_COMPILE3 推测已被逐字节实测推翻（ADR-0101 §1.1 修正）。
- Tatum 无 CodeView 实现，`coff_section_flags()` 未给调试节专门标志。

## 设计方案（五要素）

1. **改动点与文件**
   - 新模块 `src/codeview.{c,h}`：`codeview_emit_win()` 生成两个调试节，
     复用 `LangAsmSpans + LangSrcMap` 坐标，记录地址字段走
     `lang_obj_add_reloc()` 指向 `.text` 节符号。
   - `src/CMakeLists.txt`：登记 `codeview.c`。
   - `src/lang_obj.c`：`coff_section_flags()` 对 `.debug$S/.debug$T` 给
     实测 flags；COFF writer 对调试节不加节符号（NASM 的调试节不进
     COFF 符号表，需实测确认映射到当前 writer 的节模型）。
   - `src/lang_run.c`：`want_debug` 纳入 win32/win64；emit 按格式分派。
   - `src/cli.c`：格式白名单放开（与 TC-138 共用同一处改动）。
   - `tests/`、golden、`syntax-v0.1.md`、对比报告、状态/编年/ADR 索引。

2. **数据语义**
   - `.debug$S` 最小记录集：compiland 名、producer、每个 `.text` 标签
     一对 `S_GPROC32`/`S_END`、行号记录；地址走 4 个重定位。
   - `.debug$T`：`LF_ARGLIST`(0) + `LF_PROCEDURE`（`void()`）。
   - 行号坐标经 `lang_srcmap_find()` 换源行，不新立判据；只记产生字节
     的 span。

3. **错误与边界**
   - `-f bin -g` 报 `CL006`；非装配前端组合不变；`--show-config` 不变。
   - 无 `-g` 的 win32/win64 对象字节逐字节不变（golden 守卫）。

4. **测试策略（红→绿）**
   - 新增 `TestWinDebugInfo`（约 5 例）：两格式都有 `.debug$S/.debug$T`、
     signature=4、节 flags、记录结构可解析、`S_GPROC32` 地址与节布局
     一致、无 `-g` 字节零变化。
   - 绿后跑 Debug/Release CTest、`unit_tests.py`、三判据、七道门禁。

5. **文档同步**
   - `syntax-v0.1.md` §9 `-g` 段扩展到 win；`nasm-gap-analysis` T8 的
     CodeView 行改「已落地」；状态/编年/会话交接。

## 白名单（允许改动）

新 `src/codeview.{c,h}`、`src/CMakeLists.txt`、`src/lang_obj.c`、
`src/lang_run.c`、`src/cli.c`、`tests/`、`tests/golden/expected/`、
`docs/adr/README.md`、`docs/adr/0101-debug-info-other-formats.md`、
`docs/syntax-v0.1.md`、`docs/comparison/nasm-gap-analysis-2026-11.md`、
`docs/development-status.md`、`docs/development-log.md`、
`.ai/sessions/`、`.workbuddy/memory/`。不改 `include/tatum/tatum.h`、
`src/config.{c,h}`、既有诊断码、Mach-O 路径（TC-138）。

## 验收

- [x] ADR-0101 转 Accepted、本卡转 Confirmed（人工批准范围）
- [ ] 红阶段：新用例在改动前二进制上全红
- [ ] 绿阶段：全通过，CodeView 记录结构合法、地址/行号与源码一致
- [ ] 无 `-g` 的 golden、三判据、七道门禁逐字节零变化
- [ ] Debug/Release CTest、`unit_tests.py` 全绿
- [ ] 受控文档、ADR 索引、状态与编年同步
- [ ] 提交信息含 type 前缀与 TC-139/ADR-0101 锚点（待用户授权）

## 实际改动 / 偏离项

- 已落地：新模块 `src/codeview.{c,h}` 生成 `.debug$S`（sig=4 + f3/f4/
  f2/f1 四子节）与 `.debug$T`（sig=4 + LF_ARGLIST/LF_PROCEDURE）；
  `src/CMakeLists.txt` 登记；`src/lang_obj.{c,h}` 给调试节特判 flags
  `0x42100040`；`src/cli.c` 放开六种格式、`src/lang_run.c` 分派。
- **取证修正**：初稿的 `S_GPROC32`/`S_COMPILE3` 是按 C++ 工具链推测，
  实测 NASM 只发 `S_OBJNAME`/`S_COMPILE2`/`S_LABEL32`；flags 实为
  `DISCARDABLE|ALIGN_1|INIT|R`（不是 `LNK_INFO|ALIGN_16`）。两处已
  记回 ADR-0101 §1.1。
- **偏离**：不追 NASM 的文件校验和 MD5（写固定 0，语义无影响）；
  producer 写 `Tatum`；符号记录的重定位位置按本 writer 的节符号口径，
  与 NASM 逐字节不同（判据是语义对拍，ADR-0101 D5）。
- **验证**：红阶段 6 例全红，绿阶段 14 例（含继承 ELF）全绿；
  `unit_tests.py` 356→384（与 TC-138 合计）；Debug/Release CTest
  各 280/280；三判据与七道门禁全绿；诊断码 492 不变、调用点 802→803
  （`codeview.c` 的 `diag_oom()`）。
