---
card_id: TC-038
title: 文本驻留池（记号文本改为借用）
level: L2
status: Completed
owner: funnyddq
created: 2026-11-19
related_adr: [ADR-0037]
related_task: [P8]
related_inv: [INV-01]
---

# TC-038 文本驻留池

> **定为 L2 的依据**（`change-control.md` §1）：①数据结构——新增 `LangPool`
> 并把它接到词法/解析/执行三层的签名上，`LangTok.text` 等字段由「拥有」
> 改「借用」；②前端主流程——`lang_run_stream` 与四个单测入口的调用序列都变。
> 语言可见行为、字节、诊断、清单**零变化**。

## 目标（ADR-0037 D1–D3）

| 项 | 改动前 | 改动后 |
| --- | --- | --- |
| 记号文本 | 每个记号一次 `str_dup` | 驻留池去重，百万记号收敛到几千个串 |
| 文本副本数 | 词法/解析/汇编合并/执行各一份（3–4 份） | 全链路共用一份 |
| `merge_local_refs` | 每条语句整段 `malloc` + `strcpy` | 无 `.` 引用时零分配（返回原切片） |
| 释放路径 | 四层各自 `free(text)` | 全部删除，池统一释放 |

## 不变式

1. **产物零变化**：字节、诊断文案、`--dump-tokens`、清单、xref 全不变；
   golden 与单测期望一条不改。
2. **单一所有权**：池里的文本不可写、不单独释放（`const char *` 在类型层面
   表达）；汇编符号表与对象文件的符号名/重定位名仍自有（生命周期比前端长）。
3. **生命周期**：池在最外层建、在所有借用者之后释放（`design-text-pool.md` §2.3）。
4. **不做**（ADR-0037 D4）：AST/IR 节点的 arena、操作数解析缓存、`%` 前端。

## 改动清单

- 新增 `src/lang_pool.{h,c}`：FNV-1a 开放寻址去重 + 8 KiB 分块 arena。
- `src/lang_lexer.{h,c}`：`lang_lex` 增 `LangPool *` 参数；`push_tok` 改驻留；
  `text` 改 `const char *`；`lang_tokvec_free` 不再释放文本。
- `src/lang_parser.c`：13 处 `str_dup(token->text)` 改为直接借用指针；`lang_parse`
  **不加**池参数——它存的每个名字都来自已经驻留的记号文本（落地后修正了本卡的
  原始设想，理由记在 `design-text-pool.md` §2.3）。
- `src/lang_exec.{h,c}`：`lang_exec` 增池参数；8 处 `str_dup` 改驻留；
  `lval_free` 不再释放 `text`。
- `src/lang_ast.{h,c}`：`LangTok.text`、`LangExpr.u.text` 等改 `const char *`；
  `lang_toklist_free`/`lang_expr_free` 删除文本释放。
- `src/lang_ir.{h,c}`：IR 记号的文本借用；`lang_ir_free` 不释放文本。
- `src/lang_asm.c`：`merge_local_refs` 改指针复制（局部名驻留）。
- `src/lang_run.c`：建池、传给三层、最外层释放。
- 单测入口（`test_lang_lexer`/`test_lang_parser`/`test_lang_exec`/
  `test_lang_asm`/`test_lang_obj` 五处的辅助函数）各建一个整份单测共用的池。
- `src/CMakeLists.txt`：加 `lang_pool.c`。
- 文档：`design-text-pool.md`（新增，06 组）、ADR-0037 与索引、FR-86、
  `07-traceability`、`00-index`、`development-{status,log}`、`plan/roadmap.md`、
  `.ai/sessions/`。

## 验收

- [x] 产物零变化（golden + 既有断言零修改，Debug/Release ctest **233/233**；
      232 → 233 是新增 `test_lang_pool` 所致）。
- [ ] 同一语料 stash 前后各测峰值内存：20 万行 **159 → 130.9 MB（−18%）**、
      `--emit-asm` 156 → 128.1 MB、`--dump-tokens` 87 → 69.4 MB。
      **「≤ 100 MB」的预估值未达成**：当时只估算文本副本，没算三份记号数组
      本身（各 ≈28 MB）与 `LangTokVec` 的倍增容量（≈50 MB）。文本这一层已
      收口，再降要动记号数组 → 已登记 `plan/roadmap.md` §12 的 P14，另立卡。
- [x] 五道文档门禁全绿（`check_docs` 82 份 / 1288 处 ID 引用、`doc_version`、
      `gen_test_docs --check` 233 例、`check_insn_tables`、`check_doc_cpu_names`）。
- [x] 新增 `test_lang_pool`（2029 项）与 `test_lang_asm` 的四组局部引用合并
      回归（8112 → 8120，字节由 NASM 3.02 逐例取得）。
