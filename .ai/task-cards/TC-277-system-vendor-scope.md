---
card_id: TC-277
title: 系统/虚拟化/厂商扩展：先定支持范围再补码
level: L2
status: Draft
owner: funnyddq
created: 2026-12-02
confirmed: -
related_adr: 需先立 ADR（支持范围与非目标）
related_task: 指令覆盖普查 2026-12（TC-273…TC-279）
related_inv: INV-01, INV-03, INV-07
---

# TC-277 系统/虚拟化/厂商扩展：先定支持范围再补码

## 目标

对普查中的 64 条系统/虚拟化/SGX/SEV 指令、RTM、MPX、Cyrix、
PadLock、AMD LWP 做**范围决策**：哪些补编码，哪些登记为非目标并给出
替代诊断。避免「静默 0 字节」或零散补码。

## 依据

- 普查报告 §4：系统/虚拟化 64、RTM 3、MPX 7、Cyrix 19、
  AMD LWP 2，以及 §5 的静默项。
- 现状：`serialize`/`encls`/`vmrun`/`xtest` 等被当标签静默吞掉；
  `bndcl` 等报 `AS121`。
- 政策依据：Intel SDM（非弃用系统指令）、AMD APM、项目非目标
  （[`docs/01-charter.md`](../../docs/01-charter.md) §3）。

## 设计方案

### 1. 改动点与文件

- 先决 ADR：一张**支持范围表**，逐族标记 `支持 / 非目标 / 待定`。
  建议默认：
  - 支持：SDM/APM 现行、非弃用的 `serialize`、`invpcid`、
    `wbnoinvd`、`vmrun/vmload/vmsave/vmmcall`、`encls/enclu/enclv`、
    `rmpadjust`、`pvalidate`、`clzero`、`rdpru`、`mwaitx/monitorx`。
  - 非目标：MPX（Intel 已弃用）、Cyrix EMMI/SMM、VIA PadLock、
    287/LOADALL 等历史指令；给出明确 `AS121` + 文档说明。
  - 待定：RTM/HLE（`xbegin/xend/xabort/xtest`）与 AMD LWP。
- `tools/insns.dat`：按 ADR 结果补「支持」族的数据行。
- `tools/cpus.dat`：补/核对 `rtm`、`mpx`、`sgx`、`sev`、`svm` 等键。
- `tools/gen_insn_tables.py`：若 `0F 01` 组或 MPX 前缀需要新规格，
  先补生成器。
- `docs/comparison/`、`docs/keywords.md`、`docs/01-charter.md` §3：
  非目标与诊断说明同步。
- `tests/compare_nasm/`、`tests/test-cases.cmake`、`docs/test-cases.md`。

### 2. 取向

- 范围先行：没有 ADR 不写行；「非目标」要有负向诊断用例。
- 支持的指令走数据表；`0F 01` 组尽量复用既有系统指令规格。
- MPX 前缀组合（`66/F2/F3` + `0F 1A/1B`）如现有规格表达不了，
  单独评估，不硬塞。
- 非目标不实现为「静默标签」，必须报 `AS121`。

### 3. 兼容性与影响面

- 新增系统指令会扩大 `--show-config` 的 ISA 键面，属公共契约。
- 把某族定为非目标会固定诊断行为；需在 charter/关键词文档写明。
- 不改变既有系统指令的字节与门控；不引入运行时依赖。

### 4. 被否决的方案

- **全部实现**：Cyrix/PadLock/MPX 无现代硬件可验，维护成本高。
- **保持现状（静默吞掉）**：源文件「成功」但丢指令，最危险。
- **只做 TC-273 的报错、不做范围决策**：用户无法知道哪些是
  有意不支持。

### 5. 验证方式

- 「支持」族：`nasm_diff.py` 每族至少一例；`iced_check.py` 能解的
  必须一致；门控正反例。
- 「非目标」族：负向用例断言 `AS121` + 诊断文案；无字节输出。
- `--show-config` Golden；完整 Debug/Release ctest。

## 允许改动的文件

- 先决 ADR 文档（新建）
- `tools/insns.dat`、`tools/cpus.dat`、`tools/gen_insn_tables.py`
- `tests/compare_nasm/` 语料、`tests/test-cases.cmake`、`docs/test-cases.md`
- `docs/keywords.md` §7、`docs/01-charter.md` §3、`--show-config` Golden

## 明确禁止

- 未定范围就批量补行或批量报错。
- 把非目标实现成静默标签。
- 借机改其它诊断/退出码契约。

## 验收

- ADR 的支持范围表逐族有结论，无「待定」遗留。
- 支持族逐字节对拍；非目标族有负向用例与文档。
- 完整 Debug/Release ctest 通过。

## 实际改动 / 偏离项

（实施后填写）
