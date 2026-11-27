---
card_id: TC-145
title: 覆盖率引导 fuzz：libFuzzer 进程内 harness
level: L2
status: Completed
owner: funnyddq
created: 2026-11-27
related_adr: [ADR-0105]
related_task: [TC-072, TC-085, TC-086, TC-099]
related_inv: [INV-05]
---

# TC-145 覆盖率引导 fuzz：libFuzzer 进程内 harness

> 设计见 ADR-0105（已 `Accepted`）。2026-11-27 用户确认开工后实施，实施结论与
> 四处偏离见 ADR-0105 §7；白名单之外的文件未改，`src/` 只多了一处
> `target_compile_options` 与一个提前 `return()`。

## 目标

- 新增进程内 harness `tests/fuzz/fuzz_tatum.c`：`LLVMFuzzerTestOneInput`
  按首字节分派到三条路径（`asm` 全前端、`lang` 前端、反汇编
  `lang_disasm_one()`），比例 2/3 + 1/3 与 ADR-0055 D8 一致。
- 新增构建选项 `TATUM_FUZZ`（默认 `OFF`，只接 clang-cl），把
  `-fsanitize=fuzzer-no-link,address` 加到 `tatum_core`、
  `-fsanitize=fuzzer,address` 加到 harness。
- 语料与词典进仓库（`tests/fuzz/corpus/`、`tests/fuzz/tatum.dict`），
  崩溃产物落 `temp/fuzz-failures/` 不进仓库。
- 跑一轮短 fuzz（`-runs=20000`）留下覆盖率与执行速度数字，写进
  `docs/08-security-privacy.md` §2，把「libFuzzer 未接 harness」这条改成
  「已接，见 ADR-0105」。

## 依据

- ADR-0105 D1–D8。
- `include/tatum/tatum.h`：`tatum_run_stream()` 是唯一进程内汇编入口。
- `src/lang_disasm.h`：`lang_disasm_one()` 不写 `FILE*`，只解一条指令。
- `docs/08-security-privacy.md` §2 T-01 的「仍缺」清单。

## 变更级别与理由

**L2**。理由：新增构建选项与构建目标（构建契约变更）、新增受控文件若干，
并把一条安全项的结论从「缺」改为「有」。不改 `src/`、不改产物字节、
不新增诊断码、不动公共头。

## 影响文件

- `tests/fuzz/fuzz_tatum.c`（新增）
- `tests/fuzz/tatum.dict`（新增）
- `tests/fuzz/corpus/asm/*.asm`、`tests/fuzz/corpus/disasm/*.bin`（新增种子）
- `CMakeLists.txt`：新选项 `TATUM_FUZZ` 与编译器校验
- `tests/CMakeLists.txt`：`fuzz_short` 目标（仅 `TATUM_FUZZ=ON` 时注册）
- `docs/adr/0105-coverage-guided-fuzz.md`、`docs/adr/README.md`（索引）
- `docs/08-security-privacy.md` §2/§8、`docs/testing.md` §1.1
- `docs/09-operations.md`（新增「怎么跑长跑」一条，可选）
- `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`

## 不做（白名单外）

- 不改 `src/` 下任何文件；不给 `tatum` 加命令行选项。
- 不把 `fuzz_short` 注册进默认 CTest；不接 CI。
- 不新增诊断码；不改 `tests/fuzz/fuzz_smoke.py` 的既有语义。
- 不在本卡修 fuzz 找出来的 bug（另开 BUG 卡）。

## 实施步骤（红 → 绿）

1. **红阶段**：先只加 `fuzz_tatum.c` 与 CMake 接线，**不填语料**。判据是
   「默认树 `cmake --build` 完全不变（`TATUM_FUZZ=OFF`）、
   `TATUM_FUZZ=ON` 的 clang-cl 树能编出 `fuzz_tatum.exe` 并跑起空语料」。
   真正的红信号是：此时 harness 里对 `tatum_run_stream()` 的返回值检查
   还没写，故意喂一个必然失败的空输入，确认「没有断言时它照样退出 0」——
   把这条当反例记进卡里，再补检查。
2. **绿阶段**：补语料与词典，跑 `-runs=20000`，记录 `cov`/`ft`/`exec/s`；
   再跑一次 `-runs=20000 -seed=<同值>` 确认可复现。
3. **收口**：`fuzz_short` 在 `TATUM_FUZZ=ON` 树里注册通过；
   默认 MSVC 树 CTest 仍是 282/282（数字不变，因为没有新增用例）；
   七道门禁全绿；文档与状态同步。

## 验收

- [x] ADR-0105 转 `Accepted`、本卡转 `Confirmed`（2026-11-27 用户批准）
- [x] `TATUM_FUZZ=OFF`（默认）时配置与产物不变：默认 Debug 树重建后
      CTest 仍 **282/282**，`fuzz_short` 不在其中
- [x] `TATUM_FUZZ=ON` + 非 clang-cl 时 `FATAL_ERROR`（实测用 VS 生成器
      配到 MSVC 时即报「只在 clang-cl 上可用」）
- [x] `fuzz_tatum.exe` 跑 `-runs=20000` 不崩：43 s、465 exec/s、
      `cov 3452` / `ft 13280`、语料 11 → 1512 单元
- [x] 三条路径都被执行过：语料里 `asm-*`（首字节 `c`）、`lang-*`（`a`）、
      `disasm-*`（`b`）各有种子，2 万轮内三条都吃到新覆盖
