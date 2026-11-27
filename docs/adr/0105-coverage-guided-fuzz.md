---
title: 覆盖率引导 fuzz：libFuzzer 的进程内 harness
adr_id: ADR-0105
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-27
source_of_truth: false
---

# ADR-0105 覆盖率引导 fuzz：libFuzzer 的进程内 harness

- **状态**：Accepted（2026-11-27，用户确认开工；实施结论见 §7）
- **日期**：2026-11-27
- **影响范围**：`tests/fuzz/fuzz_tatum.c`（新增）、`tests/fuzz/tatum.dict`
  （新增）、`tests/fuzz/corpus/`（新增种子）、`CMakeLists.txt`（新选项
  `TATUM_FUZZ`，默认 `OFF`）、`tests/CMakeLists.txt`（`fuzz_short` 目标，
  **不进默认 CTest**）、`docs/08-security-privacy.md` §2/§8、
  `docs/testing.md` §1.1、状态与编年
- **相关**：ADR-0055（ASan + `fuzz_smoke` 变异冒烟）、ADR-0067（UBSan
  陷阱模式）、`docs/08-security-privacy.md` T-01、TC-072 / TC-085 /
  TC-086 / TC-099、INV-05（零第三方运行时依赖）

## 1. 问题

现有 `tests/fuzz/fuzz_smoke.py`（347 行）是**黑盒的确定性变异**：随机改
种子字节、起一个 `tatum` 进程、只判三件事——退出码属于 `{0,1,2}`、stderr
没有 sanitizer 报告、不超时。它守住了「不许崩」，但有三处结构性限制：

1. **变异是盲的**。没有覆盖率反馈，随机改字节只能走到种子邻域；
   `%rep` 嵌套、宏递归、EVEX 元组压缩这类深路径靠运气。
2. **每轮一个进程**。热路径占整轮时间的比例极低，`fuzz_smoke` 因此只敢
   跑 120 轮（见 `tests/CMakeLists.txt` 的注释）。
3. **只看退出码**。ASan 树能抓内存错误，但抓不到「契约被破坏」：例如
   `tatum_run_stream()` 返回 0 却什么都没写，或返回非 0 却留下了半截输出。

`docs/08-security-privacy.md` §2 把这条列为**唯一还没补的安全项**：
「libFuzzer 的覆盖率引导（运行时是有的，缺的是进程内 harness）」。

## 2. 决策

### D1 形态：单文件 harness + libFuzzer 运行时

新增 `tests/fuzz/fuzz_tatum.c`，只实现 `LLVMFuzzerTestOneInput`。不写
`main`——用 `clang_rt.fuzzer`（带 `main` 的那份）。运行时在本机已具备：
`~/tools/llvm/c/lib/clang/23/lib/windows/clang_rt.fuzzer-x86_64.lib` 与
`clang_rt.fuzzer_no_main-x86_64.lib`（clang 23.1.6）。

### D2 模式分派：首字节选出口，比例与既有冒烟一致

`b = data[0] % 3`：

| `b` | 出口 | 入口 |
| --- | --- | --- |
| `0` | 全前端 `asm`（宏展开 + 汇编，flat bin） | `tatum_run_stream()`，`frontend = TATUM_FRONTEND_ASM` |
| `1` | `lang` 前端（只汇编，走 `emit_asm` 渲染） | `tatum_run_stream()`，`frontend = TATUM_FRONTEND_LANG` |
| `2` | 反汇编 | `lang_disasm_one()` 逐条吃字节，直到取尽 |

比例沿用 ADR-0055 D8 的「汇编 2/3、反汇编 1/3」，不新开口径。

### D3 入口只用公共 API（汇编侧），反汇编走内部头

