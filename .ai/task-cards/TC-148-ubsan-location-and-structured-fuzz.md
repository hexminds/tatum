---
card_id: TC-148
title: UBSan 源码行定位与 libFuzzer 结构化变异
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-28
related_adr: [ADR-0107]
related_task: [TC-099, TC-145]
related_inv: [INV-05, INV-01]
---

# TC-148 UBSan 源码行定位与 libFuzzer 结构化变异

> 设计见 ADR-0107（`Proposed`）。本卡在 ADR 转 `Accepted`、本卡转
> `Confirmed` 后开工。两块都是**验证设施**增强：不碰发布产物、不新增
> 诊断码、不改 CLI 契约。

## 目标

1. 新增 `TATUM_SANITIZE=undefined-report` 模式：UB 命中时 stderr 打印
   `runtime error: <检查类型> at <文件>:<行>:<列>`，不链官方 ubsan
   运行时（本机实测链不上），退出码仍不属于 `{0,1,2}`。
2. `fuzz_tatum.c` 定义 `LLVMFuzzerCustomMutator`：按行/空白切 token 做
   结构保持变异，保留首字节出口选择器，随机由 libFuzzer 的 `seed` 决定，
   解析失败退回 `LLVMFuzzerMutate`。
3. `08-security-privacy.md` §2 T-01 的两条「仍缺」改成「已补」，§8/§9
   同步；`undefined`（trap）与 `address` 两条既有路径零变化。

## 依据

- `08-security-privacy.md` §2 T-01 的「仍缺」栏明确列了 UBSan 无行定位、
  无结构化变异；§9 第 6 条规定补齐后必须重审本章。
- ADR-0067 §2.5 实测官方 ubsan 运行时不可用；D3 选 trap 的代价就是
  没有诊断文字。
- ADR-0105 D2 的首字节分派与 D7 的 fuzz_short 门禁；§7.2 记录 ASan 与
  libFuzzer 不能混链（本卡不尝试解这条）。
- 本机 2026-11-28 探针：`temp/probe-ubsan*.c/.obj/.exe`，证明自定义
  handler 能拿到 `temp\probe-ubsan.c:6:11`；运行时库里有
  `LLVMFuzzerCustomMutatorDef` 弱符号。

## 级别判定

**L2（需 ADR）**。触发条款是 `change-control.md` §1 的「验证矩阵调整」：
虽然不碰发布产物，但要新增 sanitizer 构建模式与一个 fuzz 入口函数，
并改动 `08-security-privacy.md` 的安全结论。ADR-0107 已起草，卡转
`Confirmed` 后方可写实现代码。

## 设计方案

### 改动点与文件

| 文件 | 改什么 |
| --- | --- |
| `docs/adr/0107-ubsan-location-and-structured-mutation.md` | 转 `Accepted`（0.2），§8 填实测结果。 |
| `CMakeLists.txt` | `TATUM_SANITIZE` 取值正则与 `STRINGS` 加 `undefined-report`；新分支加 `-fsanitize=undefined`、排除 `clang_rt.ubsan_standalone` 的链接选项；守卫只接 clang-cl。 |
| `tests/ubsan/ubsan_report.c`（新建） | `__ubsan_handle_*` 实现集：按链接错误增量补齐；统一从首个参数取 `file/line/column`，写 `runtime error: ... at file:line:col` 后 `abort()`。 |
| `tests/ubsan/probe.c`（新建） | 故意触发一个已知 UB（有符号溢出）的最小程序，用于人工验证行号输出；不入 CTest。 |
| `tests/CMakeLists.txt` | `undefined-report` 模式下给各目标链 handler 库；`TATUM_FUZZ=ON` 分支不动（继续与两个 undefined 模式互斥）。 |
| `tests/fuzz/fuzz_tatum.c` | 增 `LLVMFuzzerCustomMutator`：token 切分 + 四种操作 + `LLVMFuzzerMutate` 兜底；首字节选择器不变。 |
| `docs/08-security-privacy.md` | §2 T-01 与结论段、§8 清单、§9 第 6 条同步两条已补项；保留 ASan/LSan 的如实缺口。 |
| `docs/testing.md` §1.1 / `docs/09-operations.md` §2/§3 | 新构建模式的命令与适用范围；fuzz 自定义变异的说明。 |
| `docs/development-status.md` / `docs/development-log.md` | 状态与编年同步；数字按命令实测填写。 |

### 取向

- **新模式与旧模式正交**：`undefined` 保留 trap、零运行时、全量全绿；
  `undefined-report` 走自定义 handler，两者可在不同树上并行跑。
- **handler 不进发布树**：只在 `undefined-report` 模式构建，用
  `-fno-sanitize=undefined` 编译自身避免自举；链接时排除
  `.drectve` 请求的 `clang_rt.ubsan_standalone-x86_64.lib`。
- **handler 集合按链接错误增量补齐**，不照抄完整接口表；每补一个就在
  §8 记录检查名，避免把没验证过的 handler 写成已支持。
- **报告格式沿用 UBSan 标准的 `runtime error` 前缀**，让 ADR-0055
  `fuzz_smoke.py` 的 `SANITIZER_MARKERS` 判据零改动复用。
- **变异只动首字节之后**：汇编出口按行/空白切 token，反汇编出口按字节块；
  `seed` 驱动全部随机选择；`LLVMFuzzerMutate` 兜底防覆盖率塌陷。

### 兼容性与影响面

- 默认 MSVC 树（Debug/Release）的源码、编译/链接选项、CTest 用例数、
  产物字节全部不变；`address` 与 `undefined` 两棵既有树的行为不变。
