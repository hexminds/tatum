---
card_id: TC-127
title: NASM -O 优化级别开关
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-24
related_adr: [ADR-0091, ADR-0074, ADR-0054]
related_task: [TC-126]
related_inv: [INV-01]
---

# TC-127 NASM `-O` 优化级别开关

## 目标

新增 CLI `-O<level>`，让从 NASM 迁来的构建脚本（`-O2`/`-Ox`/`-O3`…）不再
报 `CL011`；`level >= 2` 接受且不改变产物（tatum 只有一档择优，与
NASM `-O2`/`-Ox` 逐字节等价），`level <= 1` 与非数字取值报新码 `CL022`，
不静默产出与 NASM 不同的字节。

## 依据

- 事实取证：ADR-0091 §2（`temp/opt/probe.py`、`probe2.py`、`probe3.py`）。
  NASM 3.02 只有三档行为：`-O0` 不择优、`-O1` 只缩立即数、`-O2`+ 全择优；
  `-O2`…`-O10`/`-Ox` 在 18 条写法上逐字节相同；`-O1` 的 `jz` 前向比 `-O0`
  更长（非单调）。
- 决策与理由：ADR-0091 D1–D6。
- 判据层级（ADR-0054）：编码行为以实测字节为准；CLI 面以 NASM 的接受面
  为准，但**不接受会改变字节的档位**（`diff` 比 `gap` 危险）。

## 变更级别与理由

L2：新增 CLI 可见选项、一条诊断码与新码位；不改编码器、不改产物、不改
公共 API。按黄区完整流程执行（ADR + 卡 Confirmed 后动代码）。

## 设计方案（编码前必填）

1. **改动点与文件**：`src/cli.c` 选项表加短选项 `O`（需要参数）与分发分支、
   `src/cli.h` 若需暴露级别则加字段（默认 2）、`src/diag_codes.def` 加
   `CL022`；`tests/unit_tests.py` 加 CLI 用例。
2. **解析**：取 `optarg`，允许前导 `+`、前导零，十进制；溢出饱和为大值；
   负数/非数字/空值 → `CL022`。重复出现最后生效（用「遍历即赋值」的既有
   形态自然满足）。
3. **语义**：`level >= 2` 接受且**不写进产物路径**（不设标志、不传下游），
   等价于不带 `-O`；`level <= 1` → `CL022`（文案说明本实现口径是
   `-O2`/`-Ox`）。
4. **兼容性与影响面**：不带 `-O` 的行为零变化；`--show-config` 不新增字段；
   `-E`/`-M`/`--disasm` 等其它入口对 `-O` 同样按上述规则接受/拒绝。
5. **被否决的方案与理由**：静默接受 `-O0`（A，静默错字节）、实现三档
   （B，复刻 NASM 趟数副作用）、只认 `-Ox`/`-O2`（C，`-O3`…`-O10` 与之
   逐字节相同）、把 `-O` 做成 tatum 自己的优化旋钮（D，无第二档可调）。
6. **验证方式**：红阶段 CLI 用例在改实现前因 `CL011` 失败；绿阶段
   `-O2`/`-O3`/`-O10`/`-Ox` 的产物与不带 `-O` 逐字节相同，
   `-O0`/`-O1`/`-Oz`/`-O-1` 报 `CL022`。

## 允许改动的文件（白名单）

- `src/cli.c` / `src/cli.h` / `src/diag_codes.def`（生成物由脚本重生成）
- `tests/unit_tests.py`
- `docs/adr/0091-nasm-opt-level.md` / `docs/adr/README.md` /
  `docs/adr/0074-nasm-syntax-mode.md` / `docs/syntax-v0.1.md` /
  `docs/plan/roadmap.md` / `docs/development-status.md` /
  `docs/development-log.md` / `.ai/sessions/`
- `.ai/task-cards/TC-127-nasm-opt-level.md`

## 明确禁止

