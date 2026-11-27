---
title: 调试产物消费者兼容性修复（ELF aranges / COFF 符号表 / CodeView）
adr_id: ADR-0102
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-27
source_of_truth: false
---

# ADR-0102 调试产物消费者兼容性修复（ELF aranges / COFF 符号表 / CodeView）

- **状态**：Accepted（2026-11-27，用户卡片批准 TC-140 / TC-141 开工）
- **日期**：2026-11-27
- **影响范围**：`src/dwarf.c`、`src/codeview.c`、`src/lang_obj.{c,h}`、
  `tests/unit_tests.py`、`tests/golden/expected/`、`docs/syntax-v0.1.md`
  与受控文档。
- **相关**：ADR-0099（ELF DWARF）、ADR-0101（Mach-O DWARF / win CodeView，
  其 §4.1 记录本 ADR 的取证来源）、TC-136/138/139（既有 `-g` 实现）、
  NASM 3.02 与 MSVC `link.exe` 14.52 / LLVM `llvm-symbolizer` 24.0.0git。

## 1. 背景与证据

ADR-0101 §4.1 已登记消费者端复审：Mach-O 通过，ELF 与 win 不通过。
本 ADR 把「结构合法」提升为「真实消费者可读」，证据如下（均在同一源
`temp/debug-consumer/t.asm`，产物与临时修补对象保留在该目录）：

1. **ELF**：`llvm-symbolizer --obj=t64.o` 报
   `premature terminator entry at offset 0x10`，只给 `_start` / `??:0:0`。
   Tatum `.debug_aranges` 的 `high_pc` 字节是 0，加数 6 挂在
   `.rela.debug_aranges` offset `0x18`；NASM 同位置直接写常量 6，
   只有 `low_pc` 走重定位。临时把 high_pc 改成 6 后消费者正确输出
   `t.asm:5` / `t.asm:6`。
2. **COFF 符号表**：MSVC `link.exe /DEBUG` 对 Tatum `win64 -g` 与无 `-g`
   对象都报 `LNK1235`，`dumpbin.exe` 在首条符号后异常；NASM 对象 rc=0。
   `coff_write()` 首条符号是全零项，NASM 首条是 `.file`。
   临时删除全零符号并下调重定位符号下标后，无调试对象可链接。
3. **CodeView**：原始 `-g` 对象另有 `LNK4209`。逐字节对照发现
   ① f3/f4/f2/f1 子节之间缺 4 字节对齐（Tatum 下一个头在 `0x13`，
   NASM 在 `0x4c`）；② `.debug$T` 的 `LF_PROCEDURE` 数据 8 字节，
   NASM 12 字节；③ f2 缺 C13 line block header（NASM 12 字节
   `02 00 00 00 / 1c 00 00 00 / 00 00 00 00`）；④ `S_LABEL32` 的
   segment 字段写成 4 字节，NASM 是 2 字节；⑤ `.debug$S` 重定位类型
   与字段不匹配：地址字段应 `SECREL`(0x0b)，segment 字段应
   `SECTION`(0x0a)，Tatum 两类都写 `ADDR32`(0x02)；⑥ COFF 重定位
   没有 addend 字段，但 `lang_obj_add_reloc()` 的 addend 在 COFF writer
   中被丢弃，调试地址字段全为 0，NASM 把非零加数直接写进字段。
4. **临时原型边界**：在 `temp/debug-consumer/t64-cvfix*.obj` 逐步补
   ①–⑥、绝对源路径与 `.file` 符号后，`link.exe /DEBUG` 已 rc=0，
   但 `llvm-symbolizer` 仍只给 `_start` / `??:0:0`。因此「能链接」
   与「能读源码行」必须分两级验收，后者仍需在 TC-141 内继续取证。

## 2. 决策

### D1 ELF：`high_pc` 写常量，`low_pc` 保留重定位

`emit_aranges()` 对 `low_pc` 继续用 `put_patch_addr()`；对 `high_pc`
直接写 `text_size`，不挂重定位。判据与 NASM 3.02 一致：未链接对象里
`(low_pc,high_pc)` 不能同时为 0，否则 LLVM 把表首项当提前终止。
`.debug_info` / `.debug_line` 的地址字段口径不变。

