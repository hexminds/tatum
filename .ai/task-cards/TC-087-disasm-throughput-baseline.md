---
card_id: TC-087
title: 量化 --disasm 吞吐：已知编码与未知字节分开量
level: L1
status: Done
owner: funnyddq
created: 2026-11-21
related_adr: [ADR-0029, ADR-0053, ADR-0055]
related_task: [TC-086, TC-065, TC-066]
related_inv: [INV-05]
---

# TC-087 量化 `--disasm` 吞吐：已知编码与未知字节分开量

## 目标

TC-086 量到一条观察：**64 MB 全随机字节反汇编要 45 秒（约 1.4 MB/s）**。
那个数现在被写在 `08-security-privacy.md` §2.1 里当观察项，但它**不能代表
典型反汇编输入**——全随机字节几乎逐字节 `UNKNOWN`，走的是「读 1 字节 →
查表失败 → `db`」这条最慢的路；真实二进制里绝大多数是能认出的编码。

本卡把这条观察拆成两档量清楚：**已知编码**（tatum 自己汇编出来的、以及
重复的已知指令）与**未知/前缀密集字节**，给出 MB/s 与每条指令的字节数，
写进 `design-disassembler.md` §8.3。**只量化，不优化**——优化目标要先有
需求；本卡的产出是「该不该优化、优化哪里」的依据。

## 依据

- `docs/08-security-privacy.md` §2.1 第 4 条结论（64 MB 随机字节 45 秒）
- `docs/design-disassembler.md` §8（未知与前缀截断的形态）、§10（验收不含
  性能项）、`docs/03-requirements.md` 无对应 NFR
- NFR-07 口径先例（`tools/bench_assemble.py`）：测量脚本不入 CTest，
  数字人工核对

## 变更级别与理由

L1：**不动 `src/`**，新增一个测量脚本与一节文档。默认产物、诊断、CLI 契约
零变化。之所以要卡而不是按绿区处理：脚本量出来的数字会写进设计文档，成为
后续性能工作的判据，属要事前确认验收标准。

## 设计方案（编码前必填）

1. **改动点与文件**

   | 文件 | 改什么 |
   | --- | --- |
   | `tools/bench_disasm.py` | 新建：造四类输入、跑 `--disasm`、量耗时与输出行数，打印 markdown 表 |
   | `docs/design-disassembler.md` | 新增 **§8.3 吞吐基线**：表 + 结论（含「瓶颈在 UNKNOWN 重试」的定位） |
   | `docs/09-operations.md` | §2 在 `bench_memory.py` 之后登记用法（同样不入 CTest） |
   | `docs/08-security-privacy.md` | §2.1 第 4 条的观察补上「已知编码档是 X MB/s」的指向，避免读者拿 1.4 MB/s 当典型值 |
   | `docs/development-status.md` / `development-log.md` | 本批记录 |

2. **取向：四类输入，覆盖慢路径的每个分支**

   | 类 | 构造 | 打的是什么 |
   | --- | --- | --- |
   | `roundtrip` | `bench_assemble.build_source()` 造 80 万行源码 → `tatum -f bin` 汇编成 4–6 MB 真实字节 → 反汇编它 | **典型输入**（几乎全是可认编码，且是 tatum 自己的产物） |
   | `known-repeat` | 16 MiB 重复 `F3 0F 1E FA`（`endbr64`，4 字节定长） | 已知编码的**上界**：无前缀歧义、无长度回退 |
   | `random` | 16 MiB 均匀随机字节 | **下界**（TC-086 那条 45 秒的来源） |
   | `prefix-dense` | 16 MiB 由 `66 67 F2 F3` 循环构成 | 前缀扫描与截断分支，这是 §8 的另一条慢路 |

3. **取向：量什么、怎么算**

   - 计时用 `time.perf_counter()` 包住整个进程，`--reps 5` 取**中位**
     （与 `bench_assemble.py` 的 `min/med` 口径一致，避免首轮冷缓存）。
   - 吞吐按**输入 MB / 秒**（不是输出行 / 秒）：输入的字节数才是用户给的量。
   - 同时数输出行数，并分出 `db` 行数——`db` 行占比就是「这条路径有多少
     字节是在走 §8 的退化分支」，它比耗时更能说明瓶颈在哪。
   - stdout 重定向到文件（不是 `DEVNULL`）：`--disasm` 的清单走 stdout，
     真实用法会把清单落盘，把格式化与写盘算进去才是端到端口径。

4. **取向：脚本与 `bench_memory.py` 的关系**

   两个脚本各自独立，**不合并**：一个量峰值内存、一个量吞吐，输入构造也
   不同（内存那份要语料规模，这份要编码类型）。共用的是
   `bench_assemble.build_source()` 与「不入 CTest、Release 口径」两条约定。

