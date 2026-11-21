---
title: 内存安全验证：ASan 构建配置与变异 fuzz 冒烟入口
doc_id: ADR-0055
adr_id: ADR-0055
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-21
source_of_truth: true
---

# ADR-0055 内存安全验证：ASan 构建配置与变异 fuzz 冒烟入口

- 状态：Accepted（2026-11-21）
- 相关：`08-security-privacy.md` §2 的 T-01、`plan/risks.md` RISK-08、
  `testing.md` §1.1、`09-operations.md` §2、TC-072
- 上游：用户 2026-11-21 指令「继续开发」并选定「内存安全验证立项」

## 1. 背景

`08-security-privacy.md` §2 的结论写得很硬：本项目**没有系统化的内存安全
验证**——没有 sanitizer 构建、没有 fuzz 目标、没有压力基线，且「立项前
不得声称内存安全已验证」。RISK-08 因此长期是「活跃」状态，`01-charter.md`
§7 也把这条列为已知缺口。

现在阻塞解除：P9–P15 全部收口，缺陷台账无开放项，是补这块工程债的窗口。
落地前必须先回答四个问题：本机有没有可用的 sanitizer、它跟现有的静态
CRT 决策冲不冲突、没有 clang 时 fuzz 怎么做、以及做到哪一步算收口。

**实测结论（2026-11-21，本机 VS 18 Enterprise / MSVC 14.51.36231）**：

1. MSVC 的 `/fsanitize=address` 可用，运行时为动态 DLL：
   `VC/Tools/MSVC/<ver>/bin/Hostx64/x64/clang_rt.asan{,_dbg}_dynamic-x86_64.dll`，
   导入库在 `lib/x64/clang_rt.asan{,_dbg}_dynamic-x86_64.lib`。
2. **ASan 与静态 CRT（`/MT`）可以共存**。探针（堆上故意越界写 1 字节）
   在 `CMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded` 下编译、链接、运行全部成功，
   并正确报出 `heap-buffer-overflow`。这一点与「MSVC ASan 必须 `/MD`」的
   常见说法相反，实测推翻——因此**不必改发布构建的 CRT 策略**。
3. 运行期必须让上面那个 DLL 可被找到，否则进程直接以 `127` 退出
   （`STATUS_DLL_NOT_FOUND`），报告一行都没有。注入 `PATH` 即正常。
4. 本机**没有 clang / clang-cl**，因此没有 libFuzzer，也没有 UBSan。

## 2. 决策

**D1 新增 CMake 选项 `TATUM_SANITIZE`，取值 `OFF`（缺省）与 `address`。**
开启后对全部目标追加 `/fsanitize=address /Zi /Oy-` 与链接选项
`/INCREMENTAL:NO`。非 MSVC 工具链直接 `FATAL_ERROR`——不在本机验证过的
组合上留「看起来支持」的假象。

**D2 ASan 用独立构建树 `build-asan`，不复用 `build/`。**
`/fsanitize=address` 会改变每个编译单元的代码生成，与常规树的
`CMakeCache` 及其产物无法共存；两者混在一棵树里只会让「这次跑的是哪个
二进制」变成记忆负担（这条路在 TC-062 统一构建目录时已经吃过一次）。
发布构建的 CRT 策略（静态 `MultiThreaded`）**不动**，理由见 §1 实测 2。

**D3 ASan 运行时目录由 CTest 注入，不要求用户手工设 `PATH`。**
`tests/CMakeLists.txt` 在 `TATUM_SANITIZE=address` 时用
`ENVIRONMENT_MODIFICATION` 把 `CMAKE_C_COMPILER` 所在目录（即
`bin/Hostx64/x64`）前置到 `PATH`。缺了这一步的失败形态是**退出码 127 且
无任何输出**，与「汇编器崩了」极难区分，必须自动化。