表头之后一律补齐到 16 字节，使首项落在**单项大小（8 字节）的整数倍**上。
32 位的表头同样是 12 字节，原先只给 64 位补对齐，导致 ELF32 的项从
offset 12 开始，LLVM 报 `address range table at offset 0x0 has length
that is not a multiple of the tuple size`（虽仍能回落到 `.debug_line`
给出行号，属「带告警可用」）。NASM 3.02 在 elf32/elf64 都在此补 4 个 0。

### D2 COFF：符号表不设空首项，`-g` 时补 `.file`

删除 `coff_write()` 的全零首符号；节符号与用户符号下标整体左移，
所有重定位的 `SymbolTableIndex` 同步重算。每个对象格式都必须可被
MSVC `dumpbin` / `link` 解析。仅 `-g` 时在符号表首部加一条 `.file`
（StorageClass `DEBUG`=103）和 aux 文件名，与 NASM 对拍；无 `-g`
对象的符号表只做「去空首项」这一处必要变化，golden 需按实际字节更新。

### D3 CodeView：按 C13 记录布局修结构，并把 addend 写回字段

- 每个 `.debug$S` 子节（含最后一个）之后补 0–3 字节，使下一子节头
  4 字节对齐；`Size` 字段仍是 payload 长度（NASM 实测口径）。
- `.debug$T` 的 `LF_PROCEDURE` 数据按 NASM 写 12 字节，arglist 索引
  用类型索引基值 `0x1000`，不再把 2 字节 0 当 arglist。
- f2 写 C13 line block header；地址字段用 `SECREL`，segment 字段
  用 `SECTION`，并保证行号/地址变化序列与 NASM 语义一致。
- `S_LABEL32` 的 segment 字段改为 2 字节，地址字段用 `SECREL`。
- COFF 重定位字段的 addend 必须在写节数据时回填（沿用 ELF32 writer
  的 `elf32_patch_addend()` 思路），不能只存在内部 `LangObjReloc`。

**范围边界**：源码行可被 `llvm-symbolizer` 稳定解析是本卡的最终验收；
若原型中仍未满足，TC-141 必须继续定位，不允许用「链接 rc=0」代替。

### D4 分两张卡，ELF 与 win 不合并

- **TC-140**：D1，ELF `.debug_aranges` 字段修正。
- **TC-141**：D2+D3，COFF 符号表与 CodeView 结构/行号修正。

理由同 ADR-0101 D1：writer、记录格式与消费者判据都不同；合并会让
回归面与失败定位失控。两卡可分别批准、分别提交。

### D5 验证判据分两级，外部工具不进 CI 硬依赖

- **门禁级**（必跑）：`unit_tests.py` 新增字段级断言，检查
  `high_pc` 无重定位、`nsym` 无空首项、子节对齐、记录长度/字段宽度、
  addend 已写回；Debug/Release CTest、三判据、七道门禁全绿，无 `-g`
  的 ELF 字节零变化，win golden 按 D2 的必要变化更新。
- **证据级**（本机执行并记录）：`llvm-symbolizer` 能解析 ELF 与
  win 链接产物的源码行，MSVC `link.exe /DEBUG` rc=0。工具来自本机
  VS 18 Enterprise，不加入 CTest 硬依赖，不把 PATH 缺失当通过；
  结果写入任务卡与编年。

## 3. 否决的路径

- **继续用自写解析器「结构合法」当验收**：ADR-0101 §4.1 已证明它
  放过三类真实消费者拒绝的产物，不能继续当唯一判据。
- **只删 COFF 空首符号、不改 CodeView**：原型证明这样至多让链接
  通过，源码行仍不可读；属于「静默不可用」，否决。
- **把 addend 只留在 `LangObjReloc`**：COFF 重定位没有 addend 字段，
  不写回就是让消费者看到全零地址；否决。
- **引入第三方调试信息库**：会改变项目的零运行时依赖约束；
  本修复只需按既有 NASM 实测布局补齐字段。
- **把 `llvm-symbolizer` / MSVC `link.exe` 设为 CI 必装工具**：
  本机工具路径不可移植；改为证据级验证并在任务卡记录版本与命令。
- **复刻 NASM 的绝对路径与 producer 字符串**：逐字节相同不是目标
  （ADR-0099 D6 / ADR-0101 D5）；只对齐消费者需要的结构与语义。

## 4. 风险与复审触发

- win32 尚未做消费者实测；TC-141 完成 win64 后必须补 win32 的
  `dumpbin` / 链接检查，否则不得宣称两种格式都修好。
