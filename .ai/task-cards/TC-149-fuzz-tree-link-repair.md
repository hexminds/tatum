---
card_id: TC-149
title: 修复 clang-cl fuzz 树链接并验证结构化变异
level: L1
status: Completed
owner: funnyddq
created: 2026-11-28
related_adr: [ADR-0105, ADR-0107]
related_task: [TC-145, TC-148]
related_inv: [INV-05]
---

# TC-149 修复 clang-cl fuzz 树链接并验证结构化变异

> TC-148 的剩余项。开工前先读 ADR-0107 §8.2/§8.3（四条已回退的尝试与
> 判定性实验）。本卡在确认后开工；**不要**把 fuzz 能跑写成既成事实。

## 目标

1. 让 `-DTATUM_FUZZ=ON` 的 clang-cl 树在本机重新出 `fuzz_tatum.exe`，
   `fuzz_short`（2 万轮）全绿；ADR-0105 §7.1 的基线数字可复现。
2. 验证 TC-148 已写入工作树的 `LLVMFuzzerCustomMutator`：同语料同轮数的
   `cov`/`ft` 与基线对照、同一 `-seed` 两次结果相同、零崩溃。
3. 默认 MSVC 树、CI、发布产物与 CTest 用例数零变化。

## 依据

- 2026-11-28 判定性实验：把 `tests/fuzz/fuzz_tatum.c` 恢复成 `HEAD` 原版
  后，`temp/build145-fuzz` 仍报 `__coe_win::ContinueOnError` /
  `Sym*` / `QueryVirtualMemoryInformation` 未定义——不是 TC-148 引入。
- ADR-0105 §7.6 的「ubsan 库只是 LNK4217 警告」在当前工具链
  （MSVC 14.52.37025）已变成硬失败；§8.2 详细记录四条无效尝试。
- ADR-0107 §8.2：变异器源码已在 `tests/fuzz/fuzz_tatum.c`，编译通过、
  零外部符号依赖，但从未跑过一轮 fuzz。
- 2026-11-28 探针（详情见 ADR-0107 §8.2）：补 `dbghelp.lib`、
  `ntdll.lib` 与三个符号桩（两个 `__coe_win::*` 加
  `__imp_QueryVirtualMemoryInformation`）后 `fuzz_tatum.exe` 可链接、
  `-runs=0` 正常退出；`-runs>=3` 必现 libFuzzer `ERROR: Failed to
  munmap`。同名符号探针证明：失败地址是合法的 `MEM_COMMIT` 区域，
  `VirtualFree` 被误判为失败；必须**同时**覆盖 `UnmapOrDie` 与
  `ReportMunmapFailureAndDie` 才稳定生效（只覆盖前者时链接器仍选库版本）。

## 级别判定

**L1（无新 ADR）**：修的是既有验证基线的工具链适配，不改产品行为、
CLI、诊断或生成物契约；问题与四次失败尝试已在 Accepted 的 ADR-0107
§8 登记，不需要再立 ADR。但改的是构建链接规则，按黄区流程建卡并确认。

## 设计方案

### 改动点与文件

| 文件 | 改什么 |
| --- | --- |
| `CMakeLists.txt` | `TATUM_FUZZ=ON` 分支的链接规则；只在该分支生效，默认树零改动。 |
| `tests/fuzz/fuzz_tatum.c` | 仅当验证表明变异器本身有问题时才改；否则保持 TC-148 的版本。 |
| `tests/ubsan/` 或 `tests/fuzz/` | 若采用「自补 sancov 边界符号」，在此新增最小定义文件。 |
| `docs/adr/0107-*.md` | §8.2 的「未验证」改写为实测结论；§8.3 收口。 |
| `docs/09-operations.md` | fuzz 树配置命令若变化则同步。 |
| 状态与编年 | 数字按实测填写。 |

### 取向

先做**最小侵入**修复：在不排除 `clang_rt.ubsan_standalone` 的前提下，
让它引用的缺失符号得到满足（C 桩以 GNU 汇编别名导出 C++ 修饰名 +
`dbghelp.lib` / `ntdll.lib`），从而保住库里定义的两组 sancov 边界符号。
2026-11-28 探针证明：只补链接符号后 `-runs>=3` 必现 `Failed to munmap`
——根因是 ubsan 库提供的 `UnmapOrDie` / `ReportMunmapFailureAndDie` 在
libFuzzer + ubsan 混链的 Windows CRT 环境下误判释放失败。因此 C 桩还要
**同时覆盖这两个符号**（只覆盖 `UnmapOrDie` 不够：`/FORCE:MULTIPLE`
下链接器仍可能选库版本）。覆盖实现沿用上游逻辑：先 `MEM_RELEASE`，
失败再 `MEM_DECOMMIT`，仍失败才报告。

