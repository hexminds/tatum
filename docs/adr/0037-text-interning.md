---
title: 文本驻留池（记号文本改为借用）
adr_id: ADR-0037
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-19
source_of_truth: true
---

# ADR-0037 文本驻留池

- **状态**：Accepted（用户 2026-11-19 选「做记号驻留 + arena」）
- **日期**：2026-11-19
- **影响范围**：新增 `src/lang_pool.{h,c}`；`lang_lexer`、`lang_parser`、
  `lang_exec`、`lang_ast`、`lang_ir`、`lang_asm` 的文本字段与释放路径；
  契约文档 [`design-text-pool.md`](../design-text-pool.md)

## 1. 背景与问题

同一段源码文字在前端被复制 3–4 次（词法、解析、汇编的 `merge_local_refs`、
执行的 `tb_push_clone`），每份都是一次独立 `malloc`。实测（Release，
20 万行合成语料）：

| 阶段 | 峰值内存 |
| --- | --- |
| 只词法（`--dump-tokens`） | 87 MB |
| 前端全流程（`--emit-asm`） | 156 MB |
| 完整汇编 | 159 MB |

同规模 NASM 13 MB。逐记号 `malloc` 的头部开销与 size class 取整，把 4 字节的
`mov` 放大到 32 字节；四份就是 128 字节。

## 2. 决策

### D1 新增 `LangPool`：内容去重 + 分块 arena

```c
LangPool   *lang_pool_new(void);
void        lang_pool_free(LangPool *pool);
const char *lang_pool_intern(LangPool *pool, const char *s, size_t n);
```

- 开放寻址表（FNV-1a）做**内容去重**：相同内容返回同一指针。寄存器名、
  助记符、标点、常用立即数的重复率极高，百万级记号收敛到几千个不同串。
- 字符串本体来自 `8 KiB` 分块 arena，`lang_pool_free` 一次释放；不逐项
  `free`，也不为每个串留 malloc 头。
- 与 `lang_symbol`（ADR-0033）、xref（ADR-0034）、`Scope`（ADR-0035）同一套
  FNV-1a + 开放寻址；区别是**值本身**也是池分配的，不再单独持有。

### D2 记号与 AST 的文本字段改为借用

`LangTok.text`、`LangExpr.u.text`、AST/IR 语句的记号文本、模块里各类名字
全部改成 `const char *`，**指向池**。释放路径（`lang_tokvec_free`、
`lang_toklist_free`、`lang_expr_free`、`lval_free`、`lang_ir_free`）里对应的
`free` 全部删除。

原则写在契约文档 §2.2：**活不过「一次前端跑完」的借池，要活到对象文件写出的
自己持有**。所以汇编符号表（`LangSymbol.name`）、对象文件符号与重定位名
（`LangObjSym.name`、`AsmReloc.name`）保持 `str_dup` 自有——它们的生命周期
比前端长。

### D3 `merge_local_refs` 降级为指针复制

它原先**每条语句**把操作数记号整段 `malloc` + 逐字符 `strcpy`。文本借用后
不需要复制内容：无 `.` 局部引用时直接返回原切片（零分配），有 `.` 时只为
合并出的 `主标.局部` 名字驻留一次。

这一条不改变「每趟重建记号数组」的事实——那是操作数解析缓存（另立卡）的事。

### D4 本批不做

| 项 | 为什么不在本批 |
| --- | --- |
| IR / AST 节点本身的 arena | 节点生命周期与「改一条语句」的粒度绑定，要重排 `lang_ir`、`lang_ast` 的构建；文本已占大头，先做文本 |
| 操作数解析结果缓存（同一语句解析 3–4 次） | 要引入「旁挂表 + 失效判据」，与 §3.2 的趟结构改动耦合，另立卡 |
| 把 `%` 前端的 `lexer.c` 也接进池 | 两条前端各自独立；`%` 前端不经过 `LangTok`，收益面小 |

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 只做 arena、不做驻留 | 去重才是大头：百万记号的文本里不同串只有几千个；只换分配器省的是头部开销，省不掉四份副本 |
| 只做驻留、不做 arena | 每个不同串仍一次 `malloc`（几千次），收益接近；但 arena 让「不释放」成为契约的一部分，释放路径能整体删掉，代码更简单 |
| 引用计数 / 手动共享指针 | 引入跨层所有权协议，前端每个结构都要处理计数，出错面比「一个池」大得多 |
| 让 `LangTok.text` 指向源码缓冲区（切片） | 源码在词法后即释放（`lang_run_stream` 里 `sbuf_free(&src)`），且解析需要 `\0` 结尾的串；切片省内存但要改一遍「按长度比较」的全部代码 |

## 4. 后果

- **产物零变化**：所有文本内容一致，字节、诊断文案、清单输出都不变。
- 内存（实测，20 万行 Release）：完整汇编 159 → **131 MB**、`--emit-asm`
  156 → **128 MB**、`--dump-tokens` 87 → **69 MB**。文本副本从 4 份降到 1 份
  （去重后），逐记号 malloc 归零。
- 剩余地板是**记号数组本身**（三份 × ≈28 MB，叠加 `LangTokVec` 倍增容量），
  与文本无关——列为 D4 的后续项（节点/数组 arena、IR 别名 AST 切片）。
- 代码：`const char *` 化让「谁改文本」在类型层面不可写；释放路径变短。
  代价是**所有权不再由结构自身表达**，必须靠契约文档 + 池的生命周期纪律。
- 风险点集中在一处：漏删 `free` → 双重释放；漏驻留 → 悬垂指针。两者都
  不在编译期暴露，只能靠全量回归 + 内存实测 + 契约文档 §2.4 的清单。

## 5. 复审触发条件

- 若前端与汇编拆成两条库调用/两个进程，池的生命周期要拆；
- 若支持并行编译多个翻译单元，`LangPool` 需要每单元一份（现在就是），
  但共享会出问题（无锁）；
- 若语料形态变成「每个记号都是唯一长标识符」，去重率下降，§2.1 的分块
  策略要重新评估。

## 6. 依据

- [`design-text-pool.md`](../design-text-pool.md)（所有权契约）。
- 实测与验证：`docs/development-log.md` 的 TC-038 条目。
- 分析：`comparison/nasm-gap-analysis-2026-11.md` §4.1。
