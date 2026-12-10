---
card_id: TC-322
title: tatum-ar 增量操作（r 合并 / d 删除）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-11
confirmed: 2026-12-11
related_adr: [ADR-0227]
related_task: TC-321
related_inv: [INV-01, INV-07, INV-08]
---

# TC-322 tatum-ar 增量操作（`r` 合并 / `d` 删除）

## 目标

- `tatum-ar r <archive> <object>...` 在归档已存在时合并：同名成员原位
  替换，新成员追加到末尾；归档不存在时仍从零创建，字节与现状一致。
- 新增 `tatum-ar d <archive> <member>...` 删除指定成员，允许删空。
- `t`/`x`、归档布局、`AR001`–`AR008` 与 `tatum`/`tatum-dbg`/`tatum-link`
  行为不变。

## 依据

- ADR-0227（本批次，Accepted 后开工）
- ADR-0226（`tatum-ar` 的布局、符号索引、输入校验与诊断）
- ADR-0223 D14 / ADR-0225（`tatum-link -l` 对归档的读取口径）
- `docs/design-linker.md` §18（归档工具章节）

## 变更级别与理由

L2：`r` 的语言可见行为改变（从覆盖重建改为合并），新增 `d` 子命令，
属于公开 CLI 契约变化；按 `change-control.md` §1 需 `Accepted` ADR 与
`Confirmed` 任务卡。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/ar/ar_main.c`：`r` 改为「存在则合并」，新增 `d` 分派与用法文本；
  新增「归档条目 → `ArMember`」深拷贝、合并/删除与原子写出的静态辅助。
- `tests/unit/test_ar_lib.c`：新增空归档写出/读回、解析后重建字节一致。
- `tests/link/ar_e2e.py`：新增合并、原位替换、删除、删空、可复现与负例。
- `tests/test-cases.cmake`：更新 `ar_e2e` 的 PURPOSE 描述。
- `docs/test-cases.md`：由 `tests/gen_test_docs.py` 重新生成。
- 文档：`docs/adr/0227-ar-incremental.md`（新增）、`docs/adr/README.md`、
  `docs/design-linker.md` §18、`docs/05-high-level-design.md`（`ar` 模块
  一行）、`docs/09-operations.md` §4、`README.md`、
  `docs/03-requirements.md`（FR-105）、`docs/07-traceability.md`、
  `docs/development-status.md`、`docs/development-log.md`。
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡。

### 2. 取向

- **合并**：`ar_lib_parse_file` 读旧归档 → 每条 `ArEntry` 深拷贝成
  `ArMember`（`str_dup` 名字、`malloc`+`memcpy` 数据），逐条
  `ar_omf_scan` 重建符号 → 输入按 basename 线性查找：命中则
  `ar_member_free` 后就地写新字段，未命中追加 → `ar_lib_build` 重建两个
  链接成员 → 原子写出。实现留在 `ar_main.c`，不改 `ar_lib.c` 的布局与
  符号代码。
- **删除**：同样解析成 `ArMember`，逐个成员名精确匹配并打删除标记；
  全部命中才压缩数组，任一缺失报 `AR008` 且不写。
- **重复名**：输入之间在建数组前用 O(n²) 比较报 `AR005`（`ar_lib_build`
  的检查无法覆盖「替换后名字已唯一」的情形）。
- **空归档**：`ar_lib_build` 已支持 0 成员（两个链接成员 + 全局头，共
  140 字节），不新增特例。
- **原子写**：`write_file` 改为同目录 `<archive>.tmp` + `outfile_commit`，
  失败报 `AR003` 并 `remove` 临时文件。
- **存在性判定**：`fopen(path, "rb")` 探测；存在才调
  `ar_lib_parse_file`，这样「归档不存在」不会被误报 `AR004`。

### 3. 兼容性与影响面

- 归档不存在时 `r` 的产物字节不变，既有 `ar_e2e` 的逐字节断言保持。
- 归档存在时 `r` 的行为改变（原为覆盖重建），是本 ADR 的决策本身；
  已有测试没有「对已存在归档再 `r` 并期望覆盖」的断言。
- `t`/`x`、`AR` 诊断码文案、归档布局与 `tatum-link` 均不变；无新增
  诊断码，`docs/diagnostics.md` 不重生成。
- 空归档是新的合法产物：`t` 无输出、`x` 无事可做、`-l` 按既有 `LK029`
  报找不到符号。
- 写文件改为临时文件后，同目录需要可写（原本也需要）。

### 4. 被否决的方案与理由

见 ADR-0227 §3：按 mtime 实现 `u`、`u` 作为 `r` 别名、替换时先删后追加、
删除后拒绝空归档、保留旧字典只改偏移、直接覆盖原文件不做临时文件。

### 5. 验证方式

- 单测（期望值来自归档布局手工推导）：`ar_lib_build` 0 成员 → 140 字节、
  `ar_lib_parse_mem` 读回 0 条；对既有归档 `parse` 后按条目重建，字节
  与原件相同。
- e2e（期望值来自 `tatum-link` 与直接传 `.obj` 的产物逐字节比较）：
  1. 先 `r lib a.obj`，再 `r lib b.obj` → `t` 为 `[a,b]`，`-l` 链接结果
     与直接 `a.obj b.obj` 相同；
  2. 用另建的 `b.obj`（不同符号/代码）替换 → 成员顺序仍 `[a,b]`，链接
     取新符号；
  3. `d lib b.obj` → `t` 只剩 `a.obj`，只带 `a.obj` 的链接结果不变；
  4. `d` 删空 → `t` 无输出，归档可再次 `r`；
  5. 合并、替换、删除各重复执行一次，字节相同；
  6. 负例：`AR001`（`d` 无成员，rc 2）、`AR004`（`d` 不存在的归档）、
     `AR008`（`d` 不存在的成员，归档字节不变）、`AR005`（同一命令行两个
     同名 basename）、`AR006`（替换后的符号与其它成员重复）、`AR002`
     （旧归档含非 OMF 成员）、`AR003`（目标路径是目录）。
- 全量 Debug/Release ctest；门禁：`check_docs`、`gen_diag_codes --check`、
  `gen_test_docs --check`、`doc_version --check`、`check_doc_cpu_names`、
  `check_insn_tables`、`check_lexer_dfa`。

## 允许改动的文件（白名单）

- `src/ar/ar_main.c`
- `tests/unit/test_ar_lib.c`
- `tests/link/ar_e2e.py`
- `tests/test-cases.cmake`、`docs/test-cases.md`（生成）
- `docs/adr/0227-ar-incremental.md`（新增）、`docs/adr/README.md`
- `docs/design-linker.md`、`docs/05-high-level-design.md`、
  `docs/09-operations.md`、`README.md`
- `docs/03-requirements.md`（FR-105）、`docs/07-traceability.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡

## 明确禁止

- 不改 `src/ar/ar_lib.c`、`src/ar/ar_omf.c` 的布局、符号与校验逻辑；
  确需改动时先改本卡方案并记录偏离项。
- 不新增诊断码、不改 `AR001`–`AR008` 的文案；不重生成
  `docs/diagnostics.md`。
- 不改 `tatum`/`tatum-dbg`/`tatum-link` 与 `link_lib.c`。
- 不手改 `docs/test-cases.md`；不在未获授权时提交。
- 通用禁止项见 `AGENTS.md` §8。

## 测试计划（先于实现填写）

- 新增/修改的测试：`tests/unit/test_ar_lib.c` 的 `test_empty_archive`；
  `tests/link/ar_e2e.py` 的合并/替换/删除/删空与负例段落。
- 红阶段命令与预期失败：先加 e2e 断言并运行
  `python tests/link/ar_e2e.py --tatum ... --link ... --ar ...`，
  预期 `d` 报 `AR001`（未知子命令）、合并后成员断言不符而失败。
- 失败路径：`AR001`、`AR002`、`AR003`、`AR004`、`AR005`、`AR006`、
  `AR008`，其中 `AR008` 还要断言归档字节未被改动。

## 验收

- [x] 红阶段：先写测试并看到失败（记录命令 + 失败数）
- [x] 绿阶段：实现后相关测试全绿（记录命令 + 通过数）
- [x] 按 `AGENTS.md` §2.2「CLI 选项/诊断/退出码」行执行：成功与失败
      路径契约测试 + 文档同步
- [x] 生成物已重新生成并通过检查脚本
- [x] 受控文档已升版且本卡只做一轮 `+0.1`
- [x] 提交信息含 type 前缀与编号锚点（提交需另行授权）
- [x] 无新增编译警告

## 需要同步的文档

- [x] `docs/development-status.md`（快照）
- [x] `docs/development-log.md`（编年条目）
- [x] `docs/adr/README.md`、`docs/design-linker.md` §18、
      `docs/05-high-level-design.md`、`docs/09-operations.md`、`README.md`
- [x] `docs/03-requirements.md` FR-105、`docs/07-traceability.md`

## 实际改动 / 偏离项（完成后填写）

- 实现与方案一致：只改 `src/ar/ar_main.c`（未动 `ar_lib.c`/`ar_omf.c`），
  新增 `d`、`r` 合并、命令行内 `AR005` 与临时文件原子写；单测 85 → 107
  检查，`ar_e2e` 覆盖合并/替换/删除/删空/失败不改写。
- 偏离 1：ADR 初稿与 e2e 断言原写「删空后 `-l` 报 `LK029`」，实测是
  `LK005`（未定义符号）；已改 ADR-0227 D4 与测试，`LK029` 仍表示归档
  打不开或损坏。
- 偏离 2：新增 `AR003` 调用点使诊断覆盖率由 1346 变为 1351，已重跑
  `gen_diag_codes.py` 同步 `src/diag_codes_table.h`、`docs/diagnostics.md`
  与 `development-status.md`；码数与文案不变。
- 红阶段：`ar_e2e` 在实现前失败于「合并后的成员顺序不符」。
- 绿阶段：`test_ar_lib` 107 checks passed；`ar_e2e` PASS。
- 验证：Debug/Release ctest 各 308/308（3 项按 77 SKIP）；七项门禁通过，
  详见 `.ai/sessions/SESSION-20261211-11.md`。

## 风险

- **同名替换的所有权**：`ArMember` 的 name/data/syms 由 `ar_member_free`
  释放；替换时必须先释放旧字段再写新字段，否则泄漏或二次释放。
- **旧归档成员不合法**：外部 `lib.exe` 产出的 far `COMDEF` 成员会被
  `AR002` 拒绝；这是 ADR-0227 已登记的负面后果，不静默跳过。
- **空归档**：`ar_lib_build` 的 0 成员路径没有被任何既有用例覆盖，先用
  单测钉住 140 字节布局，避免 `-l` 读到异常偏移。
- **AR005 覆盖不到**：`ar_lib_build` 只在最终成员数组上查重，替换后名字
  必唯一；必须在合并前单独检查命令行内的重复 basename。
- **写失败破坏归档**：不做临时文件时，`d` 写一半失败会毁掉原归档；
  必须走 `outfile_commit` 原子替换。
