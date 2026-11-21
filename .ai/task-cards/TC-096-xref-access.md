---
card_id: TC-096
title: 清单 xref 的访问分类与 obj 格式引用补齐
level: L2
status: Done
owner: funnyddq
created: 2026-11-21
related_adr: [ADR-0065, ADR-0062, ADR-0034, ADR-0028]
related_task: [TC-095, TC-093]
related_inv: []
---

# TC-096 清单 xref 的访问分类与 obj 格式引用补齐

## 目标

两件事，一次做完：

1. **缺陷**：obj 格式（elf64/elf32/win64/win32/macho64/macho32）的 `; xref`
   只记得住分支目标——`asm_eval_refs()` 不记引用、第一趟又被
   `eval_maybe_symbol()` 的符号短路跳过。实测 `-f elf64` 下 `msg` 的 4 处
   引用全丢（`-f bin` 同一份源是 4 处全在）。
2. **功能**：`refs` 每个位置后面加一个访问标记 `R`/`W`/`RW`/`A`，数据源是
   新增的 `tools/xref_access.dat`（937 行，覆盖 1244 个 `(助记符, 操作数
   个数)` 组合里至少有一个可访存操作数的那些）。

## 依据

- ADR-0065（Accepted，2026-11-21；D1 先补 obj 引用、D2 四类访问、D3 数据源
  与覆盖率门禁、D4 访问类走参数不靠全局状态、D5 显示 `行:列 R`、D6 不覆盖）
- ADR-0062（`行:列`）、ADR-0034（xref 去重与排序）、ADR-0028（附录节）
- 用户在卡片中的选择：「真做读/写」→「`行:列 R`」+「四类 R/W/RW/A」

## 变更级别与理由

L2：改 `-l` 的生成物契约（`refs` 列的格式），并新增一张逐助记符数据表 +
生成器校验，按 `process/change-control.md` §1 要 ADR + 任务卡。

## 实现要点

1. **D1 单独提交**：`asm_eval_refs()` 的 `LANG_EXPR_IDENT` 分支补
   `asm_note_ref()`。去重键不变；`-f bin` 不过这条路，既有 bin golden 零改动。
   验收用 §1.1 的 elf64 例子。
2. **`RefAccess` 贯穿求值链**：`asm_eval` / `asm_eval_refs` / `eval_write` /
   `eval_maybe_symbol` / `mem_analyze` 各加一个 `RefAccess` 参数，
   `asm_note_ref()` 从参数取类——用参数是为了让编译器逐个点名调用点。
3. **`tools/xref_access.dat`**：`助记符[:操作数个数]` + 每个操作数一个字母
   （`r`/`w`/`x`/`a`/`-`）；`gen_insn_tables.py` 解析、校验（缺项 / 字母个数
   不符 / 可访存位置写 `-` 一律报错退出），并生成 `InsnForm.acc`
   （4 操作数 × 3 位）。
4. **取类**：内存操作数走 `form_op_access()`（解码 `f->acc`）；立即数、分支
   目标、远指针、数据初值、`times`/`org`/`align` 计数一律 `A`。
5. **渲染**：`refs` 打印成 `4:13 R`；去重键扩成 `(行, 列, 访问)`，排序键在
   `(行, 列)` 之后加访问序号（`R` < `W` < `RW` < `A`），宏体内仍只到行
   （`9 R`）。

## 验收

- elf64 例子：`; xref` 里 `msg` 的 4 处全在并与 `-f bin` 一致；
  `-f bin` 的既有输出逐字节不变（访问标记除外）；
- 单测：`mov [m],r`=W、`mov r,[m]`=R、`add [m],i`=RW、`cmp [m],i`=R、
  `push [m]`=R、`lea r,[m]`=A、`jmp m`=A、`xchg`/`bts`/`cmpxchg`=RW、
  `bt`=R、`imul:1`=R 与 `imul:2`=RW、x87 的 `fld`/`fstp`/`fadd`、
  SSE 的 `movaps`(W)/`punpcklbw`(RW)/`pshufd`(W)/`shufps`(RW)、
  AVX 的 `vaddps`(W)、`dq msg`=A；
- 宏体内两处不同类引用映射到同一调用点行时两条都保留（`9 R, 9 W`）；
- `lang_listing` golden 更新；`check_insn_tables` 能发现「表里删一条」；
  Debug/Release ctest 各 262/262；七道门禁全绿；`syntax` §9.5.1、
  FR-95、traceability、`development-status`、`development-log` 同步。

## 实际改动 / 偏离项（完成后填写）

**改动**：