- `.file` aux 文件名只有 18 字节，长路径会被截断；f3 保留完整路径，
  若消费者优先读 aux 则需要单独评估，不靠猜。
- MSVC 14.52 之后若改变 CodeView 容忍度，须重新取证 §1；
  NASM 基线升级同理。
- 若 TC-141 在补完 D3 后仍不能让 `llvm-symbolizer` 读出源码行，
  暂停提交，把 PDB 侧差异写成新证据并复审 ADR，不降低验收口径。

## 5. 验收

1. `-f elf64 -g` 对象经 `llvm-symbolizer` 输出 `t.asm:5` / `t.asm:6`，
   无 `aranges` 提前终止告警；ELF32 同口径检查。
2. `-f win64 -g` 对象经 MSVC `link.exe /DEBUG` rc=0，链接产物经
   `llvm-symbolizer` 输出源码行；win32 至少通过 `dumpbin` 结构检查。
3. 无 `-g` 的 ELF 对象字节零变化；win 对象只按 D2 的必要符号表
   变化更新 golden，其它字节零变化。
4. Debug/Release CTest、`unit_tests.py`、三判据、七道门禁全绿。
5. `docs/syntax-v0.1.md`、任务卡、状态、编年与 ADR 索引同步。

## 6. 实施结论（2026-11-27）

源码与字段级断言在 TC-140 / TC-141 内落地，证据级复跑全部通过。工具：
MSVC 14.52.37029 `link.exe` / `dumpbin.exe` / `llvm-symbolizer.exe`
（`VC/Tools/MSVC/14.52.37025/bin/Hostx64/x64/`），NASM 3.02 对照。
源文件 `temp/debug-consumer/t.asm`（64 位）与 `t32.asm`（32 位），
第 5 行 `mov`、第 6 行 `ret`。

1. **ELF64**：`tatum -f elf64 -g` → `llvm-symbolizer --obj=… 0x0 0x1 0x2 0x5 0x6`
   输出 `t.asm:5:0` ×3、`t.asm:6:0`、`??:0:0`，无提前终止告警。
2. **ELF32**：同口径输出 `t32.asm:5:0` / `t32.asm:6:0`，无
   `not a multiple of the tuple size` 告警（见 D1 补充的对齐修正）。
3. **win64**：`link.exe -DEBUG -ENTRY:_start -SUBSYSTEM:CONSOLE` rc=0
   （无 `LNK1235` / `LNK4209`）；`llvm-symbolizer --obj=t64.exe
   0x140001000…0x140001006` 输出 `t.asm:5:0` / `t.asm:6:0`。
4. **win32**：`dumpbin -SYMBOLS` 结构可解析（`.file` 首条、两节符号与
   aux 长度正确）；`link.exe -MACHINE:X86 -ENTRY:start` rc=0，
   `llvm-symbolizer --obj=t32.exe 0x401000 0x401005` 输出
   `t32.asm:5:0` / `t32.asm:6:0`。比 D5 要求的「至少 dumpbin」更进一步。
5. **门禁**：Debug / Release CTest 各 280/280；`unit_tests.py` 397 条
   （原 384，新增 13 条消费者字段断言）；`test_lang_obj` 702 项
   （原 720，删掉空首符号的 18 项字节断言）；诊断调用点 803→805；
   无 `-g` 的 ELF/Mach-O 字节未变（golden 全绿）。

**偏离与说明**：

- **addend 写回范围收窄**：只有 CodeView 的 `SECTION`/`SECREL` 字段在
  写节字节时回填加数。普通 `REL32`/`ADDR32` 的加数由 COFF 重定位语义
  隐含（链接器按「字段现值 + 符号值」计算），回填会改变既有普通对象
  字节且与 NASM 不符；TC-141 的原文「所有重定位都写回」按此收窄。
- **未链接的 win 对象单独喂 `llvm-symbolizer` 仍给 `??:0:0`**：未重定位
  对象里行号表的地址是 0，消费者没有节基址可加。验收以链接产物为准，
  这也是 D5 写「链接产物经 `llvm-symbolizer`」的原因。
- **`.file` aux 的 18 字节截断**（§4 风险）本次未改：f3 保留完整路径，
  消费者实测读的是 f3 与 `.debug$S` 的 `NameIndex`，未见依赖 aux。
- **CodeView 的 `aranges` 无对应物**：win 侧没有范围表，`??:0:0` 之外的
  地址只能靠行号表；这是格式本身的性质，不是缺口。
