---
card_id: TC-277
title: 系统/虚拟化/厂商扩展：先定支持范围再补码
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-02
confirmed: 2026-12-03
related_adr: ADR-0202（支持范围与非目标）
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

- 先决 ADR-0202：支持范围表，结论如下（2026-12-03 用户选择
  「按卡内建议开工」）。
- **支持 21 个助记符 / 22 行**，全部走既有 `FIXED` 规格（`invpcid`
  走既有 `SSE` 规格）：
  - Intel 系统：`serialize`（`0F 01 E8`）、`invpcid r32,m128` 与
    `invpcid r64,m128`（`66 0F38 82 /r`）、`wbnoinvd`（`F3 0F 09`）。
  - AMD SVM：`vmrun` `0F01D8`、`vmmcall` `0F01D9`、`vmload` `0F01DA`、
    `vmsave` `0F01DB`、`stgi` `0F01DC`、`clgi` `0F01DD`、
    `skinit` `0F01DE`（`m64`）、`invlpga` `0F01DF`、
    `vmgexit` `F2 0F01C1`。
  - Intel SGX：`encls` `0F01CF`、`enclu` `0F01D7`、`enclv` `0F01C0`。
  - AMD SEV：`rmpadjust` `F3 0F01FE`、`pvalidate` `F2 0F01FF`。
  - AMD 其它：`clzero` `0F01FC`、`rdpru` `0F01FD`、`mwaitx` `0F01FB`、
    `monitorx` `0F01FA`。
- **非目标**（维持 `AS121`，不写数据行）：
  - MPX（`bndcl/bndcn/bndcu/bndldx/bndmk/bndmov/bndstx`，7）。
  - RTM/HLE（`xbegin/xend/xabort/xtest`，4）。
  - Cyrix EMMI/SMM 与 VIA PadLock（`paddsiw` 一族、`rdshr/wrshr`、
    `rsdc/svdc`、`montmul`、`xsha*`、`xstore`、`xcrypt*`，共 26）。
  - 287/LOADALL（`loadall/loadall286`，2）。
  - AMD LWP（`lwpins/lwpval`，2）。
  - Intel 新/专用系统扩展：FRED（`erets/eretu`）、UINTR
    （`clui/stui/testui/uiret`）、MSRLIST（`rdmsrlist/wrmsrlist`）、
    `wrmsrns`、TSXLDTRK（`xresldtrk/xsusldtrk`）、`hreset`、
    `pconfig`、`pbndkb`、`getsec`、`rsm`、已移除的 `pcommit`、
    Key Locker 宽形式（`aesdecwide*/aesencwide*`）、未公开
    `udb/udw`。
- `tools/cpus.dat`：新增 9 个键 `invpcid`、`serialize`、`wbnoinvd`、
  `svm`、`sgx`、`sev`（父 `svm`）、`clzero`、`monitorx`、`rdpru`，
  106→115；只追加在 `[isa]` 末尾，不挂现有型号。
- `docs/01-charter.md` §3：把上述非目标族写进「不做什么」。
- `docs/syntax-v0.1.md` §9：补 9 个能力键。
- `docs/comparison/insn-coverage-census-2026-12.md` §11：登记承接结论。
- `tests/unit_tests.py`、`tests/compare_nasm/nasm_syntax_matrix.py`。
- 生成物（只重新生成）。

### 2. 取向

- `0F 01` 组全部用 `FIXED`，不新增编码种类；`skinit` 用 `FIXED.m64`
  限定长模式（`invlpga` 的 NASM 无操作数形式在 32 位也可编，故不加
  `m64`）。`vmgexit` 只收 NASM 的首个形式
  `F2 0F01C1`，`F3` 变体登记为未支持写法。
- `invpcid` 用既有 `SSE.66.0F38:82/r` 两行（`r32`/`r64`），不新增
  模式标志；`r64` 在 32 位由寄存器宽度自然拒绝。
- 非目标族不写任何数据行，依赖 `nasm_unimplemented.dat` 生成物与
  未知助记符路径报 `AS121`；用 `gap:` 标签锁住代表性写法，防止
  以后误实现而不改标签。
- 能力键按 CPUID 位独立建键（`svm` 不用 `vmx` 代替；`sev` 父级
  `svm`），与既有键语义保持一致。

### 3. 兼容性与影响面

- 只新增助记符/形式；不改既有 `FIXED`/`SSE` 行、字节或首匹配顺序。
- 新增 9 个能力键会扩展 `cpu` 的公开键面；`--show-config` 不输出
  ISA 键，预计 Golden 不变，仍跑门禁确认。
- `encls/enclu/enclv` 等此前因「无操作数当标签」静默输出 0 字节，
  TC-273 已改为 `AS121`；本卡把支持族转为真编码，非目标族保持报错。
- 非目标写入 charter §3 属 L3 决策，ADR-0202 与用户确认构成授权。

### 4. 被否决的方案

