---
card_id: TC-085
title: 把 --disasm 维度并进 fuzz_smoke
level: L2
status: Done
owner: funnyddq
created: 2026-11-21
related_adr: [ADR-0055, ADR-0058]
related_task: [TC-072, TC-082, TC-084]
related_inv: [INV-07]
---

# TC-085 把 `--disasm` 维度并进 `fuzz_smoke`

## 目标

让变异 fuzz 也能打到**反汇编出口**，而不是只喂汇编源码。

现状是 `fuzz_smoke.py` 的 `combos` 只有
`("lang","bin")`/`("preproc","bin")`/`("lang","elf64")` 三种——全部走
「源码 → 汇编器」这一半。`tatum --disasm` 那一支（读任意二进制 →
`lang_disasm_one` 逐条解 → `disasm_run_file` 渲染）**一次都没被 fuzz
打过**，而 TC-082/084 的改动全在 `disasm_cmd.c`（新签名、三处
`show_suppressed` 早退、`DS001`–`DS005` 聚合、`CL020` 汇总）。

2026-11-21 的 ASan 复验就是因为这条缺口，才不得不临时写脚本补打 1200 轮。
本卡把它做成常驻覆盖，删掉「靠临时脚本」这一步。

## 依据

- `docs/adr/0055-memory-safety-sanitizer-fuzz.md` D4（变异 fuzz 的形状）、
  D5（三条判据）、D6（CTest 短跑 + ASan 长跑）
- 2026-11-21 ASan 复验记录（`development-log.md` 同名小节）：3000 轮 fuzz
  零发现，但**该结论不含反汇编出口**；临时脚本 1200 轮零发现
- 用户已定：这项要做（2026-11-21 选项卡「disasm 并进 fuzz」）

## 变更级别与理由

L2：只改测试基础设施（`tests/fuzz/fuzz_smoke.py`）与 ADR-0055 的覆盖面
条款，**不动 `src/` 一个字节**。默认运行产物、诊断、CLI 契约零变化；
风险是「fuzz 序列随脚本改版而变」（同一 `--seed` 在新版脚本上得到新序列，
旧版序列不再可复现），这一点必须写进脚本注释与 `testing.md`。

## 设计方案（编码前必填）

1. **改动点与文件**

   | 文件 | 改什么 |
   | --- | --- |
   | `tests/fuzz/fuzz_smoke.py` | 新增 `binary_blob()` 与 `run_disasm()`；主循环里按比例选 mode；`save_failure()` 落 `.bin` 与按 mode 生成的复现命令 |
   | `tests/test-cases.cmake` | `fuzz_smoke` 的 `PURPOSE`/`CONDITIONS`/`RESULTS` 补反汇编维度 |
   | `docs/test-cases.md` | 重新生成 |
   | `docs/testing.md` | §1.1 矩阵的 sanitizer/fuzz 行 + 正文 fuzz 段：写明覆盖两个出口，以及「改脚本即改序列」 |
   | `docs/adr/0055-*.md` | 新增 **D8：fuzz 的覆盖面必须包含两个出口**，`§5 验证` 补 disasm 轮数；version 0.1 → 0.2 |
   | `docs/adr/README.md` | ADR-0055 行描述补「含反汇编出口」 |
   | `docs/08-security-privacy.md` | §2 T-01 的「已覆盖」措辞从「汇编前端」改为「两个前端出口（汇编 + 反汇编）」 |
   | `docs/development-status.md` / `development-log.md` | 本批记录 |

2. **取向：mode 怎么分**

   主循环里每轮先掷 mode，**disasm 占 1/3**：

   ```python
   if rng.random() < DISASM_SHARE:      # 1/3
       data = binary_blob(rng)
       spec = ("disasm", rng.choice((16, 32, 64)))
   else:
       data = mutate(rng, rng.choice(seeds))
       spec = rng.choice(ASSEMBLE_COMBOS)
   ```

   为什么不是「另起一个 CTest 用例」：`fuzz_smoke` 的价值在于**同一份判据
   代码**（ADR-0055 D5/D6 共用两条路径）。再注册一个
   `fuzz_disasm_smoke` 会把判据复制一份，两份迟早漂移。加一个 mode 既保住
   「一份判据」，也让 ASan 长跑（`--iterations 3000`）自动带上反汇编。

   为什么是 1/3 而不是各半：反汇编单轮**便宜得多**（一次线性扫描，无宏展开、
   无布局趟），同样轮数下它需要的样本量反而更少；而且 assemble 那三个
   combo 本来就要保持原有覆盖密度。

