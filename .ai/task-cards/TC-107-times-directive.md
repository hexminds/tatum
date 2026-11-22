---
card_id: TC-107
title: 引入 times 伪指令与 $$ 段首偏移，让布局按当前位置反算重复次数
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-22
related_adr: [ADR-0073, ADR-0065, ADR-0068, ADR-0039, ADR-0027]
related_task: [TC-101, TC-102]
related_inv: [INV-01]
---

# TC-107 引入 `times` 伪指令与 `$$` 段首偏移

## 目标

让 NASM 的引导扇区写法在 tatum 上直接可跑：

```asm
bits 16
org 0x7C00
start:
    cli
    ...                      // 任意长度的代码
    times 510 - ($ - $$) db 0
    dw 0xAA55
```

- 产物**恰好 512 字节**，末两字节 `55 AA`；
- 增删代码时填充量自动跟着变（不再出现「改一行变 513 字节」）；
- `times 4 db 0`、`times 3 nop` 两种形态都能用；
- 与 `nasm -f bin` 逐字节一致（同一份源）。

## 依据

- ADR-0073 D1–D9（语法形态、`$$` 语义、critical 判定、边界、body 范围、
  `resb` 分工、清单口径、上下文关键字、不做项）。
- 实测现状（2026-11-22T23:15+08:00，`build/bin/tatum.exe`）：
  `times 4 db 0` → `PA006`；`db $$` → `PA006`；`resb 510-$` → `AS129`；
  `align 510` → `AS135`。
- `$` 已存在且求值正确：`db 0xAA` 后 `dw $` 得 `AA 01 00`（`$`=1）。
- 手算常量方案能出 512 字节（`#const USED = 25` + `resb 510 - USED`），
  但把 `mov ah, 0x0E` 改成 `mov ax, 0x0E01` 后变 513 字节，签名跑偏——
  这是本卡要消除的缺陷。

## 设计方案

### 1. 词法与语法

- `src/lang_lexer.c`：新增 `$$` 记号（现有 `$` 记号旁边）。`$$` 与 `$` 都只在
  lang 前端有效；pp 侧仍报 `EX007`（不新增行为）。
- `src/lang_parser.c`：`times` 作为**语句前缀**——仅当它出现在语句起始位置、
  且后面能解析出一个表达式时，按伪指令前缀处理；否则仍按普通符号解析
  （ADR-0073 D8）。带标签的形态 `start: times 3 nop` 归到同一条语句。
- 拒绝（D5，报语法错误）：`times 2 lbl: nop`（body 带标签）、`times 2 org X`
  / `times 2 section .text` / `times 2 align 4`（位置类伪指令）、
  `times 2 times 3 db 0`（嵌套）。

### 2. 布局期求值（核心）

- 计数在**布局期**求值，求值器必须能区分「已定址」与「未定址」：
  - 允许：字面量、`#const`/`%assign` 折出的数值、`$`、`$$`、本语句之前
    已定址的标签；
  - 拒收：前向标签、未定义符号、外部符号、需重定位的值 → 新码 `AS242`。
- 负数 → 新码 `AS243`；`0` 合法（0 字节）。
- 上限复用 `--max-rep`：**先判上限再编码**，绝不为大计数预分配缓冲；
  分块写入（参考 `resb` 的现有实现路径）。
- 重复编码：对每条展开元素重新走一次「编码 → 追加字节」，地址随偏移递增。
  指令形式的选择（`match_*`）不受影响；`$` 在每条元素里取各自的偏移。

### 3. `$$` 的取值

按清单既有口径（`syntax` §9.3）：

| 格式 | `$$` |
| --- | --- |
| `bin`，无 `section` | `org` 基址 |
| `bin`，第 n 个 `section` | `org` 基址 + 该节拼接起始偏移 |
| 对象格式 | `0`（节内偏移为 0） |

`$-$$` 恒等于节内偏移，与 NASM 同义。实现上从「当前节基址」这个既有中间量
取值，不新算一遍。

### 4. 清单与 xref

- 清单：`times 3 nop` 记 3 行（地址各不同）；`times` 语句自身记一条布局类
  语句（`kind` 与 `align`/`resb` 同组），`stmts − insns − data` 口径不变。
