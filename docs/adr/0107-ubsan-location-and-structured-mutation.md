---
title: UBSan 源码行定位与 libFuzzer 结构化变异
adr_id: ADR-0107
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-28
source_of_truth: false
---

# ADR-0107 UBSan 源码行定位与 libFuzzer 结构化变异

- **状态**：Accepted（2026-11-28，用户在「开工确认」卡片中选「两块都做」；
  实施结论见 §8）
- **日期**：2026-11-28
- **影响范围**：`CMakeLists.txt`（`TATUM_SANITIZE` 新取值、链接选项）、
  `src/CMakeLists.txt` / `tests/CMakeLists.txt`（新模式的构建分支）、
  `tests/ubsan/`（handler 与探针，新增）、`tests/fuzz/fuzz_tatum.c`
  （自定义变异器）、`docs/08-security-privacy.md` §2/§8/§9、
  `docs/testing.md` §1.1、`docs/09-operations.md` §2/§3、状态与编年
- **相关**：ADR-0067（UBSan 陷阱模式，§6 复审触发第 3/5 条）、ADR-0105
  （libFuzzer harness，§7.2 的 ASan 偏离）、ADR-0055（ASan + 变异冒烟）、
  TC-099 / TC-145、INV-05（零第三方运行时依赖）

## 1. 问题

`08-security-privacy.md` §2 T-01 的「仍缺」一栏还挂着两条：

1. **UBSan 没有源码行定位**。ADR-0067 D3 选陷阱模式是因为 Windows 上官方
   `clang_rt.ubsan_standalone` 链不上（该文件 §2.5 的三条实测），代价是
   UB 命中只有 `ud1`、没有诊断文字。原方案说「拿到故障地址后用
   `llvm-symbolizer` 反查」，但 `ud1` 直接终止进程，fuzz 输入下连故障地址
   都留不下来。
2. **没有结构化变异**。ADR-0105 的进程内 harness 靠 libFuzzer 默认的
   字节级变异，词法、宏、伪指令这类有结构的输入大多死在第一行；
   `fuzz_smoke.py` 的词汇池（`VOCAB`）证明「按词变异」能进得更深，但它是
   黑盒的，每轮还要起一个进程。

这两条都不是「加个开关」就能补：前者要绕开一个实测不可用的官方运行时，
后者要在 harness 里定义新的入口。所以另立 ADR，不塞进 ADR-0067 或 0105
的「实施结论」里充当已决策事项。

## 2. 本机探针（2026-11-28，clang 23.1.6）

动手前先证伪，避免像 TC-146 那样把不存在的能力当设计前提：

1. **官方 UBSan 运行时确实不可用**：`clang-cl -fsanitize=undefined`
   （不带 `-fsanitize-trap`）自动链 `clang_rt.ubsan_standalone-x86_64.lib`，
   报 `__declspec(dllimport) getenv`、`QueryVirtualMemoryInformation`、
   `CommandLineToArgvW`、`__coe_win::ContinueOnError` 等一串未定义符号
   ——与 ADR-0067 §2.5 的三条证据一致，不是环境漂移。
2. **自定义 handler 不依赖那个运行时**：编译产物里的 `.drectve` 会请求
   `clang_rt.ubsan_standalone`；在链接时加
   `-Wl,/NODEFAULTLIB:clang_rt.ubsan_standalone-x86_64.lib` 排除它，再用
   自己实现的 handler 顶上，链接通过。handler 的第一个参数是
   `{ const char *file; unsigned line; unsigned column; }`（x64 布局），
   探针在 `INT_MAX + 1` 上实测输出：
   `UBSAN: temp\probe-ubsan.c:6:11: signed integer overflow`，退出码
   `0xC0000409`（`abort()` 的 Fast Fail，仍不在契约集合 `{0,1,2}` 内）。
3. **handler 集合可以增量补齐**：只实现 4 个 handler
   （`add_overflow` / `type_mismatch_v1` / `shift_out_of_bounds` /
   `builtin_unreachable`）就跑通了溢出探针；未实现的检查会在链接期报
   `undefined symbol`，逐条补即可，不需要猜测完整清单。
4. **libFuzzer 的自定义变异入口可用**：
   `clang_rt.fuzzer-x86_64.lib` 里有 `LLVMFuzzerCustomMutatorDef`（弱默认）
   与对 `LLVMFuzzerCustomMutator` 的引用；用户定义同名函数即可接管变异，
   不需要额外头文件或运行时。

## 3. 决策

### D1 UBSan 新增正交模式 `undefined-report`，不改 `undefined`

