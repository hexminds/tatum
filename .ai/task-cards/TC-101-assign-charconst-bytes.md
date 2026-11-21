---
card_id: TC-101
title: assign 用例去掉「假修复」：字符常量的字节等价改由真汇编用例断言
level: L1
status: Done
owner: funnyddq
created: 2026-11-22
related_adr: [ADR-0051, ADR-0031]
related_task: [TC-100]
related_inv: []
---

# TC-101 去掉 assign 用例里的假修复

## 目标

TC-100 把 `db ch` 换成了 `db ch & 0xFF`，本意是「不钉不可汇编的中间产物」，
但写法本身站不住：

1. `db ch & 0xFF` 产出的是 `61`——把 `'b'` 丢掉了。用它当「字符常量的正向
   样例」，等于用静默丢数据绕开 `AS023`，读者看到的是一处**假修复**：既没
   说明为什么 `db ch` 该拒收，也没给出真正等价的写法。
2. `dw ch` / `dd ch` / `dq ch` 三行在**文本**层面是同一个十进制字面量，比较
   文本的前段 golden 里属于纯重复，零增量覆盖。
3. 更要紧的是：`golden_assign` 只跑 `--frontend=preproc`，比的是**中间文本**，
   从来没有汇编过一次。「折成 25185 写出来是什么字节」「字符串路径与数值折叠
   是不是同一批字节」这些说法在该用例里根本没被验证——文档写了等价，测试
   没验等价。

## 依据

- `macro-system.md` §3.1：`%assign` 只存数值（ADR-0051 D1），`db ch` 报
  `AS023`（ADR-0031 D2），`dw`/`dd`/`dq ch` 写出的仍是字符字节。
- `syntax-v0.1.md` §9.7：字符串在 `db`/`dw`/`dd`/`dq` 中都支持，宽度 > 1 时
  零填充到元素宽度（ADR-0031 D7）。
- 实测（Debug 构建，preproc → lang）：
  `%assign ch 'ab'` → `dw ch` = `61 62`、`dd ch` = `61 62 00 00`、
  `dq ch` = `61 62` + 6×`00`；`db 'ab'` = `61 62`；`%define cs 'ab'` + `db cs`
  = `61 62`；`db ch` = `AS023` rc=1。

## 实现要点

1. `assign.tasm` 只留 `%assign` 算术 + 一行合法的 `dw ch`；删掉
   `db ch & 0xFF`（假修复）、`dd ch`/`dq ch`（文本重复）与 `db 'ab'`
   （不属于 `%assign` 的职责）。
2. 新增 `cases/assign_charconst_bytes.tasm` + `expected/assign_charconst_bytes.hex`：
   三条路线的**字节**等价（`%assign` 折叠值按 `dw`/`dd`/`dq` 写回、`db 'ab'`
   字符串字面量、`%define` 字符串宏），期望 18 字节。
3. 新增 `run_pipeline.cmake`：两段式**成功**驱动（preproc → lang，产物按十六
   进制逐字节比较），与既有 `run_pipeline_fail.cmake` 互为正/负两路。前段的
   `PP027` 警告不视为失败。

## 验收

- `golden_assign`、`golden_assign_charconst_bytes`、`golden_assign_charconst_db`
  三条全绿；全量 ctest 264/264（Debug/Release）
- 判据自检：期望字节改成 `61 62` → 驱动红「binary output mismatch」；用例换
  成裸 `db ch` → 驱动红「lang stage failed (rc=1)」并带 `AS023`
- 七道门禁全绿（含 `gen_test_docs.py --check`、`doc_version.py --check`）
- 产品代码零改动

## 实际改动 / 偏离项（完成后填写）

### 改动

- `tests/golden/cases/assign.tasm`、`tests/golden/expected/assign.asm`：收敛为
  算术 + `dw ch`（期望 `dw 25185`）
- `tests/golden/cases/assign_charconst_bytes.tasm`（新增）
- `tests/golden/expected/assign_charconst_bytes.hex`（新增，18 字节）
- `tests/golden/run_pipeline.cmake`（新增，成功驱动）
- `tests/golden/CMakeLists.txt`：注册 `golden_assign_charconst_bytes`
- `tests/test-cases.cmake`：改写 `golden_assign` 的 PURPOSE、新增用例说明；
  `docs/test-cases.md` 重新生成（264 例）
- `docs/macro-system.md` §3.1：改为「正向用例只留 `dw ch`；字节等价由
  `golden_assign_charconst_bytes` 断言；`db ch & 0xFF` 只丢字节、与单测重复，
  不作为正向样例」
- `docs/development-status.md`、`docs/development-log.md`：记录本次修正

### 偏离项

- **没有把 `dd ch`/`dq ch` 从字节用例里砍掉**：它们在文本层面重复，在字节层面
  是零扩展到元素宽度（`61 62 00 00` / `61 62` + 6×`00`），各自独立可验，正是
  ADR-0031 D7 与数值折叠一致性的证据。
- **`%define cs 'ab'` 一并入用例**：`PP027` 的文案是「use %define for a string
  macro」，但在本次之前没有任何用例证明这条提示照着能用。
- **产品代码零改动**：`AS023`、`PP027`、字符串零填充的行为都符合既有判据，
  这次错的只是用例写法。
