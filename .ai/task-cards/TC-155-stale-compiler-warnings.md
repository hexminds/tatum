---
card_id: TC-155
title: 清理两条陈旧编译警告（C4090 / C4456）
level: L1
status: Completed
owner: funnyddq
created: 2026-11-29
related_adr: []
related_task: []
related_inv: [INV-01]
---

# TC-155 清理两条陈旧编译警告（C4090 / C4456）

## 目标

清掉 Release 构建日志里长期存在的两条警告，让「零新增警告」这条验收能真正
被当作信号看：

- `src/preproc.c:2944` **C4090**（`'const'` 限定符不同）：`macro_defined()`
  的形参是 `const PP *pp`，却把它传给形参为 `PP *` 的 `macro_resolve()`。
- `tests/unit/test_diag.c:221` **C4456**（声明遮蔽了前一个局部声明）：内层
  块里的 `FILE *d` 遮蔽了函数作用域的 `Diag d`。

## 依据

- 事实：两条警告都在 2026-11-28 的 Release 构建日志里出现，且 TC-148 / TC-150 /
  TC-154 三轮的「无新增警告」验收都靠「这两条是既有的」来豁免——豁免久了，
  真新增一条也会被混进去。
- 代码：`src/preproc.c` 第 80 行（前置声明）、2944 行（调用点）、3072 行
  （定义）；`tests/unit/test_diag.c` 第 52 行（`Diag d`）、第 205 行（`FILE *w`
  同类用例）、第 221 行（`FILE *d`）。
- 规范：`AGENTS.md` §8「关闭警告、降低警告级别掩盖问题」属禁止项——这里不是
  关警告，而是把警告指出的不一致改对。

## 变更级别与理由

**L1**：`macro_resolve()` 是 `static`，const 化只影响编译期检查，不改任何
可观察行为；测试里的局部变量改名不进入任何契约。不涉产物字节、CLI、诊断码、
公共 API 与生成物，故不需要 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `src/preproc.c`：`macro_resolve()` 前置声明（第 80 行）与定义（第 3072 行）
     的形参由 `PP *pp` 改为 `const PP *pp`；调用点（2944、3216）不改。
   - `tests/unit/test_diag.c`：第 221 行起的 `FILE *d` 及其 5 处使用改名
     `FILE *wd`（warn-demote），与相邻的 `FILE *w`（无 spec 提升）对称。
2. **取向**：沿「谁读谁 const」——`macro_resolve()` 只读 `pp->macros` 与宏体
   字段，`ms_find()` / `ms_find_icase()` 已接受 `const MacroStore *`，所以 const
   化不需要任何内部改动，只是把已有事实写进签名。变量改名纯局部，不改结构。
3. **兼容性与影响面**：`macro_resolve()` 为 `static`，无外部调用者；
   `macro_defined()` 的行为不变；测试断言与数字不变；产物字节、Golden、
   CLI、诊断码全部不受影响。
4. **被否决的方案与理由**
   - 去掉 `macro_defined()` 形参的 `const`：等于让调用方失去「只读」约束，
     把问题往上游推，且 `macro_defined()` 有 const 语义的调用点。
   - 把外层 `Diag d` 改名：该变量在本函数内出现 40 余处，噪声远大于收益，
     且遮蔽本身是内层命名不当。
   - 用 `#pragma warning(suppress)` 或改 `/W` 级别：`AGENTS.md` §8 明令禁止。
5. **验证方式**
   - 编译期：`bash tools/build.sh -c debug` 与 `-c release`，两配置日志里
     **零** `C4090` / `C4456`（改前两条都能稳定复现）。
   - 行为：Debug/Release 全量 CTest 各 **283/283**，`unit_tests.py` 与
     `unit_tests_dbg.py` 数字不变。
   - 文档：三道门禁。

## 允许改动的文件（白名单）

- `src/preproc.c`
- `tests/unit/test_diag.c`
- `.ai/task-cards/TC-155-stale-compiler-warnings.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/`

## 明确禁止

- 不得借 const 化改动 `macro_resolve()` 的查找逻辑或别名环上限
- 不得调整警告级别、加 `#pragma` 抑制、改 `/W4`
- 不得改动 `test_diag.c` 的任何断言与用例结构
- 通用禁止项见 `AGENTS.md` §8

## 测试计划（先于实现填写）

- 本卡不加用例：改的是签名限定符与局部变量名，既有 283 个 CTest 用例就是
  回归面（`test_diag` 133 项直接覆盖该文件的运行路径）。
- 红阶段不适用（不是行为缺陷）：以「改前 Release 日志稳定出现两条警告、
  改后消失」作为等价的前后对照，两次日志都留在 `temp/`。

## 验收

- [x] Release 与 Debug 构建日志零 `C4090` / `C4456` —— 两日志 `warning`
      计数均为 **0**（`temp/build155-dbg.log`、`temp/build155-rel.log`）
- [x] Debug/Release 全量 CTest 各 283/283（`temp/ctest155-dbg.log`、
      `temp/ctest155-rel.log`）
- [x] `unit_tests.py` 417、`unit_tests_dbg.py` 46/46 —— 数字不变
- [x] 三道文档门禁绿
- [x] 提交信息含 type 前缀与 TC-155 锚点（`refactor(macro)`）

## 需要同步的文档

- [x] `docs/development-status.md`（最近完成 + 警告现状）
- [x] `docs/development-log.md`
- [x] `.ai/sessions/`

## 实际改动 / 偏离项（完成后填写）

**落地**
- `src/preproc.c`：`macro_resolve()` 的前置声明（第 80 行）与定义
  （第 3072 行）形参由 `PP *` 改为 `const PP *`；函数体与两个调用点零改动。
- `tests/unit/test_diag.c`：第 221 行起的 `FILE *d` 及 5 处使用改名
  `FILE *wd`。

**前后对照**：改前 Release 日志两条警告稳定复现（TC-148/150/154 三轮均记录在
案）；改后 Debug 与 Release 构建日志 `warning` 计数均为 0。

**无偏离**，未碰 `macro_resolve()` 的查找逻辑、别名环上限与任何断言。
