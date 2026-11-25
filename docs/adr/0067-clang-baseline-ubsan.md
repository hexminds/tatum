---
title: 引入 clang-cl 验证基线并落地 UBSan（陷阱模式）
adr_id: ADR-0067
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: true
---

# ADR-0067 引入 clang-cl 验证基线并落地 UBSan（陷阱模式）

- **状态**：Accepted（funnyddq 2026-11-22 在「下一步」卡片中选「装 clang，
  上 UBSan / libFuzzer」；新增第二构建基线属 L2，按
  `process/change-control.md` §1 要 ADR + 任务卡 TC-099）
- **日期**：2026-11-22
- **影响范围**：`CMakeLists.txt`（`TATUM_SANITIZE` 取值与守卫）、`.gitignore`
  （两棵新树）、`docs/08-security-privacy.md` §2/§8/§9、
  `docs/testing.md` §6/§8、`docs/09-operations.md` §2/§3
- **相关**：ADR-0055（ASan 与变异 fuzz 的前一批；§9 复审条件 1 就是本 ADR
  的入口）、TC-072、TC-085、TC-099

## 1. 背景

`08-security-privacy.md` §2 T-01 的空格从 2026-11-21 起一直是同一句：
「**UBSan 与 libFuzzer 未纳入**（本机无 clang）」。ADR-0055 §9 把补它的门
写死了：**引入 clang 基线（跨平台验证立项）时，D1/D4/D7 都要重审，UBSan 与
覆盖率引导 fuzz 届时可一并补上**。ADR-0055 的否决表里还有一条醒目的记录：

> 装 LLVM 用 clang-cl + `-fsanitize=address,undefined` + libFuzzer —— 换编译器
> 会同时换掉警告集合、内联与优化口径，等于给本项目引入第二条未验证的构建
> 基线；收益不足以抵这个成本。

所以这一轮不是「装个编译器就开跑」，而是**先证明第二条基线成立**
（全量测试 + golden 逐字节），再谈它能不能多查出一类缺陷。顺序搞反，
「clang 树是红的但没人看」就是最差结局。

## 2. 实测（2026-11-22，本机 VS 18 Enterprise / MSVC 14.51.36231）

1. **VS 不带编译器本体**：`VC/Tools/Llvm/{x64,ARM64}/bin` 里只有
   `clang-format.exe` 与 `clang-tidy.exe`，没有 `clang.exe` / `clang-cl.exe`。
   需要另装 LLVM。
2. **工具链来源与校验**：`clang+llvm-23.1.6-x86_64-pc-windows-msvc.tar.xz`，
   901 284 676 字节，`sha256 = 16af0591…ced82b2`，与 GitHub releases 上该资产
   的 `digest` 字段**逐字符一致**。**下载走清华 TUNA 镜像**（11.4 MB/s），
   GitHub 直连实测只有约 0.37 MB/s——镜像只是传输手段，校验和以官方资产为准。
   解包后放仓库外（`~/tools/llvm`），不进工作树。
3. **clang-cl 能自己找到 MSVC 与 SDK**：不跑 `vcvars` 也能编、能链
   （目标三元组 `x86_64-pc-windows-msvc`）。但** Ninja 生成器下会卡在
   `try_compile` 的 RC 步骤**——`rc.exe` 不在 `PATH`，报
   `RC Pass 1: command "rc /fo ..." failed`。把 SDK 的 `bin/<ver>/x64` 与 MSVC 的
   `bin/Hostx64/x64` 补进 `PATH` 后配置一次通过。这是操作坑，不是代码问题。
4. **clang 树成立**：67 个目标全部编出，全量 CTest **262/262 通过**，
   `golden_*` 与 `golden_disasm_*` 全部逐字节通过——**输出文本与 MSVC 构建一致**。
   额外 11 条警告是 MSVC 不报的那类（`-Wmissing-field-initializers` 若干、
   `ST_REGS` 未使用、`addr_reg_width`/`slice_single_reg` 未使用），
   已存在的代码，不在本卡清理范围。
