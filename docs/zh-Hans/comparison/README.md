---
title: 对比与实测报告归档索引
doc_id: COMPARE-INDEX
version: 0.19
status: Draft
owner: funnyddq
last_reviewed: 2027-01-02
source_of_truth: false
---

# 对比与实测报告归档索引

本目录收的是**某一时点的取证快照**：与 NASM / MASM 的对比、对拍、差距分析，以及真实语料的一次性实测。它们回答的是「当时量到了什么、凭什么这么判」，**不是**当前行为的权威来源——行为以 `syntax-v0.1.md`、`design-*.md`、代码与 `tests/` 为准，回归数字以 `development-status.md` 为唯一出处。

归档的含义是**路径与结论冻结**：报告落盘后不再随实现演进改写（勘误除外），结论落地时以新 ADR / 任务卡 / 测试去承接，报告本身只留作历史取证。

## 1. 归档清单

| 文件 | 主题 | 一句话结论 | 落盘 | 失效条件 |
| --- | --- | --- | --- | --- |
| [`nasm-comparison.md`](./nasm-comparison.md) | 架构对比 | 设计哲学与模块边界的分工：Tatum 以 SDM 为准，NASM 只是逐字节对拍基线 | 2026-11-19 | 架构大改（如换匹配模型）时整节重写 |
| [`nasm-gap-analysis-2026-11.md`](./nasm-gap-analysis-2026-11.md) | 差距与改进落地 | 功能 / 编码长度 / 性能三类差距的实测清单与修复进度 | 2026-11-20 | 每条差距修完后该行转为「已落地」；不要当作当前缺口清单 |
| [`libjpeg-turbo-corpus-2026-11.md`](./libjpeg-turbo-corpus-2026-11.md) | 真实语料验收 | libjpeg-turbo SIMD 汇编 71 个文件经 `preproc` 前端 + NASM 汇编后**逐字节相同**（71/71）；原样 0/71 的原因是把 `.nolist` 当指令 | 2026-11-19 | `tests/corpus/libjpeg-turbo-simd/` 的字节一旦被改动（`UPSTREAM.md` 记 `ab2cb1a9` + sha256） |
| [`bios-5150-port-report.md`](./bios-5150-port-report.md) | ROM 移植验证 | IBM 5150 BIOS 8KB 镜像经 `lang` 前端重编后语义等价；顺带暴露 BUG-016/017/018 | 2026-11-18 | 输入材料与脚本不入库，重跑需自备 ROM |
| [`nasm-matching-model-2026-11.md`](./nasm-matching-model-2026-11.md) | NASM 匹配模型 | `MOK_FUZZY*` 是**死枚举**（2024-08 删掉了能用的尺寸推断回退，留下的刻度从未赋值），实际是首匹配；真正的强项是尺寸约束求交 + 唯一性判定 | 2026-11-20 | 上游出现 `return MOK_FUZZY*`（那意味着评分被真正实现并验证） |
| [`masm-matching-model-2026-11.md`](./masm-matching-model-2026-11.md) | MASM 匹配模型 | MASM 既不评分也不报歧义：宽度定不下来直接 `A2023`；`8C 00`/`66 8C 00` 的 iced 裁定给出「等价 = 同一 iced 码」的口径 | 2026-11-20 | MASM 换大版本（14.51 → **14.52**，2026-12-02 实测已换）后诊断与探针须重跑；14.52 起支持 APX 首批与三操作数 ND、EGPR 自动 REX2，见 [`reference/sources.md`](../reference/sources.md) §3 |
| [`nasm-macro-gap-2026-11.md`](./nasm-macro-gap-2026-11.md) | 宏与预处理器差距 | 按手册第 5/6/7 章建 130 条探针：`same` 38、**静默 `bytes_diff` 18**、`gap` 73；缺口收敛为「预处理器函数 25 / 单行宏机制 16 / 标准宏与宏包 22 / 多行宏参数 8」四块，另指出 `struc NAME, base` 是 TC-109 的实质缺陷 | 2026-11-23 | 任一批次（TC-110～117）落地后对应行应转 `same`；NASM 升 3.03 需重跑探针 |
| [`nasm-architecture-analysis.md`](./nasm-architecture-analysis.md) | NASM 源码架构 | NASM 3.02 的模块分层与流水线（预处理—解析—多遍编码—后端输出），编码以数据表为真相源、后端差异靠函数表隔离；逐节标注可借鉴处与历史包袱 | 2026-11-21 | NASM 换大版本后行号与函数名需重核 |
| [`nasm-syntax-linebreak-evidence-2026-11.md`](./nasm-syntax-linebreak-evidence-2026-11.md) | 换行处理与 NASM 兼容剩余缺口取证 | 续行分两层：预处理层认行尾 `\`、lang 词法层只认 `()`/`[]` 内换行，默认 `asm` 双路径逐字节一致；`--syntax=nasm` 的两条 gap 与有意偏离清单；手册 §3.3 括号跨行例子在默认前端报 `PA002`（未开卡） | 2026-11-29 | 手册或 lang/preproc 分层行为改动后按新 ADR / 任务卡更新；不得把本文当当前行为权威 |
| [`instruction-coverage-probe-2026-11.md`](./instruction-coverage-probe-2026-11.md) | 16/32/64 覆盖与执行能力探针 | 现行三判据全绿（CTest 283/283、矩阵 117/186、语料 71/71、往返 1622 项）；`tatum-dbg` 加单步/寄存器撞 Non-goal + ADR-0052 D4 + P17 边界，无现成 CPU 状态可复用 | 2026-11-29 | ADR-0112 批准或判据扩充后按新卡更新；不得把本文当当前行为权威 |
| [`nasm-insn-coverage-audit-2026-11.md`](./nasm-insn-coverage-audit-2026-11.md) | 指令覆盖审计 | 以 NASM 3.02 手册 Appendix F 为候选全集、固定模板黑盒双汇编，只给「NASM 接受而 tatum 拒绝」的候选清单与三类计数（当前快照：两侧成功 1268 / 候选 10 / 未定 599；10 条候选已由 TC-252 逐条定性为有意偏离或超范围，矩阵以 `gap:` 锁定）；字面差集含别名/手写族假阳性，不作缺口判据（ADR-0115 / TC-163） | 2026-11-30 | NASM 版本或 `TEMPLATE_VERSION` 变动后须重跑 `--check`；候选补码按新 ADR/TC 承接，不得把本文当当前行为权威 |
| [`insn-coverage-census-2026-12.md`](./insn-coverage-census-2026-12.md) | 指令助记符普查 | 以 NASM 3.02 `insns.dat` 的 1996 个助记符为全集，bits 16/32/64 逐字节对拍：615 个 NASM 独有里 **363 个 tatum 编不出**（77 个静默输出 0 字节、286 个 `AS121`）；缺口按 AVX-512/VEX/x87/系统/厂商分类 | 2026-12-02 | NASM 版本、模板或 tatum 指令表变动后重跑 [`insn_census.py`](../../tools/probes/insn_census.py)；结论由 TC-273…TC-279 承接 |
| [`intelxed-crosscheck-2026-12.md`](./intelxed-crosscheck-2026-12.md) | XED 交叉验证参考 | 登记 XED 本地检出（`v2026.11.29` / `65b44ab`）作为「旁证」来源：APX 字段重解释核对表 7 项，发现 map4 未禁掩码（真缺陷，`push2 {k5}` 被 NASM 拒/本项目接受）与 `evexb` 实为 ND 的命名偏差 | 2026-12-02 | XED 换大版本或本项目补 NDS/SCC/NF 形式后按检索式重核；报告结论不当时以新 ADR/TC 承接 |
| [`insn-form-gap-audit-2026-12.md`](./insn-form-gap-audit-2026-12.md) | 形式级审计收口 | 4063 个签名 / 11374 变体逐字节审计；初测 337 条候选经 TC-284…TC-291 全部定性，终测 same 10784 / reject 86 / diff 20 / nasm_fail 156，86 条全为 NASM 宽松、无真实缺口（TC-283/291，ADR-0204/0206） | 2026-12-03 | 指令表或 NASM 版本变动后重跑 `insn_form_census.py --check`；补这 86 条须先立 ADR 改判 §4.2；本文 status: Accepted，是当前结论的承接处 |
| [`preproc-read-buffer-2026-11.md`](./preproc-read-buffer-2026-11.md) | 读入策略基准 | `--read-buffer` 流模式与 `fgets` 按行路径在真实语料上差 −1.2%…+1.1%（噪声内），`N=0` 保持默认；收益是能力而非速度，双模式恒等由 `TestReadBuffer` 守住（TC-132 / ADR-0096） | 2026-11-25 | 换机器或语料后重跑 `tools/bench/preproc_read.py`；计时绝对值不是契约，双模式恒等才是 |
| [`x86-shift-count-one-encoding.md`](./x86-shift-count-one-encoding.md) | 编码兼容性说明 | 移位/循环移位「计数为 1」的编码说明与 `D0`/`D1` 建议；落地结论见 ADR-0010、ADR-0012（原在 `compatibility/`，ADR-0232 D1 迁入） | 2026-11-18 | 指令表或编码选择策略变动后重核；落地结论以 ADR 为准，本文只留说明 |
| [`bochs-qemu-architecture-comparison-2027-01.md`](./bochs-qemu-architecture-comparison-2027-01.md) | Bochs/QEMU 架构对比 | Bochs 3.1 与 QEMU 11.1.5 均无 x86 文本汇编器；Bochs 用 X-Macro 统一解码与 Intel/GAS 反汇编，QEMU 把 SDM 风格 `decode-new` 与 Capstone 反汇编彻底解耦，而 Tatum 保持零依赖、用单一 `insns.dat` 双向驱动汇编与反汇编 | 2027-01-02 | Bochs/QEMU 升大版本或 Tatum 指令表架构大改后重核 |

## 2. 归档规则

1. **新报告先登记**：一律落到本目录并在本文件 §1 表格增加一行，`source_of_truth: false`；结论需要落地时按 ADR-0008 开卡。上级地图 `../index.md` §1.5 用 `comparison/*.md` 通配登记本目录，不逐份抄表，因此**不必**再改 `index.md`；无需修改上级地图也意味着本文件的清单必须覆盖本目录每一份报告。
2. **不留半权威副本**：临时目录里的分析稿在结论形成后**要么转正到本目录、要么删除**。两份不同步比没有更糟。
3. **数字口径分开**：报告里的数字是单次实测，与 `development-status.md` 的回归数字不是同一套口径，不得互相覆盖。
4. **取证脚本转正**：能重跑的探针放 [`../../tools/probes/`](../../tools/probes/)，只写 `temp/probes/`，不进 CTest；要长期生效的判定必须落进 `tests/`。
5. **勘误不改结论**：发现报告写错时改该报告并升 `version`，同时在 `../../../tracking/development-log.md` 记一笔；不要把报告改写成「现在仍然成立」的样子。

## 3. 2026-11 批次的取证环境

| 对象 | 版本 / 位置 |
| --- | --- |
| NASM 二进制 | 3.02，`~/AppData/Local/Programs/NASM/` |
| NASM 源码 | `nasm-3.02-50-gfbdc88565`，`~/github/netwide-assembler/nasm` |
| MASM | `ml64.exe 14.52.37029.0`（VS 2026 Enterprise 18.12.12412.261，工具链目录 `14.52.37025`；无公开源码）——**已登记为 S-11**（[`reference/sources.md`](../reference/sources.md) §2），定位结构旁证、不进三判据 |
| 反汇编裁定 | `iced-x86`（Python 3.15） |
| Intel XED | `v2026.11.29` / `65b44ab`，本地检出 `~/github/intelxed/xed`（只读旁证，Apache-2.0） |
| Tatum | 2026-11-18…20 各报告落盘时的 `master` HEAD，见 `../../../tracking/development-log.md` |

## 4. 结论的去向

| 报告结论 | 承接处 |
| --- | --- |
| 「三家都不是评分模型，消除歧义有三条路线」 | ADR-0054 §2 D2/D3、`design-insn-tables.md` §3 |
| 「NASM 的强项是尺寸求交 + 唯一性判定」 | ADR-0054 §2 D4（明确不采纳的理由：本仓没有「本形式允许哪些尺寸」的声明） |
| 「等价 = 同一 iced 码」 | ADR-0054 §9 的 0.3 修订 |
| libjpeg-turbo 71/71 | `development-status.md` 的语料验收条目 |
| BIOS 8KB 语义等价 + 三条缺陷 | `tracking/bug-log.md`（BUG-016 / BUG-017 / BUG-018） |
| MASM 的诊断分级 | ADR-0054 落地步骤 S2 |