`TATUM_SANITIZE` 扩为四个取值：`OFF` / `address` / `undefined` /
`undefined-report`。后者只在 clang-cl 上可用，编译参数是
`-fsanitize=undefined`（**不加** `-fsanitize-trap=undefined`），链接时排除
官方 ubsan 运行时。既有 `undefined` 的 trap 行为一个字节不动——它已经是
一条全量全绿的验证基线（ADR-0067 §7），不能为了拿行号把它换掉。

### D2 handler 自己实现，输出与 UBSan 标准格式兼容

新增 `tests/ubsan/ubsan_report.c`，实现项目实际触发到的 `__ubsan_handle_*`
集合（从链接错误增量补齐，清单写进 §8）。每个 handler 从第一个参数取
`file`/`line`/`column`，写 stderr：

```
runtime error: <检查类型> at <file>:<line>:<column>
```

`runtime error` 这个前缀是刻意的：ADR-0055 `fuzz_smoke.py` 的
`SANITIZER_MARKERS` 已经包含它，报告天然落进既有判据，不用改脚本。
写完 `abort()`：退出码 `0xC0000409` 仍满足 ADR-0067 D5 的
「退出码不属于 `{0,1,2}` 即失败」。handler 文件本身用 `-fno-sanitize=undefined`
编译（避免自举），只在 `undefined-report` 模式下被构建，发布树看不到它。

### D3 只换诊断方式，不换插桩覆盖面

`undefined-report` 与 `undefined` 用的是同一组 UBSan 检查（只是 handler
不同）。判据因此相同：全量 CTest 零触发、golden 逐字节一致。两者并行跑，
`undefined` 继续守「零运行时」，`undefined-report` 只在需要定位时启用。

### D4 结构化变异走 `LLVMFuzzerCustomMutator`，不预生成语料

在 `tests/fuzz/fuzz_tatum.c` 定义自定义变异器：

- **首字节选择器不动**（ADR-0105 D2，`data[0] % 3` 选出口），变异只作用于
  后续字节，保证汇编/反汇编比例仍是 2:1；
- **按行与空白切 token**，随机做替换（从同一输入已有的 token 里挑）、
  删除、插入（从输入已有 token 复制）、交换；换行结构保留，这样汇编侧
  变异出来的仍是多行源码，能穿过词法与宏展开；
- **反汇编出口按字节块变异**（不切 token），保持任意字节的语义；
- **libFuzzer 传入的 `seed` 决定所有随机选择**，不读全局 `rand()`——
  同一 `seed` 必须复现同一变异序列；
- **结构无法解析时退回 `LLVMFuzzerMutate`**（libFuzzer 导出的默认变异
  入口），保证覆盖率不会因为变异器自己的边界条件而塌掉。

词典不另建一份：libFuzzer 的 `-dict=tatum.dict` 仍由默认变异器使用，
自定义变异器只做结构保持，避免第二份词表漂移。

### D5 `fuzz_short` 判据不变，覆盖率只记录不设硬阈值

fuzz 本身有随机性，把 `cov`/`ft` 写成门禁阈值会让绿树随机变红。验收只钉：
2 万轮零崩溃、单轮不超 10 s、默认树 CTest 用例数不变；覆盖率数字记进
§8 供对照，不设门槛。自定义变异器的确定性用「同一 `-seed` 两次跑得到
相同 `cov`/`ft`」单独验。

### D6 两条路都不碰发布产物

新构建模式与自定义变异器都只在验证树上存在；默认 MSVC 树的源码、编译
选项、链接选项、CTest 用例数、产物字节全部不变。`TATUM_FUZZ=ON` 与
`TATUM_SANITIZE=undefined` / `undefined-report` 仍然互斥（后两者不链
sancov 运行时），这条守卫沿用 ADR-0105 §7.3 的理由。

## 4. 否决与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 链官方 `clang_rt.ubsan_standalone` | §2.1 与 ADR-0067 §2.5 实测双重确认：缺 `getenv` / `__coe_win` / `Sym*` 等符号，且不能与 `/MT` 共存 |
| trap 模式 + `llvm-symbolizer` 反查故障地址（ADR-0067 D3 原设想） | 进程被 `ud1` 直接终止，Windows 侧拿异常地址要引入 SEH 或 dump，违反 INV-05；fuzz 输入下更没有可用地址 |
| 把 `undefined` 改成 report 模式 | 动的是已全绿验证基线的插桩语义，会让「零运行时」这条既有性质消失；新增正交模式可以两者兼得 |
| handler 打印自行设计的 `UBSAN: ...` 格式 | 与 `fuzz_smoke.py` 的 `runtime error` 判据脱节，要改脚本和文档两处；标准前缀零成本复用 |
| 用 Python 预生成结构化语料喂给默认变异器 | 仍是盲变异，且每轮起进程的成本没变；libFuzzer 的自定义变异是进程内接口，语义更匹配 |
| 自定义变异器里再维护一份助记符词典 | 与 `tatum.dict` 形成两份事实源；结构保持已能显著提高入库率，不值得为此引入漂移 |

