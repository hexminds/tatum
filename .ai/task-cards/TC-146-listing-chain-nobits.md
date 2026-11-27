---
card_id: TC-146
title: 清单（-l）展开链调用点、循环序号与 nobits 占用
level: L2
status: Completed
owner: funnyddq
created: 2026-11-27
related_adr: [ADR-0106]
related_task: [TC-091, TC-093, TC-094]
related_inv: [INV-05]
---

# TC-146 清单（`-l`）展开链调用点、循环序号与 nobits 占用

> 设计见 ADR-0106（`Accepted`，0.2 修订：D3 作废、`?` 形态删除）。
> 三条都是**展示层**增强：不改产物字节、不加诊断码、不动 CLI。

## 目标

1. **每层宏的调用点**：链上每个宏名后面缀 `(文件:行)`，
   形如 `%m (a.asm:12) <- %outer (main.asm:3)`。数据来源是 `%line` 标记里
   新增的 `"#at" "<file>" "<line>"` 三元组，按宏帧顺序（inner→outer）出现。
2. **循环序号**：`%rep` 写 `@<i>/<n>`（总数已知）；解析侧同时接受旧形态
   `@<n>`（总数未知，原样显示）。**`%while`/`%for` 不存在**，ADR-0106 0.2
   已作废原来的 D3。
3. **`nobits` 占用**：`b_len == 0 && size > 0` 的行在源码后追加
   `; 占 <N> 字节`（`res*` 与 `nobits` 段的 `align` 都走这条）。

## 依据

- ADR-0106 D1–D5。
- `src/preproc.c`：`marker_chain_text()` / `marker_defs_text()` 的现有写法。
- `src/lang_ir.c`：`lang_srcmark_parse()` 的 `#def` 分支与显示串拼接。
- `src/lang_asm.c`：行记录里的 `size`（第一趟布局）与 `b_len`（第二趟）。
- `docs/syntax-v0.1.md` §9.7 登记的三条限制。

## 变更级别与理由

**L2**。理由：清单文本是用户可见输出，`%line` 标记是 preproc 与 lang 之间
的既有契约（ADR-0064/0070），两者都要改；带 `%line` 的 golden 用例会变。
不改产物字节、不改诊断码、不动公共头。

## 影响文件

- `src/preproc.c`：`marker_chain_text()` 写 `@<i>/<n>`；新增 `marker_at_text()`
  追加 `"#at" ...`（遍历条件与链的宏名分支逐字相同）；`%rep` 帧记总轮数。
- `src/lang_ir.h` / `src/lang_ir.c`：`LangSrcMark` 增 `ats` 数组；
  `lang_srcmark_parse()` 认 `#at`，并把尾随字段改成「先收集、后拼串」两趟
  （`#at` 出现在链之后，一趟拼不出来）；显示串拼接时把 `(file:line)` 缀到
  宏名后。
- `src/lang_asm.c`：清单渲染对 `b_len == 0 && size > 0` 追加占用注解。
- `tests/unit/test_lang_ir.c`（或现有最近的文件）：`#at` 解析与显示串单测。
- `tests/golden/`：带 `%line` 的用例重生成；新增 `res*`/`align` 的清单用例。
- `docs/syntax-v0.1.md` §9.7、`docs/reference/`（清单章节）、状态与编年。

## 不做（白名单外）

- 不改 `tatum-dbg`（它没有清单）。
- 不给 `-l` 加新命令行开关或配置键；不做 JSON/HTML 结构化输出。
- 不改诊断附注（`PP105`）的形态——那是另一条链路。
- 不新增诊断码；畸形标记仍走现有 `PA`/`LX` 码。

## 实施步骤（红 → 绿）

1. **红阶段**：先写单测与 golden 断言（`@2/5`、`(a.asm:12)`、`; 占 16 字节`
   三个形态），确认它们在当前实现上失败，记下失败数。
2. **绿阶段**：先改 `preproc` 侧写标记（此时 lang 侧还不认，显示串会多出
   裸 `#at`——用单测钉住「不认识就当宏名」的旧行为，确认它不会崩），再改
   `lang_ir` 解析，最后改清单渲染。