- xref：计数里的符号记 `A`（ADR-0065 数据表已有此条，不需新增分类）。
- `; stats` 的 `insns`/`data` 按展开后计（与 `%rep` 一致）。

### 5. 诊断码

| 码 | 级别 | 触发 | 文案要求 |
| --- | --- | --- | --- |
| `AS242` | error | 计数在布局期不可求值 | 必须点出**哪个符号没有定址**（前向引用 / 未定义共用），并给「移到前面或改成常量」的修法 |
| `AS243` | error | 计数为负 | 说明重复次数不能为负 |

编号以 `src/diag_codes.def` 实际下一个可用为准；`docs/diagnostics.md` 重生成，
覆盖率必须是「调用点全带码」。

### 6. 文档

- `docs/syntax-v0.1.md`：新增「`times` 与 `$$`」小节（放在数据伪指令一节内），
  写清 critical 判定与 body 限制；§9.3 的差异表不用改（本来就列在 NASM 侧）。
- `docs/keywords.md`：伪指令表加 `times`，表达式一节加 `$$`。
- `docs/guide-user-manual.md` §9.3：把「`times` 不存在（用 `#repeat` 或 `resb`）」
  与「`$` 填充不支持，手算常量」两行改成「支持 `times 510-($-$$) db 0`」。
- `docs/03-requirements.md`：FR-102（已在本轮先立，状态 `未实现`）；
  `docs/07-traceability.md` 同步。
- `docs/development-status.md` / `development-log.md` 按批次补条目。

## 测试计划

| 类型 | 用例 | 断言 |
| --- | --- | --- |
| 单测 | `times 4 db 0` / `times 3 nop` | 4 / 3 字节，内容各自正确 |
| 单测 | `times 0 db 0` | 0 字节，rc=0 |
| 单测 | `times -1 db 0` | `AS243` |
| 单测 | `times later-$$ db 0`（`later` 在后） | `AS242`，文案含符号名 |
| 单测 | `times 2 lbl: nop` / `times 2 times 3 db 0` | 语法错误 |
| 单测 | `times: db 1`（标签名为 `times`） | 正常，1 字节（D8 回归） |
| golden | MBR：25 字节代码 + `times 510-($-$$) db 0` + `dw 0xAA55` | 512 字节，末两字节 `55 AA` |
| golden | 同上源码，改一行使代码变 26 字节 | 仍是 512 字节，签名仍在 510（**这是本卡的核心收益**） |
| golden | 清单 | `times 3 nop` 三行、地址递增 |
| 对拍 | 同一份 MBR 源 | 与 `nasm -f bin` 产物逐字节一致 |

判据自检：

- 把 critical 判断放宽成「任何表达式都接受」→ 前向引用用例必须红；
- 去掉 `--max-rep` 判断 → 大计数用例必须被挡住（超时或 OOM 都算未通过）。

## 验收标准

- Debug / Release ctest 全绿（当前 277，预计 +8～12）。
- `unit_tests.py` 全绿，新增条数与上表一致。
- 五道门禁全绿；诊断码总数与覆盖率按实际调用点重算并写进 ADR/卡。
- MBR 用例与 `nasm -f bin` 逐字节一致。
- `times: db 1` 与 `db times` 的既有语义零变化（D8 回归）。

## 风险

- **`$$` 在 `org` 后置时的语义**：当前 `org` 必须是第一条汇编语句，故
  `$$` 无歧义。实现时在取值处留注释，说明若放开 `org` 后置则需重新定义。
- **大计数的内存**：必须「先判上限、再分块写」，不能先 `malloc(count*size)`。
- **与 `%rep` 的叠加**：`%rep 2 / times 3 db 0 / %endrep` 会先被 pp 复制成
  两行 `times`，这是自然结果，不额外处理。

## 实际改动

- `src/lang_ast.h` / `src/lang_ast.c`：新增 `LANG_EXPR_SECBASE`（`$$`），与既有
  `LANG_EXPR_CURRENT`（`$`）同属「仅在汇编期求值」一类；`lang_expr_free` 一并
  放行。
