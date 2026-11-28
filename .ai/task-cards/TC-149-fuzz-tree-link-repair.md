---
card_id: TC-149
title: 修复 clang-cl fuzz 树链接并验证结构化变异
level: L1
status: Draft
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
- 2026-11-28 只读探针（详情见 ADR-0107 §8.2）：补 `dbghelp.lib`、
  `ntdll.lib` 与三个符号桩（两个 `__coe_win::*` 加
  `__imp_QueryVirtualMemoryInformation`）后 `fuzz_tatum.exe` 可链接、
  `-runs=0` 正常退出；`-runs>=3` 必现 libFuzzer `ERROR: Failed to
  munmap`，2 万轮基线仍不可复现，**卡保持 Draft**。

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
让它引用的缺失符号得到满足（链接器 `/ALTERNATENAME` 把 C++ 私有符号
重定向到 C 桩 + `dbghelp.lib` 补 `Sym*`），从而保住库里定义的两组 sancov
边界符号。若这条路不通，再评估自补 `__start___sancov_cntrs` /
`__stop___sancov_pcs`（COFF 下需显式定义，不能指望链接器自动生成）。

不再尝试的四条见「依据」，逐条都在 ADR-0107 §8.2 有失败证据。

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

- [ ] fuzz 树链接恢复，`fuzz_short` 2 万轮零崩溃
- [ ] 结构化变异器跑通；同 seed 两次结果相同；覆盖率对照写入 ADR §8
- [ ] 默认树 Debug/Release CTest 与黑盒/golden/三判据零变化
- [ ] 七道门禁全绿；ADR/状态/编年与 TC-148 同步收口
- [ ] 交接记录写入 `.ai/sessions/`

## 白名单

`CMakeLists.txt`、`tests/fuzz/`、`tests/ubsan/`、`docs/adr/0107-*.md`、
`docs/09-operations.md`、`docs/development-status.md`、
`docs/development-log.md`、`.ai/task-cards/TC-149-*.md`、`.ai/sessions/`。

## 实际改动 / 偏离项

尚未正式开工（卡仍为 Draft）。2026-11-28 只读探针结论见「依据」最后一条
与 ADR-0107 §8.2，探针产物只在 `temp/`，仓库工作树零改动。偏离项：原取向
隐含「补齐符号即可让 fuzz 树可用」，探针证明它只走到链接成功这一步，
运行时 `munmap` 失败仍未解；正式开工须先定位该失败，不得把补桩当作
修复完成。
