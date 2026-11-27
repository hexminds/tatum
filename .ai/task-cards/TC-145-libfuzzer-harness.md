---
card_id: TC-145
title: 覆盖率引导 fuzz：libFuzzer 进程内 harness
level: L2
status: Draft
owner: funnyddq
created: 2026-11-27
related_adr: [ADR-0105]
related_task: [TC-072, TC-085, TC-086, TC-099]
related_inv: [INV-05]
---

# TC-145 覆盖率引导 fuzz：libFuzzer 进程内 harness

> 设计见 ADR-0105（`Proposed`）。本卡在 ADR 转 `Accepted` 后才开工；
> 白名单之外的文件不改，`src/` 一个字节都不动。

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

- [ ] ADR-0105 转 `Accepted`、本卡转 `Confirmed`（人工批准范围）
- [ ] `TATUM_FUZZ=OFF`（默认）时 `cmake` 配置与构建产物与改动前完全一致
- [ ] `TATUM_FUZZ=ON` + 非 clang-cl 时 `FATAL_ERROR` 给出明确原因
- [ ] `fuzz_tatum.exe` 能跑 `-runs=20000` 不崩；`-seed` 相同则输出相同
- [ ] 三条路径都被实际执行过（用 `-runs=3` 手工喂三份首字节不同的输入验证）
- [ ] 覆盖率与 `exec/s` 数字记入 `08-security-privacy.md` §2
- [ ] `fuzz_smoke` 既有语义未变（ASan 树仍通过）
- [ ] 默认树 Debug/Release CTest 仍 282/282；七道门禁全绿
- [ ] 受控文档、状态、编年与 ADR 索引同步；诊断码不变（495）

## 实际改动 / 偏离项

尚未开工；实施后填写。

## 风险

- **单轮成本失控**：深层宏递归 + 大输入会让单轮到秒级，libFuzzer 的
  `-timeout=10` 会把它们当超时杀掉，看起来像「崩溃」。缓解：`max_len`
  压到 64 KB，先测单轮 P99 再谈 `-max_total_time`。
- **诊断 sink 只计数会掩盖问题**：汇侧契约「返回非 0 表示有错误」仍能
  判，但错误码分布丢了。若将来要 fuzz 诊断码，得换一个记录前 N 条码的 sink。
- **语料进仓库会膨胀**：本卡限定 < 64 KB；若后续语料增长，改用
  「生成脚本 + 少量种子」。