- `TATUM_FUZZ=ON` 树只多一个函数定义，构建方式、语料复制、`fuzz_short`
  参数与判据不变；覆盖率只记录不设门禁阈值。
- 不新增诊断码、不改 CLI、不动 `src/` 中的产品代码。
- 需要的构建树：`temp/build148-ubsan-report`（clang-cl + Ninja）与复用
  `temp/build145-fuzz`；两者都落在 `.gitignore` 范围内。

### 被否决的方案与理由

1. **链官方 `clang_rt.ubsan_standalone`**：本机探针与 ADR-0067 §2.5 双重
   实测缺符号，且与 `/MT` 不共存。
2. **trap + `llvm-symbolizer` 反查**：`ud1` 直接终止进程，Windows 侧取
   异常地址要 SEH/dump，违反 INV-05。
3. **把 `undefined` 直接改成 report**：动既有全绿基线的插桩语义，丢失
   「零运行时」性质。
4. **Python 预生成结构化语料**：仍是盲变异 + 每轮起进程，与进程内
   CustomMutator 的语义不匹配。
5. **第二份助记符词典**：与 `tatum.dict` 形成双事实源；结构保持已足够。

### 验证方式

- **红阶段**：先写 `tests/ubsan/probe.c` 与自定义变异器骨架，确认在未接线
  前 `undefined-report` 报未知取值、fuzz 树未接管变异（或覆盖率基线先记）。
- **UBSan 行定位**：`clang-cl` 建 `undefined-report` 树 → 编译并运行
  `probe.c`，期望 stderr 含 `runtime error:` 与探针源码的**确切行号**，
  退出码不在 `{0,1,2}`；该树全量 CTest 零触发、golden 逐字节一致。
- **handler 清单**：逐个补到链接无 `undefined symbol`，最终清单写进
  ADR-0107 §8；`undefined` 树的 `ud1` 计数仍非零（插桩未退化）。
- **结构化变异**：同语料同轮数（2 万轮）跑 `fuzz_short`，记录 `cov`/`ft`
  与 ADR-0105 §7.1 基线（3452 / 13280）对照；零崩溃、单轮 < 10 s；
  同一 `-seed` 两次跑 `cov`/`ft` 完全相同（确定性）。
- **默认树**：Debug/Release CTest 全绿（仍各 283/283），`unit_tests.py`
  417 条、全部 Golden 与三判据逐字节不变；七道门禁全绿。
- **文档**：`check_docs.py` / `doc_version.py --check` /
  `gen_test_docs.py --check` / `gen_diag_codes.py --check` 全绿。

## 验收清单

- [x] ADR-0107 转 `Accepted`、本卡转 `Confirmed`
- [x] `undefined-report` 探针输出确切源码行号与检查类型，退出码异常终止
- [x] handler 集合完整（链接无未定义符号），清单写入 ADR §8
- [x] `undefined` 树仍全绿、零触发；`address` 树不受影响
- [ ] **（阻塞 → TC-149）**自定义变异器接管成功；同 seed 两次结果相同；
  覆盖率不低于基线量级
- [ ] 默认树 Debug/Release CTest 与黑盒/golden/三判据逐字节零变化
- [ ] 七道门禁全绿；安全文档与状态/编年同步
- [ ] 交接记录写入 `.ai/sessions/`，卡内「实际改动 / 偏离项」填写完毕

> **部分完成（2026-11-28）**：UBSan 行定位已交付；结构化变异器源码已写且
> 编译通过，但 `-DTATUM_FUZZ=ON` 树因工具链升级已不可链接（原版 harness
> 同样失败，见 ADR §8.2），未跑过一轮 fuzz。本卡保持 `Confirmed`，修复
> 与验证移入 TC-149；不要标 `Completed`。

## 白名单

`CMakeLists.txt`、`src/CMakeLists.txt`、`tests/CMakeLists.txt`、
`tests/ubsan/`、`tests/fuzz/fuzz_tatum.c`、`docs/adr/0107-*.md`、
`docs/08-security-privacy.md`、`docs/testing.md`、`docs/09-operations.md`、
`docs/development-status.md`、`docs/development-log.md`、
`.ai/task-cards/TC-148-*.md`、`.ai/sessions/`。

## 实际改动 / 偏离项

1. **链接选项改用 lld-link 原生语法**（偏离设计文案）：方案里写的是
   `-Wl,/NODEFAULTLIB:...`，实测 clang-cl + Ninja 下 CMake 直接调
   lld-link，该前缀被当未知参数忽略；改为 `/NODEFAULTLIB:...` 后 report
   树链接通过。已同步回 ADR §8.1。
2. **handler 集合按链接错误增量补齐**：先写 4 个跑通探针，再补 15 个到
   全量链接无未定义符号，最终 19 个清单见 ADR §8.1。没有照抄完整接口表。
3. **自定义变异器的兜底不再调用 `LLVMFuzzerMutate`**（偏离 D4 文字）：
   该导出符号会把 sanitizer 符号化对象拉进链接；改为自带字节级变异，
   语义等价且零外部符号依赖。因 fuzz 树整体不可链接，这条偏离尚未实测。
4. **TC-145 的 fuzz 树在本机已失效**：判定性实验（恢复 HEAD 原版 harness
   重建）同样链接失败，证明与本次改动无关。四条修复尝试全部回退，
   `CMakeLists.txt` 与 `tests/CMakeLists.txt` 的 fuzz 分支恢复原样。
   变异器源码留在工作树，等待 TC-149。ADR §8.2/§8.3 已如实记录。
