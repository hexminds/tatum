---
card_id: TC-269
title: 把 lang_asm_parse.c 的内存寻址解析拆成独立编译单元
level: L1
status: Confirmed
owner: funnyddq
created: 2026-12-02
confirmed: 2026-12-02
related_adr: []
related_task: [P22 可维护性]
related_inv: [INV-01, INV-04, INV-08]
---

# TC-269 把 `lang_asm_parse.c` 的内存寻址解析拆成独立编译单元

## 目标

`src/lang_asm_parse.c`（2310 行）里，内存操作数解析从
`slice_single_reg`（L489）到 `parse_mem_flat` 结束（L1575）整段与其它
解析职责无关。把这 1087 行原样搬进新文件 `src/lang_asm_mem.c`，让
`lang_asm_parse.c` 只留引号字面量、寄存器表、操作数/装饰符与分派；
语法、诊断码/文案、行序与编码字节全部不变。

## 依据

- 规范：`docs/05-high-level-design.md` §1（`lang_asm` 模块拆分口径，
  TC-260～TC-266 同模式）；`docs/design-insn-tables.md`（ADR-0074 D3/D8
  的 NASM 地址表达式语义）。
- 不变量：INV-01、INV-04（形式匹配按行序）、INV-08。
- 级别：L1（内部搬移，不改语言可见行为）。

## 设计方案

### 1. 改动点与文件

- `src/lang_asm_mem.c`（新增）：承接原文件 L489–L1575，含
  `slice_single_reg`、`slice_has_reg`、`strip_outer_parens`、
  `slice_index_reg`、`nasm_paren_reg`、`eval_scale`、`push_punct`、
  `fb_push_punct`、`fb_push_number`、`flat_has_top_add`、`flat_split_add`、
  `flat_split_mul`、`flat_const_value`、`nasm_dist_term`、
  `nasm_dist_emit`、`nasm_needs_distribute`、`parse_mem_flat` 的前向
  声明、`apply_seg_override`、`parse_mem`、`parse_mem_flat`。
  函数体原样搬移，只在需要跨文件时去 `static`。
- `src/lang_asm_parse.c`：删除上述区间；`parse_operand` 仍按原序调用
  `parse_mem`/`apply_seg_override`。
- `src/lang_asm_internal.h`：新增「---- lang_asm_mem.c ----」段，
  声明 `bool parse_mem(Asm *, const LangTok *, size_t, Operand *);` 与
  `bool apply_seg_override(Asm *, Operand *, const RegDef *, int, int);`
  （原实现从 `static` 改为外部可见）。
- `src/CMakeLists.txt`：`tatum_core` 增 `lang_asm_mem.c`。
- `docs/05-high-level-design.md` §1、`docs/development-status.md`、
  `docs/development-log.md`、`.ai/sessions/`。

### 2. 取向

- 切片以「只有本段使用」为界：`strip_outer_parens`、`slice_*`、
  `nasm_*`、`flat_*`、`fb_*`、`eval_scale`、`push_punct` 全部只被
  本段调用（已在全仓核对），随段搬走并保持 `static`。
- 跨文件出口只开两个：`parse_mem` 与 `apply_seg_override`，因为
  `parse_operand`（留在 `lang_asm_parse.c`）要用。
- 新文件只 include `lang_asm_internal.h`，共享 `Operand`/`Term`/
  `FlatBuf`/`FlatTerm`/`MemEnc` 等既有类型。

### 3. 兼容性与影响面

- 不改公共头 `lang_asm.h`、诊断码/文案、生成物、Golden。
- `parse_mem` 的调用顺序与递归路径不变，INV-04 的「首匹配」不受影响。
- 仅内部符号可见性变化（两个函数从 `static` 变外部）。

### 4. 被否决的方案

- **把 `parse_operand`/`parse_decorators` 也一起搬**：它们与引号字面量、
  寄存器表耦合较小，但会让新文件同时承担「操作数分派」，边界反而模糊；
  本轮只拆内存寻址，否决。
- **只搬 `parse_mem`/`parse_mem_flat`、把 16 个 helper 留在原文件并去
  `static`**：会让内部头多出十几个只为跨文件可见的声明，扩大耦合面，
  否决。
- **新开一个公共头**：内部模块不需要对外暴露，沿用
  `lang_asm_internal.h` 即可，否决。

### 5. 验证方式

- 基线：拆分前 Debug/Release 全量 CTest 各 286/286。
- 拆分后：`test_lang_asm`（14060 检查，含 NASM 地址表达式用例）、
  `unit_python`、`nasm_diff_8086`、`iced_check_8086` 与全部 CLI golden
  全绿；Debug/Release 全量 CTest 各 286/286。
- 检查脚本：`check_insn_tables.py`、`gen_test_docs.py --check`、
  `gen_diag_codes.py --check`（902/902）、`check_docs.py`、
  `doc_version.py --check`。

## 允许改动的文件（白名单）

- `src/lang_asm_mem.c`
- `src/lang_asm_parse.c`
- `src/lang_asm_internal.h`
- `src/CMakeLists.txt`
- `docs/05-high-level-design.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/` 本轮交接记录
- `.ai/task-cards/TC-269-lang-asm-mem-split.md`

## 明确禁止

- 不得改公共头、诊断码/文案、CLI 契约、Golden 与测试用例。
- 不得改任何解析判据、诊断触发顺序或错误位置（行/列）。
- 不得改动本段之外的函数。

## 验收

- [x] Debug/Release 全量 CTest 全绿且用例数不变
- [x] 诊断触发顺序、文案与行/列逐字节一致
- [x] 五个检查脚本全部通过，无新增编译警告
- [x] 受控文档已升版，提交信息含 `TC-269`

## 实际改动 / 偏离项（完成后填写）

- 实际新增 `src/lang_asm_mem.c`，承接原 L489–L1575（1087 行），函数体
  原样搬移；`slice_*`、`strip_outer_parens`、`nasm_*`、`flat_*`、`fb_*`、
  `eval_scale`、`push_punct`、`parse_mem_flat` 随段留在新文件并保持
  `static`。
- 偏离：除卡内计划的 `parse_mem`/`apply_seg_override` 外，`expr_has_wrt`
  也必须去 `static`（原与 `parse_mem_flat` 同文件，拆后成为跨文件依赖）。
  它是通用表达式谓词，留在 `lang_asm_parse.c` 并在内部头声明，未搬入
  新文件。
- `src/CMakeLists.txt` 增 `lang_asm_mem.c`。
- 验证：Debug/Release 全量 CTest 各 **286/286**；`test_lang_asm`
  （14060 检查）、`nasm_diff_8086`、`iced_check_8086` 与五个检查脚本
  通过，无新增警告。
