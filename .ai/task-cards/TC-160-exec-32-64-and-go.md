---
card_id: TC-160
title: 扩展执行引擎到 32/64 位整数并实现 G 连续执行
level: L2
status: Completed
owner: funnyddq
created: 2026-11-29
related_adr: [ADR-0112]
related_task: [P18]
related_inv: [INV-01, INV-05, INV-06, INV-07, INV-08]
---

# TC-160 扩展执行引擎到 32/64 位整数并实现 `G` 连续执行

## 目标

在 TC-159 的 16 位执行器上按 `docs/design-execution-engine.md` §6.2 扩展
32/64 位整数执行（REX/SIB/disp32、符号扩展立即数、按宽度的栈），并在
`tatum-dbg` 增加 `G [addr [bp ...]]` 连续执行与断点，超过步数上限报 DB013。

## 依据

- ADR：ADR-0112（Accepted，§2 第 4 条「32/64 位与向量另开卡」）
- 设计：`docs/design-execution-engine.md` 0.3 §3/§6.2/§7/§8/§9
- 上游：TC-159（16 位子集已绿，103 checks / 284 CTest）
- 权限：用户 2026-11-29 选项卡片选定「启动 TC-160：32/64 位 + G 连续执行」

## 变更级别与理由

L2：在已 Accepted 的 L3 授权范围内扩展模块与交互命令，新增诊断码 DB013；
不改 `tatum` 的 CLI 契约与产物字节，不动架构不变量。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `src/exec.h`：`gpr[16]`（R8–R15）、`EXEC_R8..` 索引、前缀位与有效
     操作数宽度字段；保留 `ExecCpu` 全状态在调用方的设计。
   - `src/exec.c`：16/32/64 三档译码与执行、REX/66 前缀、32 位 SIB 与
     disp32、imm32 符号扩展、按宽度栈与 CALL/RET、`0F 80..8F`。
   - `src/dbg.c`：`cmd_go()` 与 `G` 分派、帮助行；`G` 复用 `T` 的反汇编行与
     摘要行渲染，不另造版式。
   - `src/diag_codes.def`：DB013；生成物由 `gen_diag_codes.py` 重生成。
   - `tests/unit/test_exec.c` 扩展、`tests/unit_tests_dbg.py` 增 `go_*` 用例、
     `tests/test-cases.cmake` 与 `docs/test-cases.md` 同步。
2. **取向**
   - 译码先收集前缀（66/REX）再取 opcode；写状态仍遵守「先 NEED 全部字节
     再写」的纪律，失败时 `ExecCpu` 快照逐字段不变。
   - 16 位路径保持 TC-159 行为逐字节不变（回归全绿）。
   - 访存仍用地址低 16 位（64 KiB 镜像的有意边界，写进手册 §7）。
   - `G` 每步前检查断点集合（最多 8 个），碰到就停下并打印位置；HLT 停机；
     上限 1,000,000 步报 DB013，返回命令态。
3. **兼容性与影响面**
   - `tatum` 批处理零引用，既有 Golden 与 CLI 零变化（INV-07/08）。
   - `tatum-dbg` 既有 `A/D/O/B/W/Q/?/U/R/T` 输出逐字节不变，只新增 `G`
     与帮助行；DB012 的 16 位文案不变。
4. **被否决的方案与理由**
   - 扩大内存到全 32/64 位：离线 flat 镜像只有 64 KiB，扩大会让 `Dbg`
     栈上结构暴涨且与现有 `org` 语义不符，登记为有意边界。
   - 把 32/64 位做成独立第二个执行器：会复制译码器与标志语义，违反单一
     事实源；共用 `exec_step()` 按宽度分派。
   - `G` 用独立断点命令 `K`：多一条命令不如 `G` 的参数列表直观，且与 DOS
     DEBUG 的 `G [addr] [bp...]` 习惯不符。
   - 向量指令：ADR-0112 明确排除，需新 ADR。
