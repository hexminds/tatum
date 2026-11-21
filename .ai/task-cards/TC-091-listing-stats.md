---
card_id: TC-091
title: 清单统计信息附录（`; stats`）
level: L2
status: Done
owner: funnyddq
created: 2026-11-21
related_adr: [ADR-0060, ADR-0028, ADR-0008]
related_task: [TC-029, TC-089, TC-090]
related_inv: [INV-04]
---

# TC-091 清单统计信息附录（`; stats`）

## 目标

`-l` 的清单现在有语句行 + `; symbols` + `; xref` 三段。按 ADR-0060 追加
第四段 `; stats (N sections)`，给每段的 `size`（字节）与
`stmts`/`insns`/`data`（三列都是「条」），并给一行 `; total`。同时把
清单的哨兵断言从「第 N 行」改成**按节头定位**，还掉加一次节就要改一遍
断言的债。

## 依据

- ADR-0060（Proposed，用户 2026-11-21 批准）定了口径与格式；
- ADR-0028 §3 曾否决「顺带输出统计信息」，理由是**口径未定**（条数按
  语句还是按展开行）——本卡把它定死为「展开后语句数 + 三列同单位」；
- `syntax-v0.1.md` §9.7 第一句「清单……不含统计信息（各段字节数、
  指令条数）」需要改写；
- `src/lang_asm.c:89`–`96` 的 `LstRec` 有 `b_len`（有没有字节）但没有
  「指令还是数据」这个信息，所以要在分派点标注。

## 变更级别与理由

L2：`-l` 的输出是 CLI 契约（`syntax` §9.7 + 用户手册 + golden 用例），
按 `change-control.md` §1 需 ADR（ADR-0060）+ 任务卡。产品字节
（`-f bin|obj`）不受影响。

## 设计方案（编码前必填）

1. **改动点与文件**

   | 文件 | 改什么 |
   | --- | --- |
   | `src/lang_asm.c` | `LstRec` 加 `kind`；`Asm` 加 `cur_kind`；`asm_stmt_inner()` 各分派点标注；新增 `render_listing_stats()` 并在 `render_listing()` 末尾调用 |
   | `tests/unit/test_lang_asm.c` | 新增 `; stats` 断言；把「清单在第 N 行结束」的哨兵改成按节头定位 |
   | `tests/golden/` | `-l` 用例重新生成并逐行复核 |
   | `docs/syntax-v0.1.md` §9.7 | 改写「不含统计信息」那句 |
   | `docs/guide-user-manual.md` / `.tex` | `-l` 一节补 `; stats` |
   | `docs/03-requirements.md` / `07-traceability.md` | 新增 FR |
   | `docs/development-{status,log}.md` | 本批记录 |

2. **取向：类别在分派点标注，`LstRec.kind` 三值**

   `asm_stmt_inner()` 的分派顺序是固定的十二个分支，在每支的
   `return` 前把 `a->cur_kind` 设好：

   | 分支 | kind |
   | --- | --- |
   | `db`/`dw`/`dd`/`dq`（`is_data_directive()`）、`float`、`double` | **DATA** |
   | `global`/`extern`/`type`/`org`/`section`/`align`/`res*`/`bits`/`cpu`、纯标签语句 | **OTHER** |
   | 落到最后的 `encode_insn()` | **INSN**（默认值） |

   默认值取 OTHER（入口置位），只有 `encode_insn()` 那条路改成 INSN。
   理由：写漏一个布局分支的后果是「少数一条指令」，比「多算一条指令」
   容易发现（总量对不上时会去数）。

   **`align` 归 OTHER 而不是按字节判**：它确实写填充字节，但不是指令。
   这也是 §4 里 ADR-0060 那句「OTHER = 不产出字节的语句」需要按实现
   修正的地方——已在 ADR 里补一句。

3. **取向：统计只扫一遍清单数组**

   `render_listing_stats()` 只依赖 `a->list[0..n)`、`a->n_secs`、
   `a->secs[k].name/.size`，不碰编码器与布局。先在栈上按段号累加
   （`n_secs` 是个位数），再出一张表 + 总计行。

   语句归属的段 = `r->sec`；`sec < 0` 或越界的记录（第一趟失败的语句）
   计入总计的 `stmts` 但不进任何段行——**总计可能大于各行之和**，
   这个差额本身是信息（有语句没归到段），ADR里写明。