5. **UBSan 的运行时在 Windows 上不可用**（三条独立证据）：
   - 官方包的 `clang_rt.ubsan_standalone-x86_64.lib` 按**动态 CRT** 编译，
     与 `/MT` 链接报 `undefined symbol: __declspec(dllimport) getenv`；
   - 改用 `/MD` 仍缺 `QueryVirtualMemoryInformation`、`CommandLineToArgvW`，
     补 `shell32.lib`/`kernel32.lib` 后又缺 `__coe_win::ContinueOnError`；
   - 该库的构建路径是 `D:\a\_work\1\s\src\vctools\asan\…`，即**微软侧构建**，
     依赖 MSVC 私有的 `__coe_win` 支持符号，而这些符号**不随 LLVM 包发布**
     （逐库检查 `lib/clang/23/lib/windows/*.lib` 均无）；
     MSVC 自己的 `lib/x64` 里只有 `clang_rt.asan*` 与 `clang_rt.fuzzer*`，**没有 ubsan**。
6. **陷阱模式成立**：`-fsanitize=undefined -fsanitize-trap=undefined` 不链任何
   运行时，与静态 CRT 共存；探针（`int x = INT_MAX; x = x + 1;`）运行即
   非法指令（SIGILL，退出码 132），反汇编里是 `ud1`（`67 0F B9 00`）。
   Tatum 二进制里 `ud1` 计数：**插桩树 803 / 常规树 0**——插桩确实生效。
   该树全量 CTest **262/262 通过**，**零触发**。
7. **libFuzzer 的运行时是有的**：clang 包带 `clang_rt.fuzzer{,_interceptors,
   _no_main}-x86_64.lib`，MSVC 的 `lib/x64` 带 `clang_rt.fuzzer_{MT,MD}{,d}-x86_64.lib`。
   「Windows 上没有 libFuzzer」是错的——缺的是**进程内 harness**，不是库。

## 3. 决策

**D1 引入 clang-cl 作为「验证」基线，不是发布基线。**
同一份 CMake，只换 `CMAKE_C_COMPILER`，独立树 `build-clang/`。`build/`（MSVC）
仍是唯一发布口径，两个产物 `tatum` / `tatum-dbg` 的对外承诺不变。
理由：换编译器换的是警告集合与优化口径，直接拿它当发布基线等于同时改两件
事；而把它限定为「再跑一遍同一套测试」，收益（第二个编译器视角 + sanitizer）
就是纯增量。

**D2 成立判据：全量 CTest 全绿 + golden 逐字节一致。**
golden 比的是文本，与编译器无关。**不一致就说明代码依赖了未定义行为或
编译器特有行为**，那正是这一层要抓的东西，不允许「clang 树红但忽略」。
二进制不要求可比（内联与代码布局本来就不同）。

**D3 UBSan 用陷阱模式，不用 standalone 运行时。**
`-fsanitize=undefined -fsanitize-trap=undefined`：不链运行时、与 `/MT` 共存、
UB 命中即 `ud1` 非法指令。代价是**没有诊断文字**（拿不到源码行与检查类型），
收益是**零运行时依赖 + 不需要 /MD**。在「有没有 UB」这个二分问题上，
代价可接受；要知道「在哪」，用故障地址配 `llvm-symbolizer --obj=<exe>` 反查。

**D4 `TATUM_SANITIZE` 扩为 `OFF` / `address` / `undefined`，并按编译器 ID 守卫。**
`address` 要求 `CMAKE_C_COMPILER_ID == MSVC`，`undefined` 要求
`CMAKE_C_COMPILER_ID` 匹配 `Clang`；不满足一律 `FATAL_ERROR` 并说明原因。
**这一条收紧了原有行为**：改之前 `if(MSVC)` 对 clang-cl 也为真（clang-cl 模拟
MSVC），会静默走进 ASan 分支并把运行时目录算成 LLVM 的 `bin/`——错的目录、
错的运行时。两条守卫都实测过（clang-cl + `address` 被拒、MSVC + `undefined`
被拒，消息见 §6）。

**D5 陷阱的判定口径：进程异常终止。**
Windows 上是状态码 `0xC000001D`（`STATUS_ILLEGAL_INSTRUCTION`），MSYS 下是
SIGILL/132。现有测试口径「退出码不属于 {0,1,2} 即失败」天然覆盖它，
`fuzz_smoke` 与各单测不需要为 UBSan 改判据。

**D6 明确不覆盖的四件事。**
① 没有诊断文字，只判「有没有」不判「在哪」；② 不替代 ASan——两者查的是
不同缺陷（越界 vs 未定义行为），**要两个都跑**；③ Windows 版 ASan 仍无 LSan，
**泄漏检测依旧没有**；④ UBSan 只对 clang 树生效，发布树（MSVC）不带任何插桩。

