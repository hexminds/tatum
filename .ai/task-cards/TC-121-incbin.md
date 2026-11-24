---
card_id: TC-121
title: NASM incbin 读入外部二进制文件
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-24
related_adr: [ADR-0085, ADR-0074, ADR-0078, ADR-0069]
related_task: [TC-120]
related_inv: [INV-01]
---

# TC-121 NASM `incbin` 读入外部二进制文件

## 目标

消掉 `nasm_syntax_matrix` 的 `gap:incbin`：在 `--syntax=nasm` 下支持
`incbin "file"[, skip[, count]]`，判据是与 NASM 3.02 逐字节相同。tatum
默认方言仍报 `AS121`。

## 依据

- 事实与源码取证：ADR-0085 §2（NASM 3.02 逐字节样本与 `I_INCBIN` 分支）。
- 决策与理由：ADR-0085 D1–D8。
- 防漂移：`tests/compare_nasm/nasm_syntax_matrix.py` 删除 `incbin` 的
  `gap`，新增 skip/count、表达式、`times` 正例与语法/文件负例。

## 变更级别与理由

L2：跨 `lang_asm`（新伪指令 + 选项字段）与 `preproc`（名字表）两个模块，
新增 3 个诊断码，但不动指令编码表、对象格式与 CLI 契约；按
`change-control.md` §1 判为黄区。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `src/lang_asm.h`：`LangAsmOptions` 增加 `include_dirs` / `n_include_dirs`。
   - `src/lang_asm.c`：`Asm` 增加同名字段；`asm_init()` / `relax_step()`
     形参同步；新增 `asm_incbin()` 接在 `asm_body()` 的数据伪指令分支后；
     `nasm_opens_stmt()` 的语句头表加 `incbin`；`struc` 产出字节检查加
     `incbin`；`ASM_DIR_NAMES` 同步在 `src/preproc.c`。
   - `src/lang_run.c`：两处 `LangAsmOptions` 构造把 `-I` 目录传下去。
   - `src/diag_codes.def`：新增 `AS250`–`AS252`（生成物由脚本重生成）。
   - 测试：矩阵 + `tests/unit/test_lang_asm.c`。
2. **取向**：汇编层直接读文件，复用 `split_operands()` / `decode_quoted()` /
   `lang_parse_expr_tokens()` / `first_unresolved()` / `asm_eval()` /
   `check_nobits_write()`；第一趟只算长度，第二趟读字节；路径先字面、
   再 `-I` 目录；不引新模块，不改变两趟结构。
3. **兼容性与影响面**：只在 `--syntax=nasm` 生效，默认方言与既有字节
   不变；`%ifdirective incbin` 由 0 转 1（能力变化，已登记）；诊断码
   480 → 483，覆盖率表需重生成；`times` / `struc` / nobits 三处复用
   既有校验，不新增语义。
4. **被否决的方案与理由**：预处理层标准宏方案会让 `--frontend=lang`
   无法直接用 `incbin`（ADR-0085 A）；两方言都开放会推翻 ADR-0074 D3
   （B）；第一趟缓存文件会放大松弛轮内存（C）。
5. **验证方式**：NASM 3.02 `-f bin` 逐字节样本（ADR-0085 §2.2），
   矩阵 `incbin*` 全 `same`；负例两侧都拒（`nasm_err`）。

## 允许改动的文件（白名单）

- `src/lang_asm.c` / `src/lang_asm.h` / `src/lang_run.c` / `src/preproc.c`
- `src/diag_codes.def` / `src/diag_codes_table.h`（生成物，由脚本重生成）
- `tests/compare_nasm/nasm_syntax_matrix.py` / `tests/unit/test_lang_asm.c`
- `docs/adr/0085-incbin.md` / `docs/adr/0074-nasm-syntax-mode.md` /
  `docs/adr/README.md` / `docs/syntax-v0.1.md` / `docs/diagnostics.md`（生成物）
- `docs/plan/roadmap.md` / `docs/development-status.md` /
  `docs/development-log.md` / `.ai/sessions/`