- [x] 覆盖率与 `exec/s` 记入 `08-security-privacy.md` §2 与 `ADR-0105 §7.1`
- [x] `fuzz_smoke` 语义未变（未改脚本；ASan 树仍按原注入方式跑）
- [x] 默认树 Debug CTest 282/282；七道门禁全绿
- [x] 受控文档、状态、编年与 ADR 索引同步；诊断码不变（495）
- [ ] ~~fuzz 输入与 ASan 同时生效~~：**做不到**，本机 LLVM 只有动态 ASan，
      与自带静态 CRT 的 libFuzzer 混链会在 libFuzzer 内部假崩
      （ADR-0105 §7.2）。替代流程是「fuzz 长语料 → 回 ASan 树回放」，
      命令写在 `09-operations.md`

## 实际改动 / 偏离项

### 实际改动（按文件）

| 文件 | 改动 |
| --- | --- |
| `tests/fuzz/fuzz_tatum.c`（新增，约 170 行） | `LLVMFuzzerTestOneInput`：首字节 `% 3` 分派（`asm` / `lang` / 反汇编）；汇编侧喂 `tmpfile` 给 `tatum_run_stream()`，输出写系统临时目录；诊断走只计数 sink 并校验「返回 0 不许有 ERROR」；反汇编侧逐条 `lang_disasm_one()` + `lang_disasm_print_row()` 渲染进 `tmpfile`，单轮最多 4096 条 |
| `tests/fuzz/corpus/`（新增 10 个种子 + README） | 6 个手写（宏、对象格式、16 位、EVEX、经典字节、EVEX 字节）+ 4 个从 `tests/fuzz/seeds/` 加首字节复制而来；README 说明「首字节是出口选择器」这个非常规约定 |
| `tests/fuzz/tatum.dict`（新增） | 82 条：助记符、伪指令、`%` 指令、装饰符、尺寸词、段前缀 |
| `CMakeLists.txt` | 新选项 `TATUM_FUZZ`（默认 `OFF`，只接 clang-cl，与 `TATUM_SANITIZE=undefined` 互斥）；覆写 `CMAKE_C_LINK_EXECUTABLE` 让 clang-cl 直接链接 |
| `src/CMakeLists.txt` | `TATUM_FUZZ=ON` 时给 `tatum_core` 加 `-fsanitize=fuzzer-no-link` 并提前 `return()`（该树只产 harness） |
| `tests/CMakeLists.txt` | 顶部 `TATUM_FUZZ=ON` 分支：`fuzz_tatum` 目标、语料复制到构建目录、`fuzz_short`（2 万轮）注册，随后 `return()` |
| `tests/test-cases.cmake`、`docs/test-cases.md` | 新增 `fuzz_short` 的用例说明（283 条） |
| `docs/adr/0105-coverage-guided-fuzz.md` | 转 `Accepted`（0.2），新增 §7 实施结论（四处偏离 + 实测数字） |
| `docs/08-security-privacy.md`、`docs/testing.md`、`docs/09-operations.md` | §2/§8 结论、验证矩阵的一行、fuzz 树怎么建怎么跑怎么回放 |

### 偏离项

1. **不叠 ASan**（D4/D5 原写「ASan + 覆盖率」）。本机 LLVM 23 只发布动态
   ASan（要求 `/MD`），而同版本 `clang_rt.fuzzer-x86_64.lib` 自带静态 CRT
   对象；混链时链接期几百条 `LNK4217`、运行期在**空输入**上就报
   `_asan_wrap_strlen` 的 `global-buffer-overflow`（错在 libFuzzer 内部）。
   改为只做覆盖率插桩（`/MT` 静态 CRT，与 libFuzzer 一致）。后果：fuzz
   找到的输入要拿回 ASan 树回放，**这不等于 ASan 覆盖了 fuzz 输入**。
2. **链接改由 clang-cl 驱动**：CMake 默认 `vs_link_exe` → `lld-link`，
   `-fsanitize=fuzzer` 到不了驱动、运行时库不加。覆写
   `CMAKE_C_LINK_EXECUTABLE`，且**不能**展开 `<LINK_FLAGS>`（`/machine:x64`
   会被 clang-cl 当输入文件）。代价：不嵌 manifest。
3. **fuzz 树只产 harness**：其余目标链不到 sancov 运行时，`src/` 与
   `tests/` 的 CMakeLists 在该选项下提前 `return()`。默认树一行不受影响。
4. **语料复制到构建目录**：fuzz 会往第一个语料目录生长（2 万轮 +1415 个
   单元），直接用 `tests/fuzz/corpus` 会把仓库写脏。
5. **额外观察**：链接时 clang-cl 还自动带入 `clang_rt.ubsan_standalone`，
   等于 UB 检查也在跑；未刻意关掉（只产生警告，不影响产物）。

## 风险

- **单轮成本失控**：深层宏递归 + 大输入会让单轮到秒级，libFuzzer 的
  `-timeout=10` 会把它们当超时杀掉，看起来像「崩溃」。缓解：`max_len`
  压到 64 KB，先测单轮 P99 再谈 `-max_total_time`。
- **诊断 sink 只计数会掩盖问题**：汇侧契约「返回非 0 表示有错误」仍能
  判，但错误码分布丢了。若将来要 fuzz 诊断码，得换一个记录前 N 条码的 sink。
- **语料进仓库会膨胀**：本卡限定 < 64 KB；若后续语料增长，改用
  「生成脚本 + 少量种子」。