4. **被否决的方案**

   见 ADR-0060 §3（加开关、只给字节、字节恒等式、渲染期字符串表、
   并进 `; section` 头行、按源码语句计）。本卡不重复。

5. **兼容性与影响面**

   - `-f bin|elf64|win64|macho64|elf32|win32|macho32` 的产物字节**零变化**
     （只在 `want_list` 时收集，且统计是渲染期只读）。
   - `-l` 的文本：末尾多一段；前面的语句行/符号表/交叉引用**逐字节不变**。
   - 不开 `-l` 时零成本（`cur_kind` 只在 `want_list` 路径上被读）。

6. **验证方式**

   - **单元**：`test_lang_asm` 新增 `; stats` 的行文本断言（含 nobits 段、
     空段、只有布局语句的段）；哨兵改为「找 `; stats (` 行，其后恰有
     N 行」。
   - **Golden**：`-l` 用例重新生成后逐行复核 diff，确认只有新增段落。
   - **全量**：Debug/Release ctest 各 262/262；七道门禁全绿。
   - **产物**：抽一条 `-f bin` 用例比对加统计前后字节相同（单测里已有
     `listing changed the output bytes` 断言，沿用）。

## 验收标准

- [x] `LstRec.kind` + 分派点标注，`align` 归 OTHER
- [x] `; stats (N sections)` 段 + `; total` 行，列宽照 ADR-0060 D5
- [x] 单测覆盖：普通两段、nobits 段、空段、无段
- [x] 清单哨兵改成按节头定位（不再依赖「第 N 行」）
- [x] golden `-l` 用例重新生成并复核
- [x] `syntax` §9.7 / 用户手册 / `.tex` / FR / traceability 同步
- [x] Debug + Release ctest 262/262，七道门禁全绿
- [x] 提交信息含 type 前缀与编号锚点

## 实际改动 / 偏离项（完成后填写）

**改动**：`src/lang_asm.c` 加 `LST_KIND_*` 三值 + `LstRec.kind` +
`Asm.cur_kind`；`asm_stmt_inner()` 入口置 OTHER、`encode_insn` 分支置
INSN、`db`/`dw`/`dd`/`dq`/`float`/`double` 置 DATA；`asm_stmt()` 把
`cur_kind` 存进记录；新增 `render_listing_stats()`（栈上按段累加，只读
`a->list`/`a->secs`），在 `render_listing()` 末尾调用。

**偏离 2 处**：

1. **表头按数目取单复数**：设计里写 `; stats (N sections)`，实现成
   `; stats (1 section)` / `; stats (3 sections)`。ADR-0060 D5 已补这一句。
2. **ADR 里「OTHER = 不产出字节的语句」这句定义不严**：`align` 会写填充
   字节却不是指令。实现按「分派点归类」而不是「有没有字节」，ADR-0060
   D3 已改成点名列出布局类伪指令。

**统计数字核对**（`tests/golden/cases/lang_listing.tasm`）：`.text` 28 字节
= 3+2+2+3+2 指令 + 16 数据；`stmts 8` = `start:`/5 条指令/`msg:`/`db`；
总计 11 条 = 8 + `bits 16`/`org`/`cpu`（这三条尚未进段，只进总计）。

**测试**：新增 `list_find_section()` 助手 + 5 处哨兵改造（16 位 bin、
64 位 bin、空源码、多段 align、elf64 三段含 nobits）+ 每处的 `; stats`
断言。`test_lang_asm` 8588 → **8611**。`golden_lang_listing` 重新生成，
diff 只有新增一节。

**验证**：Debug/Release ctest 各 **262/262**；七道门禁全绿；
`FR-90` + traceability 行 + `syntax` §9.7 + 手册 md/tex 同步。

**环境问题**：双配置构建时 `tatum-dbg.vcxproj` 的 post-build 复制报
`Permission denied`，是残留的 `tatum-dbg.exe` 进程占用，杀掉后正常，
与代码无关。
