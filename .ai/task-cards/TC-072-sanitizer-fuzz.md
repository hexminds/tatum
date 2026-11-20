---
card_id: TC-072
title: ASan 构建配置与变异 fuzz 冒烟入口
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-21
related_adr: [ADR-0055]
related_task: [持续项 / RISK-08]
related_inv: [INV-07]
---

# TC-072 ASan 构建配置与变异 fuzz 冒烟入口

## 目标

给项目补上可重复执行的内存安全验证：`cmake -DTATUM_SANITIZE=address` 能
配出一棵 ASan 构建树并跑通 `tatum`；新增 CTest 用例 `fuzz_smoke`，用确定性
变异 fuzz 喂 `tatum`，把「退出码非法 / ASan 报告 / 超时」三种情况判红。

改完后：

- `ctest -C Debug -R fuzz_smoke` 通过（常规树），且完整 ctest 从 245 条
  变为 246 条，其余全绿。
- `cmake -S . -B build-asan -DTATUM_SANITIZE=address && \
  cmake --build build-asan --config Debug --target tatum` 产出
  `build-asan/bin/Debug/tatum.exe`。
- 缺省构建（不传 `-DTATUM_SANITIZE`）的产物字节、诊断与 CLI 契约零变化。

## 依据

- `docs/08-security-privacy.md` §2 T-01（无 sanitizer、无 fuzz）与 §5（结论
  段「立项前不得声称内存安全已验证」）
- `docs/plan/risks.md` RISK-08（无内存安全验证）
- `docs/testing.md` §1.1（验证矩阵，本卡新增一行）
- `docs/adr/0055-memory-safety-sanitizer-fuzz.md`（D1–D7）
- 上游：用户 2026-11-21 选定「内存安全验证立项」

## 变更级别与理由

L2：新增构建选项（构建策略基线）+ 新增 CTest 用例（验证矩阵调整）。
两项都在 `adr/README.md` §1 的「必须开 ADR」清单里，故先立 ADR-0055。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `CMakeLists.txt`：新增 `option(TATUM_SANITIZE ... OFF)`；`address` 时
     追加 `/fsanitize=address /Zi /Oy-` 与 `/INCREMENTAL:NO`；非 MSVC 报
     `FATAL_ERROR`；把 ASan 运行时目录导出为 `TATUM_SANITIZER_RUNTIME_DIR`。
   - `tests/CMakeLists.txt`：注册 `fuzz_smoke`（`SKIP_RETURN_CODE` 不用，
     缺 Python 时整段已跳过）；有 `TATUM_SANITIZER_RUNTIME_DIR` 时用
     `ENVIRONMENT_MODIFICATION` 前置 `PATH`。
   - `tests/fuzz/fuzz_smoke.py`（新增）：变异 fuzz 驱动，单文件、零依赖。
   - `tests/fuzz/seeds/*.asm`（新增）：4 个种子，覆盖两个前端与对象格式。
   - `tests/test-cases.cmake`：登记 `fuzz_smoke`（新用例必须登记，否则
     `test_docs_sync` 会红）。
   - `tools/build.sh`：新增 `--asan`，等价于 `-d build-asan` 并在建树前
     传 `-DTATUM_SANITIZE=address`。
2. **取向**
   - 选项在 `add_subdirectory()` 之前生效（编译选项是目录级属性，写在后面
     不作用于子目录）。
   - fuzz 只在「跑进程」这一层做封装：不 import 项目内任何模块，不解析
     诊断文本，判据只碰退出码、stderr 关键字、超时。
   - 变异用 `random.Random(seed)` 保证同 `--seed` 同序列，失败可复现；
     变体落盘路径由脚本自己 `tempfile.mkdtemp()` 管，失败样本另存
     `temp/fuzz-failures/`。
3. **兼容性与影响面**
   - 缺省构建零变化：不传选项时 `TATUM_SANITIZE=OFF`，走原有分支。
   - 新增一条 CTest 用例会改变 ctest 总数与 `docs/test-cases.md`（生成物，
     重新生成）。
   - 不影响 `tatum`/`tatum-dbg` 的字节、诊断、退出码与任何 Golden。
4. **被否决的方案与理由**
   - 装 LLVM 走 clang-cl + UBSan + libFuzzer：换编译器会引入第二条未验证
     的构建基线（ADR-0055 §3）。
   - 把发布构建改成 `/MD`：实测不必（ADR-0055 §1 实测 2），且违背静态 CRT
     的既定决策。
   - fuzz 用随机生成整份源码：全在词法阶段被拒，覆盖不到编码器。
5. **验证方式**
   - 探针：`temp/asan_probe.c` 在动态/静态 CRT 两配置下均报
     `heap-buffer-overflow`（已完成，见 ADR-0055 §1）。
   - 构建级：`build-asan` 配置 + `--target tatum` 成功。
   - 用例级：常规树 `ctest -R fuzz_smoke` 通过；ASan 树手动
     `--iterations 2000` 无 `AddressSanitizer` 字样。

## 允许改动的文件（白名单）