**D4 fuzz 用 Python 驱动的变异 fuzz，不引入 libFuzzer。**
理由是本机无 clang（§1 实测 4），装 LLVM 只为 fuzz 会把「换编译器」
的字节/警告口径一起带进来。做法：种子语料 + 固定 `--seed` 的确定性 PRNG，
逐轮做字节替换/插入/删除/块复制，把变体写进临时文件喂给 `tatum`。

**D5 fuzz 判据是「三条不许」，不是「必须报错」。**
每轮只断言：(a) 退出码 ∈ {0, 1, 2}（即 `keywords.md` §11 的契约，既不是
崩溃也不是断言）；(b) stderr 不含 `AddressSanitizer` / `runtime error`
字样；(c) 未超过 `--timeout`（默认 10s）。不比对诊断文本、不要求一定
编出字节——fuzz 的目的是找崩溃，不是找语义错误，后者归 golden 与对拍。
失败即把变体与 stderr 落到 `temp/fuzz-failures/` 并退出 1。

**D6 同一支脚本两种用法：CTest 短跑 + ASan 树手动长跑。**
CTest 用例 `fuzz_smoke` 注册在常规树上（默认 120 轮，约十几秒），
守的是「普通构建也不崩、也不死循环」；ASan 树不跑全套 ctest（16 个单测
可执行文件在 ASan 下慢一个数量级且收益低），而是直接
`python tests/fuzz/fuzz_smoke.py --tatum build-asan/bin/Debug/tatum.exe
--iterations 2000`。两条路径共用同一份判据代码。

**D7 UBSan 明确不做，缺口照旧登记。**
MSVC 不提供 UBSan，做不了就是做不了。`08-security-privacy.md` §2 的
T-01 从「无」改为「部分补齐」，并写明**未覆盖项**：无 UBSan、无 libFuzzer
的结构化变异、无覆盖率反馈、无压力基线（T-02 仍开放）。不允许把
「有 ASan + 变异 fuzz」写成「内存安全已验证」。

**D8 覆盖面按「出口」算，不按「轮数」算：fuzz 必须同时打汇编与反汇编。**
（2026-11-21 / TC-085 补记）D4–D6 落地时 `fuzz_smoke` 只喂汇编源码，走
`--frontend lang|preproc -f bin|elf64`；`--disasm` 那一支（读任意二进制 →
`lang_disasm_one` 逐条解 → `disasm_run_file` 渲染）**一次都没被 fuzz 打
过**，而 TC-082/084 的改动全在那里。一次 3000 轮的 ASan 长跑因此得出
「零发现」，实际记录的是一段不存在的覆盖。

条款：

1. **每轮先掷出口**，disasm 约占 1/3（`--disasm-share` 可调，门禁用默认
   值）。反汇编单轮便宜得多（一次线性扫描，无宏展开、无布局趟），同样轮数
   下 1/3 已够覆盖它的分支；汇编那三个 combo 要保持原有密度。
2. **反汇编的输入造任意字节**，重点不是「合法」而是**前缀密度**（`66/67/
   F2/F3/REX/C4/C5/62`）：越界与截断最容易藏在这些字节里，纯随机字节大多
   第一个字节就 `UNKNOWN`。长度必须含 **0**，并周期性指向**不存在的路径**
   以打到 `read_all` 失败那条早退。
3. **两条出口共用同一份判据代码**（`check_result`）。不新注册第二个 CTest
   用例——判据复制两份迟早漂移，且 ASan 长跑会自动带上反汇编。
4. **确定性口径改为「同一 seed + 同一版脚本」**：新增出口会换 PRNG 消费
   顺序，旧 seed 在新版脚本上得到新序列。这是 D6「同一 seed 必得同一序列」
   的收紧说明，不是推翻。
5. **新增出口时同步 `tests/test-cases.cmake`、`testing.md` 与
   `08-security-privacy.md` §2 的措辞**——「零发现」的含义必须与「喂了哪些
   出口」一致，否则就是在报告里制造假证据（ADR-0054 的取证判据层级同样
   适用于此：覆盖声明也是判据）。

## 3. 备选与否决