- `src/lang_asm.c`（主体）：
  - 新增 `RefAccess`（`NONE`/`READ`/`WRITE`/`RW`/`ADDR`）+ `ref_access_text()`；
    `XrefRec` / `XrefPos` / `SrcRef` 各加 `acc`，去重键扩成 `(行, 列, 访问)`、
    排序键在 `(行, 列)` 后接 `R < W < RW < A`，渲染成 `", %d:%d %s"`（D5）。
  - `asm_eval()` / `asm_eval_refs()` / `eval_write()` / `eval_maybe_symbol()` /
    `mem_analyze()` 各加一个 `RefAccess` 参数（D4）；34 处调用点全部改名，
    由编译器点名——不留「漏设一处静默继承」的口子。
  - **D1**：`asm_eval_refs()` 的 `LANG_EXPR_IDENT` 分支补 `asm_note_ref()`。
    这是 obj 格式 xref 缺引用的正解（第一趟被 `eval_maybe_symbol()` 的符号
    短路、第二趟走 `eval_write()` 却不记，两头都漏）。
  - `op_access()`：用指针差 `op - a->cur_ol->ops` 还原操作数序号，再取
    `a->cur_acc` 的第 `3*idx` 位；`cur_ol` 为空或越界返回 `REF_ACC_ADDR`。
  - `Asm` 加 `cur_ol` / `cur_acc`：`emit_insn_form()` 入口设置，
    `asm_stmt_inner()` 每条语句入口清空（防止上一条指令的分类漏到下一条）。
  - `RipFix` 加 `acc`：64 位 `[msg]` 的求值推迟到 `resolve_rip_fixes()`，
    那时 `cur_ol` 已清，必须由 `emit_modrm()` 当场把类存进 fix。
- `tools/xref_access.dat`（新增）：937 条数据行 + 27 行注释头。键是
  `助记符` 或 `助记符:操作数个数`，每个操作数一个字母 `r`/`w`/`x`/`a`/`-`
  （`x` = 读改写、`a` = 只取地址、`-` = 该位置不适用）。
- `tools/gen_insn_tables.py`：新增 `ACC_PATH`、`ACC_CODE`、`load_xref_access()`、
  `mem_capable()`、`pack_xref_acc()`、`acc_fail()`；`InsnForm` 加
  `unsigned short acc`，按 3 位 × 4 操作数打包成 `0x%03X`。三条拒绝：缺项、
  字母个数与操作数个数不符、可访存位置写 `-`（D3 的覆盖率门禁）。
- `src/lang_insn_tables.h`：重新生成，2462 个形式全带 `.acc`。
- `tests/check_insn_tables.py`：`GEN_FILES` 加 `xref_access.dat`；为 18+12 条
  合成数据行补 `x` 存根（`_access_stubs()`，`seen` 去重、未知助记符用
  `groups.get()` 容错、`_ENC_FIRST` 补 `void`）；新增 `check_access_coverage()`，
  两条反例（删掉 `mov` 行 / 把 `mov` 改成 `- -`）要求生成器拒收且报错含
  `access`。
- `tests/unit/test_lang_asm.c`：+3 个用例块 / +6 条 CHECK——整数与分支矩阵
  （`mov` 双向、`add`/`cmp`/`push`/`lea`/`jmp`/`xchg`/`bts`/`bt`/`imul`/
  立即数/`dw` 共 13 条）、向量与 x87 矩阵（`movaps` 双向、`punpcklbw`、
  `pshufd`、`shufps`、`comiss`、`vaddps`、`vmovaps`、`fld`/`fstp`/`fadd`/
  `fild`/`fistp`、`setz`、`pop` 共 17 条）、宏体同点两访问（`msg 3 R, 3 W`）。
- `tests/golden/expected/lang_listing.lst`：唯一动到的既有 golden，
  `msg 6:13` → `msg 6:13 A`。
- 文档 9 份：`docs/adr/0065-xref-access.md`（新增）+ `adr/README.md`、
  `syntax-v0.1.md` §9.5.1、`03-requirements.md`（FR-95）、`07-traceability.md`、
  `development-status.md`、`development-log.md`、`guide-user-manual.md`（+`.tex`）、
  `design-insn-tables.md`。

**偏离 2 处**：

1. 卡片要点 4 写的是 `form_op_access()`，落地名是 `op_access()`。理由：它不只
   服务 `InsnForm` 里的形式，还要覆盖立即数、分支目标、远指针、数据初值、
   `times`/`org`/`align` 计数这些「没有 form 也在求值」的点；叫 `op_access()`
   才贴合「按操作数位置取类」的实际职责。口径未变。
2. `-f elf64` 第一版五个引用**全成 `A`**：RIP 相对回填发生在
   `resolve_rip_fixes()`，那时 `cur_ol` 已清，`op_access()` 退化成
   `REF_ACC_ADDR`。补 `RipFix.acc` 后正确。这是 D4「不靠全局状态」的延伸——
   凡把求值推迟到指令之后的地方，类必须跟着数据一起走。

**既有断言翻面 7 条**（访问字母让旧文本全部失效，按「改口径要翻面不能只删」
逐个改）：`4:13`→`4:13 A`、`5:8, 9`→`5:8 A, 9 A`（两处）、`3:8`→`3:8 A`、
`A 5:8, 6:8`→`A 5:8 A, 6:8 A`、`B 5:12`→`B 5:12 A`、
`C 7:8, 7:12`→`C 7:8 A, 7:12 A`。

**验证**：`test_lang_asm` 8703 → **8709**；Debug / Release ctest 各 **262/262**；
七道门禁全绿（`check_docs` 118 docs / 117 ids / 2102 id refs / 102 requirements /
65 ADRs；`gen_diag_codes --check` 440 码 / 覆盖率 635/635；`check_insn_tables`
18 invalid + 12 valid + 2 覆盖率反例）。手测同一份源两个格式：
`-f elf64` 得 `msg 5:14 A, 6:15 R, 7:15 A, 8:10 W, 9:16 RW`，
`-f bin` 得 `msg 4:13 A, 5:14 R, 6:10 W, 7:15 RW`——**obj 的四处引用不再丢**，
且两侧访问类逐条一致。
