---
card_id: TC-099
title: 引入 clang-cl 验证基线并补 UBSan
level: L2
status: Done
owner: funnyddq
created: 2026-11-22
related_adr: [ADR-0067, ADR-0055]
related_task: [TC-072, TC-085]
related_inv: []
---

# TC-099 引入 clang-cl 验证基线并补 UBSan

## 目标

把 **clang-cl 作为第二「验证」基线**（不是发布基线）引入，用它补掉
`08-security-privacy.md` §2 T-01 的两个空格之一——**UBSan**；libFuzzer 视
实测结果（clang-cl 在 Windows 上的 libFuzzer 可用性）决定是否本卡落地。

## 依据

- ADR-0055 §9 复审条件 1：「引入 clang 基线（跨平台验证立项）时，本 ADR 的
  D1/D4/D7 都要重审，UBSan 与覆盖率引导 fuzz 届时可一并补上」
- `08-security-privacy.md` §2 T-01：「**UBSan 与 libFuzzer 未纳入**（本机无 clang）」
- ADR-0055 否决表：装 LLVM 只为 fuzz 被否——**理由是「换编译器会引入第二条
  未验证的构建基线」**，因此本卡的第一件事就是把这条基线验证到底（全量 ctest
  + golden 逐字节），而不是装了就用
- `plan/roadmap.md` §12 持续项「跨平台验证」；本卡不动 Linux，只动编译器维度

## 实现要点

1. **工具链获取**：LLVM 预编译包解到仓库外（`~/tools/llvm`），不进工作树、
   不进仓。版本与校验和记在 ADR 里（T-09 供应链条目的最低要求）。
2. **独立构建树** `build-clang/`：同一份 CMake，只换 `CMAKE_C_COMPILER`；
   不共 `CMakeCache`（理由同 ADR-0055 D2）。
3. **判据先立**：clang 树必须 **全量 ctest 全绿**、且 `golden_disasm_*` 与
   `golden_*` 的文本**逐字节一致**（golden 比的是文本，与编译器无关；不一致
   就说明代码依赖了未定义行为或编译器特有行为）。
4. **`TATUM_SANITIZE` 增加取值 `undefined`**：clang-cl 下追加
   `-fsanitize=undefined`；MSVC 下明确 `FATAL_ERROR`（MSVC 无 UBSan，不给
   「看起来支持」的假象——沿用 ADR-0055 D1 的写法）。
5. **运行时目录注入**：clang-cl 的 sanitizer 运行时不与 `clang-cl.exe` 同目录
   （在 `lib/clang/<ver>/lib/windows/`），`TATUM_SANITIZER_RUNTIME_DIR` 要按
   实测目录注入，不能照抄 MSVC 的 `bin/Hostx64/x64`。
6. **不改发布口径**：`build/`（MSVC）仍是唯一发布基线；两个产物 `tatum`、
   `tatum-dbg` 不变。

## 门槛与降级

- 若 clang-cl 树**编不过或测试红**：先判定是「代码可移植性缺陷」还是
  「工具链差异」；前者修，后者记进 ADR 并降级为「只跑 UBSan 子集」，
  **不允许**把红的树写成绿的。
- 若 libFuzzer 在 Windows 上不可用：如实写进 T-01 与 ADR，不硬凑。

## 验收

- clang 树全量 ctest **全绿**（条数与 MSVC 树一致），golden 逐字节一致；
- UBSan 树全量 ctest 全绿且**零 UBSan 报告**（`fuzz_smoke` 在 UBSan 树上跑）；
- `08-security-privacy.md` §2 T-01 的「未覆盖项」按实测收窄；
  §8 清单、§9 复审触发条件同步；
- `testing.md` §5/§6 补 clang 树的命令；`09-operations.md` 若涉及构建树清单一并改；
- MSVC 侧 Debug/Release ctest 仍各 262/262（不许把发布基线带红）；
- ADR-0067 Accepted + 索引行；七道门禁全绿。