3. **取向：反汇编的输入怎么造**

   反汇编的输入是**任意字节**，所以不受「文本要先过词法」的约束；关键不是
   「合法」而是**前缀密度**（越界与截断最容易藏在 `66/67/F2/F3/REX/C4/C5/62`
   这些多字节前缀里）。四种形态按权重取：

   | 形态 | 造法 | 打的是什么 |
   | --- | --- | --- |
   | 纯随机 | `bytes(rng.randrange(256) ...)` | 任意长度的 `UNKNOWN` 与重新同步 |
   | 前缀密集 | 从 `PREFIXISH`（`66/67/F0/F2/F3/2E/36/3E/26/64/65/0F/8F/C4/C5/62/8C/8E/C6/C7/FF`）抽 | `PREFIX_ONLY` / `TRUNCATED` / EVEX 半截 |
   | 混合 | 70% 前缀、30% 随机 | `UNKNOWN` 之后的重新同步 |
   | 整块重复 | `F3 0F 1E FA`（`endbr64`）× n | 长输入下的地址进位与 `db` 聚合 |

   长度从 `{0, 1, 2, 5, 15, 64, 300, 1200, 4096}` 里取，**含 0**——空文件
   走 `disasm_run_file` 的 `n == 0` 早退（返回 0 且仍出 `CL020`）。

4. **取向：命令行与早退路径**

   ```text
   tatum --no-config --disasm <工作目录>/case.bin --disasm-bits <16|32|64>
         [--base <0x…>] [--suppress=DS00x|DS|IO] [--show-suppressed]
   ```

   - `--base` 一半概率带，值域取到 `0xFFFFFFFF`（覆盖 `ds_count` 的
     `off > INT_MAX → line = -1` 分界）。
   - `--suppress` 的码池只放**合法**的（`DS001`–`DS005`、前缀 `DS`/`IO`）：
     非法规格是 `CL018`（退出 2，合法用法错误），混进来只会让判据变噪音。
   - `--show-suppressed` 一半概率带（覆盖末尾 `CL020` 与「抑制后 DS005 不发」）。
   - **每 97 轮插一次「文件不存在」**，覆盖 `read_all` 失败的
     `return 1` 早退（这一支同样要先出统计再解绑）。
   - stdout 必须重定向 `DEVNULL`：反汇编清单走 stdout，不重定向会把日志
     冲成几十万行。

5. **取向：判据与失败复现**

   - 判据**一行不改**，仍用 `check_result()`：退出码 ∈ `{0,1,2}`、stderr
     不含 `AddressSanitizer`/`runtime error`、不超时。理由：反汇编「认出
     几个字节」不是 fuzz 该管的事（那是往返判据的活），fuzz 只守「不崩、
     不卡、不越界」。
   - `save_failure()` 按 mode 决定落盘后缀与复现命令：assemble 落 `.asm`
     并给 `--frontend … -f …`，disasm 落 `.bin` 并给
     `--disasm --disasm-bits …`。**复现命令必须能直接粘去跑**，否则失败
     样本等于没存。
   - 确定性口径写进 docstring：同一 `--seed` + **同一版脚本**必得同一序列；
     脚本改版（增删 mode / 改消费顺序）会换序列，属预期。

6. **兼容性与影响面**

   - `src/` 零改动；常规树与 ASan 树的构建产物不变。
   - `fuzz_smoke` 仍是**一个** CTest 用例，CTest 总数不变（262），
     `gen_test_docs` 只需重生成说明文字。
   - 默认 120 轮的短跑会因为 1/3 分给 disasm 而让 assemble 覆盖从 120 轮
     降到约 80 轮——**这是取舍，写进 ADR-0055 D8**：短跑轮数不变、覆盖面
     变宽、单方向密度下降；ASan 长跑（3000 轮）足以补回来。
   - 旧失败样本目录里的 `.asm` 不受影响（文件名格式不变，只多了 `.bin`
     形态）。

