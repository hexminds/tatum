---
card_id: TC-146
title: 清单（-l）展开链调用点、循环序号与 nobits 占用
level: L2
status: Draft
owner: funnyddq
created: 2026-11-27
related_adr: [ADR-0106]
related_task: [TC-091, TC-093, TC-094]
related_inv: [INV-05]
---

# TC-146 清单（`-l`）展开链调用点、循环序号与 nobits 占用

> 设计见 ADR-0106（`Proposed`）。本卡在 ADR 转 `Accepted` 后开工。
> 三条都是**展示层**增强：不改产物字节、不加诊断码、不动 CLI。

## 目标

1. **每层宏的调用点**：链上每个宏名后面缀 `(文件:行)`，
   形如 `%m (a.asm:12) <- %outer (main.asm:3)`。数据来源是 `%line` 标记里
   新增的 `"#at" "<file>" "<line>"` 三元组，按宏帧顺序（inner→outer）出现。
2. **循环序号**：`%rep` 写 `@<i>/<n>`（总数已知）；`%while`/`%for` 也进链
   （`@1`、`@2`…），但它们总数未知，显示为 `@2/?`。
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
  或在同一处追加 `"#at" ...`；`%for`/`%while` 帧置 `iteration`。
- `src/lang_ir.h` / `src/lang_ir.c`：`LangSrcMark` 增 `ats` 数组；
  `lang_srcmark_parse()` 认 `#at`；显示串拼接时把 `(file:line)` 缀到宏名后。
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

- [ ] ADR-0106 转 `Accepted`、本卡转 `Confirmed`
- [ ] 三层嵌套宏的清单出现三段 `(文件:行)`，与源文件对得上
- [ ] `%rep 5` 的链显示 `@1/5`…`@5/5`；`%while` 显示 `@1/?`
- [ ] `nobits` 段 `resb 16` 行显示 `; 占 16 字节`；`db` 行**不**显示
- [ ] 不带 `%line` 时清单与改动前逐字节相同
- [ ] 手写旧形态 `%line ... "m" "@2"` 仍被接受（向后兼容）
- [ ] golden 差异只有上述三类文本；产物字节零变化
- [ ] Debug/Release CTest、`unit_tests.py`、三判据、七道门禁全绿
- [ ] 诊断码不变；受控文档/状态/编年/ADR 索引同步

## 实际改动 / 偏离项

尚未开工；实施后填写。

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