| 方案 | 否决理由 |
| --- | --- |
| 装 LLVM 用 clang-cl + `-fsanitize=address,undefined` + libFuzzer | 换编译器会同时换掉警告集合、内联与优化口径，等于给本项目引入第二条未验证的构建基线；收益（UBSan + 覆盖率引导）不足以抵这个成本 |
| 把发布构建改成 `/MD` 以便 ASan | §1 实测 2 已证明不必；且会推翻 `CMakeLists.txt` 里「静态链接 C 运行库，产物不依赖可再发行组件」的既定决策 |
| 只做 fuzz 不做 sanitizer | 越界读常常不改退出码也不改输出，没有 ASan 就看不见；这正是 T-01 的核心威胁 |
| 用 `gflags`/`_CrtSetDbgFlag` 之类替代 ASan | 只能查堆，查不到栈与全局越界，也查不到 use-after-free 的即时性 |
| fuzz 走「随机生成整份源码」而非变异种子 | 纯随机文本几乎全在词法阶段就被拒，覆盖不到编码器；变异种子能保住结构 |
| 反汇编单独注册 `fuzz_disasm_smoke` 用例（TC-085 备选） | 判据代码要复制一份，两份迟早漂移；且 ASan 长跑（按 D6 只跑 `fuzz_smoke`）不会自动带上它。加一个 mode 既保住「一份判据」，又让两条路径共享同一轮数与同一份失败落盘逻辑 |

## 4. 后果

- 新增一条**可选**构建路径与一个 CTest 用例；缺省构建（`build/`、无
  选项）的产物字节、诊断、CLI 契约零变化。
- 代价是 `build-asan/` 这棵树要单独占磁盘（约 1.5 倍源码大小），且
  ASan 下运行慢 2–5 倍——只用于验证，不用于日常开发或基准测试
  （`tools/bench_assemble.py` 的数字**不得**在 ASan 树上取）。
- fuzz 找到的崩溃按 `.ai/bug-log.md` 登记，不建「fuzz 缺陷」新类别：它
  暴露的是既有模块的缺陷，归到对应模块的编号序列。
- 该用例进 `tests/test-cases.cmake` 与 `docs/test-cases.md`（生成物），
  因此收口时必须重新生成并 `--check`。

## 5. 验证

- **探针级**：`temp/asan_probe.c`（不进仓库）验证 ASan 在本机确实能报
  `heap-buffer-overflow`，覆盖动态与静态 CRT 两种配置。
- **构建级**：`cmake -S . -B build-asan -DTATUM_SANITIZE=address` 配置成功，
  `--build build-asan --config Debug --target tatum` 产出可执行文件。
- **用例级**：`ctest -R fuzz_smoke` 在常规 Debug/Release 树通过；
  ASan 树手动跑 `--iterations 3000` 无 `AddressSanitizer` 字样，且摘要里的
  `assemble=` / `disasm=` 两档计数都不为 0（D8：证明两条出口真的跑到了）。
- **覆盖级（D8）**：`--disasm-share 1.0` 与 `0` 各跑一轮短跑，确认单出口
  配置也不崩——防止「加了 mode 但一次没进去」的假覆盖。
- **回归级**：常规树完整 Debug/Release ctest 全绿，全量往返数字不变
  （`ok 2719 / bad 5`）。

## 6. 复审触发条件

1. 引入 clang 基线（跨平台验证立项）时：本 ADR 的 D1/D4/D7 都要重审，
   UBSan 与覆盖率引导 fuzz 届时可一并补上。
2. fuzz 连续多轮零发现且轮数已达数万：考虑把 CTest 短跑的轮数下调，
   避免「跑得久但从不变红」的门禁变成形式。
3. ASan 报出首个真实缺陷：按 bug-log 登记，并在本 ADR §4 补一句
   「首个真实发现」的时间与编号——这是这块投入是否值得的唯一证据。
4. MSVC 升级后 ASan 运行时路径或 `/MT` 兼容性变化：§1 三条实测需重跑。