- 不改编码器的形式选择与分支松弛（不实现 `-O0`/`-O1` 的字节）。
- 不让 `-O<n>` 影响任何产物、清单或 `--show-config` 输出。
- 不实现 `--optimize` 长选项、`--info`、趟数报告。
- 不手改 `src/diag_codes_table.h` / `docs/diagnostics.md` 生成物。

## 测试计划（先于实现填写）

- 红阶段：`-O2`/`-Ox` 接受、`-O0`/`-O1` 报 `CL022`、`-Oz` 报 `CL022`、
  重复参数最后生效，四条用例在现实现上全部因 `CL011` 失败。
- 绿阶段：`-O2`/`-O3`/`-O10`/`-Ox` 与不带 `-O` 的产物逐字节相同（同一
  源码两次汇编比对）；`-O00`/`-O01` 分别按 0/1 拒收。
- 失败路径：`-O` 后接非数字（`-O foo`）报 `CL022`，退出码 2。

## 验收

- [x] 红阶段：CLI 用例在改实现前失败（旧选项表无 `O` ⇒ `CL011`；本轮
      无可回放的旧二进制，按静态推断确认，未实时复跑）
- [x] 绿阶段：接受面与拒绝面全部符合 ADR-0091 D2/D3
- [x] 完整验证：Debug/Release CTest、`unit_tests.py`、三判据与七道门禁全绿
- [x] 受控文档已升版（ADR-0091、ADR 索引、0074/语法/路线图/状态/日志）
- [ ] 提交信息含 type 前缀与编号锚点（待用户授权）

## 需要同步的文档

- [x] `docs/adr/0074-nasm-syntax-mode.md` §4.2 移除 `-O` 缺口、登记
      `-O0`/`-O1` 拒收为 gap
- [x] `docs/syntax-v0.1.md` §9.5 CLI 一节增加 `-O` 及其「不改变产物」说明
- [x] `docs/plan/roadmap.md` §12 P16 缺口表
- [x] `docs/development-status.md` / `docs/development-log.md`

## 实际改动 / 偏离项（完成后填写）

**实际改动**

- `src/cli.c`：选项表新增 `{NULL, 'O', true}`（**纯短选项**，无长选项
  别名）；新增 `parse_opt_level()`（十进制、前导 `+`、前导零，溢出饱和到
  99，仅小写 `x` 为最高档）；选项扫描后统一校验 `level < 2` 与非数字，
  报 `CL022`、退出码 2；`usage()` 增加 `-O <n>` 一行。`-O` 不进入产物
  路径，`--show-config` 无新字段。
- `src/diag_codes.def`：新增 `CL022`（tool error）。生成物
  `src/diag_codes_table.h` 与 `docs/diagnostics.md` 由脚本重生成。
- `tests/unit_tests.py`：新增 `TestOptimizeFlag` 4 项——`-O2`/`-O3`/
  `-O10`/`-Ox` 接受且产物与不带 `-O` 逐字节相同、`-O00`/`-O01` 按
  0/1 拒收、`-O0`/`-O1`/`-Oz`/`-OX`/`-O-1`/`-O` 缺参数分别报 `CL022`
  且退出 2、重复参数最后生效。
- 文档：ADR-0091（新建，Accepted）、ADR 索引、ADR-0074 §4.2 与 D5、
  `syntax-v0.1.md` §9.5、`roadmap.md` §12、`development-status.md`、
  `development-log.md` 全部同步并升版。

**偏离项**

1. 前一位协作者用 `{"opt-level", 'O', true}` 引入了长选项 `--opt-level`。
   这会让既有 `--o` 的唯一前缀缩写（`--output`）变成 ambiguous，属于
   未登记的公共 CLI 契约变化，也与本卡「只加短选项」不符；已改为
   `{NULL, 'O', true}`，并把「不另立长选项名」写进 ADR-0091 D5。
2. `-OX`（大写）原实现接受；NASM 3.02 实测拒收，已改为拒收并补进负例。
3. `src/cli.h` 未改动：级别不需要跨模块暴露，符合卡内「若需暴露则加字段」
   的条件式表述。
