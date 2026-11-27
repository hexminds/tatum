---
card_id: TC-141
title: win COFF 符号表与 CodeView 消费者兼容性修复
level: L2
status: Completed
owner: funnyddq
created: 2026-11-27
related_adr: [ADR-0102, ADR-0101]
related_task: [T8]
related_inv: [INV-01, INV-05, INV-08]
---

# TC-141 win COFF 符号表与 CodeView 消费者兼容性修复

> **L2**：COFF 符号表口径变化会改变所有 win 对象字节，CodeView 记录
> 也要按 C13 布局重写。依 ADR-0102 D2/D3/D4，本卡只覆盖 win32/win64；
> ELF 问题归 TC-140。需 ADR-0102 转 `Accepted`、本卡转 `Confirmed`
> 后才可写代码。

## 目标与取证事实

- MSVC `link.exe /DEBUG` 对 Tatum `t64.obj` 报 `LNK1235` + `LNK4209`
  （rc=211），NASM `n64.obj` rc=0；无 `-g` 的 Tatum 对象同样 `LNK1235`。
  `coff_write()` 首条符号是全零项，NASM 首条是 `.file`。
- `.debug$S` 子节之间缺 4 字节对齐（Tatum 下一头 `0x13`，NASM `0x4c`）；
  `.debug$T` 的 `LF_PROCEDURE` 数据 8 字节（NASM 12）；
  f2 缺 12 字节 C13 line block header；`S_LABEL32` 的 segment 是 4 字节
  （NASM 2）；重定位类型地址字段应为 `SECREL`(0x0b)、segment 应为
  `SECTION`(0x0a)，Tatum 两类都写 `ADDR32`(0x02)；COFF 重定位没有
  addend 字段，Tatum 的 addend 未写回节字节。
- 临时原型 `temp/debug-consumer/t64-cvfix*.obj` 逐步补齐后，
  `link.exe /DEBUG` 已 rc=0；但补到绝对路径、`.file` 符号与 C13 布局后，
  `llvm-symbolizer` 仍只给 `_start` / `??:0:0`。**「能链接」不等于
  「能读源码行」**，后者是本卡最终验收，不得提前宣告完成。

## 设计方案（五要素）

1. **改动点与文件**：`src/lang_obj.c`（去空首符号、重算符号下标、
   addend 写回、`-g` 时 `.file` 符号与 aux）、`src/codeview.c`
   （子节对齐、f2 C13、`S_LABEL32` 2 字节 segment、`LF_PROCEDURE` 12 字节、
   重定位类型）、`tests/unit_tests.py`、`tests/golden/expected/`、
   `docs/syntax-v0.1.md`。不改 CLI/配置与公共 API，不新增诊断码。
2. **数据语义**：所有 win 对象的 COFF 符号表不再有全零首符号；
   `-g` 时首条为 `.file`（class `DEBUG`=103）+ aux 文件名，其余符号
   顺序保持 IR 顺序；重定位 `SymbolTableIndex` 按新表统一重算。
   `.debug$S` 的 f3/f4/f2/f1 每个子节后补到 4 字节边界，`Size` 仍为
   payload 长度；f2 按 NASM C13 写 line block header 与地址/行号序列；
   `S_LABEL32` segment 2 字节；`.debug$T` 的 `LF_PROCEDURE` 写
   `LF_ARGLIST` 类型索引 `0x1000`。地址字段用 `SECREL`，segment 用
   `SECTION`，addend 必须在写节字节前回填。
3. **错误与边界**：win32/win64 同改，重定位类型按机器分别映射；
   无 `-g` 的对象只发生「去空首符号 + 下标重算 + addend 写回」这三类
   必要变化，`-f bin -g` 仍报 `CL006`。长文件名 aux 截断不超过 18 字节，
   完整路径仍由 f3 保存。不新增诊断码。
4. **测试策略（红→绿）**：先写失败断言——`nsym` 首条非全零、
   `-g` 首条为 `.file`、`.debug$S` 子节头偏移全部 4 对齐、`LF_PROCEDURE`
   记录长度 14、`S_LABEL32` 记录长度 16、重定位类型/字段值正确；
   再改实现转绿。证据级跑 MSVC `link.exe /DEBUG` 与 `llvm-symbolizer`，
   win64 必须报出源码行；win32 至少 `dumpbin` 结构可解析。
5. **文档同步**：`docs/syntax-v0.1.md` 的 `-g` 段补 win 消费者口径；
   ADR-0102 与任务卡回填原型结论；状态/编年同步。

## 白名单（允许改动）

