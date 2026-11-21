---
card_id: TC-086
title: 补压力基线（T-02）：峰值内存与超长行实测
level: L1
status: Done
owner: funnyddq
created: 2026-11-21
related_adr: [ADR-0037, ADR-0038, ADR-0055]
related_task: [TC-072, TC-085]
related_inv: [INV-05]
---

# TC-086 补压力基线（T-02）：峰值内存与超长行实测

## 目标

把 `08-security-privacy.md` §2 的 **T-02「内存耗尽」**从「未做压力基线
（峰值内存未测量）」变成**有数字、可复现**的实测结论：给一份
`tools/bench_memory.py`，跑出一张「输入规模 → 峰值工作集 / 退出码 / 诊断码」
的表，写进 08 §2.1。

T-02 的三个触发面（超大文件、超长行、巨量宏展开）都要有一条对应的用例；
另外补 `--disasm` 的任意字节输入（反汇编一次把整个文件读进内存，是另一条
吃内存的路径）。

## 依据

- `docs/08-security-privacy.md` §2 威胁表 T-02 行；§3 三项硬上限
  （`--max-depth` 256 / `--max-include` 64 / `--max-rep` 1000000）
- `docs/development-status.md` 「下一步」第 5 条：压力基线可独立补，
  **口径是「峰值内存与超长行的实测数字」，不是计时**
- 历史数字的语料与量法：ADR-0037 §1（20 万行 159 MB）、ADR-0038 §1
  （分阶段采样，最终 74.3 MB）——本卡沿用同一份合成语料，否则新数字与
  历史数字不可比
- NFR-07 的口径先例：测量脚本**不入 CTest**，数字随机器变化，判据人工核对

## 变更级别与理由

L1：**不动 `src/` 一个字节**，只新增一个测量脚本（`tools/`）与文档。默认
运行产物、诊断、CLI 契约零变化。之所以仍是黄区而不是绿区：新增的是**工具**
而非「跑检查」，且它产出的数字会写进安全文档的「现状」列，属于要事前确认
验收标准的那一类。

## 设计方案（编码前必填）

1. **改动点与文件**

   | 文件 | 改什么 |
   | --- | --- |
   | `tools/bench_memory.py` | 新建：量峰值工作集 + 记退出码/诊断码，打印 markdown 表 |
   | `docs/08-security-privacy.md` | §2 T-02 行的「现状/缺口」改写；新增 **§2.1 压力基线实测**（表 + 口径）；§2 结论段与 §8 汇总表同步 |
   | `docs/09-operations.md` | §2 在 `bench_assemble.py` 旁边登记本脚本的用法与「不入 CTest」理由 |
   | `docs/development-status.md` / `development-log.md` | 本批记录；「下一步」第 5 条与「遗留问题」表更新 |

2. **取向：峰值怎么量**

   用 **`PeakWorkingSetSize`**（`psapi!GetProcessMemoryInfo`）。做法是
   `Popen` 之后立刻 `OpenProcess(PROCESS_QUERY_INFORMATION)` 拿自己的句柄，
   `wait()` 之后再查一次——**进程对象在最后一个句柄关闭前一直存在**，
   所以退出后仍能读到 OS 维护的峰值，不需要轮询。

   ```python
   k32.OpenProcess.restype = wintypes.HANDLE
   psapi.GetProcessMemoryInfo.argtypes = [HANDLE, POINTER(PMC), DWORD]
   ```

   已实测：`tatum --version` 在此口径下 **9.7 MB**（进程启动地板）。

3. **取向：语料复用，不另造**

   `tools/bench_memory.py` 直接 `from bench_assemble import BLOCKS,
   build_source` 拿合成语料（`int` 画像，`bits 64` + `org 0x1000`）。理由：
   ADR-0037/0038 的 159/131/74.3 MB 都是「20 万行同一画像」，新表必须能与
   它们横向对比；复制一份语料只会让两份逐渐漂移。

4. **取向：用例矩阵（覆盖 T-02 三个面 + 反汇编）**

   | 用例 | 构造 | 打的是什么 |
   | --- | --- | --- |
   | 启动地板 | `--version` | 进程 + CRT 固定开销（表里的减数） |
   | 行数 200k / 800k / 1.6M | `int` 画像合成源 | 超大文件；线性度（4 倍行数 → 几倍内存） |
   | 超长行 1 MiB / 4 MiB | **一行** `db 0x90,0x90,…` | 超长行；词法器按行切、无行长上限 |
   | `%rep` 恰好 1e6 | `%rep 1000000` + `nop` | 巨量宏展开（等于上限允许） |
   | `%rep` 1e6+1 | 同上 +1 | 超限必须**报错而不是 OOM**，且带码 |
   | 反汇编 64 MiB | 随机字节，`--disasm` | 一次读全文件的另一条路径 |

5. **取向：表里必须同时有「行为」列**

   只报峰值不够——T-02 要区分「吃 300 MB 但成功」和「吃 300 MB 然后
   被上限拒绝」。所以每例都记 **rc** 与 **首条诊断码**（正则 `[A-Z]{2}\d{3}`，
   取 stderr 第一行里的第一个）。这正是 `09-operations.md` §3 与诊断体系的
   判据：拒绝要给码，不能静默截断。