5. **验证方式**
   - C 单测：32 位 MOV/ADD/SUB/CMP/INC/DEC/JMP/Jcc/CALL/RET/PUSH/POP；
     64 位 REX.W MOV/ADD、R8–R15、SIB scale/index/base、disp32、
     imm32 符号扩展；每条期望取 SDM Vol.2 指令页与 §2.1.5/2.1.7/
     2.2.1.6，注释写推导式。
   - 失败路径：不支持前缀（67/LOCK/REP）、截断、白名单外、越权寄存器
     访问——CPU 快照逐字段不变。
   - 黑盒：`G` 到 HLT、`G 100 104` 断点、死循环 `G` 报 DB013、
     `G` 后 `R`/`T` 继续可用；既有 50 例全绿。
   - 回归 Debug/Release 全量 CTest、四道门禁零红。

## 允许改动的文件（白名单）

- `src/exec.h`, `src/exec.c`, `src/dbg.c`, `src/diag_codes.def`
- `src/diag_codes_table.h`, `docs/diagnostics.md`（生成物，只由生成器写）
- `tests/unit/test_exec.c`, `tests/unit_tests_dbg.py`, `tests/test-cases.cmake`,
  `docs/test-cases.md`（生成物）
- `docs/design-execution-engine.md`, `docs/reference/tatum-dbg.md`,
  `docs/development-status.md`, `docs/development-log.md`, `docs/00-index.md`
- `.ai/bug-log.md`, `.ai/sessions/`

## 明确禁止

- 不得引入第三方依赖；不得改 `tatum` 的 CLI 与产物；不得改既有命令输出。
- 不得实现向量、I/O、中断、全地址空间、JIT（需新 ADR）。
- 不得手改生成物或为过测试放宽判据。

## 测试计划（先于实现填写）

- 新增/修改：`tests/unit/test_exec.c` 增 `exec32_*` / `exec64_*` 用例；
  `tests/unit_tests_dbg.py` 增 `go_*` 4 例。
- 红阶段：先加用例与 DB013 断言，当前无 `G`（报 `DB008`）、无 REX 执行
  （`DB012`），`gen_diag_codes --check` 报 DB013 未登记。
- 失败路径：白名单外与前缀拒绝必须保持 IP/寄存器/内存不变。

## 验收

- [x] `test_exec` 32/64 位逐类与失败路径全绿（153 checks，16 位既有用例不变）
- [x] `unit_tests_dbg.py` 新增 4 条 `G` 用例全绿，既有 50 例不变（54/54）
- [x] Debug / Release 全量 CTest 仍各 284/284（本批不新增 CTest 目标）
- [x] `tatum --help` 与既有 Golden 零变化；`tatum-dbg ?` 含 `G`
- [x] 四道文档门禁全绿

## 实际改动 / 偏离项

- `src/exec.h`：`gpr[16]`、`ip` 改 `uint64_t`、`EXEC_R8..R15` 与访问器映射。
- `src/exec.c`：保留 `exec_step16()`，新增 `exec_step_wide()`（REX/66、
  SIB/disp32/RIP 相对、imm32 符号扩展、按宽度栈、`0F 80..8F`）；
  `exec_step()` 按位宽分派。修两处译码缺陷（mod=11 用错 reg/rm、非 SIB
  寻址多算 RAX），均由单测抓出。
- `src/dbg.c`：新增 `cmd_go()` 与 `G` 分派、帮助行；反汇编行渲染抽成
  `print_exec_row()` 供 `T`/`G` 共用；64 位 `R` 追加 R8–R15。
- `src/diag_codes.def` 加 `DB013`，生成物重生成（498 码 / 827 调用点）。
- 文档：`design-execution-engine.md` 0.4、`tatum-dbg.md` 0.20、STATUS 2.55、
  LOG 0.238、`test-cases.md` 重生成（285 条）。
- 偏离：无。访存仍用地址低 16 位（64 KiB 离线镜像的有意边界，已写入
  设计文档与手册 §7）；向量/I/O/JIT 需新 ADR。
- 未提交（用户未授权）。