- **全部实现**：MPX 已被 Intel 弃用，Cyrix/PadLock/287 无现代硬件
  可验，维护成本高于收益。
- **保持静默 0 字节**：源文件「成功」但丢指令，最危险（TC-273 已修）。
- **只报错不做范围决策**：用户无法区分「有意不支持」与「漏实现」。
- **把 `svm` 合并进 `vmx`**：两者是不同 CPUID 位，合并会让门控失真。
- **`invpcid` 新增 SSE 模式标志**：为两条行引入生成器语义，代价大于
  收益；用寄存器宽度自然门控即可。

### 5. 验证方式

- 支持族：`nasm_syntax_matrix.py --filter tc277` 每条逐字节 `same`；
  `unit_tests.py` 字节金标准；门控正反例（`cpu serialize` 等）。
- 非目标族：5 个代表性 `gap:` 用例（MPX、RTM、Cyrix、PadLock、
  LWP、287、Intel 新扩展）。
- `check_insn_tables.py`、重新生成、`gen_nasm_unimplemented.py --check`。
- `--show-config` Golden；完整 Debug/Release CTest 与文档门禁。

## 允许改动的文件

- `tools/insns.dat`、`tools/cpus.dat`、`tools/xref_access.dat`
- `tests/unit_tests.py`、`tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/adr/0202-*.md`、`docs/adr/README.md`
- `docs/01-charter.md` §3、`docs/syntax-v0.1.md` §9
- `docs/comparison/insn-coverage-census-2026-12.md` §11
- `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`
- 生成物：`src/lang_insn_tables.h`、`src/lang_cpu_tables.h`、
  `tools/nasm_unimplemented.dat`、`src/lang_asm_reserved.h`（只重新生成）

## 明确禁止

- 未定范围就批量补行或批量报错。
- 把非目标实现成静默标签。
- 借机改其它诊断/退出码契约。
- 手改生成物。

## 验收

- ADR 的支持范围表逐族有结论，无「待定」遗留。
- 支持族逐字节对拍；非目标族有负向用例与文档。
- 完整 Debug/Release ctest 通过。

## 实际改动 / 偏离项

### 实际改动

| 文件 | 改动 |
| --- | --- |
| `tools/insns.dat` | 22 行 / 21 助记符：Intel 3 名、AMD SVM 9 名、SGX 3 名、SEV 2 名、AMD 其它 4 名；`invpcid` 两条 `SSE` 行 |
| `tools/cpus.dat` | `invpcid`、`serialize`、`wbnoinvd`、`svm`、`sgx`、`sev`、`clzero`、`monitorx`、`rdpru`（106→115） |
| `tools/xref_access.dat` | `invpcid - r` |
| `tests/unit_tests.py` | `test_system_virtualization`、`test_system_vendor_non_goals` |
| `tests/compare_nasm/nasm_syntax_matrix.py` | 31 条 `tc277-*` |
| `docs/01-charter.md` §3 | 非目标族清单（0.8） |
| `docs/syntax-v0.1.md` §9 | 9 个能力键（1.86） |
| `docs/design-insn-tables.md` | 实现记录（0.125） |
| `docs/adr/0202-*.md`、`docs/adr/README.md` | 新 ADR / 索引 1.132 |
| `docs/comparison/insn-coverage-census-2026-12.md` | §4.2 / §11（0.5） |
| `docs/development-status.md` / `docs/development-log.md` | 2.178 / 0.360 |
| 生成物 | 1859 助记符 / 4129 形式；115 键；保留表 470 |

### 偏离项

1. 支持列表在卡内的四个 SVM 助记符之外，按「vmrun 族」纳入
   `stgi/clgi/skinit/invlpga/vmgexit`，仍归 `svm` 键。
2. `keywords.md` §7 与 `--show-config` Golden 未改：能力键的权威说明
   在 `syntax-v0.1.md` §9，而 `--show-config` 不输出 ISA 键。
3. `invpcid eax,[rbx]` 在 64 位下 tatum 接受、NASM 拒绝（`NOLONG`），
   属有意放宽，已在 ADR-0202 D3 登记。
4. `vmgexit` 只支持 `F2 0F01C1`；`F3` 变体报 `AS121`。
5. 未提交：本轮无 Git 授权。

### 验证记录

- `gen_insn_tables.py` / `gen_cpu_tables.py` / `gen_nasm_unimplemented.py`
  与 `check_insn_tables.py` 通过。
- `nasm_syntax_matrix.py --filter tc277`：31 条，22 `same`、1 条
  `diff`（NASM 不识别 RDPRU）、8 条 `gap`，不符 0。
- `unit_tests.py` 445 条通过；支持族字节与门控、非目标族 `AS121`
  全部通过。
- 普查 `--only-missing`：473 条中 383 same / 83 reject / 1 diff /
  6 no_accept；支持族 21 条全部 `same`。
- Release / Debug 全量 CTest 各 287/287；文档门禁全过。
