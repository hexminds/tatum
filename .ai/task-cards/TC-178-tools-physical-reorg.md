---
card_id: TC-178
title: tools 目录物理整理
level: L1
status: Confirmed
owner: funnyddq
created: 2026-11-30
related_adr: []
related_task: [文档框架补强]
related_inv: [INV-01]
---

# TC-178 tools 目录物理整理

## 目标

按 2026-11-30 已确认的 Phase 2 方案整理 `tools/`：把基准脚本归入
`tools/bench/`，把真实语料脚本改名为 `tools/e2e/`，把审计、检视与文档
工具分别归入 `tools/probes/`、`tools/diag/`、`tools/docs/`；同步所有
现行文档、测试注册与脚本用法，并在 `tools/README.md` 固化目录约定与
旧→新映射。

## 依据

- 用户指令（2026-11-30）：执行 Phase 2 物理整理并提交推送。
- 规范条款：`AGENTS.md` §6（单一事实源）、§8（不改历史记录）、
  `docs/00-index.md` §1.7/§1.9。
- 现状问题：`tools/` 根目录混放基准、审计、文档工具与检视脚本；
  `tools/corpus/` 与 `tests/corpus/` 同名但用途不同。

## 变更级别与理由

L1。只移动开发工具与更新路径/用法，不改语言行为、公共 API/CLI、诊断、
生成物契约或验证矩阵；已由用户明确授权。

## 设计方案（编码前必填）

1. **移动清单**：
   - `tools/bench_assemble.py`、`bench_disasm.py`、`bench_memory.py`
     → `tools/bench/`；
   - `tools/corpus/` → `tools/e2e/`；
   - `tools/audit_insn_coverage.py` → `tools/probes/`；
   - `tools/list_extensions.py` → `tools/diag/`；
   - `tools/check_doc_links.py`、`tools/render_web_diagrams.py`
     → `tools/docs/`。
2. **代码取向**：移动后修正脚本内的仓库根计算与用法字符串：
   `check_doc_links.default_root()` 多上溯一层；`render_web_diagrams.REPO`
   多上溯一层；`list_extensions` 的 `project_root` 多上溯一层；
   bench 脚本同目录导入 `bench_assemble` 保持不变；`tools/e2e/` 深度
   不变，只改用法与注释。
3. **引用同步**：更新 `tests/CMakeLists.txt`、`tests/test-cases.cmake`、
   `README.md`、`docs/00-index.md`、现行需求/追踪/安全/运维/设计/计划/
   对比报告、`tests/corpus` 说明与 `tools` 脚本用法；重新生成
   `docs/test-cases.md`。
4. **历史记录**：`docs/development-log.md` 旧条目、旧交接、旧任务卡与
   单份 Accepted ADR 保留原路径，不原地改写；在 `docs/00-index.md` §1.3
   加一句指向 `tools/README.md` 的迁移映射。
5. **被否决的方案与理由**：
   - 只写文档不移动文件：无法解决同名 `corpus` 与根目录混放；
   - 改写所有 Accepted ADR 中的路径：破坏决策记录，且不是本次授权范围；
   - 保留旧路径兼容副本：形成两份可执行脚本，长期必然漂移。
6. **验证方式**：`py_compile` 全部移动脚本；各脚本 `--help`/`--self-test`
   冒烟；`tests/check_docs.py`、`gen_test_docs.py --check`、
   `doc_version.py --check`；重新 configure 后跑 CTest 的
   `nasm_corpus_syntax`、`test_docs_sync`、`check_docs`；文档中心构建与
   站点链接检查。

## 允许改动的文件（白名单）

- 移动：`tools/bench_assemble.py`、`tools/bench_disasm.py`、
  `tools/bench_memory.py`、`tools/corpus/`、`tools/audit_insn_coverage.py`、
  `tools/list_extensions.py`、`tools/check_doc_links.py`、
  `tools/render_web_diagrams.py`
- 新增：`tools/README.md`、`tools/docs/`（目录）
- 更新：`tools/bench/preproc_read.py`、`tools/probes/README.md`、
  `tools/e2e/` 内脚本与 README
- `README.md`
- `tests/CMakeLists.txt`、`tests/test-cases.cmake`、`tests/corpus/README.md`、
  `tests/corpus/libjpeg-turbo-simd/UPSTREAM.md`
- `docs/00-index.md`、`docs/03-requirements.md`、`docs/07-traceability.md`、
  `docs/08-security-privacy.md`、`docs/09-operations.md`、
  `docs/design-disassembler.md`、`docs/plan/roadmap.md`、
  `docs/development-status.md`、`docs/adr/README.md`
- `docs/comparison/libjpeg-turbo-corpus-2026-11.md`、
  `docs/comparison/preproc-read-buffer-2026-11.md`、
  `docs/comparison/instruction-coverage-probe-2026-11.md`、
  `docs/comparison/nasm-gap-analysis-2026-11.md`
- `docs/test-cases.md`（重新生成）
- `docs/development-log.md`（仅追加）
- `.ai/task-cards/TC-178-tools-physical-reorg.md`
- `.ai/sessions/SESSION-20261130-18.md`

## 明确禁止

- 不得改 `docs/adr/*.md` 单份 ADR、`docs/development-log.md` 旧条目、
  旧交接、旧任务卡中的历史路径。
- 不得改语言行为、公共 API/CLI、诊断、生成物契约或验证矩阵。
- 不得改 `tests/` 下除上述登记/说明外的测试代码。
- 提交前必须跑完本卡的验证矩阵。

## 测试计划（先于实现填写）

- 新增/修改的测试：无；CTest 注册路径变更由 `nasm_corpus_syntax`
  覆盖。
- 红阶段命令与预期失败：移动后未改路径时
  `ctest -R nasm_corpus_syntax` 应因脚本不存在失败；改完后应 SKIP/PASS。
- 失败路径：旧路径残留、脚本根目录算错、文档链接失效、版本未升版。

## 验收

- [x] 五个移动完成，`tools/` 根目录只剩数据源、生成器、构建与 README
- [x] `tools/e2e/` 与 `tests/corpus/` 的用途在 README 中区分清楚
- [x] 现行文件不再引用旧路径；历史记录保留原路径
- [x] `py_compile`、脚本冒烟、文档门禁、相关 CTest、站点构建全绿
- [x] 提交并推送

## 需要同步的文档

- [x] `docs/00-index.md` 与现行工具路径
- [x] `tests/CMakeLists.txt`、`tests/test-cases.cmake`、`docs/test-cases.md`
- [x] `README.md`、`tests/corpus` 说明
- [x] `tools/README.md` 与 `tools/probes/README.md`
- [x] `docs/development-status.md`、`docs/development-log.md`
- [x] 交接记录

## 实际改动 / 偏离项（完成后填写）

按方案完成全部移动与引用同步，无偏离。新增 `tools/README.md` 记录目录
职责与旧→新映射；历史记录保留旧路径。验证：10 个脚本 `py_compile`
通过；5 个入口 `--help` 与 audit `--self-test` 通过；`check_doc_links`
318 条链接 OK；CTest `nasm_corpus_syntax`、`check_docs`、`test_docs_sync`
3/3 通过；`check_docs.py` OK（189 docs / 128 ADRs / 29 indexed）；
`gen_test_docs --check` OK（285 用例）；`doc_version --check` OK（14 份
升版）；站点构建 190 篇、站点链接 293 条 OK。细节见
`.ai/sessions/SESSION-20261130-18.md`。