3. **收口**：golden 重生成并逐条核对（只应多出这三类文本，字节列与地址列
   不变）；七道门禁 + Debug/Release CTest + 三判据。

## 验收

- [x] ADR-0106 转 `Accepted`、本卡转 `Confirmed`
- [x] 三层嵌套宏的清单出现三段 `(文件:行)`，与源文件对得上
- [x] `%rep 5` 的链显示 `@1/5`…`@5/5`；手写旧形态 `@2` 仍显示 `@2`
- [x] `nobits` 段 `resb 16` 行显示 `; 占 16 字节`；`db` 行**不**显示
- [x] 不带 `%line` 时清单与改动前逐字节相同
- [x] 手写旧形态 `%line ... "m" "@2"` 仍被接受（向后兼容）
- [x] golden 差异只有上述三类文本；产物字节零变化
- [x] Debug/Release CTest、`unit_tests.py`、三判据、七道门禁全绿
- [x] 诊断码不变；受控文档/状态/编年/ADR 索引同步

## 实际改动 / 偏离项

**实施完成（2026-11-27）。** 两处设计偏离已回写 ADR-0106 §7：

1. **D3 整条作废**：开工前复核发现 tatum 没有 `%while`/`%for`——
   `pp_directive_depth()` 对这两个名字落到 `PP070 unknown directive`，
   全仓也没有按它们建帧的代码。0.1 版的 D3 与 `@<i>/?` 的问号形态一并
   删除（后者是永远不出现的死形态）。
2. **`lang_srcmark_parse()` 改两趟**：`#at` 出现在链字段之后，一趟
   「边解析边拼串」拿不到位置。第一趟收集 `MarkerChainItem`/`ats`/`defs`，
   第二趟统一拼显示串。

实现要点：

- `src/preproc.c`：`TraceFrame` 增 `iter_total`（`%rep` 建帧时写入，
  `int64` 钳位到 `INT_MAX`）；`marker_chain_text()` 写 `"@<i>/<n>"`；
  新增 `marker_at_text()`，遍历条件与链的宏名分支互为补集
  （`iteration > 0 || !name` 跳过）→ 第 k 个 `#at` 严格对应第 k 个宏名；
  `mark_output_line()` 把 `#at` 纳入去重键并写在链与 `#def` 之间。
- `src/preproc.h`：新增 `last_marker_ats`（去重键用）。
- `src/lang_ir.{c,h}`：`LangMacroAt`/`LangMacroAts`、`LangSrcMark.ats`；
  `marker_dec`/`marker_iter_ok` 统一十进制正整数判据；两趟解析；
  `lang_srcmap_push()` 增两个参数。
- `src/lang_exec.c`：传参与 push 后的数组释放（顺带修掉 `defs` 的既有泄漏，
  `lang_srcmap_build()` 同）。
- `src/lang_asm.c`：`b_len == 0 && size > 0` 的行追加 `; 占 N 字节`
  （在链注释之前）。

`#at` 的语义要留意：宏体所有行的 `line_no` 都等于调用行号（`__LINE__`
口径），所以**同一条语句触发的多层宏，`#at` 全相同**——这是设计而非
缺陷；跨文件（`%include`）或手写标记才有区分度。

测试：`test_lang_asm` 8900 → **8933**（红阶段 11 项失败）、
`unit_tests.py` 414 → **417**（新类 `TestListingChain`）；四个 golden
期望更新，`golden_asm_pipeline_bin` 仍逐字节相同。

## 风险

- **`%line` 变长**：每层多一个三元组，8 层上限下标记行会明显变长；若
  某条 golden 按行比对，会看到整行差异而不是局部差异——先确认差异只有
  尾随字段。
- **`#at` 与 `#def` 顺序耦合**：两者都按宏帧顺序、各自截断，渲染时靠
  「同一个遍历顺序」对齐。若将来某一侧跳过条件变了，位置会错配——单测要
  覆盖「只有 `#at`」「只有 `#def`」「两者都有且层数不同」三种。
- **`%while` 给序号会改变去重键**：ADR-0070 D3 的去重键含链，`%while` 的
  两轮从此不同键——这正是想要的（原来会误判成同一轮），但要确认没有别的
  地方依赖旧行为。