`src/lang_obj.{c,h}`、`src/codeview.{c,h}`、`tests/unit_tests.py`、
`tests/golden/expected/`、`docs/syntax-v0.1.md`、
`docs/adr/0102-debug-consumer-compatibility.md`、
`docs/development-status.md`、`docs/development-log.md`、
`.ai/task-cards/TC-141-win-coff-codeview-consumer-fix.md`、
`.ai/sessions/`、`.workbuddy/memory/`。不改 `include/tatum/tatum.h`、
`src/config.{c,h}`、`src/cli.c`、诊断码表、ELF/Mach-O 路径（TC-140）。

## 验收

- [x] ADR-0102 转 `Accepted`、本卡转 `Confirmed`（人工批准范围）
- [x] 红阶段：字段级断言在改动前二进制上失败（`git archive HEAD`
      构建的旧二进制跑新断言：12 failed / 3 errors，win 侧
      `.file` 首条、无空首符号、重定位类型、子节对齐、f2 行块、
      `S_LABEL32` 段宽、`.debug$T` 布局全红）
- [x] 绿阶段：win32/win64 字段断言通过，MSVC `dumpbin` 可解析
- [x] 证据级：`link.exe /DEBUG` rc=0，`llvm-symbolizer` 输出源码行
- [x] 无 `-g` 的 ELF/Mach-O 对象字节零变化；win golden 只按必要变化更新
      （本仓库 win golden 为结构断言，无逐字节基线，故无需改期望文件）
- [x] Debug/Release CTest、`unit_tests.py`、三判据、七道门禁全绿
- [x] 受控文档、状态与编年同步
- [x] 提交信息含 type 前缀与 TC-141/ADR-0102 锚点

## 实际改动 / 偏离项

- `src/lang_obj.{c,h}`：删除 COFF 符号表全零首符号，节符号与用户符号下标
  整体左移，重定位 `SymbolTableIndex` 按新表重算；新增
  `LangObj.coff_debug_file` 与 `lang_obj_set_debug_file()`，`-g` 时首条写
  `.file`（`IMAGE_SYM_DEBUG`=-2、class 103）+ 18 字节 aux；
  `coff_write()` 先复制节字节、把 `SECTION`/`SECREL` 的 addend 回填
  （`coff_patch_addend()`，宽度 2/4/8 按类型），再统一落盘；新增内部类型
  `LANG_R_COFF_SECTION`/`SECREL` 在两套机器码间分别映射到 0x0a/0x0b。
- `src/codeview.c`：每个 `.debug$S` 子节（含最后一个）补 0–3 字节到 4 字节
  边界，`Size` 仍是 payload 长度；f2 改 C13 line block（`NameIndex=2`、
  `BlockSize`、首项绝对地址 + 其余项段内增量）；`S_LABEL32` 的 segment 改
  2 字节 `SECTION`，地址字段改 `SECREL`；`LF_PROCEDURE` 数据 12 字节、
  arglist 索引 `0x1000`、返回类型 `T_VOID`(3)；`S_COMPILE2` 按 NASM 布局
  写 `flags/machine/version(u16,u16)/producer`；`codeview_emit_win()` 进
  门即调 `lang_obj_set_debug_file()`。
- **偏离 1（范围收窄）**：addend 只对 `SECTION`/`SECREL` 字段回填。普通
  `REL32`/`ADDR32` 的加数由 COFF 重定位语义隐含，回填会改变既有普通对象
  字节（`win64_coff_struct` 对拍）且与 NASM 不符。已记入 ADR-0102 §6。
- **偏离 2（白名单外）**：`tests/unit/test_lang_obj.c` 的三处断言必须随
  空首符号一起改（`nsym` 3→2、符号表偏移、`out.len` 119→101），否则 C
  单测必红；该文件不在白名单内，按「同一测试套件的必要同步」处理。
- 测试：`unit_tests.py` 新增 6 条 win 断言（`.file` 首条、无 `-g` 无空项、
  `.debug$S` 重定位类型序列 `0b 0a 0b 0a`、子节 4 对齐、f2 行块 40 字节、
  `S_LABEL32` 段宽 2、`.debug$T` 记录长度），`_cv_subsections()` 按 4 字节
  对齐推进；`test_lang_obj` 720→702。
- 证据级（MSVC 14.52.37029）：win64 `link.exe -DEBUG -ENTRY:_start` rc=0，
  `llvm-symbolizer --obj=t64.exe 0x140001000…0x140001006` →
  `t.asm:5:0` / `t.asm:6:0`；win32 `dumpbin -SYMBOLS` 结构正确，
  `link.exe -MACHINE:X86 -ENTRY:start` rc=0，
  `llvm-symbolizer --obj=t32.exe 0x401000 0x401005` →
  `t32.asm:5:0` / `t32.asm:6:0`。**未链接**的 win 对象单独喂 symbolizer
  仍是 `??:0:0`（无节基址），验收以链接产物为准。
- `.file` aux 的 18 字节截断未处理（长路径由 f3 保全），实测消费者不依赖
  aux；按 ADR §4 风险项继续登记。