`run_pipeline()` 是 `src/preproc.c` 里的 `static`，不是可调入口。汇编侧
一律走 `include/tatum/tatum.h` 的 `tatum_run_stream()`——它的契约
（「返回 0 表示成功；失败不破坏已存在的 output」）本身就是被 fuzz 的对象。
反汇编没有公共 API，harness 在树内，直接引 `src/lang_disasm.h` 的
`lang_disasm_one()`：它不写 `FILE*`、只解一条指令，正适合喂任意字节。

### D4 输出与诊断：都不落盘

- 输出：`tmpfile()`，每轮 `rewind` 复用，`fclose` 在 harness 结束时。
- 诊断：`TatumOptions.diag_sink` 换成**只计数**的 sink（`diag_user` 指向
  一个 `long`），不写 stderr。理由：默认 sink 会把每条诊断刷到 stderr，
  fuzz 时这是最大的 I/O 开销，而且 libFuzzer 会把噪声混进它自己的报告。
- `max_errors = 8`：错误风暴只会拖慢单轮，不影响「找崩溃」的目标。
- `max_depth` / `max_include` / `max_rep` / `read_buffer` 用内置默认——
  它们是防炸的关键，调小反而会绕开深路径。

### D5 构建：新选项 `TATUM_FUZZ`，默认 `OFF`，只接 clang-cl

不复用 `TATUM_SANITIZE`：那个选项的取值是 `OFF|address|undefined`，
且 ADR-0055 D1 把 `address` 限定在 MSVC、ADR-0067 把 `undefined` 限定在
clang-cl，语义已经排满。新选项 `TATUM_FUZZ=ON` 要求 C 编译器是 clang-cl
（否则 `message(FATAL_ERROR)`），并带来：

- `tatum_core` 编进 `-fsanitize=fuzzer-no-link,address`；
- `fuzz_tatum` 目标编进 `-fsanitize=fuzzer,address`；
- 运行时 DLL 目录沿用 `TATUM_SANITIZER_RUNTIME_DIR` 的做法加进 `PATH`。

默认 MSVC 树、CI（MSVC）与 `build-asan` / `build-clang` 三棵既有树的行为
**一点不变**：选项默认 `OFF`，目标不生成。

### D6 语料与词典：种子进仓库，崩溃产物不进

- `tests/fuzz/corpus/asm/`：从 `tests/cases/` 抽 20–30 条覆盖不同特性的
  源文件（宏、`%rep`、NASM 方言、对象格式各取几条）；
- `tests/fuzz/corpus/disasm/`：从 `tests/golden/` 与语料二进制各切一段；
- `tests/fuzz/tatum.dict`：助记符、伪指令、`%` 指令、装饰符（`{k1}`/
  `{z}`/`{1toN}`）、段前缀。
- 崩溃产物落 `--failures-dir`（`temp/fuzz-failures/`，已在 `.gitignore`
  覆盖范围内），**不进仓库**。

### D7 门禁：`fuzz_short` 单独注册，不进默认 CTest

默认 CTest 只在 MSVC 树上跑，那里没有 `clang_rt.fuzzer`，所以
`fuzz_short`（`-runs=20000 -max_len=65536 -timeout=10`）只在
`TATUM_FUZZ=ON` 的树里注册。长跑（`-max_total_time=86400`）手动。
CI 不接这条——CI 是 MSVC，接了必然 SKIP，徒增噪声。

### D8 失败处置：本卡只负责「能跑、能复现」，不负责修

发现崩溃后：产物目录留档 → 最小化（libFuzzer `-minimize_crash=1`）→
另开 BUG 卡（编号续 `BUG-` 台账），按「取证层级」先定性再修。本卡的验收
是「harness 能持续跑、能稳定复现、覆盖率有数」，**不承诺零发现**。

## 3. 备选与否决

- **只把 `fuzz_smoke` 的轮数改大**：否决。仍是盲变异 + 每轮起进程，
  改轮数只是把时间烧在进程创建上，覆盖率不涨。