7. **验证方式**

   - **判据自检**：`--self-test` 仍 8/8（`check_result` 未动，必须仍全过）。
   - **短跑**：常规树 `ctest -R fuzz_smoke` 通过（120 轮含约 40 轮 disasm）。
   - **长跑**：ASan 树 `--iterations 3000` 零发现（约 40 秒 / 1000 轮的量级，
     3000 轮预计 2–3 分钟）。
   - **强制命中检查**：临时把 `DISASM_SHARE` 置 1.0 跑 50 轮，确认真的在走
     反汇编（`--quiet` 下靠「判红率/耗时」看不出来，改为临时打印 mode 计数，
     验证完删掉）——避免「加了 mode 但一次没进」的假覆盖。
   - **回归**：Debug + Release 完整 ctest 全绿（262/262）；门禁七道。

## 验收标准

- [x] `fuzz_smoke` 每轮按 1/3 概率走 `--disasm`，覆盖三个位宽、可选
      `--base` / `--suppress` / `--show-suppressed`
- [x] 反汇编输入四种形态 + 长度含 0 + 每 97 轮一次「文件不存在」早退
- [x] 判据代码零复制：两条路径共用同一个 `check_result()`
- [x] 失败样本按 mode 落 `.asm` / `.bin`，复现命令可直接执行
- [x] `--self-test` 8/8；常规 120 轮通过；ASan 3000 轮零发现
- [x] CTest 总数仍为 262；`gen_test_docs --check` 通过
- [x] ADR-0055 新增 D8、升 0.2；`adr/README.md` 同步描述
- [x] `testing.md` §1.1 与正文写明「覆盖两个出口」与「改脚本即改序列」
- [x] Debug + Release 完整 ctest 全绿；门禁七道全绿
- [x] 提交信息含 type 前缀与编号锚点

## 实际改动 / 偏离项（完成后填写）

**落地与设计一致**：`DISASM_SHARE = 1/3`、`binary_blob()` 四种形态、
`run_case()` 两个 mode 共用（`data is None` 表示不写文件 → 打「输入不存在」
早退）、`save_failure()` 按 mode 落 `.asm`/`.bin` 且把 `reproduce:` 行写进
`.log`、摘要打印 `assemble=` / `disasm=` 两档计数。CTest 总数不变（262）。

**偏离 1 处**：**新增 `--disasm-share` 参数**（设计里原本写「临时把比例置
1.0 验证完删掉」）。真正实现时发现「临时改常量」这种做法会诱使人把改动留在
工作树里，而且没法在文档里写「怎么单独验一条出口」；给一个带默认值的参数
既能让门禁吃默认值，也能让 §5 的覆盖级验证有稳定命令。已写进
`09-operations.md` §2。

**两个实现细节值得记**：

1. **`-o out.bin` 用相对路径**，不再传工作目录的绝对路径——`subprocess`
   的 `cwd` 已经是临时目录，相对路径既可执行又让复现命令能直接粘去跑。
2. **反汇编的 `--suppress` 池只放合法规格**（`DS001`–`DS005`、`DS`、`IO`）。
   临时的验证脚本里曾混进一个不存在的 `ZZ999`，结果每轮都以 `CL018`
   退出 2 判红——那是**合法用法错误**（退出码 2 属契约集合），不是缺陷。
   教训：fuzz 的输入池里放「故意非法」的值，只会把判据变成噪音。

**验证结果**：

- `--self-test` 8/8；常规树 `ctest -R fuzz_smoke` 通过（120 轮
  `assemble=78 disasm=42`）；ASan 树同用例通过（5.1 秒）。
- 单出口：`--disasm-share 1.0` 200 轮、`0` 200 轮，均 200/200。
- ASan 长跑 3000 轮：**`assemble=1970 disasm=1030`，零发现**（133.5 秒）。
- 常规树 Debug 262/262、Release 262/262；ASan 树此前已 262/262。
- 门禁：`check_docs`（112 docs / 59 ADRs / 1887 id refs）、`doc_version`、
  `gen_test_docs`（262）、`gen_diag_codes --check`、`check_insn_tables`、
  `check_doc_cpu_names` 全绿。

**未解决问题**：`tests/golden/_temp_*.tmp` 的滚雪球（起点有残留时
`unit_python` 的批量清扫会被宿主闸拦住，残留越积越多）——属环境，已写进
`09-operations.md` §3 与日志；根治要改 `unit_tests.py` 的清扫策略，未在本批
处理。
