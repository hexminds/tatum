---
id: TC-162
title: tatum-dbg 条件断点与内存观察点
status: Completed
level: L2
phase: P18
owner: funnyddq
created: 2026-11-29
adr: ADR-0114
---

# TC-162 tatum-dbg 条件断点与内存观察点

## 目标

按 ADR-0114 给 `tatum-dbg` 增加条件断点 `C` 与写观察点 `M`，只改
`src/dbg.c`，复用现有 `exec_*` 访问函数，不触碰执行引擎与白名单。

## 范围

- `C <addr> <expr>`：单比较条件断点，与 `P` 并存、都参与每次 `G`。
- `M [addr | -addr | *]`：只写内存观察点，上限 8，借指令边界快照检测。
- `G` 循环内合并三类停止条件：地址断点、条件断点、观察点。
- 帮助表、参考手册、执行引擎设计文档同步；诊断复用 `DB004`。

## 不在范围

- 读观察点、复合表达式、多字节观察点、命中计数、符号级调试。
- `src/exec.{h,c}` 与 `DBG_MAX_GO_STEPS` 的修改。
- 执行内存快照落盘（ADR-0113 §5 另一触发项）。

## 测试计划（红阶段先写）

1. `conditional_breakpoint_stops_only_when_true`：同一地址经过两次，
   条件 `ax=0x1234` 只在第二次为真，断言只停一次且输出含条件原文。
2. `conditional_breakpoint_flag_condition`：`zf=1` 条件在 `cmp` 后置位时停。
3. `conditional_breakpoint_rejects_bad_expr`：未知寄存器、非法运算符、
   非法地址均报 `DB004`，CPU 状态不变。
4. `watchpoint_stops_on_write`：`mov [0x200], ax` 写后停，输出
   `watchpoint at 0200`。
5. `watchpoint_ignores_reads_only`：`mov ax, [0x200]` 不触发观察点。
6. `watchpoint_net_change_limitation`：写回原值不停（登记固有限制）。
7. `watchpoint_list_add_remove_clear`：与 `P` 同构的四种操作。
8. `c_and_m_survive_reassemble`：`A` 重装配后 `C`/`M` 仍参与 `G`。

## 验证清单

- [ ] 红阶段 8 条新黑盒用例全红。
- [ ] 绿阶段 `unit_tests_dbg.py` 全绿、Debug/Release CTest 各 284/284。
- [ ] 构建零 warning，诊断码调用点随生成器更新，四道门禁全绿。
- [ ] 手册与 design-execution-engine.md 写明「只写观察点」的净变化限制。

## 实际改动 / 偏离项

- `src/dbg.c` 是唯一源码改动：`Dbg` 增 `cbp`/`ncbp`/`wp`/`nwp`；
  新增单比较解析/求值器、`cmd_cond_bp()`、`cmd_watch()`；`cmd_go()`
  合并三类停止条件；帮助表与分派各加 `C`/`M` 两行。
- `src/exec.{h,c}` 零改动，ADR-0112 白名单与零副作用纪律原样保持；
  未新增诊断码，复用 `DB004`（调用点 839→848）。
- 红阶段 8 条黑盒用例全红（其中一条假通过，补 `DB008` 断言纠正）；
  绿阶段 `unit_tests_dbg.py` 62→70、`test_exec` 164 checks 不变、
  双配置 CTest 各 284/284、构建零 warning。
- 偏离测试计划：观察点用例的汇编序列从 moffs 形式（`A3`/`A1`，执行器
  白名单不支持）改为 ModRM 形式（`C6`/`8A`）；「写回原值」用例的 `E`
  预设移到 `A` 装配之后（重装配会清零 `mem`）。均属用例写法修正，
  未改 ADR 决策。
- 真终端回执与读观察点仍为遗留，见 status 未完成事项与 ADR-0114 §4。