5. **被否决的方案**

   - **在 `bench_memory.py` 里加 `--time` 开关**：那份脚本的 docstring 已把
     「峰值取 `PeakWorkingSetSize`」写死，混进计时会让两个口径互相污染
     （例如「反汇编 64 MiB 取 1 次」的理由是内存不抖，而计时恰恰需要多次）。
   - **直接对 64 MB 随机字节测多轮**：单轮 45 秒，5 轮就是 4 分钟，而这一档
     的结论在 16 MiB 上已经稳定（同一路径、线性）。64 MiB 保留为单轮
     实录，16 MiB × 5 次取中位才是主判据。
   - **加 NFR 定性能目标**：需求层加 NFR 属要重审 `03-requirements` 与
     `07-traceability` 的改动，而当前**没有任何用户可见的性能诉求**。
     本卡只给基线；要立目标另开卡（先用户拍板）。

6. **兼容性与影响面**

   - `src/`、`tests/`、CTest 总数（262）、Golden、诊断码表零变化。
   - 只依赖 Python 3 标准库（`subprocess`/`statistics`/`time`），符合 INV-05。
   - 临时目录自建自删，不写仓库内文件。

7. **验证方式**

   - 四类输入都跑通，表里每行有 MB/s、输出行数、`db` 行占比。
   - **交叉核对**：16 MiB 随机字节的单轮耗时换算成 64 MiB 应与 TC-086 的
     45 秒同量级（±30%）；若差太远说明两类输入的随机性不同（比如生成器
     让前缀/连续 UNKNOWN 的分布变了），先查因再记数。
   - `roundtrip` 那档必须 `rc == 0`，且 `db` 行占比应远低于随机档——
     这是「tatum 自己的产物绝大多数能认出来」的直接证据。
   - 文档门禁七道全绿；Debug/Release ctest 仍 262/262（证明没碰代码）。

## 验收标准

- [ ] 新增 `tools/bench_disasm.py`，四类输入、中位耗时、MB/s、`db` 占比
- [ ] `roundtrip` 与 `random` 两档的差额被写清楚（倍数关系）
- [ ] `design-disassembler.md` 新增 §8.3，含表与「瓶颈在 UNKNOWN 重试」的定位
- [ ] `09-operations.md` 登记用法；`08-security-privacy.md` §2.1 加指向
- [ ] 不新增 NFR（本卡只量化，目标另议）
- [ ] 门禁七道全绿；Debug/Release ctest 262/262
- [ ] 提交信息含 type 前缀与编号锚点

## 实际改动 / 偏离项（完成后填写）

**落地与设计一致**：`tools/bench_disasm.py` 四类输入、5 次中位、MB/s 与
`db` 占比、`design-disassembler.md` §8.3、`09-operations.md` §2 登记、
`src/` 与 `tests/` 零改动、未新增 NFR。

**结果**（Release，5 次中位）：

| 输入类 | 大小 | 中位 | 吞吐 | `db` 占比 |
| --- | --- | --- | --- | --- |
| `roundtrip` | 2.2 MB | 0.92s | 2.4 MB/s（81.5 万条/s） | 0% |
| `known-repeat` | 16.0 MB | 2.36s | 6.8 MB/s（178 万条/s） | 0% |
| `random` | 16.0 MB | 10.37s | 1.5 MB/s（63.3 万条/s） | 13.4% |
| `prefix-dense` | 16.0 MB | 1.29s | 12.4 MB/s | 100% |

**偏离 1 处（重要）**：设计的验证项里写「`roundtrip` 的 `db` 占比应**远低于**
随机档」——实测 `roundtrip` 是 **0%**，这条成立；但同一批数据**推翻了
TC-086 的成因判断**：随机字节只有 13.4% 退化成 `db`（不是「几乎全是
UNKNOWN」），45 秒的真实成因是**指令条数**（2600 万条 × 63 万条/s）。
`08-security-privacy.md` §2.1 第 4 条已按新证据改写，原始猜测没有留。

**另一条设计外的发现**：`prefix-dense` 整段进**一个** `db`（16 MB → 1 行、
1600 万个项），12.4 MB/s。它不是性能缺陷（§8 明确「不在指令中间重新同步」），
但「输出会爆」这一点之前没人写过，现在写进 §8.3 第 4 条。

**验证**：四类全跑通；`random` 外推 64 MiB ≈ 41 秒 vs TC-086 实测 45 秒
（同量级，证明两类输入的随机性可比、且行为线性）。