## 实际改动 / 偏离项（完成后填写）

**改动**：
- `CMakeLists.txt`：`TATUM_SANITIZE` 取值扩为 `OFF` / `address` / `undefined`，
  加取值校验；`address` 守卫从 `if(NOT MSVC)` 改成
  `CMAKE_C_COMPILER_ID == MSVC`（**收紧**：clang-cl 也满足 `MSVC`，会静默走进
  ASan 分支且把运行时目录算成 LLVM 的 `bin/`）；`undefined` 走
  `-fsanitize=undefined -fsanitize-trap=undefined`。
- `.gitignore`：新增 `/build-clang/`、`/build-ubsan/`。
- 仓库外：`~/tools/llvm`（LLVM 23.1.6），不入工作树、不入库。

**结果**：

| 项 | 值 |
| --- | --- |
| clang 树全量 CTest | **262/262**，`golden_*` / `golden_disasm_*` 逐字节一致 |
| clang 树新增警告 | 11 条（`missing-field-initializers`、`ST_REGS` 未使用等，均为既有代码） |
| UBSan 树全量 CTest | **262/262**，零触发 |
| 插桩证据 | tatum 二进制 `ud1` **803** 个；常规 clang 树 **0** 个 |
| 陷阱探针 | `int x=INT_MAX; x=x+1` → SIGILL（132），反汇编为 `ud1`（`67 0F B9 00`） |
| 守卫（clang-cl + address） | 配置期 `FATAL_ERROR`：「只在 MSVC 上验证过（ADR-0055 D1）」 |
| 守卫（MSVC + undefined） | 配置期 `FATAL_ERROR`：「只在 clang-cl 上可用（ADR-0067）…编译器 ID 是 MSVC」 |

**偏离 3 处**：

1. **UBSan 没走官方运行时，改走陷阱模式。** 计划里默认「装 clang 就有 UBSan」，
   实测三条都不通：`clang_rt.ubsan_standalone` 按 `/MD` 构建（`/MT` 链不上
   `__declspec(dllimport) getenv`），`/MD` 仍缺 `QueryVirtualMemoryInformation`、
   `CommandLineToArgvW`，补库后还缺 MSVC 私有的 `__coe_win::ContinueOnError`；
   该库由微软侧构建、符号不随包发布。MSVC 的 `lib/x64` 也没有 ubsan。
   → 改 `-fsanitize-trap=undefined`：零运行时、与 `/MT` 共存，代价是**没有
   诊断文字**（ADR-0067 D3/D6 已写明，并给了 `llvm-symbolizer` 的定位办法）。
2. **libFuzzer 未落地。** 运行时其实存在（clang 包 `clang_rt.fuzzer*`、MSVC
   `clang_rt.fuzzer_{MT,MD}*`），缺的是**进程内 harness**——现有测试全走进程
   边界，入口 API / 语料 / 单轮预算 / 失败落盘都要设计。按 ADR-0067 D7 留给
   下一张卡，不在本卡「顺手接」。
3. **`fuzz_smoke` 抖动一次，未定位。** clang 树首次 4 路并行全量里挂过一次，
   单跑与随后两轮全量都绿；该用例单子进程超时 10 s，首跑遇新二进制实时扫描是
   可疑原因但没有证据。已写进 ADR-0067 §7「已知抖动」，**不写成已解决**。

**未做（有意）**：11 条 clang 专有警告不清理（既有代码，改警告易带出语义变化）；
发布树（MSVC）不带任何插桩；Linux/macOS 维度不在本卡。

**验证**：MSVC 树 Debug/Release 各 262/262（`TATUM_SANITIZE=OFF` 复位后重配，
未受影响）；七道门禁全绿；文档同步 `08-security-privacy.md` §2/§8/§9、
`testing.md` §6/§8、`09-operations.md` §2/§3、`development-status.md`、
`development-log.md`、ADR-0067 + 索引。