## 5. 后果

**收益**：T-01 的两条「仍缺」变成「已补」；UB 命中能直接报源码行，
不必再靠符号化工具链反查；结构化变异让 fuzz 从「第一行就死」推进到
词法/宏/展开链的深度路径。

**代价**：多一种 sanitizer 构建模式与一棵验证树；handler 集合要随 clang
版本升级复验（放进 §6 复审触发）；fuzz harness 多一个入口函数，需证明
它不会把覆盖率跑塌。

**不变**：发布产物、默认 MSVC 树、CTest 用例数、诊断码、CLI 契约、
`undefined` 与 `address` 两条既有验证路径。

## 6. 复审触发

1. LLVM 升大版本（handler ABI 与 `.drectve` 请求库名都可能变）。
2. clang 的 UBSan 检查集合增加新的 handler 且链接报错——按 §2.3 补进
   `ubsan_report.c`，同时在 §8 更新清单。
3. `fuzz_short` 单轮超过 50 ms（ADR-0105 §6）或覆盖率相对 §8 基线
   下降一个量级——先查变异器是否把输入卡在某种结构上。
4. 将来要把 fuzz 接到 ASan（ADR-0105 §7.2 的遗留）：本 ADR 的 D4 入口
   可以直接复用，但需要重新验证运行时混链问题。
5. 官方 UBSan 运行时在 Windows 上变得可用（ADR-0067 §6 第 5 条同触发）：
   重审 D1/D2，可能撤掉自定义 handler。

## 7. 依据

- `docs/08-security-privacy.md` §2 T-01 / §8 / §9 第 6 条（复审已触发）。
- ADR-0067 §2.5 / D3 / D5 / §6（UBSan 前提与守卫）。
- ADR-0105 D2 / D7 / §7.1 / §7.3（fuzz 分派、门禁与链接方式）。
- 本机 2026-11-28 探针（§2 四条，产物在 `temp/probe-ubsan*`）。

## 8. 实施结论（2026-11-28，部分落地）

### 8.1 UBSan 行定位：已落地并验证

- 新模式 `TATUM_SANITIZE=undefined-report`：`-fsanitize=undefined`（不带
  trap）+ 链接期 `/NODEFAULTLIB:clang_rt.ubsan_standalone-x86_64.lib` +
  自定义 handler。**注意** clang-cl + Ninja 下 CMake 直接调 lld-link，
  `-Wl,` 前缀会被当未知参数忽略，必须用 lld-link 原生的 `/NODEFAULTLIB:`。
- `tests/ubsan/ubsan_report.c` 的 handler 清单（按链接错误增量补齐，共 19 个）：
  `add/sub/mul/divrem/negate_overflow`、`type_mismatch_v1`、
  `function_type_mismatch`、`out_of_bounds`、`shift_out_of_bounds`、
  `builtin_unreachable`、`load_invalid_value`、`invalid_builtin`、
  `nonnull_arg`、`nonnull_return_v1`、`pointer_overflow`、
  `vla_bound_not_positive`、`float_cast_overflow`、`float_divide_by_zero`。
- 探针 `tests/ubsan/probe.c` 实测输出：
  `runtime error: signed integer overflow at <repo>/tests/ubsan/probe.c:12:11`，
  退出码 `0xC0000409`（Fast Fail，仍不属于 `{0,1,2}`）。
- `temp/build148-report` 全量 CTest 283 项中 282 项功能/golden 全绿且**零 UB
  触发**；唯一失败是 `check_docs`（新卡/新 ADR 未入索引），文档同步后复跑全绿。
- 既有 `undefined`（trap）与 `address` 两条路径未改；默认 MSVC 树未改。

### 8.2 结构化变异：链接与运行已恢复（TC-149）

`tests/fuzz/fuzz_tatum.c` 实现了 `LLVMFuzzerCustomMutator`：首字节选择器
不变、按行/空白切 token、替换/删除/插入/交换四种操作、`seed` 驱动、
自带字节级兜底（不调用 `LLVMFuzzerMutate`）。TC-149 已让它真正跑起来，
下面的数字都是实测，不再标「未验证」。