- `.ai/task-cards/TC-121-incbin.md`

## 明确禁止

- 不在 tatum 默认方言开放 `incbin`。
- 不改指令编码表 `insns.dat`、对象格式 writer 与 CLI 选项表。
- 不改 `tests/corpus/libjpeg-turbo-simd/` 的任何字节。
- 不手改生成物（`diag_codes_table.h` / `docs/diagnostics.md` 必须脚本重生成）。

## 测试计划（先于实现填写）

- 新增/修改的测试：`nasm_syntax_matrix.py` 的 `incbin`（`gap` → `same`）
  与新增 12 条用例；`tests/unit/test_lang_asm.c` 的 `TestNasmIncbin`。
- 红阶段命令与预期失败：`python tests/compare_nasm/nasm_syntax_matrix.py
  --tatum build/Debug/tatum --filter incbin --verbose` → 全部 `tatum_err`
  与 `EXPECT` 的 `gap` 冲突；新用例默认 `same` 也会失败。
- 失败路径：缺参、非字符串文件名、非数值 skip/count、四参数、文件不存在、
  负 skip/count、nobits 节、struc 内、tatum 方言（隔离断言）。

## 验收

- [ ] 红阶段：先写测试并看到失败（记录命令 + 失败数）
- [ ] 绿阶段：实现后相关测试全绿（记录命令 + 通过数）
- [ ] 按 `AGENTS.md` §2.2 对应行执行完整验证（Debug/Release CTest、
      `unit_tests.py`、七道文档门禁）
- [ ] 生成物已重新生成并通过检查脚本
- [ ] 受控文档已升版且本卡只做一轮 `+0.1`
- [ ] 提交信息含 type 前缀与编号锚点
- [ ] 无新增编译警告

## 需要同步的文档

- [ ] `docs/development-status.md`（快照）
- [ ] `docs/development-log.md`（编年条目）
- [ ] `docs/adr/README.md`、`docs/plan/roadmap.md`、
      `docs/syntax-v0.1.md` §9.5、ADR-0074 §4.2

## 实际改动 / 偏离项（完成后填写）

- 按方案落地：`asm_incbin()`（`src/lang_asm.c`）+ `LangAsmOptions` /
  `Asm` 的 `-I` 搜索目录字段与三处接线（`asm_init()`、`relax_step()`、
  `lang_run.c` 两处构造）+ `ASM_DIR_NAMES[]` 加 `incbin` +
  `AS250`–`AS252` 三个新码。另把 `first_unresolved()` 改为同时认
  NASM `equ` 常量——否则 `incbin "f", X, X+1` 里布局期的 `X` 被误判
  未定义；`times` 也受益于这一修正（设计阶段未预见，记此偏离）。
- 测试：矩阵 89 → **101 条**，新增 12 条（`incbin-skip` 等）；
  `test_lang_asm` 8835 → **8862 checks**（含 `-I` 回退、方言隔离、
  6 类负例）。
- 红阶段证据：`python tests/compare_nasm/nasm_syntax_matrix.py --tatum
  build/bin/Debug/tatum.exe --filter incbin --verbose` → 13 条中 **8 条
  `tatum_err`**（`AS121`），`EXPECT` 不符 8。
- 绿阶段证据：同一命令 **13 条 0 不符**；全量矩阵 101 条 80 逐字节相同、
  0 不符，宏矩阵 186 条 183 same、语料 71/71 不退化。
- 诊断码 480 → **483**，覆盖 757 → **767**；生成物
  `src/diag_codes_table.h` / `docs/diagnostics.md` 由脚本重生成。
- 文档：ADR-0085（新）、ADR-0084 §4.2、ADR-0074 §4.2、ADR 索引、
  `syntax-v0.1.md` §9.5、roadmap §12、status、log 均同步并升版。
- 未解决：`-M` 依赖不含被嵌文件、相对路径按进程 CWD（ADR-0085 D8 的
  登记偏离，本卡不做）；`[es:0x10]` 的 moffs 形式仍未进矩阵。