- `CMakeLists.txt`
- `tests/CMakeLists.txt`
- `tests/fuzz/fuzz_smoke.py`
- `tests/fuzz/seeds/`（新增种子）
- `tests/test-cases.cmake`
- `docs/test-cases.md`（生成物，只经 `gen_test_docs.py` 重生成）
- `tools/build.sh`
- `docs/adr/0055-memory-safety-sanitizer-fuzz.md`
- `docs/adr/README.md`
- `docs/testing.md`
- `docs/08-security-privacy.md`
- `docs/09-operations.md`
- `docs/plan/roadmap.md`
- `docs/plan/risks.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `docs/00-index.md`
- `.ai/task-cards/TC-072-sanitizer-fuzz.md`
- `.ai/sessions/SESSION-20261121-*.md`

## 明确禁止

- 不得改 `src/` 下任何代码（本批只加验证设施，不改汇编器行为）。
- 不得手改 `docs/test-cases.md` 与任何生成物（ADR-0003）。
- 不得把发布构建的 `CMAKE_MSVC_RUNTIME_LIBRARY` 改成动态。
- 不得让 `fuzz_smoke` 依赖网络、Node 或 NASM。

## 测试计划（先于实现填写）

- 新增用例：CTest `fuzz_smoke` → `tests/fuzz/fuzz_smoke.py`。
- 红阶段命令与预期失败：先写脚本、在**未加 CMake 选项**时用普通
  `build/bin/Debug/tatum.exe` 跑 `--iterations 40`，确认脚本自身能跑通并
  打印统计（此时不红，属工具自检）；真正的红阶段是「构造一个故意越界的
  用例」——用 `--self-test` 分支在脚本内部对判据函数做注入（喂
  `rc=139`、喂含 `AddressSanitizer` 的 stderr），断言判据函数返回失败。
- 失败路径：退出码 3/负数/127、stderr 含 `AddressSanitizer`、超时，
  三条各一例（脚本 `--self-test` 覆盖，不依赖真有缺陷）。

## 验收

- [x] 红阶段：`--self-test` 三条判据在注入后均判红（`8/8 passed`，即判据有效）
- [x] 绿阶段：常规树 `ctest -R fuzz_smoke` 通过；ASan 树 3000 轮无报告
- [x] 按 `AGENTS.md` §2.2 执行完整验证（「新增/修改 CTest 用例」行 + 完整
      Debug/Release ctest：各 246/246）
- [x] 生成物已重新生成并通过检查脚本（`gen_test_docs.py --check`：246 个用例）
- [x] 受控文档已升版且本卡只做一轮 `+0.1`（8 份，`doc_version --check` 绿）
- [x] 提交信息含 type 前缀与编号锚点（`test(build): TC-072 …`，`f94df12`）
- [x] 无新增编译警告（ASan Debug/Release 树均 0 warning）

## 需要同步的文档

- [x] `docs/development-status.md`（快照，1.32 → 1.33）
- [x] `docs/development-log.md`（编年条目，0.124 → 0.125）
- [x] `docs/testing.md` §1.1 新行 + §4.4 脚本检查清单（0.23 → 0.24）
- [x] `docs/08-security-privacy.md` §2 T-01 现状与缺口、§5 结论段（0.1 → 0.2）
- [x] `docs/09-operations.md` §2 构建命令（0.13 → 0.14）
- [x] `docs/plan/roadmap.md` §12 持续项（0.62 → 0.63）
- [x] `docs/plan/risks.md` RISK-08 状态（0.8 → 0.9）
- [x] `docs/adr/README.md` 索引行（0.59 → 0.60）
- [x] `docs/00-index.md` 无需改动：ADR 由 `adr/README.md` 索引，`check_docs.py`
      的索引覆盖检查已通过（106 份文档 / 55 条 ADR）

## 实际改动 / 偏离项（完成后填写）

**改动清单**

- `CMakeLists.txt`：`TATUM_SANITIZE=OFF|address` cache 变量；`address` 时
  `/fsanitize=address /Zi /Oy-` + `/INCREMENTAL:NO /DEBUG`，导出
  `TATUM_SANITIZER_RUNTIME_DIR`；非 MSVC / 未知取值 `FATAL_ERROR`。
- `tests/CMakeLists.txt`：注册 `fuzz_smoke`；有运行时目录时 `ENVIRONMENT`
  前置 `PATH`（`\;` 转义）。
- `tests/fuzz/fuzz_smoke.py`（新增，含 `--self-test`）、
  `tests/fuzz/seeds/{basic64,basic16,vector,macro}.asm`（新增）。
- `tests/test-cases.cmake` 登记用例；`docs/test-cases.md` 重生成（246 条）。
- `tools/build.sh`：`--asan`（切 `build-asan`、未配置时自动配置、`--test`
  只跑 `-R fuzz_smoke`）。
- `.gitignore`：`/build-asan/`。
- 文档：ADR-0055、`adr/README.md` 0.59→0.60、`testing.md` 0.23→0.24、
  `08-security-privacy.md` 0.1→0.2、`09-operations.md` 0.13→0.14、
  `plan/roadmap.md` 0.62→0.63、`plan/risks.md` 0.8→0.9、
  `development-status.md` 1.32→1.33、`development-log.md`、本卡。

**红/绿证据**

- 红：`--self-test` 的判据函数在注入 `rc=0xC0000005`、含
  `AddressSanitizer` 的 stderr、超时三种结果时均判红（8/8 通过即判据有效）。
- 绿：`ctest -C Debug` 与 `-C Release` 各 **246/246**；
  `tools/build.sh --asan -t tatum --test` → `fuzz_smoke` Passed 5.41s；
  ASan Debug 3000 轮、ASan Release 200 轮、常规树 2000 轮全部零发现。

**与设计方案的差异**

1. 链接选项多加了 `/DEBUG`：Release 首次构建报 `LNK4302`（无 PDB 时 ASan
   报告不可读），属同一件事的必需项，已写进 ADR-0055 D1 的注释。
2. 环境注入用 `ENVIRONMENT` 而非 `ENVIRONMENT_MODIFICATION`：后者要
   CMake ≥ 3.22，为不动 `cmake_minimum_required(3.16)` 而退让。
3. 长跑实跑 3000 轮（门槛写的是 2000），单轮约 47ms，成本可接受。

**未解决问题**：UBSan / libFuzzer / 覆盖率反馈 / 压力基线仍未做
（ADR-0055 §2 D7、§6）。`src/` 零改动。
