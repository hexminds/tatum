---
card_id: TC-100
title: 修正 assign 用例：不钉不可汇编的中间产物，并补端到端越界负例
level: L1
status: Done
owner: funnyddq
created: 2026-11-22
related_adr: [ADR-0051, ADR-0031]
related_task: [TC-060, TC-058]
related_inv: []
---

# TC-100 修正 assign 用例并补端到端越界负例

## 目标

`tests/golden/cases/assign.tasm` 的后四行把 `db ch`（`ch` 折成 25185）钉成了
期望产物 `db 25185`。这个中间产物**下游必然拒收**（`AS023`），于是：

1. 期望文件本身不可汇编——照着它重新生成 golden 的人会得到一个无法通过
   `--frontend lang` 的期望，属于给后来人埋陷阱；
2. 用例说明声称「在 db/dw/dd/dq 四种宽度上输出同一个十进制字面量」，而
   `dw`/`dd`/`dq` 三行输出完全相同、没有提供任何增量覆盖，`db` 那行还是
   无效的——**这个用例实际只测到「折叠值是 25185」一件事**；
3. 「`db` 对折叠后的越界值必须拒收」这条契约（ADR-0031 D2 / FR-72）此前只有
   单测 `db 256` 与 golden `db 300` 覆盖，**没有一条端到端用例**把
   「preproc 折叠 → lang 值域检查」这两段串起来。

## 依据

- `syntax-v0.1.md` §9.7：「越界报 `AS023` 并**拒收**，不做 NASM 那样的
  warning + 截断——`%assign ch 'ab'` 求值为 `0x6261` 之后，`db ch` 是错误，
  不会静默写成 `0x61`」
- `macro-system.md` §3.1：同上，并给出 NASM 的偏离说明
- `03-requirements.md` FR-72（立即数不做静默截断）、FR-80 ⑥（字符常量按小端
  打包、数据指令任意宽度）
- ADR-0051 D1：`%assign` 只存数值；D2：折叠时在定义点告警 `PP027`

## 实现要点

1. `assign.tasm` 的 `ch` 段改成三种**合法**写法覆盖四宽度：
   `db ch & 0xFF`（显式取低位，下游得 97）、`dw`/`dd`/`dq ch`（25185 落在
   各自值域内），再单独一行 `db 'ab'` 走字符串路径（逐字节 `61 62`）。
   `db ch` 从正向用例里移除——它属于负例。
2. 新增 `fail_cases/assign_charconst_db.tasm` + 驱动
   `run_pipeline_fail.cmake`：先跑 `--frontend=preproc` 产出 `.pp`（要求
   退出码 0），再以 `.pp` 为输入跑 `--frontend=lang -f bin`，要求退出码 1、
   stderr 匹配 `value 25185 out of range for db`，且**失败运行不留产物**。
3. 用例注释必须用 `;;`（丢弃型）：lang 前端没有注释语义（实测 `; xref` 会被
   当成指令、非 ASCII 注释报 `LX004`），保留型注释会原样进入中间文件。

## 验收

- `golden_assign` 与 `golden_assign_charconst_db` 均通过；全量 ctest 263/263
  （Debug/Release）
- 判据自检：把前段换成 `db ch & 0xFF`（下游能收）→ 驱动必须红
  「lang stage accepted…」；把前段写成语法错误 → 必须红
  「preproc stage failed…」
- `gen_test_docs.py --check`、`check_docs.py`、`doc_version.py --check` 全绿
- 产品代码零改动

## 实际改动 / 偏离项（完成后填写）

### 改动

- `tests/golden/cases/assign.tasm`：`db ch` → `db ch & 0xFF`，末尾加 `db 'ab'`
- `tests/golden/expected/assign.asm`：同步为
  `db 25185 & 0xFF` / `dw|dd|dq 25185` / `db 'ab'`
- `tests/golden/fail_cases/assign_charconst_db.tasm`（新增）
- `tests/golden/run_pipeline_fail.cmake`（新增驱动：两段串联 + 断言不留产物）
- `tests/golden/CMakeLists.txt`：注册 `golden_assign_charconst_db`
- `tests/test-cases.cmake`：改写 `golden_assign` 的 PURPOSE，新增
  `golden_assign_charconst_db` 的说明；`docs/test-cases.md` 重新生成（263 例）
- `docs/macro-system.md` §3.1：点明正向用例用 `& 0xFF`、越界契约由端到端
  负例钉住
- `docs/development-status.md`、`docs/development-log.md`：记录本次修正

### 偏离项

- **驱动是新文件而不是扩 `run_fail.cmake`**：后者只跑一次进程，加「第二段」
  会把「单段失败用例」的语义搅浑；新文件 60 行、职责单一。
- **负例断言了「不留产物」**：`run_fail.cmake` 没有这条（它的用例多为纯语法
  错误，不会走到发射）。越界恰好发生在发射前，留下半个目标文件比没有更坏，
  因此在本驱动里显式断言。
- **没有改产品代码**：`AS023` 的行为、文案、退出码都符合既有判据（实测
  `--frontend lang` 对 `db 25185` 报 `AS023`、rc=1、无产物）。
