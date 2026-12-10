---
card_id: TC-300
title: 在 --syntax=nasm 下支持 [map] 映射文件
level: L2
status: Done
owner: funnyddq
created: 2026-12-10
confirmed: 2026-12-10
related_adr: [ADR-0212]
related_task: TC-294 登记的 [map] 缺口
related_inv: [INV-01, INV-04, INV-06]
---

# TC-300 在 `--syntax=nasm` 下支持 `[map]` 映射文件

## 目标

`--syntax=nasm` 下识别 `[map]`、`[map all]`、`[map <file>]`、
`[map all <file>]`：摘要或完整映射写到 stdout / 文件；第一条生效。
映射文本由汇编器收集，CLI 负责写出；目标字节不受影响。

## 依据

- 规范条款：ADR-0212（Accepted）、ADR-0074 §4.2
- 上游计划项：TC-294 登记的 `bracket-gap-map`

## 变更级别与理由

L2：新增 NASM 方言可见语法与一个用户可见产物（映射文件），并新增
源码级写文件能力，需 Accepted ADR（ADR-0212，用户要求收口 `[map]`）。

## 设计方案

1. **改动点与文件**：
   - `src/lang_asm.h`：`LangAsmOptions` 增加 `SBuf *map`、
     `const char **map_path_out`、`const char *output_name`。
   - `src/lang_asm_internal.h`：`Asm.map_seen/map_all/map_path`；
     声明 `asm_map()` 与 `render_map()`。
   - `src/lang_asm.c`：白名单加入 `map`；分派；`asm_init` 清零。
   - `src/lang_asm_directive.c`：`asm_map()` 解析形式与首个生效规则。
   - `src/lang_asm_output.c`：`render_map()`（摘要/详情/符号）。
   - `src/lang_run.c`：初始化 map 缓冲与路径输出；目标与清单写完后用
     `outfile_write_text` 写映射（路径 NULL = stdout）；释放缓冲。
   - `tests/unit/test_lang_asm.c`：四种形式的文本内容与路径回传；
     第一条生效；默认方言 AS165。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：`[map]`/`[map all]`
     接受且字节相同；删除 `bracket-gap-map`。
   - `tests/test-cases.cmake`、`docs/test-cases.md`（生成物）。
   - `docs/08-security-privacy.md`：源码写映射文件的边界说明。
   - `docs/adr/0212-bracket-map.md`、ADR-0074 §4.2、ADR README。
   - status/log/handoff/session/本卡。

2. **取向**：复用 `Asm.secs` 与 `sym_order` 的布局数据，不新增地址
   算法；输出文本进入调用方提供的 `SBuf`，汇编器保持无文件 I/O。映射
   首行用 `tatum Map file`，不冒充 NASM。

3. **兼容性与影响面**：只影响 `--syntax=nasm` 且源码出现 `[map]` 的
   场景；目标字节、CLI 选项、清单内容不变。新增一个输出路径（源内
   指定）与一个可选 stdout 文本；写失败走既有输出错误路径。

4. **被否决的方案与理由**：见 ADR-0212 §3（无操作接受、无文件名报错、
   汇编器直接写文件、复刻 NASM 首行/虚地址、多条各写一份）。

5. **验证方式**：
   - 单元：固定源文件与 `output_name`，断言摘要含 origin/段行/列名；
     `all` 额外含 `---- Section`、`class:`、`Real` 与符号行；`[map]`
     回传 `map_path == NULL`，`[map all f.map]` 回传 `f.map`；第二条
     `[map]` 不改文本；默认方言 `AS165`。
   - CLI：`--syntax=nasm` + `[map all out.map]` 实际生成文件，内容与
     单元断言一致；`[map]` 写 stdout 且不影响 `-o` 文件字节。
   - 矩阵：`bracket-map` / `bracket-map-all` 为 `same`（忽略 stdout）。
   - 完整 Debug/Release CTest 与文档门禁。

## 允许改动的文件（白名单）

- `src/lang_asm.h`、`src/lang_asm.c`、`src/lang_asm_internal.h`
- `src/lang_asm_directive.c`、`src/lang_asm_output.c`、`src/lang_run.c`
- `tests/unit/test_lang_asm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `tests/test-cases.cmake`、`docs/test-cases.md`（仅重新生成）
- `docs/08-security-privacy.md`（边界说明）
- `docs/adr/0212-bracket-map.md`（新增）
- `docs/adr/0074-nasm-syntax-mode.md`、`docs/adr/README.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/handoff-practices.md`、`.ai/sessions/`、本卡

## 明确禁止

- 在 `lang_asm` 内直接写文件；手改生成物；改目标字节。
- 伪造映射内容或降低 Golden 判据；支持多份 `[map]` 同时写出。
- 实现 `[warning]`（由 TC-299 负责）。

## 测试计划（先于实现填写）

- 新增：`test_lang_asm.c` 的 `[map]` 子块；矩阵 2 条。
- 红阶段：先加测试，`[map]` 预期 `AS277` 失败、路径未回传。
- 失败路径：默认方言仍 `AS165`；映射路径不可写时 CLI 失败。

## 验收

- [x] 红阶段：先写测试并看到失败（`[map]` 2 条失败）
- [x] 绿阶段：实现后相关测试全绿（`test_lang_asm` 14523 checks）
- [x] CLI 实测生成映射文件且目标字节不变
- [x] 按 AGENTS.md §2.2 执行模块测试 + 完整 Debug/Release CTest
      （各 287/287）
- [x] 矩阵 `bracket-map*` 符合 EXPECT，`bracket-gap-map` 已删除
- [x] 安全文档已更新（T-11、落盘范围）
- [x] 受控文档已升版且本卡只做一轮 `+0.1`
- [x] 无新增编译警告

## 需要同步的文档

- [x] `docs/development-status.md`
- [x] `docs/development-log.md`
- [x] `docs/08-security-privacy.md`
- [x] `docs/adr/0074-nasm-syntax-mode.md` §4.2、`docs/adr/README.md`
- [x] `.ai/handoff-practices.md`、交接记录

## 实际改动 / 偏离项（完成后填写）

- `src/lang_asm.h`：`LangAsmOptions.map/map_path_out/output_name`。
- `src/lang_asm_internal.h`：`Asm.map_seen/map_all/map_path`；
  `asm_map`、`render_map` 声明。
- `src/lang_asm_directive.c`：四种形式解析，第一条生效，多余记号忽略。
- `src/lang_asm_output.c`：`render_map()`（摘要/详情/符号，首行
  `tatum Map file`）。
- `src/lang_asm.c`：白名单、分派（不置 `seen_stmt`）、第二趟后渲染。
- `src/lang_run.c`：初始化 map 缓冲/路径，目标与清单之后写出；无文件名
  写 stdout。
- 偏离：`align`/`valign` 只在显式声明时打印数值；Virtual 与 Real 相同；
  映射直接写、无原子替换（ADR-0212 D3/D4、SEC T-11）。
- 测试：`test_lang_asm` **14523** checks；矩阵 **2200** 条（新增 2 条，
  删除 `bracket-gap-map`）；CLI 实测生成 `m.map`。
- 升版：ADR-0074 0.25→0.26、ADR README 1.139→1.140、SEC 0.14→0.15、
  status 2.202→2.203、development-log 0.388→0.389；ADR-0212 新增 0.1。
- 验证：Debug/Release 全量构建零告警；CTest 各 287/287；文档门禁全过。
- 未提交 git（未获授权）。
