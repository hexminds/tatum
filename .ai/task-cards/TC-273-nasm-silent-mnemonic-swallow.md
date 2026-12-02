---
card_id: TC-273
title: NASM 方言未实现助记符不再静默输出 0 字节
level: L1
status: Confirmed
owner: funnyddq
created: 2026-12-02
confirmed: 2026-12-02
related_adr: -
related_task: 指令覆盖普查 2026-12（TC-273…TC-279）
related_inv: INV-01, INV-06, INV-07
---

# TC-273 NASM 方言未实现助记符不再静默输出 0 字节

## 目标

`--syntax nasm` 下，NASM 认识、tatum 尚未实现的**无操作数助记符**
（如 `fptan`、`encls`、`xtest`）不再被当作标签静默产出 0 字节；
改为带源位置的 `AS121`。带冒号的同名标签与普通标签不受影响。

## 依据

- 普查报告：[`docs/comparison/insn-coverage-census-2026-12.md`](../../docs/comparison/insn-coverage-census-2026-12.md)
  §5：77 个助记符 `rc=0` 且 0 字节。
- 现状：`asm_labels()` 先把行首标识符当标签，`asm_body()` 再无机会
  报「不支持的指令」。
- NASM 对 `fptan`/`encls` 是有效指令，不会当标签；这里不是扩展语义，
  是补齐 NASM 方言的既有目标（ADR-0074）。

## 设计方案

### 1. 改动点与文件

- `tools/nasm_unimplemented.dat`（新增）：一行一个「NASM 有、tatum 表没有」
  的助记符；由脚本生成，不手改。
- `tools/gen_nasm_unimplemented.py`（新增）：读 NASM `x86/insns.dat` 与
  `tools/insns.dat`，展开 `$group` 后求差集；`--check` 只比对不写盘。
- `src/lang_asm_reserved.h`（新增生成物）：由上述脚本生成的只读名字表。
- `src/lang_asm_symbol.c`：`nasm_opens_stmt()` 在判定「后一个词是否语句头」
  时查保留表；命中则前一个裸词不再被当标签，语句进入 `asm_body()`，
  由既有 `do_insn` 路径报 `AS121`。
- `tests/test-cases.cmake`、`docs/test-cases.md`（重生成）：新增用例。
- `docs/00-index.md` §1.4：登记新的生成物与 `--check`。
- `docs/keywords.md` 或 `docs/syntax-v0.1.md`：说明该诊断。

### 2. 取向

- 通过 `nasm_opens_stmt()` 把保留词视为语句头：`asm_labels()` 不再把
  `fptan`/`encls` 吞成标签，`asm_body()` 走既有 `AS121` 路径；带冒号的
  `fptan:` 与 `fptan equ 1` 不受影响。
- 保留表按「NASM 全集 − tatum 表」生成；后续 TC-274…TC-279 补行后
  重新生成，名字自然移出。
- 诊断复用 `AS121`（不支持的指令），不新增错误码。

### 3. 兼容性与影响面

- 不再接受「把 `fptan`/`encls` 当无冒号标签」的写法；NASM 本身也不接受，
  属于修正而非破坏。
- 不改变任何已支持指令的字节、CLI 选项或退出码；`lang` 前端行为不变。
- 生成物需登记到 `00-index.md` §1.4，否则违反 INV-02。

### 4. 被否决的方案

- **所有未知无操作数词一律报错**：会拒绝 NASM 合法的无冒号标签，破坏
  方言兼容。
- **构建时解析 NASM 源码**：引入构建期外部依赖，违反 INV-05。
- **只修 `fptan` 等少量硬编码**：77 条会随 AVX-512/系统指令继续增长。

### 5. 验证方式

- 新增用例：`bits 64` + `fptan` → `AS121`；`fptan:` → 0 字节通过；
  `foo` → 标签通过；`movntps [rax], xmm0` 仍 `AS121`。
- `gen_nasm_unimplemented.py --check` 纳入 CTest（缺 NASM 源时 SKIP 77）。
- 完整 Debug/Release `ctest`；`check_docs.py`。

## 允许改动的文件

- `tools/nasm_unimplemented.dat`、`tools/gen_nasm_unimplemented.py`
- `src/lang_asm_reserved.h`（生成物）、`src/lang_asm_symbol.c`
- `tests/test-cases.cmake`、`docs/test-cases.md`、`tests/` 下新增用例
- `docs/00-index.md`、`docs/keywords.md` 或 `docs/syntax-v0.1.md`

## 明确禁止

- 手改 `src/lang_asm_reserved.h` 而不重新生成。
- 借机改其他诊断文案、退出码或标签语法。
- 把保留表实现成运行期读文件（违反单文件可执行与 INV-05）。

## 验收

- 77 条静默项中，能在 NASM 侧独立成立的无操作数助记符全部报 `AS121`。
- `fptan`/`encls`/`xtest` 三例有 CTest 覆盖，stdout/stderr/rc 全部校验。
- 生成物 `--check` 通过；完整 Debug/Release ctest 通过。

## 实际改动 / 偏离项

- 2026-12-02 计划调整：原方案在 `asm_labels()` 内查表并返回 `AS121`；
  实施改为在 `nasm_opens_stmt()` 把保留词判为语句头，复用
  `asm_body()`/`do_insn` 的既有 `AS121` 路径。行为目标不变，改动更小，
  且能同时覆盖带操作数的未实现助记符。
- 生成物：`tools/gen_nasm_unimplemented.py` 读 NASM 3.02 `x86/insns.dat`
  （1993 个真实助记符，剔除 `Jcc`/`SETcc`/`SETccZU` 条件占位模板——它们在
  NASM 里按普通标识符处理）与 `tools/insns.dat`（1715），差集 612，生成
  `tools/nasm_unimplemented.dat` 与 `src/lang_asm_reserved.h`。
- 代码：`src/lang_asm_symbol.c` 新增 `nasm_reserved_mnemonic()`（排序数组 +
  大小写不敏感二分查找），命中即视为语句头；未实现的无操作数助记符进入
  `asm_body()` 的既有 `AS121` 路径。
- 测试：`tests/unit_tests.py` 的 `TestNasmSyntax` 新增 6 条——`fptan`/
  `encls`/`xtest` 报 `AS121`、诊断带 `t.asm:2:1`、`fptan:` 与普通无冒号
  标签仍通过、带操作数的 `movntps` 仍报错、默认方言隔离。
- CTest：`tests/CMakeLists.txt` 注册 `nasm_unimplemented_gen`
  （`--check`，缺 NASM 源 SKIP 77）；`tests/test-cases.cmake` 与
  `docs/test-cases.md` 同步（288 条）。
- 文档：`docs/00-index.md` §1.6/§1.7 登记生成器与两个生成物；
  `docs/syntax-v0.1.md` §9.5.3 说明该诊断（1.78→1.79）。
- 验证：`gen_nasm_unimplemented.py --check` 612 一致；普查复查
  `diff 77→1`（仅剩 `SMSW ax` 的 `66` 前缀字节差，非静默 0 字节，与本次
  行为无关），静默 0 字节类别清零；完整 Release/Debug ctest 各 287/287；
  `check_docs.py`、`gen_test_docs.py --check`、`doc_version.py --check`、
  `git diff --check` 均通过。
- 偏离：卡内「登记到 `docs/00-index.md` §1.4」按当前文档结构落到 §1.6
  测试门禁与 §1.7 生成器两节（§1.4 现为计划与流程）；注册 CTest 需要改
  `tests/CMakeLists.txt`，按「tests/ 下新增用例」理解。
