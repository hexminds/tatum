---
title: 任务完成定义（DoD）
doc_id: PROC-DOD
version: 0.9
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-05
source_of_truth: true
---

# 任务完成定义（DoD）

> 本文件是完成判据的**唯一出处**；
> [`AGENTS.md`](../../AGENTS.md) §2 只保留速查。
> 它把"全部满足" 拆成能逐条勾选、能指向具体命令的清单，并列出最常见的假完成形态。

## 1. 三层 DoD

| 层级 | 适用范围 | 谁判定 |
| --- | --- | --- |
| 任务级 | 单张任务卡 / 单个指令批次 | 执行者自检 |
| 批次级 | 一次提交对应的完整改动 | 执行者自检 + 门禁脚本 |
| 阶段级 | [`docs/plan/roadmap.md`](../plan/roadmap.md) 中的一个任务组（如 B2.5、C3） | 用户验收 + [`development-status.md`](../development-status.md) 重写 |

## 2. 任务级清单

- [ ] 改动完成，`git diff` 无与任务无关的文件
- [ ] 按 [`../testing.md`](../testing.md)
  §1.1 对应行执行了必做验证（不是"跑了 ctest"就够）
- [ ] 新增/修改行为有测试；Bug 修复有能复现原问题的用例
- [ ] 无新增编译警告（`grep -ci warning <构建日志>` 与基线一致）
- [ ] 触及生成物时已重新生成，并跑过对应 `--check`
- [ ] 文档已同步：规范/设计/[`development-status.md`](../development-status.md)
  /[`development-log.md`](../development-log.md)
- [ ] 本轮新增的可复用实操陷阱已同步到
  [`.ai/handoff-practices.md`](../../.ai/handoff-practices.md)（无则写「无」）
- [ ] 遗留问题写进 status 的「未完成事项」表，不只留在对话里

## 3. 批次级清单（提交前）

```sh
# 1. 文档、索引与上下文预算门禁（钩子会自动跑全部这些）
python tests/check_docs.py --selftest
python tests/gen_test_docs.py --check
python tests/doc_version.py --check
python tools/gen_ai_index.py --check
python tools/check_context_budget.py
python tools/check_context_budget.py --boot

# 2. 生成物一致性
python tests/check_doc_cpu_names.py
python tests/check_insn_tables.py
python tests/check_lexer_dfa.py

# 3. 源码格式（钩子只查暂存文件；大范围改动后跑全量）
python tools/format.py --check

# 4. 空白与行尾
git diff --check
```

构建与测试（改动代码或数据时）：

```sh
unset https_proxy http_proxy      # 宿主注入的大小写重复代理会击穿 MSBuild
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure

unset PYTHONPATH                  # 宿主的 safe-delete shim 会让 unit_python 假失败
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

- [ ] Debug 与 Release 均全绿，且用例数与
  [`development-status.md`](../development-status.md) 记录的当前基线一致
- [ ] 构建日志零 warning
- [ ] 提交信息带 `type(scope):` 前缀与编号锚点

## 4. 阶段级清单

- [ ] [`docs/plan/roadmap.md`](../plan/roadmap.md)
  中该任务组的验收标准逐条有实测证据
- [ ] [`development-status.md`](../development-status.md)
  整体重写（不是追加），关键数字由命令实测
- [ ] [`syntax-v0.1.md`](../syntax-v0.1.md)
  §9.7 已知缺口表对应条目已删或已更新
- [ ] 用户验收通过；未通过项回到「未完成事项」而非直接标完成

## 5. 六种假完成

1. **只跑了相关测试。** [`../testing.md`](../testing.md)
   §1.1 要求的是完整 Debug/Release ctest，除非确属纯文档。
2. **只跑了一个配置。** Release 有独立的 `NDEBUG` 路径，
   Debug 全绿不代表 Release 全绿。
3. **改了生成物没重生成。** 下次生成就冲掉，
   且 `--check` 会红。
4. **改了测试预期值让测试变绿。** [`tdd-policy.md`](tdd-policy.md)
   §8 明令禁止；正确做法是修实现或记录为已知偏差。
5. **文档写了"已实现"，但没有对应门控或 Golden。
   ** 这类最容易混过评审，因为测试也确实全绿。
6. **遗留问题留在对话里。** 下一轮会话读不到，
   等于消失（[`AGENTS.md`](../../AGENTS.md) §8「把遗留问题留在对话里，
   不写进 status / log」）。

## 6. 与 DoR 的闭环

DoR 第 4 项要求开工前定好验证方式，
DoD 第 2 节按同一验证方式收工。两者指向同一组命令，
避免"开工时想的验证"和"收工时跑的验证"不是一回事。

## 7. 测试结果报告格式

每次代码修改完成后按下列字段报告（纯文档改动同样按此格式，
其中「测试结果」为相关文档检查的结果）。
这是报告格式的唯一出处。

- 修改内容：本次修改解决的问题或实现的功能。
- 修改范围：涉及的模块和文件。
- 新增测试：新增或修改的测试用例。
- 执行命令：实际执行的构建和测试命令。
- 测试结果：通过数量、失败数量及相关信息。
- 遗留问题：尚未解决的问题或未执行的测试。

不得虚构测试执行记录或测试结果。报告与任务卡「实际改动 / 偏离项」、
`.ai/sessions/` 交接记录三处数字必须一致。