6. **被否决的方案**

   - **轮询 `WorkingSetSize` 取最大值**：采样间隔内的峰值会漏，且对
     0.2 秒的 200k 行用例误差可观。`PeakWorkingSetSize` 是内核自己维护的
     单调峰值，没有这个问题。
   - **`resource.getrusage(RUSAGE_CHILDREN)`（POSIX 口径）**：它返回**所有**
     已回收子进程的历史最大值，不是单次峰值——连跑两个用例会得到同一个数，
     是**错的**而不是「近似」。所以脚本在非 Windows 上**明确拒绝**并提示用
     `/usr/bin/time -v`，不提供一条从未被验证过的替代路径。
   - **在 `tatum` 里加 `--stats` 输出自身峰值**：要改产品代码与 CLI 契约
     （红区），且「自己报自己的峰值」不如 OS 记录可信。
   - **注册进 CTest**：内存数字随 OS 版本、页大小、CRT 变化，断言必然抖；
     与 NFR-07 对计时的处理保持一致（人工核对）。

7. **兼容性与影响面**

   - `src/`、`tests/`、CTest 总数（262）、Golden、诊断码表**全部不变**。
   - 只依赖 Python 3 标准库（`ctypes`/`subprocess`/`tempfile`），符合 INV-05。
   - 脚本会生成临时目录并在 `finally` 里删掉；不写仓库内文件。

8. **验证方式**

   - `python tools/bench_memory.py --exe build/bin/Release/tatum` 跑通，
     六类用例全部有 rc 与峰值。
   - 交叉核对两条历史数字：200k 行 `int` 画像的峰值应落在 **ADR-0038 之后的
     74 MB 量级**（若明显偏离，说明语料或口径不一致，先查因再记数）。
   - `%rep` 超限那例必须 `rc != 0` 且有诊断码；`--rep` 恰好等于上限那例
     必须 `rc == 0`（与 `golden_max_rep_*` 的语义一致）。
   - 文档门禁七道全绿；Debug/Release 完整 ctest 仍 262/262（预期无变化，
     但要跑——证明「没碰代码」不是口头承诺）。

## 验收标准

- [ ] 新增 `tools/bench_memory.py`，只依赖标准库、不入 CTest
- [ ] 七类用例（地板 / 3 个行数 / 2 个超长行 / 2 个 `%rep` / 反汇编）
      都有峰值、rc、首条诊断码
- [ ] 200k 行峰值与 ADR-0038 的 74 MB 量级可比，线性关系写进文档
- [ ] `08-security-privacy.md` §2.1 表 + T-02 行 + 结论段 + §8 表同步，
      并写明「已量化 ≠ 已设上限」
- [ ] `09-operations.md` §2 登记脚本用法
- [ ] 非 Windows 上脚本给出明确拒绝而不是假数字
- [ ] 门禁七道全绿；Debug/Release ctest 262/262
- [ ] 提交信息含 type 前缀与编号锚点

## 实际改动 / 偏离项（完成后填写）

**落地与设计一致**：`tools/bench_memory.py`（Python 标准库 + ctypes）、九例
全跑通、`08-security-privacy.md` 新增 §2.1 + T-02 行 + 结论段 + §8 表 + §9
第 7 条、`09-operations.md` §2 登记用法、`src/` 与 `tests/` 零改动。

**偏离 2 处**：

1. **反汇编那例 `reps=1`**（设计里没写）。全随机字节几乎逐字节 `UNKNOWN`，
   64 MB 要 **45 秒**；峰值与输入规模成正比、不是随机量，跑 3 次只是白等
   （会把整个脚本从 60 秒拖到 2.5 分钟）。做法是给 `Case` 加一个 `reps`
   字段覆盖命令行值，并在构造处写明理由。
2. **`--exe` 允许省略 `.exe`**。`Path("...tatum").resolve()` 在 Windows 上
   不补后缀，第一次运行直接 `executable not found`；现在后缀不是 `.exe`
   且文件不存在时自动补一次。

**实测结果**（Release，3 次取峰值最大）：

- 地板 9.7 MB；20 万行 / 3.3 MB → **74.2 MB**（ADR-0038 记 74.3，尺子校准
  通过）；80 万行 → 265.8；160 万行 / 26.7 MB → 521.7。
- 超长行：单行 5.0 MB → 111.7；单行 20.0 MB → 414.7（系数 20.3，与普通
  源码的 19.2 同级 → 行长不额外放大）。
- `%rep` 1e6 → 9.9 MB（流式，几乎不占内存）；1e6+1 → 9.9 MB + `PP068`，
  0.01 秒。
- 反汇编 64 MB → 137.9 MB（系数 2），耗时 45.12 秒。
- 非 Windows 拒绝路径实测：模拟 `os.name = "posix"` 后 `PeakReader()` 抛出
  预期文案的 `SystemExit`；不存在的可执行文件返回 1 并打印路径。

**一条观察（不属于本卡缺陷）**：反汇编 64 MB 全随机字节 45 秒（1.4 MB/s），
慢在逐字节尝试解码后几乎全是 `UNKNOWN`；反汇编无性能 NFR，已在 §2.1 与
日志里登记为观察项。