- **AFL++ / honggfuzz**：否决。Windows 上要么走 WSL、要么带一整套额外
  工具链与运行时；本项目 INV-05 连第三方运行时依赖都不引，测试工具也不
  开这个口子。clang 自带的 fuzzer 运行时是零新增依赖。
- **外部模式（`tatum.exe` + libFuzzer 的 `-fork`）**：不采用。覆盖率只在
  进程内可得；`-fork` 在 Windows 上依赖 POSIX `fork()`，本项目未验证其
  可用性，不拿它当设计前提。
- **自己写覆盖率插桩（`-fsanitize-coverage=trace-pc-guard` + 自建驱动）**：
  否决。等于重写一个劣化版 libFuzzer，维护成本远超收益。

## 4. 后果

**收益**：两条出口都获得覆盖率反馈；单轮从「起进程」降到「函数调用」，
同时间内能跑的输入多两三个数量级；崩溃可最小化、可回归（产物直接当种子）。

**代价**：多一个默认关闭的构建选项与一条只在 clang-cl 树上存在的目标；
语料进仓库（目标 < 64 KB）；`08-security-privacy.md` §2 的「仍缺」一栏要
改写，`docs/testing.md` §1.1 要说明这条不在 CI 里。

**不影响的**：默认 MSVC 树、CI、CTest 用例数（`fuzz_short` 只在
`TATUM_FUZZ=ON` 时注册）；`src/` 一个字节都不动。

## 5. 依据

- ADR-0055 D8（两条出口 2/3 + 1/3 的比例与「两条出口都打」的原则）。
- ADR-0067（clang-cl 上的 sanitizer 用法与运行时目录）。
- `include/tatum/tatum.h` 的 `tatum_run_stream()` 契约。
- `src/lang_disasm.h` 的 `lang_disasm_one()`（不写 `FILE*`、返回消耗字节数）。
- 本机实测：`clang-cl --version` = 23.1.6；`clang_rt.fuzzer{,_no_main}-x86_64.lib`
  在 `lib/clang/23/lib/windows/` 下齐备。

## 6. 复审触发

- harness 单轮超过 50 ms → 说明 `max_len` 或 `max_errors` 没设对，先压
  单轮成本再谈覆盖率。
- 长跑 24 h 覆盖率停滞且 `ft`（features）不再增长 → 换语料、补词典，
  而不是加时间。
- 若将来要 fuzz 第三条出口（清单 `-l`、对象格式写入、`-M` 依赖输出）→
  重新评估 harness 的分派方式，本 ADR 的 D2 只覆盖汇编与反汇编。
- 若 clang 的 fuzzer 运行时在 Windows 上出现 ABI 变动 → 重审 D5 的链接方式。

## 7. 实施结论（2026-11-27）

落地文件与 D1–D8 一致，但有四处必须记下来的偏离——其中第一处改变了
「ASan 也在跑」这个预期，直接影响 `08-security-privacy.md` 的结论。

### 7.1 实测数字

`temp/build145-fuzz`（clang-cl 23.1.6 + Ninja + `-DTATUM_FUZZ=ON`，Release）：

| 指标 | 值 |
| --- | --- |
| 2 万轮耗时 | 43 s（CTest 里 37 s，含语料复制） |
| 执行速度 | 465 exec/s |
| 覆盖 | `cov: 3452` 条边、`ft: 13280` 个特征 |
| 语料增长 | 11 个种子 → 1512 个单元 / 451 KB（构建目录，不进仓库） |
| 崩溃 | 0（2 万轮内） |

单轮最慢 0 s（`slowest_unit_time_sec: 0`），峰值 RSS 45 MB——`max_len=65536`
与 `max_errors=8` 的上界是够用的，没有出现「深递归把一轮拖成秒级」的
情况，D4 的担心在这批语料上没兑现。

### 7.2 偏离 1（重要）：不叠 ASan