**D7 libFuzzer 本 ADR 不落地，但把「运行时可用」这一事实写进文档。**
接它需要进程内 harness（当前所有测试都走进程边界），属于独立设计问题：
入口 API、语料、单轮时间预算、以及「发现即复现」的落盘方式。留给下一张卡，
不在本 ADR 里用「顺手接一下」的方式处置。

**D8 工具链来源与校验和登记，纳入 T-09 供应链口径。**
版本、包名、字节数、sha256 写进 `09-operations.md` §3；下载走镜像不改变
「校验和的权威来源是官方资产」这条。

## 4. 否决

| 方案 | 否决理由 |
| --- | --- |
| 用官方 `clang_rt.ubsan_standalone` 运行时 | 三条实测都不通（§2.5）：`/MT` 链不上、`/MD` 仍缺符号、`__coe_win` 不随包发布 |
| 为 UBSan 把构建改成 `/MD` | 要改发布口径的 CRT 策略，而 `/MT` 是「无第三方运行时依赖」的落地方式（ADR-0055 §1 特意没动它） |
| 用 MSVC 的 `/fsanitize=address` 代替 UBSan | 查的是不同缺陷，替代不了 |
| 把 clang 树当第二发布基线 | 双份产物、双份兼容责任，收益只是「少一个编译器」；与 D1 冲突 |
| 用 WSL / Linux 做 UBSan | 跨平台是另一件事；而且 Linux 的 libc 路径盖不到 Windows CRT 上的 UB |
| 先接 libFuzzer，UBSan 以后再说 | 覆盖率引导的价值更高，但需要 harness；两者不互斥，先把不欠设计的那个做完 |

## 5. 后果

- **正面**：T-01 的「无 UBSan」空格补上，且是在**第二条基线先验证成立**的
  前提下补的；`golden` 逐字节一致给了「clang 树不是另一种语义」的证据。
- **成本**：多两棵构建树（`build-clang`、`build-ubsan`），多一个工具链要维护；
  新增代码要过两个编译器（clang 的警告比 MSVC `/W4` 更碎，11 条现存警告就是
  证据）。这两条已写进 §6 复审条件。
- **不变**：发布口径、CLI 契约、产物字节（MSVC 树照旧）、诊断体系。

## 6. 复审触发条件

1. 升级 LLVM 大版本（`clang_rt` 运行时布局与警告集合都会变）。
2. clang 树的 ctest 出现**失败**（不是警告）——先判「可移植性缺陷」还是
   「工具链差异」，前者修、后者记进本 ADR，**不允许**把红的树写成绿的。
3. 接 libFuzzer（D7 的遗留）——届时本 ADR 的 D3/D4 要一并重审。
4. 引入 Linux/macOS 构建（跨平台验证立项）——本 ADR 只覆盖编译器维度。
5. 官方的 UBSan 运行时在 Windows 上变得可用（D3 的前提消失）。

## 7. 验证与证据

| 项 | 命令 | 结果 |
| --- | --- | --- |
| clang 树成立 | `ctest --test-dir build-clang -j 4` | **262/262**，golden 逐字节一致 |
| 插桩生效 | `llvm-objdump -d …/tatum.exe \| grep -c ud1` | 插桩树 **803** / 常规树 **0** |
| UBSan 树无 UB | `ctest --test-dir build-ubsan -j 4` | **262/262**，零触发 |
| 陷阱真的会炸 | 探针 `int x=INT_MAX; x=x+1` | SIGILL（132），反汇编为 `ud1` |
| 守卫（clang-cl + address） | `cmake -B … -DCMAKE_C_COMPILER=clang-cl -DTATUM_SANITIZE=address` | FATAL：只在 MSVC 上验证过 |
| 守卫（MSVC + undefined） | `cmake -S . -B build -DTATUM_SANITIZE=undefined` | FATAL：只在 clang-cl 上可用，编译器 ID 是 MSVC |

**已知抖动（如实记录）**：clang 树第一次 4 路并行的全量测试里 `fuzz_smoke`
失败过一次，单独重跑与随后两轮全量均通过。该用例每个子进程有 10 s 超时，
首跑遇上新二进制的实时扫描是可疑原因，**未定位**；不把它写成「已解决」。
