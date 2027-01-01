---
title: 风险登记册
doc_id: PLAN-RISKS
version: 0.17
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
source_of_truth: true
---

# 风险登记册

> 本文件是风险登记与复审规则的唯一出处。路线图与任务组安排见 [`roadmap.md`](./roadmap.md)。
>
> 登记规则：编号 `RISK-NN` 一经分配永不复用；**关闭的风险不删行**，改「状态」为「已关闭」并写关闭依据。风险不复述缺陷——已发生的缺陷进[`tracking/bug-log.md`](../../tracking/bug-log.md)，这里只记尚未发生但可能发生的。

## 1. 风险清单

| 编号 | 风险 | 触发条件 | 影响 | 缓解 | 状态 |
| --- | --- | --- | --- | --- | --- |
| RISK-01 | **首匹配行序**导致的静默编码错误 | 同签名 VEX/EVEX 并存、值域窄者排在宽者之后 | 生成合法但错误的字节，测试全绿也发现不了 | 行序规则写入 [`design-insn-tables.md`](../design-insn-tables.md) §3；每批核对覆盖「无装饰符→VEX」「有装饰符→EVEX」两条路径（ADR-0002）；2026-11-15 B3 关掉「EVEX 行按 `avx512f` 登记、xmm/ymm 未按 `avx512vl` 门控」这一入口（新增 15 个 VL 用例） | 活跃 |
| RISK-02 | **disp8×N 元组错误** | 新增元组或改元组归属；边界位移 ±127/N | EVEX 编码最高发错误区，偏移量错一位即静默错 | 交叉核对必须含 xmm/ymm/zmm 三宽度与 N 的倍数/非倍数边界 | 活跃 |
| RISK-03 | **扩展要求组合**无法表达 | 实现 VAES（需 `avx ∧ aes`） | `feat` 是单键，会要么放过不该放的、要么拒绝该放的 | D3 先评估组合键方案；属语言可见行为（`cpu` 门控）变化，须先定语义 | 活跃 |
| RISK-04 | **C3 VSIB 改造** 位布局出错 | 实现 gather/scatter | 索引 bit4 走 `V'`、disp8 按**数据元素**宽度压缩，猜错即全族错误 | 2026-11-15 设计说明已写（[`design-insn-tables.md`](../design-insn-tables.md) §4.1），位布局经 NASM 3.02 实测反推（索引 6/14/22/30 四组对照）而非推断；顺带查出 `emit_evex_modrm` 把索引 bit4 写进 P1 bit2 的潜伏缺陷 | 已缓解（实现期仍须逐条对拍） |
| RISK-05 | 文档与实现**漂移** | 改行为未同步 §9.5/§9.6；改元数据未升版 | 门禁只校结构，语义漂移不报错 | `check_docs` + `doc_version` + DoD 清单；§9.5 须与 `insns.dat` 同步 | 活跃 |
| RISK-06 | **范围蔓延** | 「顺手」做链接器/反汇编/16 位 | 阶段目标失焦，验证面爆炸 | [`charter.md`](../charter.md) §3 的 Non-goals；新需求先进 [`roadmap.md`](roadmap.md) §11，确认后排期 | 活跃 |
| RISK-07 | **本机构建环境**失真 | 代理变量大小写重复、`PYTHONPATH` shim、构建树指向旧路径 | 构建立即失败，或测试假失败/假通过 | [`operations.md`](../operations.md) §3 的三条 `unset` 与重建流程；`build/` 已按新路径重建 | 已缓解（环境仍在，处理方式已固化） |
| RISK-08 | **无内存安全验证** | 处理畸形/恶意 `.asm` 输入 | 越界读写可能在发布后才暴露 | 2026-11-21 起有 ASan 构建（`-DTATUM_SANITIZE=address`）与 CTest 变异 fuzz `fuzz_smoke`（ADR-0055 / TC-072）；UBSan 与 libFuzzer 因本机无 clang 仍未纳入，[`security-privacy.md`](../security-privacy.md) §2 的 T-01 只算部分补齐 | 已缓解（[`security-privacy.md`](../security-privacy.md) §2 T-01，残余缺口同处登记） |
| RISK-09 | **单点备份** | 本地磁盘损坏 | 全部历史丢失 | 定期授权推送远端；2026-11-16 清掉积压（84 个提交推至 `a5cb15e`）后改为每批收口即推送，B5 收尾批（含本行）已在推送范围内 | 活跃（机制未变：仍依赖人工触发） |
| RISK-10 | **混合形式助记符的 cpu 门控覆盖不足** | 新增「VEX 与 EVEX 并存、两者扩展要求不同」的助记符族，只在 `skylake-avx512` 这类超集 cpu 上验证 | 能力门控缺陷完全逃过测试（超集同时含两侧扩展），到用户端才暴露为「该编的编不出」 | 新族至少在「只有 VEX 侧扩展」「只有 EVEX 侧扩展」「两者都有」三种 cpu 下各测一次；`BUG-009` 即由该盲区逃出（`avx512f` 的闭包父级是 `avx2`、不含 `fma`） | 活跃 |

## 2. 技术要求（对缓解措施的展开）

1. **行序核对**：每批新指令至少构造一对「无装饰符 / 有装饰符」输入，确认前者命中 VEX、后者命中 EVEX，且字节与 NASM 一致。
2. **元组边界**：对每个新元组取 disp = 0、±127/N、±127/N±1 三组值。
3. **组合键语义**：若引入 `avx+aes`，先明确 `cpu` 指令的传递性（启用 `skylake` 是否同时满足），再改生成器与 `lang_cpu_tables` 结构。
4. **VSIB 位布局**：以 SDM 的 EVEX 表为准逐位对照，禁止按「看起来像」推断。
5. **文档同步**：行为变化必须同时改 §9.5 清单、§9.6 缺口表与实施记录；三者任一缺失即视为未完成。
6. **门控三 cpu**：混合 VEX/EVEX 族必须测「只 VEX 侧扩展」「只 EVEX 侧扩展」「两侧都有」三种 cpu，且注意同一助记符在不同 cpu 下可能选中不同形式（期望字节因此不唯一）。

## 3. 复审规则

- **每批开始时**：读一遍本表，确认本批触及哪些风险项，写进任务卡或交接记录。
- **每阶段结束时**：逐条判定状态（活跃 / 已缓解 / 已关闭），关闭须写依据。
- **新增风险**：编号取当前最大值 +1，进表即生效；删除需求式风险不删行。
- **与缺陷的分工**：风险「已发生」即转 [`tracking/bug-log.md`](../../tracking/bug-log.md)，本表状态改「已关闭」并指向 `BUG-NNN`。

## 4. 已关闭

暂无（RISK-07 为「已缓解」：成因仍在，但处理方式已固化进 [`../operations.md`](../operations.md) §3，且 `BUG-001`～`BUG-003` 已收口；RISK-08 为「已缓解」：ASan + 变异 fuzz 已落地（ADR-0055），但 UBSan 与 libFuzzer 仍缺，残余缺口在 [`../security-privacy.md`](../security-privacy.md) §2 T-01 登记）。