- `src/lang_parser.c`：`parse_atom` 按「相邻两个 `$`」识别 `$$`——词法器把每个
  `$` 切成独立标点，判据是 `peek(1)` 也是 `$`。新增 `lang_parse_expr_prefix()`
  （解析一个前缀表达式并返回消耗的记号数）：`lang_parse_expr_tokens` 要求吃完
  整个切片，而 `times` 需要在语句内部找「计数与 body」的分界，两者不能共用。
- `src/lang_asm.c`：
  - `asm_stmt_inner()` 拆成「剥标签 + `asm_body()`」两层，`times` 分支对同一段
    body 反复调 `asm_body()`；第一趟/第二趟的区分仍在 `asm_body` 内部，`times`
    不重复判断。
  - `asm_times()`：布局期求值。`first_unresolved()` 在求值前扫表达式，把前向
    引用与未定义统一报 `AS242` 并点名符号（若放任落到 `asm_eval` 的 `AS012`，
    文案会丢掉「布局期不满足」这层约束）；负数与超上限报 `AS243`；body 白名单
    拒收位置类伪指令、嵌套 `times` 与带标签 body。
  - eval 的两处（标量求值、带 refs 的求值）补 `SECBASE`，取值
    `a->org_base + a->secs[sec].file_off`（不含节内偏移）；`expr_has_symbol()`
    把它计入引用符号，于是 `align $$` 仍按「必须是常量」拒绝。
  - `Asm.max_rep` 字段 + `asm_init(..., max_rep)` 参数，值来自
    `LangAsmOptions.max_rep`（0 表示回落 `TATUM_DEFAULT_MAX_REP`）。
- `src/lang_run.c`：主路径把 `opt->max_rep` 传进 `aopt`；交互式路径
  （`tatum-dbg`）不设，走默认。
- `src/diag_codes.def`：`AS242`（error）、`AS243`（error）；`docs/diagnostics.md`
  重生成 → **446 码 / 665 调用点 / 覆盖率 665/665**。
- 测试：`tests/unit_tests.py` 新增 `TestTimes`（17 条）并登记进
  `INLINE_TEST_CLASSES`；golden 新增 `golden_times_mbr`、`golden_times_mbr_grow`、
  `golden_times_forward_ref`（`run_fail`，`PASS_REGULAR_EXPRESSION
  "AS242.+later' is not defined yet"`）。
- 文档：ADR-0073（新增，v0.2）、`adr/README`（0.82）、`03-requirements` FR-102
  置 `已实现`、`07-traceability` 同步、`syntax-v0.1` §9.2（`$$` / `times` 两条，
  并改写 `resb` 那条指明分工）、`keywords` 前端能力清单、`guide-user-manual`
  §9.3 与 A.5（删掉「不支持 `times`」的旧说明）。

验证（2026-11-22）：两份 MBR 源与 `nasm -f bin` 产物**逐字节相同**；
`times_mbr_grow` 把 2 字节指令换成 3 字节后产物**仍是 512 字节**、签名仍在偏移
510（手算常量版本在这里会变 513 且不报错）。

## 偏离项

- **D7 清单口径改了**：原写「按展开后逐条记」，实现改为「`times 3 nop` 记
  **一行**、字节 `90 90 90`、类别跟随 body（`INSN`/`DATA`）」。理由是清单的
  `stmts − insns − data` 统计口径要自洽——逐条记会让 `stmts` 比源文件语句数多，
  而地址列本来就逐字节递增，逐条记只重复信息。ADR-0073 D7 已按实现改写。
- **没有新增 `TATUM_DEFAULT_MAX_REP` 的 CLI 措辞**：`--max-rep` 复用既有选项名，
  未另起 `--times-limit`，避免同一语义两个开关。
- **`resb` 的 `AS129` 未放宽**：方案里的替代方案 B（让 `resb` 也能吃 `$-$$`）
  未做——放宽会动填充语义与对象格式的 `.bss` 处理，收益被 `times` 完全覆盖。
- **`db times` 用例未单独成测试**：`times` 作符号名依赖「不在语句起始位置」
  这一条件，`times: db 1`（作标签）与 `start: times 3 nop`（带标签前缀）两条已
  覆盖上下文关键字的两侧，再补一条 `db times` 需先定义同名符号才有意义，
  收益不足。