不再尝试的四条见「依据」，逐条都在 ADR-0107 §8.2 有失败证据。
不采用自补 sancov 边界：插桩目标只引用边界符号、不定义它们，COFF 下
自补需要精确匹配 14965 个 counter 的范围，比覆盖两个释放函数侵入更大。

### 兼容性与影响面

- 只在 `TATUM_FUZZ=ON` 树下改链接；默认 MSVC 树、CI、发布产物零变化。
- 不新增诊断码、不改 CLI、不动 `src/` 产品代码。
- 若引入链接器桩，它只属于测试工具链，不进产物；需在 ADR 里说明
  它满足的是本机 LLVM 包的链接期符号，不是运行时行为。

### 被否决的方案与理由

ADR-0107 §8.2 的四条（排除 ubsan 库丢 sancov 边界、`fuzzer_no_main`
自写 main、`-fno-sanitize=undefined`、给 fuzz 树链自定义 handler）已实测
无效，本卡不重试。用 WSL/Linux 跑 libFuzzer 不采用：跨平台验证是另一件
事，也盖不到 Windows CRT 上的 UB。

### 验证方式

- 判据 A：`cmake --build temp/build145-fuzz --target fuzz_tatum` 出 exe，
  `ctest --test-dir temp/build145-fuzz -R fuzz_short` 全绿（2 万轮零崩溃）。
- 判据 B：覆盖率记录并对照 ADR-0105 §7.1 的 `cov 3452` / `ft 13280`
  （只记录、不设硬阈值，fuzz 有随机性）；同一 `-seed` 两次 `cov`/`ft`
  完全相同（变异器确定性）。
- 判据 C：默认树 Debug/Release CTest 与黑盒/golden/三判据逐字节不变；
  七道门禁全绿。

## 验收清单

- [x] fuzz 树链接恢复，`fuzz_short` 2 万轮零崩溃（40.11 s）
- [x] 结构化变异器跑通；同 seed 两次结果相同；覆盖率对照写入 ADR §8
- [x] 默认树 Debug/Release CTest 与黑盒/golden/三判据零变化（各 283/283）
- [x] 七道门禁全绿；ADR/状态/编年与 TC-148 同步收口
- [x] 交接记录写入 `.ai/sessions/`

## 白名单

`CMakeLists.txt`、`tests/fuzz/`、`tests/ubsan/`、`docs/adr/0107-*.md`、
`docs/09-operations.md`、`docs/development-status.md`、
`docs/development-log.md`、`.ai/task-cards/TC-149-*.md`、`.ai/sessions/`。

## 实际改动 / 偏离项

- `CMakeLists.txt`：仅 `TATUM_FUZZ=ON` 的 Windows 分支新增
  `tatum_fuzz_shims` 静态库、链 `dbghelp` / `ntdll`、
  `CMAKE_C_LINK_EXECUTABLE` 加 `/link /FORCE:MULTIPLE`；非 Windows 分支
  保持原样，默认树零改动。
- `tests/fuzz/win_sanitizer_shims.c`（新增）：C 源文件，GNU 汇编别名导出
  上游 C++ 修饰名；补链接期缺失符号并覆盖两个释放函数。
- 偏离项：原取向只写「补符号保住 sancov 边界」，探针证明补符号后仍有
  运行时 `munmap` 误报；方案已在同一张卡的「设计方案 / 取向」里先更新，
  再按更新后的方案实现。未采用自补 sancov 边界：插桩目标只引用边界
  符号、不定义它们，COFF 下自补需精确匹配 14966 个 counter 的范围。
- 已知边界：`/FORCE:MULTIPLE` 会产生两条 `duplicate symbol` 警告，
  属预期；Linux / macOS 的 fuzz 树未在本机验证，不声称跨平台可用。
- 验证：`fuzz_short` 2 万轮 40.11 s 全绿；同 `-seed=42` 两次
  `cov 699` / `ft 1266` 一致；增长语料下 `cov 3674` / `ft 14191`；
  默认 Debug/Release 各 283/283。
