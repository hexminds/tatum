---
title: 系统/虚拟化/厂商扩展的支持范围
adr_id: ADR-0202
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0202 系统/虚拟化/厂商扩展的支持范围

- **状态**：Accepted（2026-12-03 用户选择「按卡内建议开工」）
- **日期**：2026-12-03
- **影响范围**：`tools/insns.dat`、`tools/cpus.dat`、
  `tools/xref_access.dat`、测试、
  `docs/charter.md` §3、`docs/syntax-v0.1.md` §9
- **相关**：ADR-0074 §4.2（NASM 方言未支持项）、
  ADR-0126（地址尺寸前缀）、ADR-0201（上一批普查收口）

## 1. 背景

2026-12 普查中系统/虚拟化/SGX/SEV、RTM、MPX、Cyrix、
PadLock、AMD LWP 等族共约 64 条仍为 `reject`。
TC-273 已把静默 0 字节统一为 `AS121`，但没有回答「哪些要有意支持、
哪些是有意不支持」。本 ADR 给出逐族结论，避免零散补码与「待定」遗留。

## 2. 决策

### D1 支持：21 个助记符 / 22 行

全部复用既有 `FIXED` 规格；`invpcid` 复用既有 `SSE` 规格。

| 族 | 助记符 | 编码 | 能力键 |
| --- | --- | --- | --- |
| Intel 系统 | `serialize` | `FIXED.0F01E8` | `serialize` |
| Intel 系统 | `invpcid r32,m128` / `r64,m128` | `SSE.66.0F38:82/r` ×2 | `invpcid` |
| Intel 系统 | `wbnoinvd` | `FIXED.F30F09` | `wbnoinvd` |
| AMD SVM | `vmrun` / `vmmcall` / `vmload` / `vmsave` | `0F01D8/D9/DA/DB` | `svm` |
| AMD SVM | `stgi` / `clgi` / `skinit` / `invlpga` | `0F01DC/DD/DE/DF`；`skinit` 用 `m64` | `svm` |
| AMD SVM | `vmgexit` | `F2 0F01C1`（NASM 首个形式） | `svm` |
| Intel SGX | `encls` / `enclu` / `enclv` | `0F01CF/D7/C0` | `sgx` |
| AMD SEV | `rmpadjust` / `pvalidate` | `F3 0F01FE` / `F2 0F01FF` | `sev`（父 `svm`） |
| AMD 其它 | `clzero` / `rdpru` / `mwaitx` / `monitorx` | `0F01FC/FD/FB/FA` | `clzero` / `rdpru` / `monitorx` |

取向：

- `0F 01` 组不新增编码种类；
  `skinit`/`invlpga` 用 `FIXED.m64` 限定长模式。
- `vmgexit` 的 `F3 0F01C1` 变体不单独建行：
  同一助记符两个等长编码会让首匹配语义依赖书写顺序；
  只收 NASM 的首个形式，另一种写法报 `AS121`。
- `invpcid` 的 `r32`/`r64` 两行靠操作数宽度自然门控；
  不新增 `SSE` 的模式标志。
  `r32` 在 64 位下仍可编码（NASM 标 `NOLONG`，这是有意放宽，见 D3）。
- 能力键按 CPUID 位独立：`svm` 不复用 `vmx`；`sev` 的父级是 `svm`。

### D2 非目标

维持 `AS121`，不写数据行；在 charter §3 登记：

| 族 | 助记符（代表） | 理由 |
| --- | --- | --- |
| MPX | `bndcl/bndcn/bndcu/bndldx/bndmk/bndmov/bndstx` | Intel 已弃用 |
| RTM/HLE | `xbegin/xend/xabort/xtest` | 用户确认非目标；无事务内存需求 |
| Cyrix EMMI/SMM | `paddsiw/paveb/pmachriw/pmulhr*`、`rdshr/wrshr`、`rsdc/svdc` | 历史 CPU，无实机可验 |
| VIA PadLock | `montmul/xsha1/xsha256/xstore/xcrypt*` | 厂商扩展，无实机可验 |
| 287 / LOADALL | `loadall/loadall286` | 未公开/历史 |
| AMD LWP | `lwpins/lwpval` | 用户确认非目标 |
| Intel 新/专用 | FRED `erets/eretu`、UINTR `clui/stui/testui/uiret`、MSRLIST、`wrmsrns`、TSXLDTRK、`hreset`、`pconfig`、`pbndkb`、`getsec`、`rsm`、`pcommit` | 无编译器需求；另开卡 |
| Key Locker 宽形式 | `aesdecwide128/256kl`、`aesencwide128/256kl` | ~~窄形式已有；宽形式依赖新宽度类型词~~ **由 ADR-0207 勘误：TC-216 / ADR-0158 已实现** |
| 未公开 | `udb/udw` | 语义未公开 |

### D3 兼容性与已知放宽

- `invpcid eax,[rbx]` 在 64 位下 tatum 接受而 NASM 拒绝（`NOLONG`）。
  SDM 的寄存器形式由 REX.W 选择，接受 `r32` 不会产生歧义；
  登记为有意放宽，不因此给 `SSE` 增加模式标志。
- 新增 9 个能力键只追加在 `[isa]` 末尾，不改既有键位序；
  不挂任何型号预设，`cpu <key>` 显式启用。
- `--show-config` 不含 ISA 键，Golden 预计不变。

### D4 验证

- 支持族在 `bits 64` 下逐字节等于 NASM（`nasm_syntax_matrix.py`
  的 `tc277-*`）。
- 非目标族用 `gap:` 标签锁住代表写法：MPX、RTM、
  Cyrix、PadLock、LOADALL、LWP、Intel 新扩展。
- `unit_tests.py` 字节金标准与门控负例；完整 Debug/Release CTest。

## 3. 备选方案

| 方案 | 否决理由 |
| --- | --- |
| 全部实现 | MPX/Cyrix/PadLock/287 无现代硬件可验，维护成本高于收益 |
| 保持静默 0 字节 | 源文件「成功」但丢指令，最危险（TC-273 已修） |
| 只报错不做范围决策 | 用户无法区分「有意不支持」与「漏实现」 |
| `svm` 合并进 `vmx` | 不同 CPUID 位，合并会让门控失真 |
| 给 `SSE` 增加 `N64`/`B64` | 为两条 `invpcid` 引入生成器语义，代价大于收益 |

## 4. 后果

**正面**：21 个系统/虚拟化助记符可用；
非目标族有明确诊断与文档；能力键与 CPUID 对应关系保持清晰。

**负面**：`vmgexit` 只支持一个编码变体；`invpcid r32` 在 64 位是放宽；
非目标族以后若要支持需重新开卡并改 `gap:` 标签。

**复审触发**：① 出现 FRED/UINTR 等新系统的实际编译需求；
② ~~Key Locker 宽形式需要宽度类型词~~（由 ADR-0207 勘误：
TC-216 / ADR-0158 已实现）；③ `vmgexit` 需要第二个编码。

## 5. 验收

支持族逐字节等于 NASM；非目标族全部 `AS121` 且有 `gap:` 用例；
9 个能力键可在 `cpu` 行启停；
完整 Debug/Release CTest 与文档门禁通过。