开工后发现 `-DTATUM_FUZZ=ON` 树已经链不上；判定性实验是把 harness 临时
恢复成 `HEAD` 原版重建，**同样失败**——证明不是本轮改动引入，而是工具链
现状（MSVC 14.51 → 14.52；`clang_rt.ubsan_standalone` 引用的
`__coe_win` / `Sym*` / `QueryVirtualMemoryInformation` 不随包发布）。
ADR-0105 §7.6 记录的「只有 LNK4217 警告」在本机已变成硬失败。

尝试过并**全部回退**的四条路径：

1. 链接期排除 `clang_rt.ubsan_standalone`（`-Wl,` 与 `-Xlinker` 都试过）：
   排除后 `__start___sancov_cntrs` / `__stop___sancov_pcs` 未定义——sancov
   边界符号恰好定义在这个库里，不能只排它的坏对象。
2. 改用 `clang_rt.fuzzer_no_main` + 自写 `main`：仍需 ubsan 库提供 sancov
   边界，问题不变。
3. 给 harness 加 `-fno-sanitize=undefined`：无效，引用来自核心库的对象。
4. 给 fuzz 树也链接自定义 handler：无效，坏对象由 libFuzzer 的
   wholearchive 拉入，与 handler 符号无关。

顶层 `CMakeLists.txt` 的 fuzz 分支在 Windows 下新增
`tests/fuzz/win_sanitizer_shims.c`（C 源文件，GNU 汇编别名导出上游的
C++ 修饰名）、链 `dbghelp` / `ntdll`，并以 `/FORCE:MULTIPLE` 让桩覆盖库里
同名的两个释放函数；默认 MSVC 树与 CI 的分支完全不变。D5 的「覆盖率只
记录不设门禁」判据仍然有效。

**TC-149 探针与修复（2026-11-28）**：分三步定位。

1. **链接**：除 `dbghelp.lib` / `ntdll.lib` 外还需三个符号桩
   （`__coe_win::ContinueOnError`、`__coe_win::RawWrite`、
   `__imp_QueryVirtualMemoryInformation`）。转发 `NtQueryVirtualMemory`
   时必须按 Win32 `BOOL` 返回——直接返回 NTSTATUS 0 会被 sanitizer 当成
   失败并触发 CHECK。补桩后 `-runs=0` 正常，`cov 179` / `ft 179`，
   确认自定义变异器被识别。
2. **`munmap` 失败**：`-runs>=3` 必现 `ERROR: Failed to munmap`。用同名
   符号覆盖 `ReportMunmapFailureAndDie` 打印出 `addr` 是合法的
   `MEM_COMMIT` / `MEM_PRIVATE` 区域（32 KB，`VirtualQuery` 正常），
   `VirtualFree` 却返回 `ERROR_INVALID_HANDLE`。对照实验证明：**只覆盖
   `UnmapOrDie` 无效**（`/FORCE:MULTIPLE` 下链接器仍选库版本），必须
   **同时覆盖 `UnmapOrDie` 与 `ReportMunmapFailureAndDie`** 才稳定生效；
   覆盖实现的逻辑与上游一致（先 `MEM_RELEASE`，失败再 `MEM_DECOMMIT`）。
   结论是混链 libFuzzer 与 ubsan runtime 时库的释放路径误报，不是
   harness 或 tatum 代码的内存错误。
3. **实测**：`fuzz_short` 2 万轮全绿（40.11 s）；同 `-seed=42` 两次
   `cov 699` / `ft 1266` / `corp 203/1490b` 完全一致；用已增长的语料
   （1614 个种子）按 CTest 参数跑 2 万轮得 `cov 3674` / `ft 14191`
   （ADR-0105 §7.1 原基线 3452 / 13280，只记录不设阈值）；默认 MSVC
   Debug/Release 各 283/283，零变化。

`clang_rt.ubsan_standalone` 仍保留（sancov 边界符号在它里面），因此链接期
会打出两条 `duplicate symbol` 警告——这是 `/FORCE:MULTIPLE` 下的预期行为，
不是未定义符号。桩只在 Windows + `TATUM_FUZZ=ON` 下编译，不进产品产物。

### 8.3 对 ADR-0105 的影响

ADR-0105 §7.6 的「ubsan 库只是警告」结论在本机工具链下已不成立；这不是
设计决策变更，而是**验证基线失效**。TC-149 已在 Windows + clang-cl 上
恢复该基线（§8.2）；Linux / macOS 的 fuzz 树未在本机验证，不声称跨
平台可用。ADR-0105 D5 的「覆盖率只记录、不设硬阈值」保持不变。
