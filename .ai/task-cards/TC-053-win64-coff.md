---
card_id: TC-053
title: 新增 -f win64（COFF AMD64）目标文件输出
level: L2
status: Done
owner: funnyddq
created: 2026-11-19
related_adr: [ADR-0045]
related_task: [P9]
related_inv: [INV-01, INV-02]
---

# TC-053 `-f win64`（COFF AMD64）目标文件输出

> **L2**：新增 CLI 取值与产物契约（对象文件格式），并**收紧语言可见行为**
> （`-f win64` 下 `bits 16/32` 与 8/16 位符号重定位报错）。ADR-0045 已
> Accepted（用户 2026-11-19 选「全量开工」），本卡已落地。

## 目标

让 `tatum --frontend lang -f win64` 产出可被 MSVC `link.exe` / `lld-link`
直接接受的 COFF AMD64 `.obj`：节内容、重定位、全局符号三项与
`nasm -f win64` 的结构对拍相等。

不在范围内（ADR-0045 §4）：32 位 i386 COFF、`.drectve`/`.seh`、
`/Gy` 折叠、行号表。

## 设计方案

1. **格式枚举与 CLI**：`LangAsmFormat` 追加 `LANG_FMT_WIN64`；`cli.c` 的
   `-f` 解析加 `win64`，错误文案改为列出三个取值。
2. **判据收敛**：`lang_asm.c` 新增 `lang_fmt_is_obj()`（`!= LANG_FMT_BIN`），
   把 20 处 `format == LANG_FMT_ELF64` 替换掉。纯判据替换，不改字节——
   替换后用 Release 产物对 `tests/corpus` 抽一份源码做 `elf64` 前后 diff
   必须完全相同。
3. **模式门控**：`-f win64` 且 `bits != 64` 时在语句级报
   `format 'win64' requires bits 64`。
4. **writer**：`lang_obj_write_win64(const LangObj *, SBuf *)`，布局为
   文件头(20) → 节头表(40×N) → 节数据 → 重定位 → 符号表 → 字符串表。
   加数不重写（ADR-0045 D3 的表），只做类型映射；8/16 位重定位在**发射
   阶段**报错，不进 writer。
5. **验证脚本**：`tests/compare_nasm/coff_struct.py`——解析两个 `.obj`，
   比较节字节 / 重定位三元组 / 全局符号三张表。整文件逐字节不可用
   （NASM 写时间戳与 `.file` 绝对路径）。

## 改动清单（白名单）

- `src/lang_obj.h`、`src/lang_obj.c`（`LANG_FMT_WIN64`、COFF 结构声明、writer）
- `src/cli.c`、`src/cli.h`（`-f` 取值与文案）
- `src/lang_asm.c`（`lang_fmt_is_obj()` 替换、两处诊断）
- `tests/unit/test_lang_obj.c`（新文件则同步 `CMakeLists.txt` 与
  `tests/test-cases.cmake`）、`tests/unit/test_cli.c`（若有 CLI 断言）
- `tests/compare_nasm/coff_struct.py`、`tests/test-cases.cmake`
- `docs/design-object-files.md`、`docs/syntax-v0.1.md`、
  `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`

## 验收

1. 三行基线（`call g` / `mov eax,[g]` / `ret`）与 `nasm -f win64` 结构对拍
   相等：`.text` 字节 `e8 00 00 00 00 8b 04 25 00 00 00 00 c3`、重定位
   `(1, REL32→g)` 与 `(8, ADDR32→g)`、全局符号 `f`(sec 1, val 0)。
2. `-f win64` + `bits 32` 报 `requires bits 64`；`bits 64` 下 16 位符号
   字段报 `no 16-bit relocation`（带行列号）。
3. `-f win64` 产物能被 `dumpbin /headers`（或等效解析）读出 1 节、2 重定位、
   符号表按 D5 的类与 aux 组织。
4. 既有 `bin`/`elf64` 产物字节不变（判据收敛的回归保护）。
5. Debug/Release 全量 ctest 各 239 项起（新增用例计入），五道门禁全绿。

## 验证矩阵

`docs/testing.md` §1.1「编码器/输出 writer」行：先写失败测试（结构对拍 +
两条负例），再实现；`check_insn_tables.py` 不受影响（未改数据表）。