D4/D5 写的是「ASan + 覆盖率」。实际做不到，原因是这台机器上的 LLVM 23
只发布**动态** ASan（`clang_rt.asan_dynamic-x86_64.dll`，要求 `/MD`），
而同版本的 `clang_rt.fuzzer-x86_64.lib` 自带**静态** CRT 对象。两者一起链：

- 链接期出现上百条 `LNK4217 locally defined symbol imported`（libFuzzer 的
  `fwrite`/`fclose`/`abort` 与 libucrt 的同名符号打架）；
- 运行期在**空输入**上就报 `AddressSanitizer: global-buffer-overflow`，
  栈是 `_asan_wrap_strlen` ← `LLVMFuzzerMutate`——错误在 libFuzzer 自己
  里面，是两套 CRT 交错后的假报。

因此 harness **只做覆盖率插桩**（`-fsanitize=fuzzer`，静态 CRT `/MT`，
与 libFuzzer 运行时一致）。内存安全仍是 MSVC ASan 树（`build-asan`）+
`fuzz_smoke` 的职责：fuzz 长出来的语料要拿回那棵树上回放，命令写在
`docs/09-operations.md`。**这一条不粉饰**：`08-security-privacy.md` §2 里
「libFuzzer 覆盖率引导」可以改成「已接」，但「ASan 覆盖 fuzz 输入」仍不算
补齐——真要补齐得换一份带静态 ASan 的 LLVM，或在 MSVC 侧另写 harness
（MSVC 没有 libFuzzer 插桩，只能做覆盖率无关的变异）。

### 7.3 偏离 2：链接改由 clang-cl 驱动

CMake 对 MSVC 风格工具链默认用 `cmake -E vs_link_exe` 包一层，最终直接调
`lld-link`。这条路上 `-fsanitize=fuzzer` 传不到 clang 驱动，运行时库不会
被加进来（先是缺 `__sanitizer_cov_8bit_counters_init`，手工补库后又撞上
7.2 的假崩）。做法：在 `TATUM_FUZZ=ON` 时覆写

```cmake
set(CMAKE_C_LINK_EXECUTABLE
    "<CMAKE_C_COMPILER> <OBJECTS> -o <TARGET> -fsanitize=fuzzer <LINK_LIBRARIES>")
```

注意不能展开 `<LINK_FLAGS>`：里面是 `/machine:x64`、`/subsystem:console`
这类链接器开关，clang-cl 驱动会把它们当成输入文件（实测报
「no such file or directory: '/machine:x64'」）。代价是不嵌 manifest，
测试二进制不需要。

### 7.4 偏离 3：fuzz 树只产 harness

核心库带 `fuzzer-no-link` 插桩，`tatum` / `tatum-dbg` / 单元测试链同一个库
却拿不到 sancov 运行时，链接必然失败。所以 `src/CMakeLists.txt` 与
`tests/CMakeLists.txt` 在 `TATUM_FUZZ=ON` 时提前 `return()`：该树里只有
`fuzz_tatum` 一个目标、CTest 里只有 `fuzz_short` 一条。默认树一行都不受影响
（实测 Debug 树仍 282/282）。

### 7.5 偏离 4：语料复制到构建目录

fuzz 会往第一个语料目录里**生长**（2 万轮多出 1415 个单元）。若直接用
`tests/fuzz/corpus`，仓库会被写脏。改为 `file(COPY ...)` 到构建目录，
CTest 跑可写那份；崩溃产物（`crash-*`）也落在构建目录。

### 7.6 一处观察（未刻意处理）

链接时 clang-cl 还会自动带入 `clang_rt.ubsan_standalone-x86_64.lib`
（同样是一串 `LNK4217` 警告）。也就是说这批对象实际带着 UB 检查在跑——
这比预期的多一层保护，代价是几百条链接警告。没有关掉它：警告不影响产物，
而关掉要额外找 `-fno-sanitize=undefined` 的位置；若将来要静音，先确认
它确实不是 `-fsanitize=fuzzer` 必需的依赖。
